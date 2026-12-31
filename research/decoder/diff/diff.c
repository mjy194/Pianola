/*
 * Differential decoder harness: pno vs iced-x86 ground truth.
 *
 * Reads a boundary list produced by `iced_check dump` (offset, length,
 * mnemonic) and, for every boundary, decodes the same bytes with pno and
 * compares length, form metadata, operand kinds, registers, displacements
 * and immediates against the canonical iced description.
 *
 * Usage: diff <binary> <iced_dump> [--verbose] [--limit N]
 */
#include <pno/dec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* ---- iced canonical description parser ---- */

typedef struct {
    long len;
    char code[96];
    int nops;
    struct {
        char kind[16];
        char reg[16];
        char base[16], index[16];
        int scale;
        long long disp;
        unsigned long long imm;
    } op[5];
} iced_t;

static const char *field(const char *s, const char *key) {
    static char buf[64];
    size_t kl = strlen(key);
    const char *p = s;
    while ((p = strstr(p, key)) != NULL) {
        if ((p == s || p[-1] == ' ') && p[kl] == '=') {
            p += kl + 1;
            size_t i = 0;
            while (p[i] && !isspace((unsigned char)p[i]) && i < sizeof(buf) - 1) { buf[i] = p[i]; i++; }
            buf[i] = 0;
            return buf;
        }
        p += kl;
    }
    return NULL;
}

static int parse_iced(const char *line, iced_t *o) {
    memset(o, 0, sizeof *o);
    const char *p = strstr(line, "len=");
    if (!p) {
        unsigned long off;
        if (sscanf(line, "%lu %ld %95s", &off, &o->len, o->code) == 3)
            return 1;
        return 0;
    }
    o->len = strtol(p + 4, NULL, 10);
    p = strstr(line, "code=");
    if (!p) return 0;
    p += 5;
    size_t i = 0;
    while (p[i] && !isspace((unsigned char)p[i]) && i < sizeof(o->code) - 1) { o->code[i] = p[i]; i++; }
    o->code[i] = 0;
    /* operands */
    const char *q = line;
    while ((q = strstr(q, "op")) != NULL) {
        if (!(q[2] >= '0' && q[2] <= '9') || q[3] != '=') { q += 2; continue; }
        int idx = q[2] - '0';
        if (idx >= 5) { q += 2; continue; }
        const char *v = q + 4;
        char seg[256];
        size_t j = 0;
        const char *next_op = strstr(v, " op");
        size_t limit = next_op ? (size_t)(next_op - v) : strlen(v);
        if (limit >= sizeof(seg)) limit = sizeof(seg) - 1;
        while (j < limit) { seg[j] = v[j]; j++; }
        while (j > 0 && isspace((unsigned char)seg[j - 1])) j--;
        seg[j] = 0;
        char *semi = strchr(seg, ';');
        if (semi) { *semi = 0; snprintf(o->op[idx].kind, sizeof o->op[idx].kind, "%s", seg);
            const char *rest = semi + 1;
            if (strcmp(o->op[idx].kind, "reg") == 0) snprintf(o->op[idx].reg, sizeof o->op[idx].reg, "%s", rest);
            else if (strcmp(o->op[idx].kind, "mem") == 0) {
                const char *vfield;
                vfield = field(rest, "base");
                if (vfield) snprintf(o->op[idx].base, sizeof o->op[idx].base, "%s", vfield);
                vfield = field(rest, "idx");
                if (vfield) snprintf(o->op[idx].index, sizeof o->op[idx].index, "%s", vfield);
                vfield = field(rest, "scale");
                if (vfield) o->op[idx].scale = atoi(vfield);
                vfield = field(rest, "disp");
                if (vfield) o->op[idx].disp = (long long)strtoull(vfield, NULL, 16);
            } else o->op[idx].imm = strtoull(rest, NULL, 16);
        } else {
            snprintf(o->op[idx].kind, sizeof o->op[idx].kind, "%s", seg);
        }
        o->nops = idx + 1 > o->nops ? idx + 1 : o->nops;
        q += 2;
    }
    return 1;
}

/* ---- pno register naming ---- */

