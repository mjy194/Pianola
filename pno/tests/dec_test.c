/*
 * Decoder test driver.
 *
 * Suites are table-driven (see dec_test_cases.h); expected values come from
 * iced-x86 1.21 via research/decoder/iced-check `probe` mode. The rollback
 * suite additionally checks transactional behaviour byte by byte.
 */
#include <pno/dec.h>

#include "dec_test_framework.h"
#include "dec_test_cases.h"

#include <stdio.h>
#include <string.h>

static int test_truncation_rollback(void) {
    /* A 10-byte rex.w mov rax,imm64: every shorter prefix must roll back. */
    static const uint8_t full[] = { 0x48, 0xb8, 0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x00 };
    pno_dec_t dec;
    pno_ins_t ins, before;

    for (size_t n = 1; n < sizeof(full); n++) {
        memset(&ins, 0xA5, sizeof(ins));
        before = ins;

        if (!pno_dec_init(&dec, full, n, 0x4000, PNO_DEC_MODE_64)) {
            fprintf(stderr, "[rollback] FAIL: init failed for n=%zu\n", n);
            return 1;
        }
        if (pno_dec_decode(&dec, &ins) != PNO_DEC_TRUNCATED) {
            fprintf(stderr, "[rollback] FAIL: n=%zu not reported as truncated\n", n);
            return 1;
        }
        if (dec.p != full || dec.ip != 0x4000) {
            fprintf(stderr, "[rollback] FAIL: cursor/ip advanced for n=%zu\n", n);
            return 1;
        }
        if (memcmp(&ins, &before, sizeof(ins)) != 0) {
            fprintf(stderr, "[rollback] FAIL: output modified for n=%zu\n", n);
            return 1;
        }
    }

    /* The complete instruction must decode with the expected length. */
    if (!pno_dec_init(&dec, full, sizeof(full), 0x4000, PNO_DEC_MODE_64)
        || pno_dec_decode(&dec, &ins) != 10
        || ins.form != PNO_FORM_MOV_R64_IMM64
        || dec.ip != 0x4000 + 10) {
        fprintf(stderr, "[rollback] FAIL: full instruction did not decode\n");
        return 1;
    }

    printf("  [PASS] %-28s (%zu truncation lengths)\n", "truncation_rollback", sizeof(full) - 1);
    return 0;
}

static int test_sequential_cursor(void) {
    /* Two instructions decoded back to back must advance p and ip exactly. */
    static const uint8_t code[] = { 0x90, 0x48, 0x01, 0xc8, 0xc3 };
    pno_dec_t dec;
    pno_ins_t ins;

    if (!pno_dec_init(&dec, code, sizeof(code), 0x1000, PNO_DEC_MODE_64))
        return 1;

    if (pno_dec_decode(&dec, &ins) != 1 || ins.form != PNO_FORM_NOP
        || dec.ip != 0x1001 || dec.p != code + 1) {
        fprintf(stderr, "[sequential] FAIL: first instruction\n");
        return 1;
    }
    if (pno_dec_decode(&dec, &ins) != 3 || ins.form != PNO_FORM_ADD_RM64_R64
        || dec.ip != 0x1004 || dec.p != code + 4) {
        fprintf(stderr, "[sequential] FAIL: second instruction\n");
        return 1;
    }
    if (pno_dec_decode(&dec, &ins) != 1 || ins.form != PNO_FORM_RET
        || dec.ip != 0x1005 || dec.p != code + 5) {
        fprintf(stderr, "[sequential] FAIL: third instruction\n");
        return 1;
    }
    if (pno_dec_decode(&dec, &ins) != PNO_DEC_END) {
        fprintf(stderr, "[sequential] FAIL: expected END at buffer end\n");
        return 1;
    }

    printf("  [PASS] %-28s (3 instructions + END)\n", "sequential_cursor");
    return 0;
}

static int test_invalid_mode(void) {
    static const uint8_t code[] = { 0x90 };
    pno_dec_t dec;
    pno_ins_t ins;

    if (!pno_dec_init(&dec, code, sizeof(code), 0, (pno_dec_mode_t)7)) {
        fprintf(stderr, "[mode] FAIL: init rejected buffer\n");
        return 1;
    }
    if (pno_dec_decode(&dec, &ins) != PNO_DEC_UNSUPPORTED) {
        fprintf(stderr, "[mode] FAIL: invalid mode not rejected\n");
        return 1;
    }
    printf("  [PASS] %-28s (1 case)\n", "invalid_mode");
    return 0;
}

int main(void) {
    int failures = 0;

    failures += pno_test_run_suite("reg_width_rex", SUITE_REG,
        sizeof(SUITE_REG) / sizeof(SUITE_REG[0]));
    failures += pno_test_run_suite("addr16", SUITE_ADDR16,
        sizeof(SUITE_ADDR16) / sizeof(SUITE_ADDR16[0]));
    failures += pno_test_run_suite("addr32_64", SUITE_ADDR32_64,
        sizeof(SUITE_ADDR32_64) / sizeof(SUITE_ADDR32_64[0]));
    failures += pno_test_run_suite("ip_relative", SUITE_IP_REL,
        sizeof(SUITE_IP_REL) / sizeof(SUITE_IP_REL[0]));
    failures += pno_test_run_suite("immediates", SUITE_IMM,
        sizeof(SUITE_IMM) / sizeof(SUITE_IMM[0]));
    failures += pno_test_run_suite("relative", SUITE_REL,
        sizeof(SUITE_REL) / sizeof(SUITE_REL[0]));
    failures += pno_test_run_suite("stack_width", SUITE_STACK,
        sizeof(SUITE_STACK) / sizeof(SUITE_STACK[0]));
    failures += pno_test_run_suite("negative", SUITE_NEGATIVE,
        sizeof(SUITE_NEGATIVE) / sizeof(SUITE_NEGATIVE[0]));
    failures += pno_test_run_suite("alu_all_forms", SUITE_ALU_ALL_FORMS,
        sizeof(SUITE_ALU_ALL_FORMS) / sizeof(SUITE_ALU_ALL_FORMS[0]));
    failures += pno_test_run_suite("group1_all_forms", SUITE_GRP1_ALL_FORMS,
        sizeof(SUITE_GRP1_ALL_FORMS) / sizeof(SUITE_GRP1_ALL_FORMS[0]));
    failures += pno_test_run_suite("misc_forms", SUITE_MISC_FORMS,
        sizeof(SUITE_MISC_FORMS) / sizeof(SUITE_MISC_FORMS[0]));
    failures += pno_test_run_suite("test_nop_endbr_forms", SUITE_TEST_NOP_ENDBR_FORMS,
        sizeof(SUITE_TEST_NOP_ENDBR_FORMS) / sizeof(SUITE_TEST_NOP_ENDBR_FORMS[0]));
    failures += pno_test_verify_all_forms();
    failures += test_truncation_rollback();
    failures += test_sequential_cursor();
    failures += test_invalid_mode();

    if (failures != 0) {
        fprintf(stderr, "\n%d suite(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall decoder suites passed\n");
    return 0;
}
