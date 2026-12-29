/*
 * Fast stdin/stdout probe binary for libpianola, matching iced_check probe format.
 * Input line: "<bitness> <hexbytes>"
 * Output line: "ERR <code>" or "len=<N> form=<F> vw=<W> mask=<M> z=<Z> b=<B> op0=... ..."
 */
#include <pno/dec.h>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *reg_name(pno_reg_t r) {
    static const char *gpr[] = { "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi",
                                 "r8","r9","r10","r11","r12","r13","r14","r15" };
    static const char *gpr8l[] = { "al","cl","dl","bl","spl","bpl","sil","dil",
                                   "r8b","r9b","r10b","r11b","r12b","r13b","r14b","r15b" };
    static const char *gpr8h[] = { "ah","ch","dh","bh" };
    static const char *seg[] = { "es","cs","ss","ds","fs","gs" };
    static char buf[32];
    if (r == PNO_REG_NONE) return "none";
    if (r <= PNO_REG_R15) return gpr[r];
    if (r == PNO_REG_RIP) return "rip";
    if (r == PNO_REG_EIP) return "eip";
    if (r >= PNO_REG_AL && r <= PNO_REG_R15B) return gpr8l[r - PNO_REG_AL];
    if (r >= PNO_REG_AH && r <= PNO_REG_BH) return gpr8h[r - PNO_REG_AH];
    if (r >= PNO_REG_ES && r <= PNO_REG_GS) return seg[r - PNO_REG_ES];
    if (r >= PNO_REG_XMM0 && r <= PNO_REG_XMM31) {
        snprintf(buf, sizeof buf, "xmm%u", (unsigned)(r - PNO_REG_XMM0));
        return buf;
    }
    if (r >= PNO_REG_K0 && r <= PNO_REG_K7) {
        snprintf(buf, sizeof buf, "k%u", (unsigned)(r - PNO_REG_K0));
        return buf;
    }
    if (r >= PNO_REG_MM0 && r <= PNO_REG_MM7) {
        snprintf(buf, sizeof buf, "mm%u", (unsigned)(r - PNO_REG_MM0));
        return buf;
    }
    if (r >= PNO_REG_ST0 && r <= PNO_REG_ST7) {
        snprintf(buf, sizeof buf, "st%u", (unsigned)(r - PNO_REG_ST0));
        return buf;
    }
    snprintf(buf, sizeof buf, "reg%u", (unsigned)r);
    return buf;
}

static int hexval(int c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int main(void) {
    char line[256];
    while (fgets(line, sizeof line, stdin)) {
        char *p = line;
        while (*p && isspace((unsigned char)*p)) p++;
        if (!*p || *p == '#') continue;
        unsigned bits = (unsigned)strtoul(p, &p, 10);
        while (*p && isspace((unsigned char)*p)) p++;
        uint8_t bytes[32];
        size_t n = 0;
        while (p[0] && p[1] && n < sizeof bytes) {
            int hi = hexval((unsigned char)p[0]);
            int lo = hexval((unsigned char)p[1]);
            if (hi < 0 || lo < 0) break;
            bytes[n++] = (uint8_t)((hi << 4) | lo);
            p += 2;
        }
        pno_dec_mode_t mode = bits == 64 ? PNO_DEC_MODE_64
                            : (bits == 32 ? PNO_DEC_MODE_32 : PNO_DEC_MODE_16);
        pno_dec_t dec;
        pno_ins_t ins;
        pno_dec_init(&dec, bytes, n, 0, mode);
        int rc = pno_dec_decode(&dec, &ins);
        if (rc <= 0) {
            printf("ERR %d\n", rc);
            continue;
        }
        const pno_form_desc_t *fd = pno_form_info(ins.form);
        printf("len=%d vw=%u mask=%u z=%u b=%u nops=%u",
               rc, (unsigned)ins.vec_width, (unsigned)ins.mask,
               (unsigned)ins.zero, (unsigned)ins.evex_b,
               fd ? (unsigned)fd->op_count : 0u);
        for (unsigned i = 0; i < 4; i++) {
            pno_opd_kind_t k = pno_ins_opd_kind(&ins, i);
            if (k == PNO_OPD_NONE) break;
            if (k == PNO_OPD_REG) {
                printf(" op%u=reg;%s", i, reg_name(pno_ins_opd_reg(&ins, i)));
            } else if (k == PNO_OPD_MEM) {
                pno_mem_t m = pno_ins_mem(&ins);
                char bname[32], iname[32];
                snprintf(bname, sizeof bname, "%s", reg_name(m.base));
                snprintf(iname, sizeof iname, "%s", reg_name(m.index));
                printf(" op%u=mem;base=%s;idx=%s;scale=%u;disp=0x%llx;vsib=%u;vw=%u;bc=%u;ew=%u",
                       i, bname, iname, (unsigned)m.scale,
                       (unsigned long long)m.disp, (unsigned)m.vsib,
                       (unsigned)m.vsib_width, (unsigned)m.broadcast,
                       (unsigned)m.element_width);
            } else if (k == PNO_OPD_IMM) {
                printf(" op%u=imm;0x%llx", i, (unsigned long long)pno_ins_opd_imm(&ins, i));
            } else if (k == PNO_OPD_REL) {
                printf(" op%u=rel;0x%llx", i, (unsigned long long)pno_ins_opd_rel(&ins, i));
            }
        }
        putchar('\n');
    }
    return 0;
}