static const char *pno_reg_name(pno_reg_t r) {
    static const char *gpr[] = { "rax","rcx","rdx","rbx","rsp","rbp","rsi","rdi",
                                 "r8","r9","r10","r11","r12","r13","r14","r15" };
    static const char *gpr32[] = { "eax","ecx","edx","ebx","esp","ebp","esi","edi",
                                   "r8d","r9d","r10d","r11d","r12d","r13d","r14d","r15d" };
    static const char *gpr16[] = { "ax","cx","dx","bx","sp","bp","si","di",
                                   "r8w","r9w","r10w","r11w","r12w","r13w","r14w","r15w" };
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

/* ---- comparison ---- */
static long n_checked, n_len_ok, n_len_bad, n_unsup, n_invalid, n_invalid_agreed, n_trunc, n_error;
static long n_shape_bad, n_reg_bad, n_disp_bad, n_imm_bad;
static int verbose;
static int strict;
static int allow_unsupported;
static int limit = -1;
static unsigned long base_offset;
static FILE *report;

static void report_line(const char *what, unsigned long off, const char *iced,
                        const char *detail) {
    if (report) fprintf(report, "%s\t%lu\t%s\t%s\n", what, off, iced, detail);
}
static char compare_detail[256];
static int parse_reg_slot(const char *s, int *file, unsigned *slot) {
    static const char *gpr[16][5] = {
        { "rax", "eax", "ax", "al", "ah" }, { "rcx", "ecx", "cx", "cl", "ch" },
        { "rdx", "edx", "dx", "dl", "dh" }, { "rbx", "ebx", "bx", "bl", "bh" },
        { "rsp", "esp", "sp", "spl", NULL }, { "rbp", "ebp", "bp", "bpl", NULL },
        { "rsi", "esi", "si", "sil", NULL }, { "rdi", "edi", "di", "dil", NULL },
        { "r8", "r8d", "r8w", "r8b", NULL }, { "r9", "r9d", "r9w", "r9b", NULL },
        { "r10", "r10d", "r10w", "r10b", NULL }, { "r11", "r11d", "r11w", "r11b", NULL },
        { "r12", "r12d", "r12w", "r12b", NULL }, { "r13", "r13d", "r13w", "r13b", NULL },
        { "r14", "r14d", "r14w", "r14b", NULL }, { "r15", "r15d", "r15w", "r15b", NULL },
    };
    for (unsigned i = 0; i < 16; i++)
        for (unsigned j = 0; j < 5; j++)
            if (gpr[i][j] && strcmp(s, gpr[i][j]) == 0) {
                *file = 0; *slot = i; return 1;
            }
    if ((strncmp(s, "xmm", 3) == 0 || strncmp(s, "ymm", 3) == 0
         || strncmp(s, "zmm", 3) == 0) && s[3] >= '0' && s[3] <= '9') {
        *file = 1; *slot = (unsigned)strtoul(s + 3, NULL, 10); return 1;
    }
    if (strncmp(s, "k", 1) == 0 && s[1] >= '0' && s[1] <= '7') {
        *file = 2; *slot = (unsigned)(s[1] - '0'); return 1;
    }
    if (strncmp(s, "mm", 2) == 0 && s[2] >= '0' && s[2] <= '7') {
        *file = 3; *slot = (unsigned)(s[2] - '0'); return 1;
    }
    if (strncmp(s, "st", 2) == 0 && s[2] >= '0' && s[2] <= '7') {
        *file = 4; *slot = (unsigned)(s[2] - '0'); return 1;
    }
    if (strlen(s) > 2 && s[strlen(s) - 1] == 'l') {
        char alias[16];
        snprintf(alias, sizeof alias, "%.*sb", (int)(strlen(s) - 1), s);
        if (parse_reg_slot(alias, file, slot))
            return 1;
    }
    return 0;
}

static int pno_reg_matches(pno_reg_t got, const char *expected) {
    int gf, ef;
    unsigned gs, es;
    const char *actual = pno_reg_name(got);
    if (strcmp(actual, expected) == 0)
        return 1;
    return parse_reg_slot(actual, &gf, &gs) && parse_reg_slot(expected, &ef, &es)
        && gf == ef && gs == es;
}

/* Scalar extension checks must distinguish SS/SD even when the canonical
 * operands have identical register names. Use form IDs only when an operation
 * has multiple memory data widths absent from the dynamic operand. */
static const char *const vector_op_names[] = {
#define PNO_OP(name) [PNO_OP_##name] = #name,
#include <pno/vec_ops.def>
#undef PNO_OP
};
static int coverage_extension_matches(const iced_t *exp, const pno_ins_t *got,
                                    const pno_form_desc_t *fd) {
    if (got->form == PNO_FORM_MOV_R8_IMM8 || !strcmp(exp->code, "Mov_r8_imm8"))
        return got->form == PNO_FORM_MOV_R8_IMM8 && !strcmp(exp->code, "Mov_r8_imm8")
            && fd->op == PNO_OP_MOV && fd->width == 8 && got->vec_width == 0;
    if ((unsigned)fd->op >= sizeof(vector_op_names) / sizeof(vector_op_names[0]))
        return 1;
    const char *name = vector_op_names[fd->op];
    /* Require semantic matching even if a new encoding accidentally selects
     * an older form outside the operation whitelist below. */
    int coverage_expected = !strcmp(exp->code, "VEX_Vdivss_xmm_xmm_xmmm32")
        || !strcmp(exp->code, "Movupd_xmmm128_xmm")
        || !strcmp(exp->code, "Movupd_xmm_xmmm128")
        || !strcmp(exp->code, "Fsubr_m64fp")
        || !strcmp(exp->code, "Cvtss2si_r64_xmmm32")
        || !strcmp(exp->code, "Cvtss2si_r32_xmmm32")
        || !strcmp(exp->code, "Minss_xmm_xmmm32")
        || !strcmp(exp->code, "Addps_xmm_xmmm128")
        || !strcmp(exp->code, "Cvtsd2si_r64_xmmm64")
        || !strcmp(exp->code, "Cvtsd2si_r32_xmmm64")
        || !strcmp(exp->code, "Fcompp")
        || !strcmp(exp->code, "Fprem1")
        || !strcmp(exp->code, "Fucompp")
        || !strcmp(exp->code, "Fdivr_m64fp")
        || !strcmp(exp->code, "Fldl2t")
        || !strcmp(exp->code, "Fdivr_m32fp")
        || !strncmp(exp->code, "VEX_Vunpckhpd_", 14)
        || !strncmp(exp->code, "VEX_Vpermilpd_", 14)
        || !strncmp(exp->code, "Cvtpd2ps_", 9)
        || !strncmp(exp->code, "Cvttpd2dq_", 10)
        || !strncmp(exp->code, "Cvtdq2pd_", 9)
        || !strcmp(exp->code, "Maxss_xmm_xmmm32")
        || !strcmp(exp->code, "Minsd_xmm_xmmm64")
        || !strcmp(exp->code, "Fdiv_m64fp")
        || !strcmp(exp->code, "Fldlg2")
        || !strcmp(exp->code, "Fdivr_sti_st0")
        || !strcmp(exp->code, "Fldl2e")
        || !strcmp(exp->code, "Fcmovbe_st0_sti")
        || !strncmp(exp->code, "VEX_Vextractps_", 15)
        || !strncmp(exp->code, "VEX_Vcvtpd2ps_", 14)
        || !strncmp(exp->code, "VEX_Vfmadd213pd_", 16)
        || !strncmp(exp->code, "VEX_Vmovddup_", 13)
        || !strncmp(exp->code, "Maxsd_", 6)
        || !strcmp(exp->code, "Ffreep_sti")
        || !strcmp(exp->code, "Fldln2")
        || !strcmp(exp->code, "Fxtract")
        || !strncmp(exp->code, "Fnstsw_", 7)
        || !strncmp(exp->code, "VEX_Vucomiss_", 13)
        || !strcmp(exp->code, "Fyl2x") || !strcmp(exp->code, "Fprem")
        || !strcmp(exp->code, "Fcmovnu_st0_sti") || !strcmp(exp->code, "Fdivr_st0_sti")
        || !strncmp(exp->code, "Unpckhpd_", 9) || !strcmp(exp->code, "F2xm1")
        || !strncmp(exp->code, "VEX_Vfmadd132pd_", 16) || !strncmp(exp->code, "VEX_Vmulss_", 11)
        || !strncmp(exp->code, "VEX_Vcomiss_", 12) || !strncmp(exp->code, "VEX_Vunpcklpd_", 14)
        || !strcmp(exp->code, "Fsub_m64fp") || !strcmp(exp->code, "Fadd_m64fp") || !strncmp(exp->code, "Cmpss_", 6)
        || !strcmp(exp->code, "Fcmovnbe_st0_sti") || !strncmp(exp->code, "VEX_Vmulpd_", 11)
        || !strcmp(exp->code, "Fsubr_m32fp") || !strcmp(exp->code, "Fcomp_m64fp")
        || !strcmp(exp->code, "Fadd_m32fp")
        || !strcmp(exp->code, "Fistp_m32int") || !strcmp(exp->code, "Fistp_m64int")
        || !strcmp(exp->code, "Fyl2xp1") || !strcmp(exp->code, "Movlps_m64_xmm")
        || !strncmp(exp->code, "Andnps_", 7) || !strncmp(exp->code, "Unpcklps_", 9)
        || !strncmp(exp->code, "Mulpd_", 6) || !strncmp(exp->code, "Addpd_", 6)
        || !strncmp(exp->code, "Subpd_", 6) || !strncmp(exp->code, "Divpd_", 6)
        || !strncmp(exp->code, "Packuswb_", 9) || !strncmp(exp->code, "Pinsrw_", 7)
        || !strncmp(exp->code, "Psrlw_", 6) || !strncmp(exp->code, "Psllw_", 6)
        || !strncmp(exp->code, "Psrld_", 6)
        || !strcmp(exp->code, "Fcmovb_st0_sti") || !strcmp(exp->code, "Fcmovu_st0_sti")
        || !strcmp(exp->code, "Fcmovnb_st0_sti") || !strcmp(exp->code, "Fdiv_m32fp")
        || !strcmp(exp->code, "Fst_m64fp") || !strcmp(exp->code, "Xend")
        || !strncmp(exp->code, "Popcnt_", 7) || !strncmp(exp->code, "Crc32_", 6)
        || !strncmp(exp->code, "Adcx_", 5) || !strncmp(exp->code, "Adox_", 5)
        || !strncmp(exp->code, "VEX_Vaddss_", 11);
    int x87_extension = name && (!strcmp(name, "FCOMPP") || !strcmp(name, "FPREM1") || !strcmp(name, "FUCOMPP") || !strcmp(name, "FLDL2T") || !strcmp(name, "FDIV") || !strcmp(name, "FLDLG2") || !strcmp(name, "FLDL2E")
        || !strcmp(name, "FCMOVBE") || !strcmp(name, "FCMOVB") || !strcmp(name, "FCMOVU") || !strcmp(name, "FCMOVNB") || !strcmp(name, "FST")
        || !strcmp(name, "FFREEP")
        || !strcmp(name, "FLDLN2")
        || !strcmp(name, "FXTRACT")
        || !strcmp(name, "FNSTSW") || !strcmp(name, "FYL2X") || !strcmp(name, "FPREM")
        || !strcmp(name, "FCMOVNU") || !strcmp(name, "FDIVR") || !strcmp(name, "F2XM1")
        || !strcmp(name, "FADD") || !strcmp(name, "FMUL")
        || !strcmp(name, "FCMOVE") || !strcmp(name, "FISTP") || !strcmp(name, "FCOMP") || !strcmp(name, "FSUB") || !strcmp(name, "FDIVRP")
        || !strcmp(name, "FSUBR") || !strcmp(name, "FCMOVNBE") || !strcmp(name, "FCMOVNE") || !strcmp(name, "FNCLEX")
        || !strcmp(name, "FYL2XP1") || !strcmp(name, "FSQRT") || !strcmp(name, "FPATAN") || !strcmp(name, "FRNDINT"));
    int scalar_ext = name && (!strcmp(name, "XEND") || !strcmp(name, "POPCNT")
        || !strcmp(name, "CRC32") || !strcmp(name, "ADCX") || !strcmp(name, "ADOX"));
    int mxcsr_extension = name && (!strcmp(name, "VSTMXCSR") || !strcmp(name, "VLDMXCSR"));
    int packed_vector = name && (!strcmp(name, "CVTSS2SI") || !strcmp(name, "MINSS") || !strcmp(name, "ADDPS") || !strcmp(name, "CVTSD2SI") || !strcmp(name, "VUNPCKHPD") || !strcmp(name, "VPERMILPD") || !strcmp(name, "CVTPD2PS") || !strcmp(name, "CVTTPD2DQ") || !strcmp(name, "CVTDQ2PD") || !strcmp(name, "VCVTPD2PS") || !strcmp(name, "VFMADD213PD") || !strcmp(name, "VMOVDDUP") || !strcmp(name, "VFMADD132PD") || !strcmp(name, "VUNPCKLPD") || !strcmp(name, "VMULPD")
        || !strcmp(name, "SUBPD") || !strcmp(name, "DIVPD") || !strcmp(name, "PACKUSWB")
        || !strcmp(name, "PINSRW") || !strcmp(name, "PSRLW") || !strcmp(name, "PSLLW") || !strcmp(name, "PSRLD")
        || !strcmp(name, "VXORPS") || !strcmp(name, "VXORPD") || !strcmp(name, "VBLENDVPD"));
    if (!name || (!coverage_expected && !x87_extension && !scalar_ext && !mxcsr_extension && !packed_vector
        && strcmp(name, "VEXTRACTPS") && strcmp(name, "VMULSD") && strcmp(name, "VMOVSD")
        && strcmp(name, "VADDSD") && strcmp(name, "VDIVSS") && strcmp(name, "VDIVSD")
        && strcmp(name, "VUCOMISD") && strcmp(name, "VCOMISD") && strcmp(name, "CVTSD2SS")
        && strcmp(name, "VCMPSD") && strcmp(name, "ANDNPD")
        && strcmp(name, "VCVTTSD2SI") && strcmp(name, "CVTTSD2SI")
        && strcmp(name, "VCVTSI2SD") && strcmp(name, "VCVTSD2SS")
        && strcmp(name, "VCVTSS2SD") && strcmp(name, "UNPCKHPD") && strcmp(name, "UNPCKLPD")
        && strcmp(name, "SQRTSS") && strcmp(name, "CMPSD") && strcmp(name, "MULPD")
        && strcmp(name, "ADDPD") && strcmp(name, "VADDSS") && strcmp(name, "ANDNPS")
        && strcmp(name, "UNPCKLPS") && strcmp(name, "MOVLPS")
        && strcmp(name, "CMPSS") && strcmp(name, "VMULSS") && strcmp(name, "VUCOMISS") && strcmp(name, "VCOMISS") && strcmp(name, "MINSD") && strcmp(name, "MAXSS") && strcmp(name, "MOVUPD") && strcmp(name, "MAXSD") && strcmp(name, "SQRTSD")
        && strncmp(name, "VFM", 3) && strncmp(name, "VFNM", 4)))
        return 1;
    if (!strcmp(name, "CVTDQ2PD") && strcmp(exp->code, "Cvtdq2pd_xmm_xmmm64")) return 0;
    if (!strcmp(name, "CVTTPD2DQ") && strcmp(exp->code, "Cvttpd2dq_xmm_xmmm128")) return 0;
    if (!strcmp(name, "CVTPD2PS") && strcmp(exp->code, "Cvtpd2ps_xmm_xmmm128")) return 0;
    if (!strcmp(name, "VPERMILPD")) {
        const char *expected = got->vec_width == 128 ? "VEX_Vpermilpd_xmm_xmmm128_imm8"
            : got->vec_width == 256 ? "VEX_Vpermilpd_ymm_ymmm256_imm8" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "VUNPCKHPD")) {
        const char *expected = got->vec_width == 128 ? "VEX_Vunpckhpd_xmm_xmm_xmmm128"
            : got->vec_width == 256 ? "VEX_Vunpckhpd_ymm_ymm_ymmm256" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "CVTSD2SI")) {
        const char *expected = fd->width == 32 ? "Cvtsd2si_r32_xmmm64"
            : fd->width == 64 ? "Cvtsd2si_r64_xmmm64" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "ADDPS") && strcmp(exp->code, "Addps_xmm_xmmm128")) return 0;
    if (!strcmp(name, "MINSS") && strcmp(exp->code, "Minss_xmm_xmmm32")) return 0;
    if (!strcmp(name, "CVTSS2SI")) {
        const char *expected = fd->width == 32 ? "Cvtss2si_r32_xmmm32"
            : fd->width == 64 ? "Cvtss2si_r64_xmmm32" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "MOVUPD")) {
        const char *expected = got->form == PNO_FORM_VEC_MOVUPD_RV_MV ? "Movupd_xmm_xmmm128"
            : got->form == PNO_FORM_VEC_MOVUPD_MV_RV ? "Movupd_xmmm128_xmm" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "VDIVSS") && strcmp(exp->code, "VEX_Vdivss_xmm_xmm_xmmm32")) return 0;
    if (!strcmp(name, "FDIVR")) {
        const char *expected = got->form == PNO_FORM_VEC_FDIVR_M64 ? "Fdivr_m64fp"
            : got->form == PNO_FORM_VEC_FDIVR_M32 ? "Fdivr_m32fp"
            : got->form == PNO_FORM_VEC_FDIVR_STI_ST0 ? "Fdivr_sti_st0"
            : got->form == PNO_FORM_VEC_FDIVR_MS_MS ? "Fdivr_st0_sti" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FDIV") && fd->op_count == 1) {
        const char *expected = got->form == PNO_FORM_VEC_FDIV_M32 ? "Fdiv_m32fp"
            : got->form == PNO_FORM_VEC_FDIV_M64 ? "Fdiv_m64fp" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FST") && fd->op_count == 1
        && strcmp(exp->code, "Fst_m64fp")) return 0;
    if (!strcmp(name, "POPCNT")) {
        const char *expected = got->form == PNO_FORM_VEC_POPCNT_RG16_MG ? "Popcnt_r16_rm16"
            : got->form == PNO_FORM_VEC_POPCNT_RG32_MG ? "Popcnt_r32_rm32"
            : got->form == PNO_FORM_VEC_POPCNT_RG64_MG ? "Popcnt_r64_rm64" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "CRC32")) {
        const char *expected = got->form == PNO_FORM_VEC_CRC32_RG32_MG8 ? "Crc32_r32_rm8"
            : got->form == PNO_FORM_VEC_CRC32_RG64_MG8 ? "Crc32_r64_rm8"
            : got->form == PNO_FORM_VEC_CRC32_RG32_MG16 ? "Crc32_r32_rm16"
            : got->form == PNO_FORM_VEC_CRC32_RG32_MG32 ? "Crc32_r32_rm32"
            : got->form == PNO_FORM_VEC_CRC32_RG64_MG64 ? "Crc32_r64_rm64" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "ADCX")) {
        const char *expected = got->form == PNO_FORM_VEC_ADCX_RG32_MG ? "Adcx_r32_rm32"
            : got->form == PNO_FORM_VEC_ADCX_RG64_MG ? "Adcx_r64_rm64" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "ADOX")) {
        const char *expected = got->form == PNO_FORM_VEC_ADOX_RG32_MG ? "Adox_r32_rm32"
            : got->form == PNO_FORM_VEC_ADOX_RG64_MG ? "Adox_r64_rm64" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FSUB") && fd->op_count == 1) {
        const char *expected = got->form == PNO_FORM_VEC_FSUB_M32 ? "Fsub_m32fp"
            : got->form == PNO_FORM_VEC_FSUB_M64 ? "Fsub_m64fp" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FADD") && fd->op_count == 1) {
        const char *expected = got->form == PNO_FORM_VEC_FADD_M32 ? "Fadd_m32fp"
            : got->form == PNO_FORM_VEC_FADD_M64 ? "Fadd_m64fp" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    /* The memory operand stores address width; its data width is in form. */
    if (!strcmp(name, "FISTP")) {
        const char *expected = got->form == PNO_FORM_VEC_FISTP_M32 ? "Fistp_m32int"
            : got->form == PNO_FORM_VEC_FISTP_M64 ? "Fistp_m64int" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FNSTSW")) {
        const char *expected = got->form == PNO_FORM_VEC_FNSTSW_M16 ? "Fnstsw_m2byte"
            : got->form == PNO_FORM_VEC_FNSTSW_MG ? "Fnstsw_AX" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "MINSD") && strcmp(exp->code, "Minsd_xmm_xmmm64")) return 0;
    if (!strcmp(name, "MAXSS") && strcmp(exp->code, "Maxss_xmm_xmmm32")) return 0;
    if (!strcmp(name, "MAXSD") && strcmp(exp->code, "Maxsd_xmm_xmmm64")) return 0;
    if (!strcmp(name, "VMOVDDUP")) {
        const char *expected = got->vec_width == 128 ? "VEX_Vmovddup_xmm_xmmm64"
            : got->vec_width == 256 ? "VEX_Vmovddup_ymm_ymmm256" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    /* VCVTPD2PS keeps encoding/source width; its destination is always XMM. */
    if (!strcmp(name, "VCVTPD2PS")) {
        const char *expected = got->vec_width == 128 ? "VEX_Vcvtpd2ps_xmm_xmmm128"
            : got->vec_width == 256 ? "VEX_Vcvtpd2ps_xmm_ymmm256" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "VEXTRACTPS")) {
        const char *expected = fd->width == 32 ? "VEX_Vextractps_rm32_xmm_imm8"
            : fd->width == 64 ? "VEX_Vextractps_r64m32_xmm_imm8" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "MOVLPS") && strcmp(exp->code, "Movlps_m64_xmm")) return 0;
    if (!strcmp(name, "FSUBR") && fd->op_count == 1) {
        const char *expected = got->form == PNO_FORM_VEC_FSUBR_M32 ? "Fsubr_m32fp"
            : got->form == PNO_FORM_VEC_FSUBR_M64 ? "Fsubr_m64fp" : NULL;
        if (!expected || strcmp(exp->code, expected)) return 0;
    }
    if (!strcmp(name, "FCOMP") && fd->op_count == 1
        && strcmp(exp->code, "Fcomp_m64fp")) return 0;
    const char *code = exp->code;
    if (!strncmp(code, "VEX_", 4)) code += 4;
    else if (!strncmp(code, "EVEX_", 5)) code += 5;
    size_t n = strcspn(code, "_");
    unsigned expected_width = (x87_extension || scalar_ext || mxcsr_extension) ? 0
        : (strstr(exp->code, "_zmm")) ? 512
        : (strstr(exp->code, "_ymm")) ? 256 : 128;
    if (strlen(name) != n || got->vec_width != expected_width) return 0;
    if (!strcmp(name, "VCVTSI2SD")) {
        unsigned integer_width = strstr(code, "_r64_") || strstr(code, "_rm64") ? 64 : 32;
        if (fd->width != integer_width) return 0;
    }
    if (!strcmp(name, "CVTTSD2SI")) {
        unsigned integer_width = strstr(code, "_r64_") || strstr(code, "_rm64") ? 64 : 32;
        if (fd->width != integer_width) return 0;
    }
    if (!strcmp(name, "VCVTTSD2SI")) {
        unsigned integer_width = strstr(code, "_r64_") || strstr(code, "_rm64") ? 64 : 32;
        if (fd->width != integer_width) return 0;
    }
    for (size_t i = 0; i < n; ++i)
        if (toupper((unsigned char)code[i]) != name[i]) return 0;
    return 1;
}

