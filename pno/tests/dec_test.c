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

static int test_group2_shift_forms(void) {
    static const pno_form_t base[] = {
        PNO_FORM_ROL_RM8_1, PNO_FORM_ROR_RM8_1, PNO_FORM_RCL_RM8_1,
        PNO_FORM_RCR_RM8_1, PNO_FORM_SHL_RM8_1, PNO_FORM_SHR_RM8_1, PNO_FORM_SAR_RM8_1,
    };
    static const pno_op_t ops[] = {
        PNO_OP_ROL, PNO_OP_ROR, PNO_OP_RCL, PNO_OP_RCR, PNO_OP_SHL, PNO_OP_SHR, PNO_OP_SAR,
    };
    static const char *const names[] = { "rol", "ror", "rcl", "rcr", "shl", "shr", "sar" };
    static const uint8_t digits[] = { 0, 1, 2, 3, 4, 5, 7 };
    static const uint8_t widths[] = { 8, 16, 32, 64 };
    static const char *const counts[] = { "one", "cl", "imm8" };
    pno_test_case_t cases[85];
    char case_names[85][48];
    size_t n = 0;

    for (size_t op = 0; op < sizeof(base) / sizeof(base[0]); op++) {
        for (uint8_t count = 0; count < 3; count++) {
            for (uint8_t wi = 0; wi < 4; wi++) {
                pno_test_case_t *tc = &cases[n];
                uint8_t width = widths[wi];
                uint8_t opcode;
                size_t pos = 0;
                pno_form_t form = (pno_form_t)(base[op] + count * 4 + wi);
                const pno_form_desc_t *desc = pno_form_info(form);

                if (!desc || desc->op != ops[op] || desc->width != width || desc->op_count != 2) {
                    fprintf(stderr, "[group2] invalid form descriptor %u\n", form);
                    return 1;
                }
                memset(tc, 0, sizeof(*tc));
                if (width == 64)
                    tc->bytes[pos++] = 0x48;
                tc->mode = width == 8 || width == 64 ? PNO_DEC_MODE_64
                         : (width == 16 ? PNO_DEC_MODE_16 : PNO_DEC_MODE_32);
                if (count == 0)
                    opcode = width == 8 ? 0xd0 : 0xd1;
                else if (count == 1)
                    opcode = width == 8 ? 0xd2 : 0xd3;
                else
                    opcode = width == 8 ? 0xc0 : 0xc1;
                tc->bytes[pos++] = opcode;
                tc->bytes[pos++] = (uint8_t)(0xc0 | (digits[op] << 3));
                if (count == 2)
                    tc->bytes[pos++] = 0x5a;
                tc->len = (uint8_t)pos;
                tc->expected_rc = (int)pos;
                tc->expected_form = form;
                tc->expected_cc = PNO_CC_NONE;
                tc->opd_count = 2;
                tc->opd[0].kind = PNO_OPD_REG;
                tc->opd[0].reg = width == 8 ? PNO_REG_AL : PNO_REG_RAX;
                tc->opd[1].kind = count == 1 ? PNO_OPD_REG : PNO_OPD_IMM;
                tc->opd[1].reg = PNO_REG_CL;
                tc->opd[1].imm = count == 0 ? 1 : 0x5a;
                snprintf(case_names[n], sizeof(case_names[n]), "%s rm%u,%s", names[op], width, counts[count]);
                tc->name = case_names[n];
                n++;
            }
        }
    }

    /* /6 is the architectural SAL alias for /4 SHL. */
    cases[n] = (pno_test_case_t){
        .name = "sal alias shl rm8,1", .mode = PNO_DEC_MODE_64,
        .bytes = { 0xd0, 0xf0 }, .len = 2, .expected_rc = 2,
        .expected_form = PNO_FORM_SHL_RM8_1, .expected_cc = PNO_CC_NONE,
        .opd_count = 2, .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(1) },
    };
    n++;
    return pno_test_run_suite("group2_shift_forms", cases, n);
}

