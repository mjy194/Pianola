#ifndef PNO_DEC_TEST_FRAMEWORK_H
#define PNO_DEC_TEST_FRAMEWORK_H

#include <pno/dec.h>

#include <inttypes.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct pno_test_opd {
    pno_opd_kind_t kind;
    pno_reg_t reg;
    pno_mem_t mem;
    uint64_t imm;
    uint64_t rel;
} pno_test_opd_t;

typedef struct pno_test_case {
    const char *name;
    pno_dec_mode_t mode;
    uint64_t ip;
    uint8_t bytes[15];
    uint8_t len;

    int expected_rc;
    pno_form_t expected_form;
    pno_cc_t expected_cc;
    uint8_t expected_lock;

    uint8_t opd_count;
    pno_test_opd_t opd[2];
} pno_test_case_t;

#define OPD_NONE { .kind = PNO_OPD_NONE }
#define OPD_REG(r) { .kind = PNO_OPD_REG, .reg = (r) }
#define OPD_IMM(v) { .kind = PNO_OPD_IMM, .imm = (uint64_t)(v) }
#define OPD_REL(v) { .kind = PNO_OPD_REL, .rel = (uint64_t)(v) }
#define OPD_MEM(b, i, s, d, w) { \
    .kind = PNO_OPD_MEM, \
    .mem = { .base = (b), .index = (i), .scale = (s), .disp = (int64_t)(d), .addr_width = (w), .segment = PNO_REG_NONE } \
}
#define OPD_MEM_SEG(b, i, s, d, w, seg) { \
    .kind = PNO_OPD_MEM, \
    .mem = { .base = (b), .index = (i), .scale = (s), .disp = (int64_t)(d), .addr_width = (w), .segment = (seg) } \
}

static unsigned char pno_test_form_seen[PNO_FORM_COUNT];