static int compare_operands(
    const iced_t *exp, const pno_ins_t *got, unsigned long ip, int *kind) {
    const pno_form_desc_t *fd = pno_form_info(got->form);
    unsigned n;
    compare_detail[0] = 0;

    if (!fd) {
        snprintf(compare_detail, sizeof compare_detail, "form=%u no-desc",
                 (unsigned)got->form);
        return 0;
    }
    if (!coverage_extension_matches(exp, got, fd)) {
        *kind = 1;
        snprintf(compare_detail, sizeof compare_detail, "scalar semantic name/width mismatch");
        return 0;
    }
    if (fd->op_count == 0)
        return 1;
    if (exp->nops != fd->op_count) {
        *kind = 1;
        snprintf(compare_detail, sizeof compare_detail, "pno_nops=%u iced_nops=%d",
                 (unsigned)fd->op_count, exp->nops);
        return 0;
    }
    n = fd->op_count;
    for (unsigned i = 0; i < n; i++) {
        const char *ek = exp->op[i].kind;
        pno_opd_kind_t ak = pno_ins_opd_kind(got, i);
        if (strncmp(ek, "reg", 3) == 0) {
            pno_reg_t reg = pno_ins_opd_reg(got, i);
            if (ak != PNO_OPD_REG || !pno_reg_matches(reg, exp->op[i].reg)) {
                *kind = 2;
                snprintf(compare_detail, sizeof compare_detail, "op%u got=%s exp=%s",
                         i, pno_reg_name(reg), exp->op[i].reg);
                return 0;
            }
        } else if (strncmp(ek, "mem", 3) == 0) {
            long long ed = exp->op[i].disp;
            char gb[16], gi[16];
            if (ak != PNO_OPD_MEM) { *kind = 1; return 0; }
            pno_mem_t mem = pno_ins_mem(got);
            snprintf(gb, sizeof gb, "%s", pno_reg_name(mem.base));
            snprintf(gi, sizeof gi, "%s", pno_reg_name(mem.index));
            if (!pno_reg_matches(mem.base, exp->op[i].base)
                || !pno_reg_matches(mem.index, exp->op[i].index)
                || mem.scale != exp->op[i].scale) {
                *kind = 2;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u base=%s/%s index=%s/%s scale=%u/%d", i, gb,
                    exp->op[i].base, gi, exp->op[i].index,
                    mem.scale, exp->op[i].scale);
                return 0;
            }
            if (strcmp(exp->op[i].base, "eip") == 0) {
                if ((uint32_t)mem.disp != (uint32_t)ed) {
                    *kind = 3;
                    snprintf(compare_detail, sizeof compare_detail,
                        "op%u disp=%lld/%lld", i,
                        (long long)mem.disp, ed);
                    return 0;
                }
            } else if (mem.addr_width == 32) {
                if ((uint32_t)mem.disp != (uint32_t)ed) {
                    *kind = 3;
                    snprintf(compare_detail, sizeof compare_detail,
                        "op%u disp=%lld/%lld", i,
                        (long long)mem.disp, ed);
                    return 0;
                }
            } else if (mem.disp != ed) {
                *kind = 3;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u disp=%lld/%lld", i,
                    (long long)mem.disp, ed);
                return 0;
            }
        } else if (strncmp(ek, "imm", 3) == 0) {
            uint64_t got_imm = pno_ins_opd_imm(got, i);
            uint64_t exp_imm = exp->op[i].imm;
            if (fd->width == 16) {
                got_imm = (uint16_t)got_imm;
                exp_imm = (uint16_t)exp_imm;
            } else if (fd->width <= 32) {
                got_imm = (uint32_t)got_imm;
                exp_imm = (uint32_t)exp_imm;
            }
            if (ak != PNO_OPD_IMM || got_imm != exp_imm) {
                *kind = 4;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u imm=0x%llx/0x%llx", i,
                    (unsigned long long)got_imm,
                    (unsigned long long)exp_imm);
                return 0;
            }
        } else if (strncmp(ek, "rel", 3) == 0) {
            uint64_t got_rel = pno_ins_opd_rel(got, i);
            if (ak != PNO_OPD_REL || got_rel != exp->op[i].imm) {
                *kind = 4;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u rel=0x%llx/0x%llx", i,
                    (unsigned long long)got_rel,
                    (unsigned long long)exp->op[i].imm);
                return 0;
            }
        } else {
            *kind = 1; return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv) {
    const char *binpath = NULL, *dumppath = NULL;
    const char *reportpath = "/tmp/diff_report.txt";
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--verbose") == 0) verbose = 1;
        else if (strcmp(argv[i], "--strict") == 0) strict = 1;
        else if (strcmp(argv[i], "--allow-unsupported") == 0) allow_unsupported = 1;
        else if (strcmp(argv[i], "--report") == 0 && i + 1 < argc)
            reportpath = argv[++i];
        else if (strcmp(argv[i], "--base") == 0 && i + 1 < argc)
            base_offset = strtoul(argv[++i], NULL, 0);
        else if (strcmp(argv[i], "--limit") == 0 && i + 1 < argc) limit = atoi(argv[++i]);
        else if (!binpath) binpath = argv[i];
        else if (!dumppath) dumppath = argv[i];
    }
    if (!binpath || !dumppath) {
        fprintf(stderr, "usage: diff <bin> <iced_dump> [--base N] [--strict] [--allow-unsupported] [--report PATH]\n");
        return 2;
    }

    FILE *bf = fopen(binpath, "rb");
    if (!bf) { perror(binpath); return 2; }
    fseek(bf, 0, SEEK_END); long sz = ftell(bf); fseek(bf, 0, SEEK_SET);
    uint8_t *buf = malloc((size_t)sz);
    if (fread(buf, 1, (size_t)sz, bf) != (size_t)sz) return 2;
    fclose(bf);

    FILE *df = fopen(dumppath, "r");
    if (!df) { perror(dumppath); return 2; }
    report = fopen(reportpath, "w");
    if (!report) { perror(reportpath); return 2; }

    char line[2048];
    unsigned long off, ilen;
    char mnem[64];
    pno_dec_t dec; pno_ins_t ins;
    while (fgets(line, sizeof line, df)) {
        if (sscanf(line, "%lu %lu %63s", &off, &ilen, mnem) != 3) continue;
        if (base_offset > (unsigned long)sz
            || off > (unsigned long)sz - base_offset
            || ilen > (unsigned long)sz - base_offset - off)
            continue;
        off += base_offset;
        if (limit > 0 && n_checked >= limit) break;

        iced_t exp;
        /* iced dump has no operand detail; probe output is the oracle */
        if (!parse_iced(line, &exp)) continue;

        n_checked++;
        if (!pno_dec_init(&dec, buf + off, (size_t)ilen, off, PNO_DEC_MODE_64)) return 3;
        int rc = pno_dec_decode(&dec, &ins);
        if (rc <= 0) {
            if (rc == PNO_DEC_UNSUPPORTED) { n_unsup++; report_line("UNSUPPORTED", off, exp.code, mnem); }
            else if (rc == PNO_DEC_INVALID) {
                if (strcmp(exp.code, "INVALID") == 0) {
                    n_invalid_agreed++;
                    report_line("INVALID_AGREED", off, exp.code, mnem);
                } else {
                    n_invalid++;
                    report_line("INVALID", off, exp.code, mnem);
                }
            }
            else if (rc == PNO_DEC_TRUNCATED) { n_trunc++; report_line("TRUNCATED", off, exp.code, mnem); }
            else { n_error++; report_line("ERROR", off, exp.code, mnem); }
            continue;
        }
        if ((long)rc != exp.len) {
            n_len_bad++;
            char det[128];
            snprintf(det, sizeof det, "pno=%d iced=%ld", rc, exp.len);
            report_line("LEN_MISMATCH", off, exp.code, det);
            continue;
        }
        int cmp_kind = 0;
        if (!compare_operands(&exp, &ins, off, &cmp_kind)) {
            const char *what = cmp_kind == 1 ? "SHAPE_MISMATCH"
                : (cmp_kind == 2 ? "REG_MISMATCH"
                   : (cmp_kind == 3 ? "DISP_MISMATCH" : "IMM_MISMATCH"));
            if (cmp_kind == 1) n_shape_bad++;
            else if (cmp_kind == 2) n_reg_bad++;
            else if (cmp_kind == 3) n_disp_bad++;
            else n_imm_bad++;
            report_line(what, off, exp.code, compare_detail[0] ? compare_detail : mnem);
            continue;
        }
        n_len_ok++;
    }
    printf("checked=%ld  len_ok=%ld  len_bad=%ld  shape_bad=%ld  reg_bad=%ld  disp_bad=%ld  imm_bad=%ld  unsup=%ld  invalid=%ld  invalid_agreed=%ld  trunc=%ld  error=%ld\n",
           n_checked, n_len_ok, n_len_bad, n_shape_bad, n_reg_bad, n_disp_bad,
           n_imm_bad, n_unsup, n_invalid, n_invalid_agreed, n_trunc, n_error);
    return strict && (!n_checked || n_error || n_len_bad || n_shape_bad || n_reg_bad || n_disp_bad
        || n_imm_bad || (!allow_unsupported && n_unsup) || n_invalid || n_trunc) ? 1 : 0;
}