static int test_group3_integer_forms(void) {
    static const pno_form_t base[] = {
        PNO_FORM_NOT_RM8, PNO_FORM_NEG_RM8, PNO_FORM_MUL_RM8,
        PNO_FORM_IMUL_RM8, PNO_FORM_DIV_RM8, PNO_FORM_IDIV_RM8,
    };
    static const pno_op_t ops[] = {
        PNO_OP_NOT, PNO_OP_NEG, PNO_OP_MUL, PNO_OP_IMUL, PNO_OP_DIV, PNO_OP_IDIV,
    };
    static const char *const names[] = { "not", "neg", "mul", "imul", "div", "idiv" };
    static const uint8_t digits[] = { 2, 3, 4, 5, 6, 7 };
    static const uint8_t widths[] = { 8, 16, 32, 64 };
    pno_test_case_t cases[24];
    char case_names[24][40];
    size_t n = 0;

    for (size_t op = 0; op < sizeof(base) / sizeof(base[0]); op++) {
        for (uint8_t wi = 0; wi < 4; wi++) {
            pno_test_case_t *tc = &cases[n];
            uint8_t width = widths[wi];
            size_t pos = 0;
            pno_form_t form = (pno_form_t)(base[op] + wi);
            const pno_form_desc_t *desc = pno_form_info(form);

            if (!desc || desc->op != ops[op] || desc->width != width || desc->op_count != 1) {
                fprintf(stderr, "[group3] invalid form descriptor %u\n", form);
                return 1;
            }
            memset(tc, 0, sizeof(*tc));
            tc->mode = width == 8 || width == 64 ? PNO_DEC_MODE_64
                     : (width == 16 ? PNO_DEC_MODE_16 : PNO_DEC_MODE_32);
            if (width == 64)
                tc->bytes[pos++] = 0x48;
            tc->bytes[pos++] = width == 8 ? 0xf6 : 0xf7;
            tc->bytes[pos++] = (uint8_t)(0xc0 | (digits[op] << 3));
            tc->len = (uint8_t)pos;
            tc->expected_rc = (int)pos;
            tc->expected_form = form;
            tc->expected_cc = PNO_CC_NONE;
            tc->opd_count = 1;
            tc->opd[0].kind = PNO_OPD_REG;
            tc->opd[0].reg = width == 8 ? PNO_REG_AL : PNO_REG_RAX;
            snprintf(case_names[n], sizeof(case_names[n]), "%s rm%u", names[op], width);
            tc->name = case_names[n];
            n++;
        }
    }
    return pno_test_run_suite("group3_integer_forms", cases, n);
}