static inline int pno_test_run_suite(const char *suite_name, const pno_test_case_t *cases, size_t count) {
    pno_dec_t dec;
    pno_ins_t ins;

    for (size_t i = 0; i < count; i++) {
        const pno_test_case_t *tc = &cases[i];

        if (!pno_dec_init(&dec, tc->bytes, tc->len, tc->ip, tc->mode)) {
            fprintf(stderr, "[%s] FAIL: init failed for case: %s\n", suite_name, tc->name);
            return 1;
        }

        memset(&ins, 0xA5, sizeof(ins));
        pno_ins_t before = ins;

        int rc = pno_dec_decode(&dec, &ins);
        if (rc != tc->expected_rc) {
            fprintf(stderr, "[%s] FAIL [%s]: rc mismatch: got %d, expected %d\n",
                    suite_name, tc->name, rc, tc->expected_rc);
            fprintf(stderr, "  bytes (len %u):", tc->len);
            for (uint8_t b = 0; b < tc->len; b++)
                fprintf(stderr, " %02x", tc->bytes[b]);
            fprintf(stderr, "\n");
            return 1;
        }

        if (rc <= 0) {
            /* 验证事务性回滚：解码失败时不得修改 cursor、ip 和输出实例 */
            if (dec.p != tc->bytes) {
                fprintf(stderr, "[%s] FAIL [%s]: dec.p advanced on error\n", suite_name, tc->name);
                return 1;
            }
            if (dec.ip != tc->ip) {
                fprintf(stderr, "[%s] FAIL [%s]: dec.ip modified on error\n", suite_name, tc->name);
                return 1;
            }
            if (memcmp(&ins, &before, sizeof(ins)) != 0) {
                fprintf(stderr, "[%s] FAIL [%s]: output instruction modified on error\n", suite_name, tc->name);
                return 1;
            }
            continue;
        }

        /* 成功解码断言 */
        if (ins.form != tc->expected_form) {
            fprintf(stderr, "[%s] FAIL [%s]: form mismatch: got %u, expected %u\n",
                    suite_name, tc->name, (unsigned)ins.form, (unsigned)tc->expected_form);
            return 1;
        }
        if (ins.form >= PNO_FORM_COUNT) {
            fprintf(stderr, "[%s] FAIL [%s]: form out of range: %u\n",
                    suite_name, tc->name, (unsigned)ins.form);
            return 1;
        }
        pno_test_form_seen[ins.form] = 1;

        if (ins.code_size != tc->mode) {
            fprintf(stderr, "[%s] FAIL [%s]: code_size mismatch: got %u, expected %u\n",
                    suite_name, tc->name, (unsigned)ins.code_size, (unsigned)tc->mode);
            return 1;
        }

        if (tc->expected_lock != 0 && ins.lock != tc->expected_lock) {
            fprintf(stderr, "[%s] FAIL [%s]: lock mismatch: got %u, expected %u\n",
                    suite_name, tc->name, (unsigned)ins.lock, (unsigned)tc->expected_lock);
            return 1;
        }

        if (tc->expected_cc != PNO_CC_NONE && ins.cc != tc->expected_cc) {
            fprintf(stderr, "[%s] FAIL [%s]: cc mismatch: got %u, expected %u\n",
                    suite_name, tc->name, (unsigned)ins.cc, (unsigned)tc->expected_cc);
            return 1;
        }

        for (uint8_t k = 0; k < tc->opd_count; k++) {
            const pno_test_opd_t *exp = &tc->opd[k];
            const pno_opd_t *act = &ins.opd[k];

            if (act->kind != exp->kind) {
                fprintf(stderr, "[%s] FAIL [%s]: opd[%u] kind mismatch: got %d, expected %d\n",
                        suite_name, tc->name, k, act->kind, exp->kind);
                return 1;
            }

            switch (exp->kind) {
            case PNO_OPD_REG:
                if (act->value.reg != exp->reg) {
                    fprintf(stderr, "[%s] FAIL [%s]: opd[%u] reg mismatch: got %u, expected %u\n",
                            suite_name, tc->name, k, act->value.reg, exp->reg);
                    return 1;
                }
                break;
            case PNO_OPD_IMM:
                if (act->value.imm != exp->imm) {
                    fprintf(stderr, "[%s] FAIL [%s]: opd[%u] imm mismatch: got 0x%" PRIx64 ", expected 0x%" PRIx64 "\n",
                            suite_name, tc->name, k, act->value.imm, exp->imm);
                    return 1;
                }
                break;
            case PNO_OPD_REL:
                if (act->value.rel != exp->rel) {
                    fprintf(stderr, "[%s] FAIL [%s]: opd[%u] rel mismatch: got 0x%" PRIx64 ", expected 0x%" PRIx64 "\n",
                            suite_name, tc->name, k, act->value.rel, exp->rel);
                    return 1;
                }
                break;
            case PNO_OPD_MEM: {
                const pno_mem_t *m_act = &act->value.mem;
                const pno_mem_t *m_exp = &exp->mem;
                if (m_act->base != m_exp->base || m_act->index != m_exp->index ||
                    m_act->scale != m_exp->scale || m_act->disp != m_exp->disp ||
                    m_act->addr_width != m_exp->addr_width ||
                    m_act->segment != m_exp->segment) {
                    fprintf(stderr,
                            "[%s] FAIL [%s]: opd[%u] mem mismatch:\n"
                            "  got: [base=%u, idx=%u, scale=%u, disp=0x%" PRIx64 ", width=%u, seg=%u]\n"
                            "  exp: [base=%u, idx=%u, scale=%u, disp=0x%" PRIx64 ", width=%u, seg=%u]\n",
                            suite_name, tc->name, k,
                            m_act->base, m_act->index, m_act->scale, (uint64_t)m_act->disp, m_act->addr_width, m_act->segment,
                            m_exp->base, m_exp->index, m_exp->scale, (uint64_t)m_exp->disp, m_exp->addr_width, m_exp->segment);
                    return 1;
                }
                break;
            }
            default:
                break;
            }
        }
    }

    printf("  [PASS] %-28s (%zu cases)\n", suite_name, count);
    return 0;
}

static inline int pno_test_verify_all_forms(void) {
    unsigned tested = 0;
    unsigned missing = 0;

    for (pno_form_t form = 1; form < PNO_FORM_COUNT; form++) {
        const pno_form_desc_t *info = pno_form_info(form);

        if (!info || info->op == PNO_OP_INVALID)
            continue;
        if (pno_test_form_seen[form]) {
            tested++;
        } else {
            fprintf(stderr, "[form coverage] missing form %u\n", (unsigned)form);
            missing++;
        }
    }

    if (missing != 0) {
        fprintf(stderr, "[form coverage] tested %u, missing %u\n", tested, missing);
        return 1;
    }
    printf("  [PASS] %-28s (%u forms)\n", "form_coverage", tested);
    return 0;
}

#endif /* PNO_DEC_TEST_FRAMEWORK_H */
