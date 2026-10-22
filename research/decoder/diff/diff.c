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
static long n_checked, n_len_ok, n_len_bad, n_unsup, n_invalid, n_trunc, n_error;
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
        const pno_opd_t *a = &got->opd[i];
        if (strncmp(ek, "reg", 3) == 0) {
            if (a->kind != PNO_OPD_REG || !pno_reg_matches(a->value.reg, exp->op[i].reg)) {
                *kind = 2;
                snprintf(compare_detail, sizeof compare_detail, "op%u got=%s exp=%s",
                         i, pno_reg_name(a->value.reg), exp->op[i].reg);
                return 0;
            }
        } else if (strncmp(ek, "mem", 3) == 0) {
            long long ed = exp->op[i].disp;
            char gb[16], gi[16];
            if (a->kind != PNO_OPD_MEM) { *kind = 1; return 0; }
            snprintf(gb, sizeof gb, "%s", pno_reg_name(a->value.mem.base));
            snprintf(gi, sizeof gi, "%s", pno_reg_name(a->value.mem.index));
            if (!pno_reg_matches(a->value.mem.base, exp->op[i].base)
                || !pno_reg_matches(a->value.mem.index, exp->op[i].index)
                || a->value.mem.scale != exp->op[i].scale) {
                *kind = 2;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u base=%s/%s index=%s/%s scale=%u/%d", i, gb,
                    exp->op[i].base, gi, exp->op[i].index,
                    a->value.mem.scale, exp->op[i].scale);
                return 0;
            }
            if (strcmp(exp->op[i].base, "eip") == 0) {
                if ((uint32_t)a->value.mem.disp != (uint32_t)ed) {
                    *kind = 3;
                    snprintf(compare_detail, sizeof compare_detail,
                        "op%u disp=%lld/%lld", i,
                        (long long)a->value.mem.disp, ed);
                    return 0;
                }
            } else if (a->value.mem.addr_width == 32) {
                if ((uint32_t)a->value.mem.disp != (uint32_t)ed) {
                    *kind = 3;
                    snprintf(compare_detail, sizeof compare_detail,
                        "op%u disp=%lld/%lld", i,
                        (long long)a->value.mem.disp, ed);
                    return 0;
                }
            } else if (a->value.mem.disp != ed) {
                *kind = 3;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u disp=%lld/%lld", i,
                    (long long)a->value.mem.disp, ed);
                return 0;
            }
        } else if (strncmp(ek, "imm", 3) == 0) {
            uint64_t got_imm = a->value.imm;
            uint64_t exp_imm = exp->op[i].imm;
            if (fd->width == 16) {
                got_imm = (uint16_t)got_imm;
                exp_imm = (uint16_t)exp_imm;
            } else if (fd->width <= 32) {
                got_imm = (uint32_t)got_imm;
                exp_imm = (uint32_t)exp_imm;
            }
            if (a->kind != PNO_OPD_IMM || got_imm != exp_imm) {
                *kind = 4;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u imm=0x%llx/0x%llx", i,
                    (unsigned long long)got_imm,
                    (unsigned long long)exp_imm);
                return 0;
            }
        } else if (strncmp(ek, "rel", 3) == 0) {
            if (a->kind != PNO_OPD_REL || a->value.rel != exp->op[i].imm) {
                *kind = 4;
                snprintf(compare_detail, sizeof compare_detail,
                    "op%u rel=0x%llx/0x%llx", i,
                    (unsigned long long)a->value.rel,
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
            else if (rc == PNO_DEC_INVALID) { n_invalid++; report_line("INVALID", off, exp.code, mnem); }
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
    printf("checked=%ld  len_ok=%ld  len_bad=%ld  shape_bad=%ld  reg_bad=%ld  disp_bad=%ld  imm_bad=%ld  unsup=%ld  invalid=%ld  trunc=%ld  error=%ld\n",
           n_checked, n_len_ok, n_len_bad, n_shape_bad, n_reg_bad, n_disp_bad,
           n_imm_bad, n_unsup, n_invalid, n_trunc, n_error);
    return strict && (!n_checked || n_error || n_len_bad || n_shape_bad || n_reg_bad || n_disp_bad
        || n_imm_bad || (!allow_unsupported && n_unsup) || n_invalid || n_trunc) ? 1 : 0;
}