static int test_bit_scan_forms(void) {
    static const pno_test_case_t cases[] = {
        { .name = "16 bsf cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xbc, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSF_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 bsf ecx,eax", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xbc, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSF_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "64 bsf rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xbc, 0xc8 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_BSF_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "16 bsr cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xbd, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSR_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 bsr ecx,eax", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xbd, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSR_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "64 bsr rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xbd, 0xc8 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_BSR_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    };

    return pno_test_run_suite("bit_scan_forms", cases, sizeof(cases) / sizeof(cases[0]));
}

static int test_accumulator_immediate_forms(void) {
    static const pno_form_t forms8[] = {
        PNO_FORM_ADD_AL_IMM8, PNO_FORM_OR_AL_IMM8, PNO_FORM_ADC_AL_IMM8, PNO_FORM_SBB_AL_IMM8,
        PNO_FORM_AND_AL_IMM8, PNO_FORM_SUB_AL_IMM8, PNO_FORM_XOR_AL_IMM8, PNO_FORM_CMP_AL_IMM8,
    };
    static const uint8_t opcodes8[] = { 0x04, 0x0c, 0x14, 0x1c, 0x24, 0x2c, 0x34, 0x3c };
    static const pno_form_t forms16[] = {
        PNO_FORM_OR_AX_IMM16, PNO_FORM_ADC_AX_IMM16, PNO_FORM_SBB_AX_IMM16,
        PNO_FORM_AND_AX_IMM16, PNO_FORM_XOR_AX_IMM16,
    };
    static const pno_form_t forms32[] = {
        PNO_FORM_OR_EAX_IMM32, PNO_FORM_ADC_EAX_IMM32, PNO_FORM_SBB_EAX_IMM32,
        PNO_FORM_AND_EAX_IMM32, PNO_FORM_XOR_EAX_IMM32,
    };
    static const pno_form_t forms64[] = {
        PNO_FORM_OR_RAX_IMM64, PNO_FORM_ADC_RAX_IMM64, PNO_FORM_SBB_RAX_IMM64,
        PNO_FORM_AND_RAX_IMM64, PNO_FORM_XOR_RAX_IMM64,
    };
    static const uint8_t opcodes[] = { 0x0d, 0x15, 0x1d, 0x25, 0x35 };
    pno_test_case_t cases[23];
    char names[23][40];
    size_t n = 0;

    for (size_t i = 0; i < 8; i++) {
        pno_test_case_t *tc = &cases[n];
        *tc = (pno_test_case_t){
            .mode = PNO_DEC_MODE_64, .bytes = { opcodes8[i], 0xfe }, .len = 2,
            .expected_rc = 2, .expected_form = forms8[i], .expected_cc = PNO_CC_NONE,
            .opd_count = 2, .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0xfe) },
        };
        snprintf(names[n], sizeof(names[n]), "acc8 opcode %02x", opcodes8[i]);
        tc->name = names[n++];
    }
    for (size_t i = 0; i < 5; i++) {
        pno_test_case_t *tc = &cases[n];
        *tc = (pno_test_case_t){
            .mode = PNO_DEC_MODE_16, .bytes = { opcodes[i], 0x34, 0x12 }, .len = 3,
            .expected_rc = 3, .expected_form = forms16[i], .expected_cc = PNO_CC_NONE,
            .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) },
        };
        snprintf(names[n], sizeof(names[n]), "acc16 opcode %02x", opcodes[i]);
        tc->name = names[n++];
    }
    for (size_t i = 0; i < 5; i++) {
        pno_test_case_t *tc = &cases[n];
        *tc = (pno_test_case_t){
            .mode = PNO_DEC_MODE_32, .bytes = { opcodes[i], 0x78, 0x56, 0x34, 0x12 }, .len = 5,
            .expected_rc = 5, .expected_form = forms32[i], .expected_cc = PNO_CC_NONE,
            .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) },
        };
        snprintf(names[n], sizeof(names[n]), "acc32 opcode %02x", opcodes[i]);
        tc->name = names[n++];

        tc = &cases[n];
        *tc = (pno_test_case_t){
            .mode = PNO_DEC_MODE_64, .bytes = { 0x48, opcodes[i], 0x78, 0x56, 0x34, 0x12 }, .len = 6,
            .expected_rc = 6, .expected_form = forms64[i], .expected_cc = PNO_CC_NONE,
            .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) },
        };
        snprintf(names[n], sizeof(names[n]), "acc64 opcode %02x", opcodes[i]);
        tc->name = names[n++];
    }
    return pno_test_run_suite("accumulator_immediate_forms", cases, n);
}

static int test_stack_short_xchg_signext_bswap(void) {
    static const pno_test_case_t cases[] = {
        { .name = "push imm8 16", .mode = PNO_DEC_MODE_16, .bytes = { 0x6a, 0xfe }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(0xfffe) } },
        { .name = "push imm8 32", .mode = PNO_DEC_MODE_32, .bytes = { 0x6a, 0xfe }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(UINT32_MAX - 1) } },
        { .name = "push imm8 64", .mode = PNO_DEC_MODE_64, .bytes = { 0x6a, 0xfe }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(UINT64_MAX - 1) } },
        { .name = "push imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x68, 0xfe, 0xff }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_PUSH_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(0xfffe) } },
        { .name = "push imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x68, 0xfe, 0xff, 0xff, 0xff }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PUSH_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(UINT32_MAX - 1) } },
        { .name = "push imm32 signextends to64", .mode = PNO_DEC_MODE_64, .bytes = { 0x68, 0xfe, 0xff, 0xff, 0xff }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PUSH_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(UINT64_MAX - 1) } },
        { .name = "64 66 push imm8 to16", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x6a, 0xfe }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_PUSH_IMM8_16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_IMM(0xfffe) } },
        { .name = "xchg ecx,eax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x91 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_XCHG_RAX_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "xchg r9d,eax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x41, 0x91 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RAX_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_R9), OPD_REG(PNO_REG_RAX) } },
        { .name = "xchg r8,rax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x49, 0x90 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RAX_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_R8), OPD_REG(PNO_REG_RAX) } },
        { .name = "16 xchg cx,ax short", .mode = PNO_DEC_MODE_16, .bytes = { 0x91 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_XCHG_RAX_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "cbw", .mode = PNO_DEC_MODE_16, .bytes = { 0x98 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CBW, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "cwde", .mode = PNO_DEC_MODE_32, .bytes = { 0x98 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CWDE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 cwde default", .mode = PNO_DEC_MODE_64, .bytes = { 0x98 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CWDE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 cbw", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x98 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_CBW, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "cdqe", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x98 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_CDQE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 66 rexw cdqe", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x48, 0x98 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_CDQE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "cwd", .mode = PNO_DEC_MODE_16, .bytes = { 0x99 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CWD, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "cdq", .mode = PNO_DEC_MODE_32, .bytes = { 0x99 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CDQ, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 cdq default", .mode = PNO_DEC_MODE_64, .bytes = { 0x99 }, .len = 1,
          .expected_rc = 1, .expected_form = PNO_FORM_CDQ, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 cwd", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x99 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_CWD, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "cqo", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x99 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_CQO, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "64 66 rexw cqo", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x48, 0x99 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_CQO, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
        { .name = "bswap r16", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xc8 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_BSWAP_R16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_RAX) } },
        { .name = "bswap r32", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xc8 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_BSWAP_R32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_RAX) } },
        { .name = "bswap r64", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSWAP_R64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_RAX) } },
        { .name = "64 66 bswap r16", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x0f, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSWAP_R16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_RAX) } },
        { .name = "64 66 rexw bswap r64", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x48, 0x0f, 0xc8 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_BSWAP_R64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_RAX) } },
        { .name = "rex.b bswap r8d", .mode = PNO_DEC_MODE_64, .bytes = { 0x41, 0x0f, 0xc8 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_BSWAP_R32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REG(PNO_REG_R8) } },
    };

    return pno_test_run_suite("stack_short_xchg_signext_bswap", cases, sizeof(cases) / sizeof(cases[0]));
}
static int test_bit_atomic_system_forms(void) {
    static const pno_form_t bit_reg[4][3] = {
        { PNO_FORM_BT_R16_R16, PNO_FORM_BT_R32_R32, PNO_FORM_BT_R64_R64 },
        { PNO_FORM_BTS_R16_R16, PNO_FORM_BTS_R32_R32, PNO_FORM_BTS_R64_R64 },
        { PNO_FORM_BTR_R16_R16, PNO_FORM_BTR_R32_R32, PNO_FORM_BTR_R64_R64 },
        { PNO_FORM_BTC_R16_R16, PNO_FORM_BTC_R32_R32, PNO_FORM_BTC_R64_R64 },
    };
    static const pno_form_t bit_imm[4][3] = {
        { PNO_FORM_BT_RM16_IMM8, PNO_FORM_BT_RM32_IMM8, PNO_FORM_BT_RM64_IMM8 },
        { PNO_FORM_BTS_RM16_IMM8, PNO_FORM_BTS_RM32_IMM8, PNO_FORM_BTS_RM64_IMM8 },
        { PNO_FORM_BTR_RM16_IMM8, PNO_FORM_BTR_RM32_IMM8, PNO_FORM_BTR_RM64_IMM8 },
        { PNO_FORM_BTC_RM16_IMM8, PNO_FORM_BTC_RM32_IMM8, PNO_FORM_BTC_RM64_IMM8 },
    };
    static const uint8_t bit_opcode[4] = { 0xa3, 0xab, 0xb3, 0xbb };
    static const pno_form_t double_form[2][2][3] = {
        { { PNO_FORM_SHLD_RM16_R16_CL, PNO_FORM_SHLD_RM32_R32_CL, PNO_FORM_SHLD_RM64_R64_CL },
          { PNO_FORM_SHLD_RM16_R16_IMM8, PNO_FORM_SHLD_RM32_R32_IMM8, PNO_FORM_SHLD_RM64_R64_IMM8 } },
        { { PNO_FORM_SHRD_RM16_R16_CL, PNO_FORM_SHRD_RM32_R32_CL, PNO_FORM_SHRD_RM64_R64_CL },
          { PNO_FORM_SHRD_RM16_R16_IMM8, PNO_FORM_SHRD_RM32_R32_IMM8, PNO_FORM_SHRD_RM64_R64_IMM8 } },
    };
    static const uint8_t double_opcode[2][2] = { { 0xa5, 0xa4 }, { 0xad, 0xac } };
    static const uint8_t widths[3] = { 16, 32, 64 };
    pno_test_case_t cases[50] = { 0 };
    char names[50][64];
    size_t n = 0;

    for (size_t op = 0; op < 4; op++) {
        for (size_t wi = 0; wi < 3; wi++) {
            pno_test_case_t *tc = &cases[n];
            size_t pos = 0;
            tc->mode = widths[wi];
            if (widths[wi] == 64) tc->bytes[pos++] = 0x48;
            tc->bytes[pos++] = 0x0f;
            tc->bytes[pos++] = bit_opcode[op];
            tc->bytes[pos++] = 0xc8;
            tc->len = (uint8_t)pos;
            tc->expected_rc = (int)pos;
            tc->expected_form = bit_reg[op][wi];
            tc->expected_cc = PNO_CC_NONE;
            tc->opd_count = 2;
            tc->opd[0] = (pno_test_opd_t)OPD_REG(PNO_REG_RAX);
            tc->opd[1] = (pno_test_opd_t)OPD_REG(PNO_REG_RCX);
            snprintf(names[n], sizeof(names[n]), "bit register %zu/%zu", op, wi);
            tc->name = names[n++];

            tc = &cases[n];
            pos = 0;
            tc->mode = widths[wi];
            if (widths[wi] == 64) tc->bytes[pos++] = 0x48;
            tc->bytes[pos++] = 0x0f;
            tc->bytes[pos++] = 0xba;
            tc->bytes[pos++] = (uint8_t)(0xc0 | ((op + 4) << 3));
            tc->bytes[pos++] = 1;
            tc->len = (uint8_t)pos;
            tc->expected_rc = (int)pos;
            tc->expected_form = bit_imm[op][wi];
            tc->expected_cc = PNO_CC_NONE;
            tc->opd_count = 2;
            tc->opd[0] = (pno_test_opd_t)OPD_REG(PNO_REG_RAX);
            tc->opd[1] = (pno_test_opd_t)OPD_IMM(1);
            snprintf(names[n], sizeof(names[n]), "bit immediate %zu/%zu", op, wi);
            tc->name = names[n++];
        }
    }

    for (size_t op = 0; op < 2; op++) {
        for (size_t count = 0; count < 2; count++) {
            for (size_t wi = 0; wi < 3; wi++) {
                pno_test_case_t *tc = &cases[n];
                size_t pos = 0;
                tc->mode = widths[wi];
                if (widths[wi] == 64) tc->bytes[pos++] = 0x48;
                tc->bytes[pos++] = 0x0f;
                tc->bytes[pos++] = double_opcode[op][count];
                tc->bytes[pos++] = 0xc8;
                if (count) tc->bytes[pos++] = 1;
                tc->len = (uint8_t)pos;
                tc->expected_rc = (int)pos;
                tc->expected_form = double_form[op][count][wi];
                tc->expected_cc = PNO_CC_NONE;
                tc->opd_count = 3;
                tc->opd[0] = (pno_test_opd_t)OPD_REG(PNO_REG_RAX);
                tc->opd[1] = (pno_test_opd_t)OPD_REG(PNO_REG_RCX);
                tc->opd[2] = count ? (pno_test_opd_t)OPD_IMM(1) : (pno_test_opd_t)OPD_REG(PNO_REG_CL);
                snprintf(names[n], sizeof(names[n]), "double shift %zu/%zu/%zu", op, count, wi);
                tc->name = names[n++];
            }
        }
    }

    for (size_t wi = 0; wi < 4; wi++) {
        pno_test_case_t *tc = &cases[n];
        size_t pos = 0;
        uint8_t mode = wi == 0 ? PNO_DEC_MODE_64 : widths[wi - 1];
        tc->mode = mode;
        if (wi == 3) tc->bytes[pos++] = 0x48;
        tc->bytes[pos++] = 0x0f;
        tc->bytes[pos++] = wi == 0 ? 0xc0 : 0xc1;
        tc->bytes[pos++] = 0xc8;
        tc->len = (uint8_t)pos;
        tc->expected_rc = (int)pos;
        tc->expected_form = wi == 0 ? PNO_FORM_XADD_RM8_R8
                          : (wi == 1 ? PNO_FORM_XADD_RM16_R16 : (wi == 2 ? PNO_FORM_XADD_RM32_R32 : PNO_FORM_XADD_RM64_R64));
        tc->expected_cc = PNO_CC_NONE;
        tc->opd_count = 2;
        tc->opd[0] = (pno_test_opd_t)OPD_REG(wi == 0 ? PNO_REG_AL : PNO_REG_RAX);
        tc->opd[1] = (pno_test_opd_t)OPD_REG(wi == 0 ? PNO_REG_CL : PNO_REG_RCX);
        snprintf(names[n], sizeof(names[n]), "xadd %zu", wi);
        tc->name = names[n++];
    }

    for (size_t op = 0; op < 2; op++) {
        for (size_t wi = 0; wi < 3; wi++) {
            pno_test_case_t *tc = &cases[n];
            size_t pos = 0;
            tc->mode = widths[wi];
            tc->bytes[pos++] = 0xf3;
            if (widths[wi] == 64) tc->bytes[pos++] = 0x48;
            tc->bytes[pos++] = 0x0f;
            tc->bytes[pos++] = op == 0 ? 0xbc : 0xbd;
            tc->bytes[pos++] = 0xc8;
            tc->len = (uint8_t)pos;
            tc->expected_rc = (int)pos;
            tc->expected_form = op == 0
                ? (wi == 0 ? PNO_FORM_TZCNT_R16_RM16 : (wi == 1 ? PNO_FORM_TZCNT_R32_RM32 : PNO_FORM_TZCNT_R64_RM64))
                : (wi == 0 ? PNO_FORM_LZCNT_R16_RM16 : (wi == 1 ? PNO_FORM_LZCNT_R32_RM32 : PNO_FORM_LZCNT_R64_RM64));
            tc->expected_cc = PNO_CC_NONE;
            tc->opd_count = 2;
            tc->opd[0] = (pno_test_opd_t)OPD_REG(PNO_REG_RCX);
            tc->opd[1] = (pno_test_opd_t)OPD_REG(PNO_REG_RAX);
            snprintf(names[n], sizeof(names[n]), "count prefix %zu/%zu", op, wi);
            tc->name = names[n++];
        }
    }

    cases[n++] = (pno_test_case_t){ .name = "syscall", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x05 }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_SYSCALL, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "sysenter", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0x34 }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_SYSENTER, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "sysexit", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0x35 }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_SYSEXIT, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "ud2", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x0b }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_UD2, .expected_cc = PNO_CC_NONE, .opd_count = 0 };

    return pno_test_run_suite("bit_atomic_system_forms", cases, n);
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
    failures += pno_test_run_suite("scalar_ext_forms", SUITE_SCALAR_EXT_FORMS,
        sizeof(SUITE_SCALAR_EXT_FORMS) / sizeof(SUITE_SCALAR_EXT_FORMS[0]));
    failures += pno_test_run_suite("scalar_basic_forms", SUITE_SCALAR_BASIC_FORMS,
        sizeof(SUITE_SCALAR_BASIC_FORMS) / sizeof(SUITE_SCALAR_BASIC_FORMS[0]));
    failures += test_group2_shift_forms();
    failures += test_group3_integer_forms();
    failures += test_bit_scan_forms();
    failures += test_accumulator_immediate_forms();
    failures += test_stack_short_xchg_signext_bswap();
    failures += test_bit_atomic_system_forms();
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
