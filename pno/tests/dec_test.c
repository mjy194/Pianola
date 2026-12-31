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
#include "dec_test_cases_simd.h"

#include <stdio.h>
#include <stdlib.h>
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

/*
 * Every truncation of each selected decoder-path shape must roll back, and
 * every buffer boundary must report an error rather than read past `end`.
 * Scalar and SIMD forms exercise the transaction boundary; an out-of-bounds
 * read is a decoder-crash bug, and a modified `out` violates the API contract.
 */
static int test_fused_truncation_rollback(void) {
    static const uint8_t shapes[][15] = {
        { 0x01, 0xc0 },                             /* add eax, ecx        */
        { 0x48, 0x8b, 0x40, 0x08 },                 /* mov rax, [rax+8]    */
        { 0x48, 0x8b, 0x05, 0x11, 0x22, 0x33, 0x44 }, /* mov rax, [rip+..] */
        { 0x48, 0x01, 0x04, 0x25, 0x11, 0x22, 0x33, 0x44 }, /* SIB + disp32 */
        { 0x88, 0xc1 },                             /* mov cl, al          */
        { 0x90 },                                   /* nop                 */
        { 0xcc },                                   /* int3                */
        { 0xc3 },                                   /* ret                 */
        { 0x4c, 0x89, 0x44, 0x24, 0x08 },           /* mov [rsp+8], r8     */
        { 0x48, 0x01, 0x04 },                       /* SIB, disp missing   */
        { 0x74, 0x05 },                             /* jz rel8             */
        { 0xeb, 0x05 },                             /* jmp rel8            */
        { 0xe8, 0x11, 0x22, 0x33, 0x44 },           /* call rel32          */
        { 0x50 },                                   /* push rax            */
        { 0x58 },                                   /* pop rax             */
        { 0xb8, 0x11, 0x22, 0x33, 0x44 },           /* mov eax, imm32      */
        { 0x83, 0xc0, 0x01 },                       /* add eax, 1          */
        { 0x0f, 0x84, 0x11, 0x22, 0x33, 0x44 },     /* jz rel32            */
        { 0x66, 0x0f, 0x73, 0xfa, 0x0f },           /* pslldq rm, imm8   */
        { 0x66, 0x0f, 0x70, 0xd8, 0xe1 },           /* pshufd reg, rm, imm8 */
        { 0x62, 0xf3, 0x65, 0x28, 0x25, 0xe2, 0xfe }, /* vpternlogd ... imm8 */
        { 0x62, 0xf3, 0x6d, 0x22, 0x3f, 0x0f, 0x04 }, /* vpcmpb ... imm8 */
        { 0x66, 0x0f, 0x6f, 0xc0 },                 /* movdqu xmm0, xmm0 */
        { 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 0x08, 0x0b }, /* vex_mem */
        { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 0x01, 0xfe }, /* evex_mem */
        { 0x62, 0xf3, 0x65, 0xaa, 0x25, 0xe2, 0xfe }, /* evex_mask */
        { 0xc5, 0xfd, 0x6f, 0xc1 }, /* vex_noimm */
        { 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, /* evex_noimm */
        { 0xc4, 0xe2, 0x70, 0xf2, 0xc2 }, /* bmi */
    };
    static const uint8_t lengths[] = {
        2, 4, 7, 8, 2, 1, 1, 1, 5, 3, 2, 2, 5, 1, 1, 5, 3, 6,
        5, 5, 7, 7, 4, 8, 9, 7, 4, 6, 5,
    };
    unsigned checks = 0;

    for (size_t i = 0; i < sizeof(shapes) / sizeof(shapes[0]); i++) {
        pno_dec_t dec;
        pno_ins_t ins, before;
        uint8_t full[15];
        size_t len = lengths[i];
        int decoded;

        memcpy(full, shapes[i], sizeof(full));
        for (size_t n = 0; n < len; n++) {
            memset(&ins, 0xA5, sizeof(ins));
            before = ins;
            if (!pno_dec_init(&dec, full, n, 0x3000, PNO_DEC_MODE_64)) {
                fprintf(stderr, "[fused_rollback] FAIL: init n=%zu shape=%zu\n", n, i);
                return 1;
            }
            decoded = pno_dec_decode(&dec, &ins);
            if (decoded > 0) {
                fprintf(stderr, "[fused_rollback] FAIL: shape=%zu n=%zu decoded %d\n", i, n, decoded);
                return 1;
            }
            if (dec.p != full || dec.ip != 0x3000) {
                fprintf(stderr, "[fused_rollback] FAIL: shape=%zu n=%zu cursor/ip moved\n", i, n);
                return 1;
            }
            if (memcmp(&ins, &before, sizeof(ins)) != 0) {
                fprintf(stderr, "[fused_rollback] FAIL: shape=%zu n=%zu output modified\n", i, n);
                return 1;
            }
            pno_view_t view, view_before;
            memset(&view, 0xA5, sizeof(view));
            view_before = view;
            if (!pno_dec_init(&dec, full, n, 0x3000, PNO_DEC_MODE_64)
                || pno_dec_probe(&dec, &view) != decoded
                || dec.p != full || dec.ip != 0x3000
                || memcmp(&view, &view_before, sizeof(view)) != 0) {
                fprintf(stderr, "[fused_rollback] FAIL: probe shape=%zu n=%zu\n", i, n);
                return 1;
            }
            checks++;
        }
        /* A REX byte with no opcode behind it is a boundary, not a decode. */
        if (i < 2) {
            static const uint8_t rex_only[] = { 0x48 };
            memset(&ins, 0xA5, sizeof(ins));
            before = ins;
            if (!pno_dec_init(&dec, rex_only, 1, 0x3000, PNO_DEC_MODE_64)
                || pno_dec_decode(&dec, &ins) > 0
                || memcmp(&ins, &before, sizeof(ins)) != 0) {
                fprintf(stderr, "[fused_rollback] FAIL: bare REX boundary\n");
                return 1;
            }
            checks++;
        }
    }

    printf("  [PASS] %-28s (%u truncations)\n", "fused_rollback", checks);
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

/* Group lookup peeks at byte 16 before trying to consume a known row. */
static int test_x87_selector_limit(void) {
    static const struct { size_t size; uint8_t modrm; int expected; } cases[] = {
        { 15, 0x28, PNO_DEC_TRUNCATED },
        { 16, 0x20, PNO_DEC_UNSUPPORTED },
        { 16, 0x28, PNO_DEC_TOO_LONG },
    };
    uint8_t bytes[16];
    memset(bytes, 0x2e, 14);
    bytes[14] = 0xdb;
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); ++i) {
        pno_dec_t dec;
        pno_ins_t ins, saved;
        pno_view_t view, saved_view;
        bytes[15] = cases[i].modrm;
        memset(&ins, 0xa5, sizeof(ins));
        memset(&view, 0x5a, sizeof(view));
        memcpy(&saved, &ins, sizeof(ins));
        memcpy(&saved_view, &view, sizeof(view));
        if (!pno_dec_init(&dec, bytes, cases[i].size, 0x1000, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != cases[i].expected
            || dec.p != bytes || dec.ip != 0x1000 || memcmp(&ins, &saved, sizeof(ins))
            || pno_dec_probe(&dec, &view) != cases[i].expected
            || dec.p != bytes || dec.ip != 0x1000 || memcmp(&view, &saved_view, sizeof(view))) {
            fprintf(stderr, "x87 selector boundary failed at case %zu\n", i);
            return 1;
        }
    }
    return 0;
}

static int test_decoder_regressions(void) {
    static const uint8_t fallback[] = { 0x81, 0x40, 0x00, 0x01, 0x02, 0x03 };
    static const uint8_t shift_truncated[] = { 0xc1, 0xe0 };
    static const uint8_t vex_roundss[] = {
        0xc4, 0xe3, 0x79, 0x0a, 0xd8, 0x0b,
    };
    static const uint8_t evex_ternlogd[] = {
        0x62, 0xf3, 0x65, 0x28, 0x25, 0xe2, 0xfe,
    };
    uint8_t overlong[16];
    pno_dec_t dec;
    pno_ins_t ins, before;
    pno_view_t view, view_before;

    memset(&ins, 0xA5, sizeof(ins));
    before = ins;
    if (!pno_dec_init(&dec, fallback, sizeof(fallback), 0x1000, PNO_DEC_MODE_64)
        || pno_dec_decode(&dec, &ins) != PNO_DEC_TRUNCATED
        || dec.p != fallback || dec.ip != 0x1000
        || memcmp(&ins, &before, sizeof(ins)) != 0) {
        fprintf(stderr, "[regressions] FAIL: fused fallback consumed truncated group1\n");
        return 1;
    }

    memset(&view, 0xA5, sizeof(view));
    view_before = view;
    if (!pno_dec_init(&dec, fallback, sizeof(fallback), 0x1000, PNO_DEC_MODE_64)
        || pno_dec_probe(&dec, &view) != PNO_DEC_TRUNCATED
        || dec.p != fallback || dec.ip != 0x1000
        || memcmp(&view, &view_before, sizeof(view)) != 0) {
        fprintf(stderr, "[regressions] FAIL: probe fallback consumed truncated group1\n");
        return 1;
    }
    if (!pno_dec_init(&dec, vex_roundss, sizeof(vex_roundss), 0x1000, PNO_DEC_MODE_64)
        || pno_dec_decode(&dec, &ins) != (int)sizeof(vex_roundss)
        || dec.p != vex_roundss + sizeof(vex_roundss)
        || pno_dec_init(&dec, evex_ternlogd, sizeof(evex_ternlogd), 0x1000, PNO_DEC_MODE_64) == false
        || pno_dec_probe(&dec, &view) != (int)sizeof(evex_ternlogd)
        || dec.p != evex_ternlogd + sizeof(evex_ternlogd)) {
        fprintf(stderr, "[regressions] FAIL: VEX/EVEX direct path\n");
        return 1;
    }


    memset(&ins, 0xA5, sizeof(ins));
    before = ins;
    if (!pno_dec_init(&dec, shift_truncated, sizeof(shift_truncated), 0x1000,
                      PNO_DEC_MODE_64)
        || pno_dec_decode(&dec, &ins) != PNO_DEC_TRUNCATED
        || dec.p != shift_truncated || dec.ip != 0x1000
        || memcmp(&ins, &before, sizeof(ins)) != 0) {
        fprintf(stderr, "[regressions] FAIL: truncated grouped shift modified output\n");
        return 1;
    }

    memset(overlong, 0x66, sizeof(overlong));
    overlong[sizeof(overlong) - 1] = 0x90;
    memset(&ins, 0xA5, sizeof(ins));
    before = ins;
    if (!pno_dec_init(&dec, overlong, sizeof(overlong), 0x1000, PNO_DEC_MODE_64)
        || pno_dec_decode(&dec, &ins) != PNO_DEC_TOO_LONG
        || dec.p != overlong || dec.ip != 0x1000
        || memcmp(&ins, &before, sizeof(ins)) != 0) {
        fprintf(stderr, "[regressions] FAIL: overlong prefix sequence was accepted\n");
        return 1;
    }

    memset(&view, 0xA5, sizeof(view));
    view_before = view;
    if (!pno_dec_init(&dec, overlong, sizeof(overlong), 0x1000, PNO_DEC_MODE_64)
        || pno_dec_probe(&dec, &view) != PNO_DEC_TOO_LONG
        || dec.p != overlong || dec.ip != 0x1000
        || memcmp(&view, &view_before, sizeof(view)) != 0) {
        fprintf(stderr, "[regressions] FAIL: probe accepted overlong prefix sequence\n");
        return 1;
    }

    printf("  [PASS] %-28s (6 cases)\n", "decoder_regressions");
    return 0;
}


static int test_random_boundary_fuzz(void) {
    uint32_t state = UINT32_C(0x9e3779b9);
    unsigned checks = 0;

    static const pno_dec_mode_t modes[] = {
        PNO_DEC_MODE_16, PNO_DEC_MODE_32, PNO_DEC_MODE_64,
    };
    for (unsigned round = 0; round < 300000; round++) {
        uint8_t bytes[15];
        pno_dec_t dec, probe;
        pno_ins_t ins, before;
        pno_view_t view, view_before;
        pno_dec_mode_t mode = modes[round % 3];
        size_t n;

        for (size_t i = 0; i < sizeof(bytes); i++) {
            state = state * UINT32_C(1664525) + UINT32_C(1013904223);
            bytes[i] = (uint8_t)(state >> 24);
        }
        n = (state % sizeof(bytes)) + 1;
        memset(&ins, 0xA5, sizeof(ins));
        before = ins;
        memset(&view, 0xA5, sizeof(view));
        view_before = view;
        if (!pno_dec_init(&dec, bytes, n, UINT64_C(0x100000000), mode)
            || !pno_dec_init(&probe, bytes, n, UINT64_C(0x100000000), mode))
            return 1;

        int rc = pno_dec_decode(&dec, &ins);
        int pr = pno_dec_probe(&probe, &view);
        if (pr != rc || probe.p != dec.p || probe.ip != dec.ip
            || (rc <= 0 && memcmp(&view, &view_before, sizeof(view)) != 0)
            || (rc > 0 && (view.ip != ins.ip || view.len != ins.len
                || view.form != ins.form || view.cc != ins.cc || view.lock != ins.lock
                || view.code_size != ins.code_size || view.mask != ins.mask
                || view.zero != ins.zero || view.vec_width != ins.vec_width
                || view.evex_b != ins.evex_b))) {
            fprintf(stderr, "[random_fuzz] FAIL: full/probe disagreement at round=%u mode=%u\n",
                round, (unsigned)mode);
            return 1;
        }
        if (rc > 0) {
            uint64_t next_ip = UINT64_C(0x100000000) + (uint64_t)rc;
            if (mode == PNO_DEC_MODE_16)
                next_ip = (uint16_t)next_ip;
            else if (mode == PNO_DEC_MODE_32)
                next_ip = (uint32_t)next_ip;
            if (rc > 15 || dec.p != bytes + rc || dec.ip != next_ip) {
                fprintf(stderr, "[random_fuzz] FAIL: invalid successful state at round=%u\n", round);
                return 1;
            }
        } else if (dec.p != bytes || dec.ip != UINT64_C(0x100000000)
                   || memcmp(&ins, &before, sizeof(ins)) != 0) {
            fprintf(stderr, "[random_fuzz] FAIL: failed decode escaped transaction at round=%u rc=%d n=%zu bytes=", round, rc, n);
            for (size_t i = 0; i < n; i++)
                fprintf(stderr, "%02x", bytes[i]);
            fprintf(stderr, "\n");
            return 1;
        }
        checks++;
    }
    printf("  [PASS] %-28s (%u random inputs)\n", "random_boundary_fuzz", checks);
    return 0;
}
static int test_vector_metadata(void) {
    static const pno_test_case_t cases[] = {
        { .name = "movsw string width", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0xa5 }, .len = 2, .expected_rc = 2,
          .expected_form = PNO_FORM_VEC_MOVSW_NONEE_NONEE, .expected_cc = PNO_CC_NONE },
        { .name = "movsq string width", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x48, 0xa5 }, .len = 2, .expected_rc = 2,
          .expected_form = PNO_FORM_VEC_MOVSQ_NONEE_NONEE, .expected_cc = PNO_CC_NONE },
        { .name = "stosw string width", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0xab }, .len = 2, .expected_rc = 2,
          .expected_form = PNO_FORM_VEC_STOSW_NONEE_NONEG, .expected_cc = PNO_CC_NONE },
        { .name = "stosq string width", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x48, 0xab }, .len = 2, .expected_rc = 2,
          .expected_form = PNO_FORM_VEC_STOSQ_NONEE_NONEG, .expected_cc = PNO_CC_NONE },
        { .name = "vzeroupper", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc5, 0xf8, 0x77 }, .len = 3, .expected_rc = 3,
          .expected_form = PNO_FORM_VEC_VZEROUPPER, .expected_cc = PNO_CC_NONE },
        { .name = "vzeroall", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc5, 0xfc, 0x77 }, .len = 3, .expected_rc = 3,
          .expected_form = PNO_FORM_VEC_VZEROALL, .expected_cc = PNO_CC_NONE },
        { .name = "fnstsw ax", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xdf, 0xe0 }, .len = 2, .expected_rc = 2,
          .expected_form = PNO_FORM_VEC_FNSTSW_MG, .expected_cc = PNO_CC_NONE },
        { .name = "fnstsw wrong selector", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xdf, 0xe1 }, .len = 2, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "movntps register form", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x0f, 0x2b, 0xc0 }, .len = 3, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex reserved length", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xb1, 0xfd, 0x68, 0x6f, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fixed p1 bit", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf1, 0x7a, 0x48, 0x6f, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex zeroing k0", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf1, 0x7e, 0xc8, 0x6f, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 5 bare64", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf5, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex fp16 map 5 adrsz general", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x67, 0x62, 0xf5, 0x7c, 0x48, 0x58, 0xc0 }, .len = 7,
          .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex fp16 map 6 bare64", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf6, 0x7c, 0x48, 0x13, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex fp16 map 6 adrsz general", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x67, 0x62, 0xf6, 0x7c, 0x48, 0x13, 0xc0 }, .len = 7,
          .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex reserved p0 bit 3", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf9, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex reserved p0 bit 3 map 5", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xfd, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex reserved map 0", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf0, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex reserved map 4", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf4, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex reserved map 7", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf7, 0x7c, 0x48, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 5 legacy 66", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0x62, 0xf5, 0x7c, 0x48, 0x58, 0xc0 }, .len = 7,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 6 legacy rex", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x48, 0x62, 0xf6, 0x7c, 0x48, 0x13, 0xc0 }, .len = 7,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 5 reserved length", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf5, 0x7c, 0x68, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 6 reserved length", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf6, 0x7c, 0x68, 0x13, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "evex fp16 map 5 zeroing k0", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf5, 0x7c, 0xc8, 0x58, 0xc0 }, .len = 6,
          .expected_rc = PNO_DEC_INVALID },
        { .name = "vector group truncation", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0x0f, 0x71 }, .len = 3,
          .expected_rc = PNO_DEC_TRUNCATED },
        /* Full operands checked with iced_check probe before adding these rows. */
        { .name = "slow vex_mem", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 0x08, 0x0b }, .len = 8,
          .expected_rc = 8, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
          .expected_cc = PNO_CC_NONE, .opd_count = 4,
          .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64), OPD_IMM(0x0b) } },
        { .name = "slow evex_mem", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 0x01, 0xfe }, .len = 9,
          .expected_rc = 9, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
          .expected_cc = PNO_CC_NONE, .opd_count = 4,
          .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 32, 64), OPD_IMM(0xfe) } },
        { .name = "slow evex_mask", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf3, 0x65, 0xaa, 0x25, 0xe2, 0xfe }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
          .expected_cc = PNO_CC_NONE, .opd_count = 4,
          .opd = { OPD_REG(PNO_REG_XMM4), OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM2), OPD_IMM(0xfe) } },
        { .name = "slow vex_noimm", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc5, 0xfd, 0x6f, 0xc1 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
          .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        { .name = "slow evex_noimm", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA64_RV_MV,
          .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
    };
    pno_dec_t dec;
    pno_ins_t ins;
    int failures = pno_test_run_suite("vector_metadata", cases,
        sizeof(cases) / sizeof(cases[0]));
    if (failures)
        return failures;

    {
        static const uint8_t evex_reg[] = { 0x62, 0xb1, 0xfd, 0x28, 0x6f, 0xc0 };
        if (!pno_dec_init(&dec, evex_reg, sizeof(evex_reg), 0, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 6
            || !pno_form_info(ins.form) || pno_form_info(ins.form)->width != 0
            || ins.vec_width != 256
            || pno_ins_opd_reg(&ins, 0) != PNO_REG_XMM0
            || pno_ins_opd_reg(&ins, 1) != PNO_REG_XMM16) {
            fprintf(stderr, "[vector_metadata] FAIL: EVEX register extensions/width\n");
            return 1;
        }
    }
    {
        static const uint8_t compressed[] = { 0x62, 0xf1, 0x7e, 0x48, 0x6f, 0x40, 0x01 };
        if (!pno_dec_init(&dec, compressed, sizeof(compressed), 0, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 7
            || ins.vec_width != 512
            || pno_ins_mem_disp(&ins) != 0x40) {
            fprintf(stderr, "[vector_metadata] FAIL: EVEX compressed displacement\n");
            return 1;
        }
    }
    {
        static const uint8_t masked[] = { 0x62, 0xe1, 0x7f, 0xaa, 0x6f, 0x16 };
        if (!pno_dec_init(&dec, masked, sizeof(masked), 0, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 6
            || ins.mask != 2 || ins.zero != 1
            || pno_ins_opd_reg(&ins, 0) != PNO_REG_XMM18) {
            fprintf(stderr, "[vector_metadata] FAIL: EVEX mask metadata\n");
            return 1;
        }
    }
    {
        static const uint8_t broadcast[] = {
            0x62, 0xf3, 0x7d, 0x50, 0x1f, 0x40, 0x01, 0x01
        };
        if (!pno_dec_init(&dec, broadcast, sizeof(broadcast), 0, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 8
            || ins.evex_b != 1 || !pno_ins_mem_broadcast(&ins)
            || pno_ins_mem_element_width(&ins) != 32
            || pno_ins_mem_disp(&ins) != 4) {
            fprintf(stderr, "[vector_metadata] FAIL: EVEX.b metadata\n");
            return 1;
        }
    }
    {
        static const uint8_t vex_32[] = { 0xc4, 0xe1, 0xb8, 0x54, 0xc0 };
        if (!pno_dec_init(&dec, vex_32, sizeof(vex_32), 0, PNO_DEC_MODE_32)
            || pno_dec_decode(&dec, &ins) != 5
            || pno_ins_opd_reg(&ins, 1) != PNO_REG_XMM0) {
            fprintf(stderr, "[vector_metadata] FAIL: non-64-bit VEX.vvvv masking\n");
            return 1;
        }
    }
    printf("  [PASS] %-28s (5 metadata cases)\n", "vector_metadata_extra");
    return 0;
}

static int test_evex_disp8_scale_and_broadcast(void) {
    static const struct {
        const char *name;
        uint8_t p1, p2, opcode;
        uint8_t has_imm;
        uint8_t imm;
        uint16_t bcast_bits;
        pno_form_t form;
    } bcast_ops[] = {
        { "vpcmpeqd",   0xf1, 0x7d, 0x76, 0, 0x00, 32, PNO_FORM_VEC_VPCMPEQD_RK_VV_MV },
        { "vpxorq",     0xf1, 0xfd, 0xef, 0, 0x00, 64, PNO_FORM_VEC_VPXORQ_RV_VV_MV },
        { "vpternlogd", 0xf3, 0x7d, 0x25, 1, 0xfe, 32, PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II },
        { "vpminud",    0xf2, 0x7d, 0x3b, 0, 0x00, 32, PNO_FORM_VEC_VPMINUD_RV_VV_MV },
        { "vptestmd",   0xf2, 0x7d, 0x27, 0, 0x00, 32, PNO_FORM_VEC_VPTESTMD_RK_VV_MV },
        { "vptestnmd",  0xf2, 0x7e, 0x27, 0, 0x00, 32, PNO_FORM_VEC_VPTESTNMD_RK_VV_MV },
        { "vpcmpd",     0xf3, 0x7d, 0x1f, 1, 0x01, 32, PNO_FORM_VEC_VPCMPD_RK_VV_MV_II },
    };
    static const uint16_t widths[3] = { 128, 256, 512 };
    static const uint8_t p3_nobcast[3] = { 0x08, 0x28, 0x48 };
    static const uint8_t p3_bcast[3] = { 0x18, 0x38, 0x58 };
    static const int8_t disp8s[2] = { 1, -1 };
    pno_dec_t dec;
    pno_ins_t ins;
    unsigned checks = 0;

    /* All 21 legal EVEX broadcast forms (7 ops x 3 widths) + non-broadcast counterparts. */
    for (size_t i = 0; i < sizeof(bcast_ops) / sizeof(bcast_ops[0]); i++) {
        const pno_form_desc_t *fd = pno_form_info(bcast_ops[i].form);
        if (!fd || fd->vec_broadcast_width != bcast_ops[i].bcast_bits) {
            fprintf(stderr, "[evex_disp8] FAIL: descriptor broadcast width for %s\n",
                    bcast_ops[i].name);
            return 1;
        }
        for (size_t w = 0; w < 3; w++) {
            for (size_t d = 0; d < 2; d++) {
                uint8_t buf[8];
                size_t len = bcast_ops[i].has_imm ? 8 : 7;
                int64_t exp_bcast_disp = (int64_t)disp8s[d] * (int64_t)(bcast_ops[i].bcast_bits / 8u);
                int64_t exp_full_disp = (int64_t)disp8s[d] * (int64_t)(widths[w] / 8u);

                /* EVEX.b = 1 (broadcast) */
                buf[0] = 0x62;
                buf[1] = bcast_ops[i].p1;
                buf[2] = bcast_ops[i].p2;
                buf[3] = p3_bcast[w];
                buf[4] = bcast_ops[i].opcode;
                buf[5] = 0x40; /* mod=1, reg=0, rm=0 ([rax + disp8]) */
                buf[6] = (uint8_t)disp8s[d];
                buf[7] = bcast_ops[i].imm;
                if (!pno_dec_init(&dec, buf, len, 0x1000, PNO_DEC_MODE_64)
                    || pno_dec_decode(&dec, &ins) != (int)len
                    || ins.form != bcast_ops[i].form
                    || ins.vec_width != widths[w]
                    || ins.evex_b != 1
                    || pno_ins_mem_broadcast(&ins) != 1
                    || pno_ins_mem_element_width(&ins) != bcast_ops[i].bcast_bits
                    || pno_ins_mem_disp(&ins) != exp_bcast_disp) {
                    fprintf(stderr,
                            "[evex_disp8] FAIL: %s/%u bcast disp8=%d got disp=%" PRId64
                            " bc=%u ew=%u (exp disp=%" PRId64 " bc=1 ew=%u)\n",
                            bcast_ops[i].name, widths[w], (int)disp8s[d],
                            pno_ins_mem_disp(&ins), pno_ins_mem_broadcast(&ins),
                            pno_ins_mem_element_width(&ins),
                            exp_bcast_disp, bcast_ops[i].bcast_bits);
                    return 1;
                }
                checks++;

                /* EVEX.b = 0 (full vector disp8*N) */
                buf[3] = p3_nobcast[w];
                if (!pno_dec_init(&dec, buf, len, 0x1000, PNO_DEC_MODE_64)
                    || pno_dec_decode(&dec, &ins) != (int)len
                    || ins.form != bcast_ops[i].form
                    || ins.vec_width != widths[w]
                    || ins.evex_b != 0
                    || pno_ins_mem_broadcast(&ins) != 0
                    || pno_ins_mem_element_width(&ins) != 0
                    || pno_ins_mem_disp(&ins) != exp_full_disp) {
                    fprintf(stderr,
                            "[evex_disp8] FAIL: %s/%u full disp8=%d got disp=%" PRId64
                            " bc=%u ew=%u (exp disp=%" PRId64 " bc=0 ew=0)\n",
                            bcast_ops[i].name, widths[w], (int)disp8s[d],
                            pno_ins_mem_disp(&ins), pno_ins_mem_broadcast(&ins),
                            pno_ins_mem_element_width(&ins), exp_full_disp);
                    return 1;
                }
                checks++;
            }
        }
    }

    /* VPTERNLOGD SIB+disp8+imm8 broadcast (verifies non-split_imm_shape SIB path). */
    {
        static const uint8_t ternlog_sib_bcast[] = {
            0x62, 0xf3, 0x65, 0x58, 0x25, 0x54, 0x24, 0x03, 0xfe
        };
        if (!pno_dec_init(&dec, ternlog_sib_bcast, sizeof(ternlog_sib_bcast), 0x1000, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 9
            || ins.form != PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II
            || ins.vec_width != 512
            || pno_ins_mem_base(&ins) != PNO_REG_RSP
            || pno_ins_mem_broadcast(&ins) != 1
            || pno_ins_mem_element_width(&ins) != 32
            || pno_ins_mem_disp(&ins) != 12) {
            fprintf(stderr, "[evex_disp8] FAIL: vpternlogd SIB broadcast\n");
            return 1;
        }
        checks++;
    }

    /* All 4 legal EVEX Tuple1 Scalar (T1S) forms: VBROADCASTSS (128/256/512) & VMOVQ m64, xmm. */
    {
        static const struct {
            const char *name;
            uint8_t p1, p2, p3, opcode;
            uint16_t vec_width;
            uint8_t scale;
            pno_form_t form;
        } t1s_cases[] = {
            { "vbroadcastss/128", 0xf2, 0x7d, 0x08, 0x18, 128, 4, PNO_FORM_VEC_VBROADCASTSS_RV_MV },
            { "vbroadcastss/256", 0xf2, 0x7d, 0x28, 0x18, 256, 4, PNO_FORM_VEC_VBROADCASTSS_RV_MV },
            { "vbroadcastss/512", 0xf2, 0x7d, 0x48, 0x18, 512, 4, PNO_FORM_VEC_VBROADCASTSS_RV_MV },
            { "vmovq/m64",        0xf1, 0xfd, 0x08, 0xd6, 128, 8, PNO_FORM_VEC_VMOVQ_MV_RV },
        };
        if (pno_form_info(PNO_FORM_VEC_VBROADCASTSS_RV_MV)->vec_mem_width != 4
            || pno_form_info(PNO_FORM_VEC_VMOVQ_MV_RV)->vec_mem_width != 8) {
            fprintf(stderr, "[evex_disp8] FAIL: descriptor vec_mem_width mismatch\n");
            return 1;
        }
        for (size_t i = 0; i < sizeof(t1s_cases) / sizeof(t1s_cases[0]); i++) {
            for (size_t d = 0; d < 2; d++) {
                uint8_t buf[7] = {
                    0x62, t1s_cases[i].p1, t1s_cases[i].p2, t1s_cases[i].p3,
                    t1s_cases[i].opcode, 0x40, (uint8_t)disp8s[d]
                };
                int64_t exp_disp = (int64_t)disp8s[d] * (int64_t)t1s_cases[i].scale;
                if (!pno_dec_init(&dec, buf, sizeof(buf), 0x1000, PNO_DEC_MODE_64)
                    || pno_dec_decode(&dec, &ins) != 7
                    || ins.form != t1s_cases[i].form
                    || ins.vec_width != t1s_cases[i].vec_width
                    || ins.evex_b != 0
                    || pno_ins_mem_broadcast(&ins) != 0
                    || pno_ins_mem_element_width(&ins) != 0
                    || pno_ins_mem_disp(&ins) != exp_disp) {
                    fprintf(stderr,
                            "[evex_disp8] FAIL: %s disp8=%d got disp=%" PRId64 " (exp %" PRId64 ")\n",
                            t1s_cases[i].name, (int)disp8s[d], pno_ins_mem_disp(&ins), exp_disp);
                    return 1;
                }
                checks++;
            }
        }
    }

    /* 512-bit non-broadcast form (VMOVDQU64) rejects EVEX.b=1 and scales disp8*64 with EVEX.b=0. */
    {
        static const uint8_t zmm_illegal_bcast[] = {
            0x62, 0xf1, 0xfe, 0x58, 0x6f, 0x40, 0x01
        };
        static const uint8_t zmm_valid_full[] = {
            0x62, 0xf1, 0xfe, 0x48, 0x6f, 0x40, 0x01
        };
        if (!pno_dec_init(&dec, zmm_illegal_bcast, sizeof(zmm_illegal_bcast), 0x1000, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != PNO_DEC_INVALID) {
            fprintf(stderr, "[evex_disp8] FAIL: 512-bit illegal EVEX.b=1 must return INVALID\n");
            return 1;
        }
        if (!pno_dec_init(&dec, zmm_valid_full, sizeof(zmm_valid_full), 0x1000, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != 7
            || ins.form != PNO_FORM_VEC_VMOVDQU64_RV_MV
            || ins.vec_width != 512
            || pno_ins_mem_disp(&ins) != 64
            || pno_ins_mem_broadcast(&ins) != 0
            || pno_ins_mem_element_width(&ins) != 0) {
            fprintf(stderr, "[evex_disp8] FAIL: 512-bit valid disp8*64 check\n");
            return 1;
        }
        checks += 2;
    }

    printf("  [PASS] %-28s (%u checks)\n", "evex_disp8_scale_broadcast", checks);
    return 0;
}

/* Golden operand order was checked with iced_check probe for every row,
 * ST(i), and bitness. D8 and DC share a form, but reverse the destination. */
static int test_x87_operand_order(void) {
    static const struct {
        uint8_t opcode, selector;
        pno_form_t form;
        bool st0_first;
    } rows[] = {
        { 0xd8, 0xc0, PNO_FORM_VEC_FADD_MS_MS, true },
        { 0xdc, 0xc0, PNO_FORM_VEC_FADD_MS_MS, false },
        { 0xd8, 0xf0, PNO_FORM_VEC_FDIV_MS_MS, true },
        { 0xdc, 0xf8, PNO_FORM_VEC_FDIV_MS_MS, false },
        { 0xd8, 0xc8, PNO_FORM_VEC_FMUL_MS_MS, true },
        { 0xdc, 0xc8, PNO_FORM_VEC_FMUL_MS_MS, false },
        { 0xde, 0xc0, PNO_FORM_VEC_FADDP_MS_MS, false },
        { 0xde, 0xf8, PNO_FORM_VEC_FDIVP_MS_MS, false },
    };
    static const pno_dec_mode_t modes[] = {
        PNO_DEC_MODE_16, PNO_DEC_MODE_32, PNO_DEC_MODE_64,
    };
    pno_test_case_t cases[sizeof(rows) / sizeof(rows[0]) * 8 * 3];
    size_t n = 0;

    for (unsigned m = 0; m < 3; m++) {
        for (unsigned r = 0; r < sizeof(rows) / sizeof(rows[0]); r++) {
            for (unsigned i = 0; i < 8; i++) {
                cases[n++] = (pno_test_case_t){
                    .name = "x87 ST0/STi direction", .mode = modes[m],
                    .bytes = { rows[r].opcode, (uint8_t)(rows[r].selector + i) },
                    .len = 2, .expected_rc = 2, .expected_form = rows[r].form,
                    .expected_cc = PNO_CC_NONE, .opd_count = 2,
                    .opd = {
                        OPD_REG(PNO_REG_ST0 + (rows[r].st0_first ? 0 : i)),
                        OPD_REG(PNO_REG_ST0 + (rows[r].st0_first ? i : 0)),
                    },
                };
            }
        }
    }
    return pno_test_run_suite("x87_operand_order", cases, n);
}

static int test_movq_register_class(void) {
    static const pno_test_case_t cases[] = {
        { .name = "16 movq xmm1,xmm1", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xf3, 0x0f, 0x7e, 0xc9 }, .len = 4, .expected_rc = 4,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM1) } },
        { .name = "32 movq xmm1,xmm1", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xf3, 0x0f, 0x7e, 0xc9 }, .len = 4, .expected_rc = 4,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM1) } },
        { .name = "64 movq xmm1,xmm1", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf3, 0x0f, 0x7e, 0xc9 }, .len = 4, .expected_rc = 4,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM1) } },
        { .name = "64 movq xmm10,xmm9", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf3, 0x45, 0x0f, 0x7e, 0xd1 }, .len = 5, .expected_rc = 5,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM10), OPD_REG(PNO_REG_XMM9) } },
        { .name = "64 movq xmm0,m64", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf3, 0x0f, 0x7e, 0x44, 0x24, 0x08 }, .len = 6, .expected_rc = 6,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0),
              OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64) } },
        { .name = "64 movq xmm0,rcx", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0x48, 0x0f, 0x6e, 0xc1 }, .len = 5, .expected_rc = 5,
          .expected_form = PNO_FORM_VEC_MOVQ_RV_MG, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_RCX) } },
        { .name = "64 movq rcx,xmm0", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0x48, 0x0f, 0x7e, 0xc1 }, .len = 5, .expected_rc = 5,
          .expected_form = PNO_FORM_VEC_MOVQ_MG_RV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_XMM0) } },
    };
    return pno_test_run_suite("movq_register_class", cases,
        sizeof(cases) / sizeof(cases[0]));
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
    pno_test_case_t cases[56] = { 0 };
    char names[56][64];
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
    cases[n++] = (pno_test_case_t){ .name = "sysenter64", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x34 }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_SYSENTER, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "sysexit64", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x35 }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_SYSEXIT, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "sysexitq64", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0x35 }, .len = 3,
        .expected_rc = 3, .expected_form = PNO_FORM_SYSEXIT64, .expected_cc = PNO_CC_NONE, .opd_count = 0 };
    cases[n++] = (pno_test_case_t){ .name = "ud2", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x0b }, .len = 2,
        .expected_rc = 2, .expected_form = PNO_FORM_UD2, .expected_cc = PNO_CC_NONE, .opd_count = 0 };

    return pno_test_run_suite("bit_atomic_system_forms", cases, n);
}

/*
 * Intel-classification coverage for MOVBE, JCXZ/JECXZ/JRCXZ, PAUSE and the
 * VEX-encoded BMI1/BMI2 scalar subset. Expected values come from iced-x86
 * via research/decoder/iced-check `probe`.
 */
static int test_intel_extension_forms(void) {
    static const pno_test_case_t cases[] = {
        /* MOVBE: integer forms; mod=11 is invalid. */
        { .name = "movbe ax,[rax]", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x0f, 0x38, 0xf0, 0x00 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MOVBE_R16_M16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },
        { .name = "movbe eax,[rax]", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x38, 0xf0, 0x00 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_MOVBE_R32_M32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },
        { .name = "movbe rax,[rax]", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0x38, 0xf0, 0x00 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MOVBE_R64_M64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },
        { .name = "movbe [rax],ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x0f, 0x38, 0xf1, 0x00 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MOVBE_M16_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RAX) } },
        { .name = "movbe [rax],eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x38, 0xf1, 0x00 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_MOVBE_M32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RAX) } },
        { .name = "movbe [rax],rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0x38, 0xf1, 0x00 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MOVBE_M64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RAX) } },
        { .name = "movbe register form invalid", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x38, 0xf0, 0xc0 }, .len = 4,
          .expected_rc = PNO_DEC_INVALID },

        /* JCXZ family: selected by effective address size. */
        { .name = "16 jcxz", .mode = PNO_DEC_MODE_16, .ip = 0x100, .bytes = { 0xe3, 0x02 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_JCXZ_REL8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REL(0x104) } },
        { .name = "32 jecxz", .mode = PNO_DEC_MODE_32, .ip = 0x100, .bytes = { 0xe3, 0x02 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_JECXZ_REL8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REL(0x104) } },
        { .name = "64 jrcxz", .mode = PNO_DEC_MODE_64, .ip = 0x100, .bytes = { 0xe3, 0x02 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_JRCXZ_REL8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REL(0x104) } },
        { .name = "64 67 jecxz", .mode = PNO_DEC_MODE_64, .ip = 0x100, .bytes = { 0x67, 0xe3, 0x02 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_JECXZ_REL8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
          .opd = { OPD_REL(0x105) } },

        /* PAUSE is F3 90; plain 90 stays NOP. */
        { .name = "64 pause", .mode = PNO_DEC_MODE_64, .bytes = { 0xf3, 0x90 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_PAUSE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },

        /* BMI1. */
        { .name = "andn eax,ecx,edx", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "andn rax,rcx,rbx", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf0, 0xf2, 0xc3 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R64_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RBX) } },
        { .name = "bextr edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x78, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BEXTR_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsi ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x70, 0xf3, 0xd8 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSI_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsmsk ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x70, 0xf3, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSMSK_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsr ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x70, 0xf3, 0xc8 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSR_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsi rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf0, 0xf3, 0xd8 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSI_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

        /* BMI2. */
        { .name = "bzhi edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x78, 0xf5, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BZHI_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "mulx edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x73, 0xf6, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MULX_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "pdep edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x73, 0xf5, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PDEP_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "pext edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x72, 0xf5, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PEXT_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "rorx ecx,eax,1", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe3, 0x7b, 0xf0, 0xc8, 0x01 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_RORX_R32_RM32_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(1) } },
        { .name = "rorx ecx,eax,2", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe3, 0x7b, 0xf0, 0xc8, 0x02 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_RORX_R32_RM32_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(2) } },
        { .name = "rorx rcx,rax,1", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe3, 0xfb, 0xf0, 0xc8, 0x01 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_RORX_R64_RM64_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(1) } },
        { .name = "sarx edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x7a, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SARX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "shlx edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x79, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHLX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "shrx edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x7b, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHRX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "64 67 shlx edx,ecx,[eax]", .mode = PNO_DEC_MODE_64, .bytes = { 0x67, 0xc4, 0xe2, 0x79, 0xf7, 0x10 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_SHLX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_REG(PNO_REG_RAX) } },

        /* 64-bit lane coverage for the same forms. */
        { .name = "bextr rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf8, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BEXTR_R64_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsmsk rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf0, 0xf3, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSMSK_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "blsr rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf0, 0xf3, 0xc8 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSR_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "bzhi rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf8, 0xf5, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BZHI_R64_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "mulx rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf3, 0xf6, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_MULX_R64_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "pdep rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf3, 0xf5, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PDEP_R64_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "pext rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf2, 0xf5, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_PEXT_R64_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "sarx rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xfa, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SARX_R64_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "shlx rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xf9, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHLX_R64_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "shrx rdx,rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0xfb, 0xf7, 0xd1 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHRX_R64_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

        /* VEX extension bits (inverted) reach r8-r15 in 64-bit mode. */
        { .name = "andn r10d,ecx,edx", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0x62, 0x70, 0xf2, 0xd2 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_R10), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RDX) } },
        { .name = "andn r10,rcx,rdx", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0x62, 0xf0, 0xf2, 0xd2 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R64_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_R10), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RDX) } },
        { .name = "andn eax,ecx,r8d", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xc2, 0x70, 0xf2, 0xc0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_R8) } },
        { .name = "blsi r9d,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xc4, 0xe2, 0x30, 0xf3, 0xd8 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_BLSI_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_R9), OPD_REG(PNO_REG_RAX) } },

        /* VEX in 16/32-bit code: extension bits are ignored, W is ignored. */
        { .name = "32 andn edx,ecx,eax", .mode = PNO_DEC_MODE_32, .bytes = { 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 andn edx,ecx,eax (W ignored)", .mode = PNO_DEC_MODE_32, .bytes = { 0xc4, 0xe2, 0xf0, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 andn edx,ecx,eax (vvvv high bit ignored)", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4, 0xe2, 0xb8, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 andn edx,ecx,eax (R/B ignored)", .mode = PNO_DEC_MODE_32, .bytes = { 0xc4, 0xc2, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "16 andn edx,ecx,eax", .mode = PNO_DEC_MODE_16, .bytes = { 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "16 shlx edx,[bx+si],eax", .mode = PNO_DEC_MODE_16, .bytes = { 0xc4, 0xe2, 0x79, 0xf7, 0x10 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHLX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16), OPD_REG(PNO_REG_RAX) } },
        { .name = "32 shlx edx,[eax],eax", .mode = PNO_DEC_MODE_32, .bytes = { 0xc4, 0xe2, 0x79, 0xf7, 0x10 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_SHLX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_REG(PNO_REG_RAX) } },

        /* 67 and segment overrides may precede VEX; 66/F2/F3/REX/LOCK may not. */
        { .name = "64 67 shlx edx,[eax],eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x67, 0xc4, 0xe2, 0x79, 0xf7, 0x10 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_SHLX_R32_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_REG(PNO_REG_RAX) } },
        { .name = "64 64 andn edx,ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x64, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_ANDN_R32_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
          .opd = { OPD_REG(PNO_REG_RDX), OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
        { .name = "64 66 before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 f2 before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf2, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 f3 before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf3, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 rex before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x48, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 lock before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xf0, 0xc4, 0xe2, 0x70, 0xf2, 0xd0 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 66 67 before vex invalid", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x66, 0x67, 0xc4, 0xe2, 0x79, 0xf7, 0x10 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "64 c4 e2 74 (L=1) unsupported", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc4, 0xe2, 0x74, 0xf2, 0xd0 }, .len = 5, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 les is not vex", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4, 0x62, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 3, .expected_form = PNO_FORM_LES_R32_M, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RSP), OPD_MEM(PNO_REG_RDX, PNO_REG_NONE, 1, 0x70, 32) } },
        { .name = "16 les is not vex", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xc4, 0x62, 0x70, 0xf2, 0xd0 }, .len = 5,
          .expected_rc = 3, .expected_form = PNO_FORM_LES_R16_M, .expected_cc = PNO_CC_NONE, .opd_count = 2,
          .opd = { OPD_REG(PNO_REG_RSP), OPD_MEM(PNO_REG_RBP, PNO_REG_RSI, 1, 0x70, 16) } },
        { .name = "64 c5 map0f unsupported", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc5, 0xf1, 0xf7, 0xd1 }, .len = 4, .expected_rc = PNO_DEC_UNSUPPORTED },

        /* RORX reserves VEX.vvvv = 1111b (decoded form must be 0). */
        { .name = "64 c4 e3 73 rorx invalid vvvv", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xc4, 0xe3, 0x73, 0xf0, 0xc8, 0x01 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 c4 e3 3b rorx invalid vvvv", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4, 0xe3, 0x3b, 0xf0, 0xc8, 0x01 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
    };

    return pno_test_run_suite("intel_extension_forms", cases, sizeof(cases) / sizeof(cases[0]));
}

/*
 * Intel CPUID feature metadata is a first-class form property. Pin the
 * classes for the families whose SDM CPUID Feature Flag is known, so a
 * mislabelled row fails the build gate.
 */
static int test_isa_metadata(void) {
    static const struct {
        pno_form_t form;
        pno_isa_ext_t isa;
    } rows[] = {
        /* CPUID Feature Flag: CMOV */
        { PNO_FORM_CMOV_R16_RM16, PNO_ISA_CMOV },
        { PNO_FORM_CMOV_R32_RM32, PNO_ISA_CMOV },
        { PNO_FORM_CMOV_R64_RM64, PNO_ISA_CMOV },
        /* CPUID Feature Flag: MOVBE */
        { PNO_FORM_MOVBE_R16_M16, PNO_ISA_MOVBE },
        { PNO_FORM_MOVBE_R32_M32, PNO_ISA_MOVBE },
        { PNO_FORM_MOVBE_R64_M64, PNO_ISA_MOVBE },
        { PNO_FORM_MOVBE_M16_R16, PNO_ISA_MOVBE },
        { PNO_FORM_MOVBE_M32_R32, PNO_ISA_MOVBE },
        { PNO_FORM_MOVBE_M64_R64, PNO_ISA_MOVBE },
        /* CPUID Feature Flag: BMI1 */
        { PNO_FORM_ANDN_R32_R32_RM32, PNO_ISA_BMI1 },
        { PNO_FORM_ANDN_R64_R64_RM64, PNO_ISA_BMI1 },
        { PNO_FORM_BEXTR_R32_RM32_R32, PNO_ISA_BMI1 },
        { PNO_FORM_BEXTR_R64_RM64_R64, PNO_ISA_BMI1 },
        { PNO_FORM_BLSI_R32_RM32, PNO_ISA_BMI1 },
        { PNO_FORM_BLSI_R64_RM64, PNO_ISA_BMI1 },
        { PNO_FORM_BLSMSK_R32_RM32, PNO_ISA_BMI1 },
        { PNO_FORM_BLSMSK_R64_RM64, PNO_ISA_BMI1 },
        { PNO_FORM_BLSR_R32_RM32, PNO_ISA_BMI1 },
        { PNO_FORM_BLSR_R64_RM64, PNO_ISA_BMI1 },
        { PNO_FORM_TZCNT_R16_RM16, PNO_ISA_BMI1 },
        { PNO_FORM_TZCNT_R32_RM32, PNO_ISA_BMI1 },
        { PNO_FORM_TZCNT_R64_RM64, PNO_ISA_BMI1 },
        /* CPUID Feature Flag: BMI2 */
        { PNO_FORM_BZHI_R32_RM32_R32, PNO_ISA_BMI2 },
        { PNO_FORM_BZHI_R64_RM64_R64, PNO_ISA_BMI2 },
        { PNO_FORM_MULX_R32_R32_RM32, PNO_ISA_BMI2 },
        { PNO_FORM_MULX_R64_R64_RM64, PNO_ISA_BMI2 },
        { PNO_FORM_PDEP_R32_R32_RM32, PNO_ISA_BMI2 },
        { PNO_FORM_PDEP_R64_R64_RM64, PNO_ISA_BMI2 },
        { PNO_FORM_PEXT_R32_R32_RM32, PNO_ISA_BMI2 },
        { PNO_FORM_PEXT_R64_R64_RM64, PNO_ISA_BMI2 },
        { PNO_FORM_RORX_R32_RM32_IMM8, PNO_ISA_BMI2 },
        { PNO_FORM_RORX_R64_RM64_IMM8, PNO_ISA_BMI2 },
        { PNO_FORM_SARX_R32_RM32_R32, PNO_ISA_BMI2 },
        { PNO_FORM_SARX_R64_RM64_R64, PNO_ISA_BMI2 },
        { PNO_FORM_SHLX_R32_RM32_R32, PNO_ISA_BMI2 },
        { PNO_FORM_SHLX_R64_RM64_R64, PNO_ISA_BMI2 },
        { PNO_FORM_SHRX_R32_RM32_R32, PNO_ISA_BMI2 },
        { PNO_FORM_SHRX_R64_RM64_R64, PNO_ISA_BMI2 },
        /* CPUID Feature Flag: LZCNT */
        { PNO_FORM_LZCNT_R16_RM16, PNO_ISA_LZCNT },
        { PNO_FORM_LZCNT_R32_RM32, PNO_ISA_LZCNT },
        { PNO_FORM_LZCNT_R64_RM64, PNO_ISA_LZCNT },
        /* CPUID Feature Flag: SSE2 */
        { PNO_FORM_VEC_PEXTRW_RG_O_NONE_II, PNO_ISA_SSE2 },
        /* CPUID Feature Flag: None (ordinary architectural instructions) */
        { PNO_FORM_ADD_RM32_R32, PNO_ISA_BASE },
        { PNO_FORM_JRCXZ_REL8, PNO_ISA_BASE },
        { PNO_FORM_JECXZ_REL8, PNO_ISA_BASE },
        { PNO_FORM_PAUSE, PNO_ISA_BASE },
        { PNO_FORM_NOP, PNO_ISA_BASE },
    };
    int failures = 0;

    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); i++) {
        const pno_form_desc_t *desc = pno_form_info(rows[i].form);

        if (!desc) {
            fprintf(stderr, "[isa_metadata] FAIL: form %u has no descriptor\n",
                (unsigned)rows[i].form);
            failures++;
            continue;
        }
        if (desc->isa_ext != rows[i].isa) {
            fprintf(stderr, "[isa_metadata] FAIL: form %u isa got %d, expected %d\n",
                (unsigned)rows[i].form, (int)desc->isa_ext, (int)rows[i].isa);
            failures++;
        }
    }
    if (failures == 0)
        printf("  [PASS] %-28s (%zu rows)\n", "isa_metadata",
            sizeof(rows) / sizeof(rows[0]));
    return failures;
}

/* Iced-confirmed encodings cover every fused vector family and then reuse
 * the same output for integers, so stale vector metadata cannot go unnoticed. */
static int test_fused_vector_width_sequence(void) {
    static const uint8_t bytes[] = {
        0x66, 0x0f, 0x6f, 0xc1, 0x01, 0xc0,
        0xf3, 0x0f, 0x6f, 0x00, 0x90,
        0x0f, 0x28, 0xc1, 0x01, 0xc0,
        0x66, 0x0f, 0x6e, 0xc1, 0x01, 0xc0,
        0x66, 0x0f, 0x70, 0xc1, 0x1b, 0x01, 0xc0,
        0xc5, 0xfc, 0x77, 0x01, 0xc0,
        0x66, 0x0f, 0x65, 0xd3,
        0x66, 0x0f, 0x66, 0xd3,
        0x66, 0x0f, 0xc5, 0xc1, 0x01,
        0x62, 0xf3, 0x65, 0xaa, 0x25, 0xe2, 0xfe,
        0xd9, 0xe9,
        0x66, 0x0f, 0x6f, 0xc1,
        0xd8, 0x38,
        0x01, 0xc0,
    };
    static const uint16_t widths[] = {
        128, 0, 128, 0, 128, 0, 128, 0, 128, 0, 256, 0, 128, 128, 128, 256, 0, 128, 0, 0,
    };
    static const uint8_t lengths[] = { 4, 2, 4, 1, 3, 2, 4, 2, 5, 2, 3, 2, 4, 4, 5, 7, 2, 4, 2, 2 };
    static const uint8_t masks[] = {
        PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE,
        PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE,
        PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE,
        2, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE, PNO_MASK_NONE,
    };
    static const uint8_t zeros[] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0 };
    pno_dec_t dec, probe;
    pno_ins_t ins;
    pno_view_t view;
    memset(&ins, 0xa5, sizeof(ins));
    memset(&view, 0xa5, sizeof(view));
    if (!pno_dec_init(&dec, bytes, sizeof(bytes), 0x1000, PNO_DEC_MODE_64)
        || !pno_dec_init(&probe, bytes, sizeof(bytes), 0x1000, PNO_DEC_MODE_64))
        return 1;
    for (size_t i = 0; i < sizeof(lengths); i++) {
        if (pno_dec_decode(&dec, &ins) != lengths[i]
            || pno_dec_probe(&probe, &view) != lengths[i]
            || ins.vec_width != widths[i] || view.vec_width != widths[i]
            || ins.mask != masks[i] || view.mask != masks[i]
            || ins.zero != zeros[i] || view.zero != zeros[i]
            || ins.evex_b || view.evex_b || dec.p != probe.p || dec.ip != probe.ip) {
            fprintf(stderr, "[fused_vector_width] FAIL: item %zu\n", i);
            return 1;
        }
    }
    if (dec.p != dec.end) return 1;
    printf("  [PASS] fused_vector_width_sequence (20 instructions)\n");
    return 0;
}

static int test_probe_fast_paths_parity(void) {
    static const struct {
        const char *name;
        pno_dec_mode_t mode;
        uint64_t ip;
        uint8_t bytes[18];
        uint8_t len;
    } cases[] = {
        /* 64-bit VEX (C5 / C4 / BMI fallback) */
        { "vex64 c5 vmovdqa mem", PNO_DEC_MODE_64, 0x1000,
          { 0xc5, 0xfd, 0x6f, 0x07 }, 4 },
        { "vex64 c5 vpxor reg", PNO_DEC_MODE_64, 0x1000,
          { 0xc5, 0xf5, 0xef, 0xc2 }, 4 },
        { "vex64 c5 vmovdqu rip", PNO_DEC_MODE_64, 0x1000,
          { 0xc5, 0xfe, 0x6f, 0x05, 0x20, 0x00, 0x00, 0x00 }, 8 },
        { "vex64 c4 0f38 vpbroadcastb", PNO_DEC_MODE_64, 0x1000,
          { 0xc4, 0xe2, 0x7d, 0x78, 0x06 }, 5 },
        { "vex64 c4 0f3a vroundss sib+disp8+imm8", PNO_DEC_MODE_64, 0x1000,
          { 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 0x08, 0x0b }, 8 },
        { "vex64 c4 0f3a vroundss sib+disp32+imm8", PNO_DEC_MODE_64, 0x1000,
          { 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88, 0x78, 0x56, 0x34, 0x12, 0x0b }, 11 },
        { "vex64 bmi fallback andn", PNO_DEC_MODE_64, 0x1000,
          { 0xc4, 0xe2, 0x70, 0xf2, 0xc2 }, 5 },
        /* 64-bit EVEX */
        { "evex64 vmovdqa64 reg", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, 6 },
        { "evex64 vmovdqa64 rip", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf1, 0xfd, 0x48, 0x6f, 0x05, 0x00, 0x01, 0x00, 0x00 }, 10 },
        { "evex64 vpternlogd mask+zero", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf3, 0x65, 0xaa, 0x25, 0xe2, 0xfe }, 7 },
        { "evex64 vpternlogd sib+disp8", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf3, 0x65, 0x48, 0x25, 0x54, 0x24, 0x80, 0xfe }, 9 },
        { "evex64 vpternlogd sib+disp32", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x14, 0x8d, 0x78, 0x56, 0x34, 0x12, 0xfe }, 12 },
        { "evex64 vpcmpb mask+mem+imm8", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf3, 0x6d, 0x22, 0x3f, 0x0f, 0x04 }, 7 },
        { "evex64 invalid zeroing k0", PNO_DEC_MODE_64, 0x2000,
          { 0x62, 0xf1, 0x7e, 0xc8, 0x6f, 0xc0 }, 6 },
        /* 64-bit F2 0F */
        { "f2_0f64 movsd reg", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x0f, 0x10, 0xc1 }, 4 },
        { "f2_0f64 movsd mem", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x0f, 0x11, 0x47, 0x08 }, 5 },
        { "f2_0f64 addsd reg", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x0f, 0x58, 0xc2 }, 4 },
        { "f2_0f64 mulsd sib+disp8", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x0f, 0x59, 0x4c, 0x24, 0x10 }, 6 },
        { "f2_0f64 subsd rex+mem", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x44, 0x0f, 0x5c, 0x45, 0x00 }, 6 },
        { "f2_0f64 divsd rip", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x0f, 0x5e, 0x05, 0x10, 0x00, 0x00, 0x00 }, 8 },
        { "f2_0f64 cvtsi2sd rex.w", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x48, 0x0f, 0x2a, 0xc0 }, 5 },
        { "f2_0f64 decline non-0f", PNO_DEC_MODE_64, 0x3000,
          { 0xf2, 0x90 }, 2 },
        /* 64-bit F3 0F */
        { "f3_0f64 movss reg", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x10, 0xc1 }, 4 },
        { "f3_0f64 movss load sib+disp8", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x10, 0x4c, 0x24, 0x08 }, 6 },
        { "f3_0f64 movss store rip", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x11, 0x05, 0x10, 0x00, 0x00, 0x00 }, 8 },
        { "f3_0f64 addss reg", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x58, 0xc2 }, 4 },
        { "f3_0f64 mulss rex+mem", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x44, 0x0f, 0x59, 0x45, 0x00 }, 6 },
        { "f3_0f64 cvtsi2ss rex.w", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x48, 0x0f, 0x2a, 0xc0 }, 5 },
        { "f3_0f64 movq mem", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x7e, 0x44, 0x24, 0x08 }, 6 },
        { "f3_0f64 movdqu mem", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x6f, 0x07 }, 4 },
        { "f3_0f64 endbr64", PNO_DEC_MODE_64, 0x4000,
          { 0xf3, 0x0f, 0x1e, 0xfa }, 4 },
        /* 16-bit ModRM addressing */
        { "mode16 mod0 [bx+si]", PNO_DEC_MODE_16, 0x100,
          { 0x8b, 0x00 }, 2 },
        { "mode16 mod0 rm6 [disp16]", PNO_DEC_MODE_16, 0x100,
          { 0x8b, 0x06, 0x34, 0x12 }, 4 },
        { "mode16 mod1 [bp+di+disp8]", PNO_DEC_MODE_16, 0x100,
          { 0x8b, 0x43, 0x7f }, 3 },
        { "mode16 mod2 [bp+disp16]", PNO_DEC_MODE_16, 0x100,
          { 0x8b, 0x86, 0x78, 0x56 }, 4 },
        { "mode16 mod2 [bx+disp16] grp1", PNO_DEC_MODE_16, 0x100,
          { 0x83, 0x87, 0x10, 0x00, 0x05 }, 5 },
        { "mode16 mod3 reg", PNO_DEC_MODE_16, 0x100,
          { 0x89, 0xc3 }, 2 },
        /* 32-bit scalar code */
        { "mode32 mov [ebp+8]", PNO_DEC_MODE_32, 0x8048000,
          { 0x8b, 0x45, 0x08 }, 3 },
        { "mode32 add sib+disp32", PNO_DEC_MODE_32, 0x8048000,
          { 0x03, 0x84, 0x8c, 0x78, 0x56, 0x34, 0x12 }, 7 },
        { "mode32 cmp [disp32]", PNO_DEC_MODE_32, 0x8048000,
          { 0x39, 0x05, 0x78, 0x56, 0x34, 0x12 }, 6 },
        { "mode32 lea sib+disp32", PNO_DEC_MODE_32, 0x8048000,
          { 0x8d, 0x04, 0x85, 0x00, 0x00, 0x00, 0x00 }, 7 },
        { "mode32 sub esp, 16", PNO_DEC_MODE_32, 0x8048000,
          { 0x83, 0xec, 0x10 }, 3 },
        /* 15-byte limit cases (exact 15 bytes vs TOO_LONG vs TRUNCATED) */
        { "limit64 12x66 nop_rm16 sib+disp8 (too long)", PNO_DEC_MODE_64, 0x5000,
          { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
            0x66, 0x66, 0x66, 0x66, 0x0f, 0x1f, 0x44, 0x00, 0x00 }, 17 },
        { "limit64 11x66 movdqu sib+disp8 (15 ok)", PNO_DEC_MODE_64, 0x5000,
          { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
            0x66, 0x66, 0x0f, 0x6f, 0x44, 0x24, 0x08 }, 15 },
        { "limit16 12x66 mov [disp16] (too long)", PNO_DEC_MODE_16, 0x200,
          { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
            0x66, 0x66, 0x66, 0x66, 0x8b, 0x06, 0x34, 0x12 }, 16 },
        { "limit32 10x66 mov sib+disp32 (too long)", PNO_DEC_MODE_32, 0x8048000,
          { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66,
            0x66, 0x66, 0x8b, 0x84, 0x24, 0x78, 0x56, 0x34, 0x12 }, 17 },
    };

    size_t checks = 0;
    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        for (size_t n = 0; n <= cases[i].len; n++) {
            pno_dec_t d1, d2;
            pno_ins_t ins;
            pno_view_t view, view_before;
            memset(&ins, 0xA5, sizeof(ins));
            memset(&view, 0xA5, sizeof(view));
            view_before = view;
            if (!pno_dec_init(&d1, cases[i].bytes, n, cases[i].ip, cases[i].mode)
                || !pno_dec_init(&d2, cases[i].bytes, n, cases[i].ip, cases[i].mode))
                return 1;
            int r1 = pno_dec_decode(&d1, &ins);
            int r2 = pno_dec_probe(&d2, &view);
            if (r1 != r2 || d1.p != d2.p || d1.ip != d2.ip
                || (r1 <= 0 && memcmp(&view, &view_before, sizeof(view)) != 0)
                || (r1 > 0 && (view.ip != ins.ip || view.len != ins.len
                    || view.cc != ins.cc || view.lock != ins.lock
                    || view.code_size != ins.code_size || view.form != ins.form
                    || view.mask != ins.mask || view.zero != ins.zero
                    || view.vec_width != ins.vec_width || view.evex_b != ins.evex_b))) {
                fprintf(stderr, "[probe_fast_paths_parity] FAIL: %s (len=%zu): "
                        "decode=%d probe=%d\n", cases[i].name, n, r1, r2);
                return 1;
            }
            checks++;
        }
    }
    printf("  [PASS] %-28s (%zu prefix/parity checks)\n", "probe_fast_paths_parity", checks);
    return 0;
}

static int test_ins_flat_layout_and_accessors(void) {
    static const uint8_t addr_widths[] = { 16, 32, 64 };
    static const uint8_t scales[] = { 1, 2, 4, 8 };
    static const uint16_t elem_widths[] = { 0, 16, 32, 64 };
    static const uint8_t broadcasts[] = { 0, 1 };
    unsigned combos = 0;

    for (size_t a = 0; a < sizeof(addr_widths) / sizeof(addr_widths[0]); a++) {
        for (size_t s = 0; s < sizeof(scales) / sizeof(scales[0]); s++) {
            for (size_t e = 0; e < sizeof(elem_widths) / sizeof(elem_widths[0]); e++) {
                for (size_t b = 0; b < sizeof(broadcasts) / sizeof(broadcasts[0]); b++) {
                    uint8_t flags = pno_mem_flags_pack(
                        addr_widths[a], scales[s], elem_widths[e], broadcasts[b]);
                    pno_ins_t ins;
                    memset(&ins, 0, sizeof(ins));
                    ins.opd_kind[0] = PNO_OPD_MEM;
                    ins.mem_flags = flags;
                    ins.mem_base = PNO_REG_RBX;
                    ins.mem_index = PNO_REG_RSI;
                    ins.mem_segment = PNO_REG_GS;
                    ins.mem_disp = -0x12345678LL;

                    if ((flags & 0x80u) != 0) {
                        fprintf(stderr, "[flat_layout] FAIL: reserved bit 7 set (0x%02x)\n", flags);
                        return 1;
                    }
                    if (pno_mem_flags_addr_width(flags) != addr_widths[a]
                        || pno_mem_flags_scale(flags) != scales[s]
                        || pno_mem_flags_element_width(flags) != elem_widths[e]
                        || pno_mem_flags_broadcast(flags) != broadcasts[b]) {
                        fprintf(stderr,
                                "[flat_layout] FAIL: mem_flags round-trip mismatch "
                                "(aw=%u sc=%u ew=%u bc=%u)\n",
                                addr_widths[a], scales[s], elem_widths[e], broadcasts[b]);
                        return 1;
                    }
                    pno_mem_t mem = pno_ins_mem(&ins);
                    if (mem.base != PNO_REG_RBX || mem.index != PNO_REG_RSI
                        || mem.segment != PNO_REG_GS || mem.disp != -0x12345678LL
                        || mem.addr_width != addr_widths[a]
                        || mem.scale != scales[s]
                        || mem.element_width != elem_widths[e]
                        || mem.broadcast != broadcasts[b]
                        || pno_ins_mem_base(&ins) != PNO_REG_RBX
                        || pno_ins_mem_index(&ins) != PNO_REG_RSI
                        || pno_ins_mem_segment(&ins) != PNO_REG_GS
                        || pno_ins_mem_disp(&ins) != -0x12345678LL
                        || pno_ins_mem_addr_width(&ins) != addr_widths[a]
                        || pno_ins_mem_scale(&ins) != scales[s]
                        || pno_ins_mem_element_width(&ins) != elem_widths[e]
                        || pno_ins_mem_broadcast(&ins) != broadcasts[b]) {
                        fprintf(stderr, "[flat_layout] FAIL: pno_ins_mem accessor mismatch\n");
                        return 1;
                    }
                    combos++;
                }
            }
        }
    }

    /* Dual-immediate accessor and out-of-range index safety. */
    {
        pno_ins_t ins;
        memset(&ins, 0, sizeof(ins));
        ins.opd_kind[0] = PNO_OPD_IMM;
        ins.opd_kind[1] = PNO_OPD_IMM;
        ins.imm = 0x1234ULL;
        ins.imm2 = 0x56u;
        if (pno_ins_opd_imm(&ins, 0) != 0x1234ULL
            || pno_ins_opd_imm(&ins, 1) != 0x56ULL
            || pno_ins_opd_imm(&ins, 4) != 0ULL
            || pno_ins_opd_imm(&ins, 5) != 0ULL
            || pno_ins_opd_rel(&ins, 0) != 0x1234ULL
            || pno_ins_opd_rel(&ins, 4) != 0ULL
            || pno_ins_opd_kind(&ins, 4) != PNO_OPD_NONE
            || pno_ins_opd_reg(&ins, 4) != PNO_REG_NONE) {
            fprintf(stderr, "[flat_layout] FAIL: dual-imm or bounds check failed\n");
            return 1;
        }

        /* Non-zero ins.imm with NO preceding PNO_OPD_IMM must still return 0 for idx >= 4. */
        memset(&ins, 0, sizeof(ins));
        ins.opd_kind[0] = PNO_OPD_REG;
        ins.opd_kind[1] = PNO_OPD_MEM;
        ins.imm = 0xdeadbeefcafebabeULL;
        ins.imm2 = 0x7777u;
        if (pno_ins_opd_imm(&ins, 4) != 0ULL
            || pno_ins_opd_imm(&ins, 100) != 0ULL
            || pno_ins_opd_imm(&ins, ~0u) != 0ULL
            || pno_ins_opd_rel(&ins, 4) != 0ULL
            || pno_ins_opd_rel(&ins, ~0u) != 0ULL) {
            fprintf(stderr, "[flat_layout] FAIL: out-of-bounds imm/rel returned non-zero\n");
            return 1;
        }
    }

    printf("  [PASS] %-28s (%u mem_flags combos + dual-imm)\n",
           "flat_layout_and_accessors", combos);
    return 0;
}

/*
 * Regression test for bounded sub-transactions (`mtx` with `tx->end - imm_len`)
 * on fast-path memory+immediate forms. Allocates exact-sized heap buffers so
 * ASan/UBSan detects any pointer-subtraction UB or out-of-bounds read when
 * 0..3 bytes remain after ModRM, and verifies exact error codes and zero
 * output mutation on rollback.
 */
static int test_mtx_truncated_mem_operands(void) {
    static const struct {
        uint8_t bytes[15];
        uint8_t len;
        const char *name;
    } cases[] = {
        /* GRP1_IMM8S (0x83): [rax], [rax+d8], [rax+d32], [rip+d32], SIB, SIB+d8, SIB+d32 */
        { { 0x83, 0x00, 0x01 }, 3, "grp1_imm8s_mem" },
        { { 0x83, 0x40, 0x08, 0x01 }, 4, "grp1_imm8s_d8" },
        { { 0x83, 0x80, 0x11, 0x22, 0x33, 0x44, 0x01 }, 7, "grp1_imm8s_d32" },
        { { 0x83, 0x05, 0x11, 0x22, 0x33, 0x44, 0x01 }, 7, "grp1_imm8s_rip" },
        { { 0x48, 0x83, 0x04, 0x24, 0x01 }, 5, "grp1_imm8s_sib" },
        { { 0x48, 0x83, 0x44, 0x24, 0x08, 0x01 }, 6, "grp1_imm8s_sib_d8" },
        { { 0x48, 0x83, 0x84, 0x24, 0x11, 0x22, 0x33, 0x44, 0x01 }, 9, "grp1_imm8s_sib_d32" },

        /* GRP1_IMM32 (0x81) */
        { { 0x81, 0x00, 0x11, 0x22, 0x33, 0x44 }, 6, "grp1_imm32_mem" },
        { { 0x81, 0x40, 0x08, 0x11, 0x22, 0x33, 0x44 }, 7, "grp1_imm32_d8" },
        { { 0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 10, "grp1_imm32_d32" },
        { { 0x81, 0x05, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 10, "grp1_imm32_rip" },
        { { 0x48, 0x81, 0x04, 0x24, 0x11, 0x22, 0x33, 0x44 }, 8, "grp1_imm32_sib" },
        { { 0x48, 0x81, 0x44, 0x24, 0x08, 0x11, 0x22, 0x33, 0x44 }, 9, "grp1_imm32_sib_d8" },
        { { 0x48, 0x81, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 12, "grp1_imm32_sib_d32" },

        /* MOV_RM_IMM32 (0xC7 /0) */
        { { 0xc7, 0x00, 0x11, 0x22, 0x33, 0x44 }, 6, "mov_rm_imm32_mem" },
        { { 0xc7, 0x40, 0x08, 0x11, 0x22, 0x33, 0x44 }, 7, "mov_rm_imm32_d8" },
        { { 0xc7, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 10, "mov_rm_imm32_d32" },
        { { 0x48, 0xc7, 0x04, 0x24, 0x11, 0x22, 0x33, 0x44 }, 8, "mov_rm_imm32_sib" },
        { { 0x48, 0xc7, 0x44, 0x24, 0x08, 0x11, 0x22, 0x33, 0x44 }, 9, "mov_rm_imm32_sib_d8" },
        { { 0x48, 0xc7, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 12, "mov_rm_imm32_sib_d32" },

        /* GRP1_IMM8 (0x80) and MOV_RM_IMM8 (0xC6 /0) */
        { { 0x80, 0x00, 0x7f }, 3, "grp1_imm8_mem" },
        { { 0x80, 0x44, 0x24, 0x08, 0x7f }, 5, "grp1_imm8_sib_d8" },
        { { 0xc6, 0x00, 0x7f }, 3, "mov_rm_imm8_mem" },
        { { 0xc6, 0x40, 0x08, 0x7f }, 4, "mov_rm_imm8_d8" },
        { { 0xc6, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f }, 7, "mov_rm_imm8_d32" },
        { { 0xc6, 0x04, 0x24, 0x7f }, 4, "mov_rm_imm8_sib" },
        { { 0xc6, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x7f }, 8, "mov_rm_imm8_sib_d32" },

        /* GRP2_IMM8 (0xC1 /4) */
        { { 0xc1, 0x20, 0x03 }, 3, "grp2_imm8_mem" },
        { { 0xc1, 0x60, 0x08, 0x03 }, 4, "grp2_imm8_d8" },
        { { 0x48, 0xc1, 0xa4, 0x24, 0x01, 0x02, 0x03, 0x04, 0x03 }, 9, "grp2_imm8_sib_d32" },

        /* TEST_RM8_IMM8 (0xF6 /0) */
        { { 0xf6, 0x00, 0x55 }, 3, "test_rm8_imm8_mem" },
        { { 0xf6, 0x40, 0x08, 0x55 }, 4, "test_rm8_imm8_d8" },
        { { 0xf6, 0x80, 0x01, 0x02, 0x03, 0x04, 0x55 }, 7, "test_rm8_imm8_d32" },
        { { 0xf6, 0x04, 0x24, 0x55 }, 4, "test_rm8_imm8_sib" },
        { { 0xf6, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x55 }, 8, "test_rm8_imm8_sib_d32" },

        /* TEST_RM_IMM (0xF7 /0) */
        { { 0xf7, 0x00, 0x11, 0x22, 0x33, 0x44 }, 6, "test_rm_imm_mem" },
        { { 0xf7, 0x40, 0x08, 0x11, 0x22, 0x33, 0x44 }, 7, "test_rm_imm_d8" },
        { { 0xf7, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 10, "test_rm_imm_d32" },
        { { 0xf7, 0x05, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 10, "test_rm_imm_rip" },
        { { 0x48, 0xf7, 0x04, 0x24, 0x11, 0x22, 0x33, 0x44 }, 8, "test_rm_imm_sib" },
        { { 0x48, 0xf7, 0x44, 0x24, 0x08, 0x11, 0x22, 0x33, 0x44 }, 9, "test_rm_imm_sib_d8" },
        { { 0x48, 0xf7, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 }, 12, "test_rm_imm_sib_d32" },
    };
    unsigned checks = 0;

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        size_t full_len = cases[i].len;

        /* Every truncated length n = 1 .. full_len - 1 in an exact-sized heap buffer. */
        for (size_t n = 1; n < full_len; n++) {
            uint8_t *buf = (uint8_t *)malloc(n);
            if (!buf) {
                fprintf(stderr, "[mtx_trunc] FAIL: malloc(%zu)\n", n);
                return 1;
            }
            memcpy(buf, cases[i].bytes, n);

            pno_dec_t dec;
            pno_ins_t ins, before;
            memset(&ins, 0xA5, sizeof(ins));
            before = ins;
            if (!pno_dec_init(&dec, buf, n, 0x5000, PNO_DEC_MODE_64)) {
                free(buf);
                fprintf(stderr, "[mtx_trunc] FAIL: init %s n=%zu\n", cases[i].name, n);
                return 1;
            }
            int rc = pno_dec_decode(&dec, &ins);
            if (rc != PNO_DEC_TRUNCATED || dec.p != buf || dec.ip != 0x5000
                || memcmp(&ins, &before, sizeof(ins)) != 0) {
                free(buf);
                fprintf(stderr,
                        "[mtx_trunc] FAIL: decode %s n=%zu rc=%d (expected %d)\n",
                        cases[i].name, n, rc, PNO_DEC_TRUNCATED);
                return 1;
            }

            pno_view_t view, view_before;
            memset(&view, 0xA5, sizeof(view));
            view_before = view;
            if (!pno_dec_init(&dec, buf, n, 0x5000, PNO_DEC_MODE_64)) {
                free(buf);
                fprintf(stderr, "[mtx_trunc] FAIL: probe init %s n=%zu\n", cases[i].name, n);
                return 1;
            }
            rc = pno_dec_probe(&dec, &view);
            if (rc != PNO_DEC_TRUNCATED || dec.p != buf || dec.ip != 0x5000
                || memcmp(&view, &view_before, sizeof(view)) != 0) {
                free(buf);
                fprintf(stderr,
                        "[mtx_trunc] FAIL: probe %s n=%zu rc=%d (expected %d)\n",
                        cases[i].name, n, rc, PNO_DEC_TRUNCATED);
                return 1;
            }

            free(buf);
            checks++;
        }

        /* Complete instruction in an exact-sized heap buffer must decode cleanly. */
        uint8_t *full_buf = (uint8_t *)malloc(full_len);
        if (!full_buf) {
            fprintf(stderr, "[mtx_trunc] FAIL: malloc(%zu)\n", full_len);
            return 1;
        }
        memcpy(full_buf, cases[i].bytes, full_len);
        pno_dec_t dec;
        pno_ins_t ins;
        pno_view_t view;
        if (!pno_dec_init(&dec, full_buf, full_len, 0x5000, PNO_DEC_MODE_64)
            || pno_dec_decode(&dec, &ins) != (int)full_len
            || !pno_dec_init(&dec, full_buf, full_len, 0x5000, PNO_DEC_MODE_64)
            || pno_dec_probe(&dec, &view) != (int)full_len
            || view.form != ins.form || view.len != ins.len) {
            free(full_buf);
            fprintf(stderr, "[mtx_trunc] FAIL: full decode %s\n", cases[i].name);
            return 1;
        }
        free(full_buf);
        checks++;
    }

    /* Verify PNO_DEC_TOO_LONG precedence over PNO_DEC_TRUNCATED across the 15-byte boundary. */
    {
        static const struct {
            uint8_t bytes[17];
            uint8_t full_len;
            uint8_t input_len;
            int expected_rc;
            const char *name;
        } boundary_cases[] = {
            /* 11 prefixes + opcode + [rax] + imm32 => full 17B > 15B, 15B input => TOO_LONG */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x00, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "grp1_imm32_mem_17b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xc7, 0x00, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "mov_rm_imm32_mem_17b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xf7, 0x00, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "test_rm_imm32_mem_17b_in15" },

            /* 7 prefixes + opcode + [rax+disp32] + imm32 => full 17B > 15B:
             * 15B input (disp32 complete, 2B imm32) => TOO_LONG;
             * 13B input (disp32 complete, 0B imm32) => TOO_LONG;
             * 12B input (disp32 truncated at 3B, <= 15B) => TRUNCATED. */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "grp1_imm32_d32_17b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 13, PNO_DEC_TOO_LONG, "grp1_imm32_d32_17b_in13" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 12, PNO_DEC_TRUNCATED, "grp1_imm32_d32_17b_in12" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xc7, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "mov_rm_imm32_d32_17b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xf7, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "test_rm_imm32_d32_17b_in15" },

            /* 6 prefixes + 0x81 + SIB + disp32 + imm32 => full 17B > 15B, 15B input => TOO_LONG */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x84, 0x24, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44 },
              17, 15, PNO_DEC_TOO_LONG, "grp1_imm32_sib_d32_17b_in15" },

            /* 9 prefixes + imm8 forms with disp32 => full 16B > 15B, 15B input => TOO_LONG */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x83, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f, 0x00 },
              16, 15, PNO_DEC_TOO_LONG, "grp1_imm8s_d32_16b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x80, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f, 0x00 },
              16, 15, PNO_DEC_TOO_LONG, "grp1_imm8_d32_16b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xc6, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f, 0x00 },
              16, 15, PNO_DEC_TOO_LONG, "mov_rm_imm8_d32_16b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xc1, 0xa0, 0x01, 0x02, 0x03, 0x04, 0x03, 0x00 },
              16, 15, PNO_DEC_TOO_LONG, "grp2_imm8_d32_16b_in15" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0xf6, 0x80, 0x01, 0x02, 0x03, 0x04, 0x55, 0x00 },
              16, 15, PNO_DEC_TOO_LONG, "test_rm8_imm8_d32_16b_in15" },

            /* 8 prefixes + 0x66 + 0x81 + disp32 + imm16 => full 17B > 15B, 15B input => TOO_LONG */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x66,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22 },
              17, 15, PNO_DEC_TOO_LONG, "grp1_imm16_d32_17b_in15" },

            /* Full instruction == 15B (<= 15B) but input truncated => must still be TRUNCATED */
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44, 0x00, 0x00 },
              15, 13, PNO_DEC_TRUNCATED, "grp1_imm32_d32_15b_in13" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44, 0x00, 0x00 },
              15, 14, PNO_DEC_TRUNCATED, "grp1_imm32_d32_15b_in14" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x44, 0x00, 0x00 },
              15, 15, 15, "grp1_imm32_d32_15b_full" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x83, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f, 0x00, 0x00 },
              15, 14, PNO_DEC_TRUNCATED, "grp1_imm8s_d32_15b_in14" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                0x83, 0x80, 0x01, 0x02, 0x03, 0x04, 0x7f, 0x00, 0x00 },
              15, 15, 15, "grp1_imm8s_d32_15b_full" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x66,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x00, 0x00 },
              15, 14, PNO_DEC_TRUNCATED, "grp1_imm16_d32_15b_in14" },
            { { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x66,
                0x81, 0x80, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x00, 0x00 },
              15, 15, 15, "grp1_imm16_d32_15b_full" },
        };
        for (size_t i = 0; i < sizeof(boundary_cases) / sizeof(boundary_cases[0]); i++) {
            size_t in_len = boundary_cases[i].input_len;
            uint8_t *buf = (uint8_t *)malloc(in_len);
            if (!buf)
                return 1;
            memcpy(buf, boundary_cases[i].bytes, in_len);

            pno_dec_t dec;
            pno_ins_t ins, before;
            memset(&ins, 0xA5, sizeof(ins));
            before = ins;
            if (!pno_dec_init(&dec, buf, in_len, 0x5000, PNO_DEC_MODE_64)) {
                free(buf);
                return 1;
            }
            int rc = pno_dec_decode(&dec, &ins);
            if (rc != boundary_cases[i].expected_rc) {
                free(buf);
                fprintf(stderr,
                        "[mtx_trunc] FAIL: boundary decode %s rc=%d (expected %d)\n",
                        boundary_cases[i].name, rc, boundary_cases[i].expected_rc);
                return 1;
            }
            if (rc < 0 && (dec.p != buf || dec.ip != 0x5000
                           || memcmp(&ins, &before, sizeof(ins)) != 0)) {
                free(buf);
                fprintf(stderr, "[mtx_trunc] FAIL: boundary decode rollback %s\n",
                        boundary_cases[i].name);
                return 1;
            }

            pno_view_t view, view_before;
            memset(&view, 0xA5, sizeof(view));
            view_before = view;
            if (!pno_dec_init(&dec, buf, in_len, 0x5000, PNO_DEC_MODE_64)) {
                free(buf);
                return 1;
            }
            rc = pno_dec_probe(&dec, &view);
            if (rc != boundary_cases[i].expected_rc) {
                free(buf);
                fprintf(stderr,
                        "[mtx_trunc] FAIL: boundary probe %s rc=%d (expected %d)\n",
                        boundary_cases[i].name, rc, boundary_cases[i].expected_rc);
                return 1;
            }
            if (rc < 0 && (dec.p != buf || dec.ip != 0x5000
                           || memcmp(&view, &view_before, sizeof(view)) != 0)) {
                free(buf);
                fprintf(stderr, "[mtx_trunc] FAIL: boundary probe rollback %s\n",
                        boundary_cases[i].name);
                return 1;
            }
            free(buf);
            checks++;
        }
    }

    printf("  [PASS] %-28s (%u exact-boundary checks)\n",
           "mtx_truncated_mem_operands", checks);
    return 0;
}

static int test_vsib_forms(void) {
    struct vsib_ok {
        const char *name;
        pno_dec_mode_t mode;
        uint8_t bytes[16];
        size_t len;
        pno_form_t form;
        uint16_t vec_width;
        uint8_t evex_mask;
        unsigned mem_op_idx;
        pno_reg_t base;
        pno_reg_t idx;
        uint8_t scale;
        int64_t disp;
        uint16_t vsib_width;
    };
    static const struct vsib_ok ok_cases[] = {
        { "vex128 vgatherdps idx=xmm4", PNO_DEC_MODE_64,
          { 0xc4, 0xe2, 0x69, 0x92, 0x4c, 0xa0, 0x10 }, 7,
          PNO_FORM_VEC_VGATHERDPS_RV_ME_VV, 128, PNO_MASK_NONE, 1,
          PNO_REG_RAX, PNO_REG_XMM4, 4, 0x10, 128 },
        { "vex256 vpgatherdd idx=ymm3", PNO_DEC_MODE_64,
          { 0xc4, 0xe2, 0x6d, 0x90, 0x4c, 0xdb, 0xe0 }, 7,
          PNO_FORM_VEC_VPGATHERDD_RV_ME_VV, 256, PNO_MASK_NONE, 1,
          PNO_REG_RBX, PNO_REG_XMM3, 8, -0x20, 256 },
        { "vex256 vgatherdpd vsib_half", PNO_DEC_MODE_64,
          { 0xc4, 0xe2, 0xed, 0x92, 0x4c, 0xa8, 0x00 }, 7,
          PNO_FORM_VEC_VGATHERDPD_RV_ME_VV, 256, PNO_MASK_NONE, 1,
          PNO_REG_RAX, PNO_REG_XMM5, 4, 0, 128 },
        { "evex512 vgatherdps idx=zmm20", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x41, 0x92, 0x4c, 0xa0, 0x04 }, 8,
          PNO_FORM_VEC_VGATHERDPS_RV_ME, 512, 1, 1,
          PNO_REG_RAX, PNO_REG_XMM20, 4, 0x10, 512 },
        { "evex512 vscatterqpd idx=zmm18", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0xfd, 0x42, 0xa3, 0x5c, 0xd0, 0x04 }, 8,
          PNO_FORM_VEC_VSCATTERQPD_ME_RV, 512, 2, 0,
          PNO_REG_RAX, PNO_REG_XMM18, 8, 0x20, 512 },
        { "evex256 vpscatterdq vsib_half idx=xmm17", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0xfd, 0x23, 0xa0, 0x64, 0x48, 0x02 }, 8,
          PNO_FORM_VEC_VPSCATTERDQ_ME_RV, 256, 3, 0,
          PNO_REG_RAX, PNO_REG_XMM17, 2, 0x10, 128 },
    };
    for (size_t i = 0; i < sizeof(ok_cases) / sizeof(ok_cases[0]); ++i) {
        const struct vsib_ok *c = &ok_cases[i];
        pno_dec_t dec;
        pno_ins_t ins;
        pno_view_t view;
        if (!pno_dec_init(&dec, c->bytes, c->len, 0x1000, c->mode))
            return 1;
        int rc = pno_dec_decode(&dec, &ins);
        pno_mem_t m = pno_ins_mem(&ins);
        if (rc != (int)c->len || ins.form != c->form || ins.vec_width != c->vec_width
            || ins.mask != c->evex_mask
            || !pno_ins_mem_vsib(&ins) || pno_ins_mem_vsib_width(&ins) != c->vsib_width
            || !m.vsib || m.vsib_width != c->vsib_width
            || m.base != c->base || m.index != c->idx
            || m.scale != c->scale || m.disp != c->disp) {
            fprintf(stderr, "[vsib] FAIL %s: rc=%d form=%u vw=%u mask=%u vsib=%u/%u idx=%u disp=%lld\n",
                    c->name, rc, (unsigned)ins.form, (unsigned)ins.vec_width,
                    (unsigned)ins.mask, (unsigned)m.vsib, (unsigned)m.vsib_width,
                    (unsigned)m.index, (long long)m.disp);
            return 1;
        }
        /* Operand accessor and probe path must match decode path. */
        if (pno_ins_opd_kind(&ins, c->mem_op_idx) != PNO_OPD_MEM
            || !pno_dec_init(&dec, c->bytes, c->len, 0x1000, c->mode)
            || pno_dec_probe(&dec, &view) != (int)c->len
            || dec.p != c->bytes + c->len || view.form != c->form
            || view.vec_width != c->vec_width || view.mask != c->evex_mask) {
            fprintf(stderr, "[vsib] FAIL probe/opd %s\n", c->name);
            return 1;
        }
        /* Truncation rollback on every prefix length. */
        for (size_t t = 1; t < c->len; ++t) {
            pno_ins_t before;
            memset(&ins, 0xA5, sizeof(ins));
            before = ins;
            if (!pno_dec_init(&dec, c->bytes, t, 0x1000, c->mode)
                || pno_dec_decode(&dec, &ins) != PNO_DEC_TRUNCATED
                || dec.p != c->bytes || dec.ip != 0x1000
                || memcmp(&ins, &before, sizeof(ins)) != 0) {
                fprintf(stderr, "[vsib] FAIL trunc %s len=%zu\n", c->name, t);
                return 1;
            }
        }
    }

    struct vsib_bad {
        const char *name;
        pno_dec_mode_t mode;
        uint8_t bytes[16];
        size_t len;
        int expected_rc;
    };
    static const struct vsib_bad bad_cases[] = {
        { "evex vgatherdps mod=3", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x41, 0x92, 0xc8 }, 6, PNO_DEC_INVALID },
        { "evex vgatherdps rm!=4", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x41, 0x92, 0x08 }, 6, PNO_DEC_INVALID },
        { "evex vgatherdps aaa=0", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x40, 0x92, 0x4c, 0xa0, 0x04 }, 8, PNO_DEC_INVALID },
        { "evex vgatherdps z=1", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0xc1, 0x92, 0x4c, 0xa0, 0x04 }, 8, PNO_DEC_INVALID },
        { "evex vgatherdps b=1", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x51, 0x92, 0x4c, 0xa0, 0x04 }, 8, PNO_DEC_INVALID },
        { "evex vgatherdps dest==idx", PNO_DEC_MODE_64,
          { 0x62, 0xf2, 0x7d, 0x49, 0x92, 0x4c, 0x88, 0x04 }, 8, PNO_DEC_INVALID },
        { "vex vgatherdps dest==mask", PNO_DEC_MODE_64,
          { 0xc4, 0xe2, 0x71, 0x92, 0x4c, 0xa0, 0x10 }, 7, PNO_DEC_INVALID },
        { "vex vgatherdps dest==idx", PNO_DEC_MODE_64,
          { 0xc4, 0xe2, 0x69, 0x92, 0x4c, 0x88, 0x10 }, 7, PNO_DEC_INVALID },
        { "32-bit 67h vex vgatherdps addr16", PNO_DEC_MODE_32,
          { 0x67, 0xc4, 0xe2, 0x69, 0x92, 0x4c, 0xa0, 0x10 }, 8, PNO_DEC_INVALID },
    };
    for (size_t i = 0; i < sizeof(bad_cases) / sizeof(bad_cases[0]); ++i) {
        const struct vsib_bad *c = &bad_cases[i];
        pno_dec_t dec;
        pno_ins_t ins, before;
        memset(&ins, 0xA5, sizeof(ins));
        before = ins;
        if (!pno_dec_init(&dec, c->bytes, c->len, 0x1000, c->mode))
            return 1;
        int rc = pno_dec_decode(&dec, &ins);
        if (rc != c->expected_rc || dec.p != c->bytes
            || memcmp(&ins, &before, sizeof(ins)) != 0) {
            fprintf(stderr, "[vsib] FAIL bad %s: rc=%d (expected %d)\n",
                    c->name, rc, c->expected_rc);
            return 1;
        }
    }

    printf("  [PASS] %-28s (6 valid + 9 invalid + truncations)\n", "vsib_forms");
    return 0;
}

static int test_evex32_and_extended_vec_forms(void) {
    /* 32-bit EVEX valid cases, BOUND non-EVEX, V'==0 rejection, ER/SAE, opmask, MOVDDUP. */
    static const pno_test_case_t cases[] = {
        { .name = "evex32 vaddps zmm1{k1},zmm2,zmm3", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x6c, 0x49, 0x58, 0xcb }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VADDPS_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3) } },
        { .name = "evex32 vpbroadcastb zmm0{k1}{z},[eax]", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf2, 0x7d, 0xc9, 0x78, 0x00 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VPBROADCASTB_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
        { .name = "evex32 vaddps xmm1,xmm2,[eax+4]{1to4}", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x6c, 0x18, 0x58, 0x48, 0x01 }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VADDPS_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM2),
                                   OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 4, 32) } },
        { .name = "32-bit BOUND (non-EVEX 0x62)", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0x00 }, .len = 2, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex32 Vprime=0 invalid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x6c, 0x41, 0x58, 0xcb }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "vex kxnorq k0,k3,k0", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0xc4, 0xe1, 0xe4, 0x46, 0xc0 }, .len = 5,
          .expected_rc = 5, .expected_form = PNO_FORM_VEC_KXNORQ_RK_VK_RK, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_K0), OPD_REG(PNO_REG_K3), OPD_REG(PNO_REG_K0) } },
        { .name = "evex64 vpbroadcastb zmm0{k1}{z},xmm0", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf2, 0x7d, 0xc9, 0x78, 0xc0 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VPBROADCASTB_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM0) } },
        { .name = "evex64 vaddps zmm {rz-sae} L'L=3", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x6c, 0x78, 0x58, 0xcb }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VADDPS_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3) } },
        { .name = "evex64 vcomiss {sae}", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x7c, 0x18, 0x2f, 0xcb }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VCOMISS_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_REG(PNO_REG_XMM3) } },
        { .name = "evex128 vmovddup disp8*8", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0xff, 0x08, 0x12, 0x48, 0x01 }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VMOVDDUP_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 8, 64) } },
        { .name = "evex256 vmovddup disp8*32", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0xff, 0x28, 0x12, 0x48, 0x01 }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VMOVDDUP_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 32, 64) } },
        { .name = "evex512 vmovddup disp8*64", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0xff, 0x48, 0x12, 0x48, 0x01 }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VMOVDDUP_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM1), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 64, 64) } },
    };
    return pno_test_run_suite("evex32_and_extended_vec", cases, sizeof(cases) / sizeof(cases[0]));
}

static int test_evex32_and_w_mismatch_boundaries(void) {
    /* VEX/EVEX W-mismatch INVALID vs UNSUPPORTED, and 32-bit 0x62 EVEX vs BOUND boundaries. */
    static const pno_test_case_t cases[] = {
        /* W-mismatch: flat & group -> PNO_DEC_INVALID */
        { .name = "evex64 W1 mismatch on W0-only vpbroadcastb", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf2, 0xfd, 0x48, 0x78, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex32 W1 mismatch on W0-only vpbroadcastb", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf2, 0xfd, 0x48, 0x78, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "vex64 W1 mismatch on W0-only vpbroadcastb", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0xc4, 0xe2, 0xf9, 0x78, 0xc1 }, .len = 5, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex64 group W1 mismatch 0x72 /2", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0xfd, 0x48, 0x72, 0xd1, 0x01 }, .len = 7, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex64 group W0 mismatch 0x73 /2", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x7d, 0x48, 0x73, 0xd1, 0x01 }, .len = 7, .expected_rc = PNO_DEC_INVALID },

        /* Genuinely unsupported EVEX maps/opcodes -> PNO_DEC_UNSUPPORTED */
        { .name = "evex64 MAP5 FP16 unsupported", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf5, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex32 MAP5 FP16 unsupported", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf5, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex64 MAP6 FP16 unsupported", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf6, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex32 reserved MAP0 invalid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf0, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex64 unallocated opcode 0x00 unsupported", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x7c, 0x48, 0x00, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },

        /* 32-bit 0x62 BOUND vs EVEX bit discrimination & 16-bit BOUND */
        { .name = "32-bit BOUND mod=01", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0x40, 0x00 }, .len = 3, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32-bit BOUND mod=10", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0x80, 0x00, 0x00, 0x00, 0x00 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "16-bit BOUND 0x62", .mode = PNO_DEC_MODE_16, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "evex32 p0 B=0 Rprime=0 masked valid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xc1, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VADDPS_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        { .name = "evex32 vvvv[3]=0 on 3-op vaddps masked valid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x3c, 0x48, 0x58, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VADDPS_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        { .name = "evex32 vvvv[3]=0 on VVVV_ZERO vmovdqa32 invalid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x3d, 0x48, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex32 p0[3]=1 reserved invalid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf9, 0x7c, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "evex32 p1[2]=0 invalid", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1, 0x78, 0x48, 0x58, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },

        /* 32-bit 0x62 truncation vs TOO_LONG precedence */
        { .name = "32-bit 0x62 bare truncated", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32-bit 0x62 f1 EVEX truncated", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x62, 0xf1 }, .len = 2, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32-bit 10x67+62+f1+7c (13B, fits in 15B) truncated", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x62, 0xf1, 0x7c },
          .len = 13, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32-bit 12x67+62+f1 (14B, EVEX tail >15B) too long", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67,
                     0x62, 0xf1 },
          .len = 14, .expected_rc = PNO_DEC_TOO_LONG },
        { .name = "32-bit 13x67+62+00 (15B BOUND) unsupported", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67,
                     0x62, 0x00 },
          .len = 15, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32-bit 14x67+62 (15B, p0 at byte 16) too long", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
          .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67,
                     0x62 },
          .len = 15, .expected_rc = PNO_DEC_TOO_LONG },
    };

    /* 11x67 + 62 f1 7c 48 58 (16B): EVEX payload exceeds 15B -> TOO_LONG with rollback. */
    {
        uint8_t evex16[16];
        pno_dec_t dec;
        pno_ins_t ins, saved;
        memset(evex16, 0x67, 11);
        evex16[11] = 0x62; evex16[12] = 0xf1; evex16[13] = 0x7c;
        evex16[14] = 0x48; evex16[15] = 0x58;
        memset(&ins, 0xA5, sizeof(ins));
        saved = ins;
        if (!pno_dec_init(&dec, evex16, sizeof(evex16), 0x1000, PNO_DEC_MODE_32)
            || pno_dec_decode(&dec, &ins) != PNO_DEC_TOO_LONG
            || dec.p != evex16 || dec.ip != 0x1000
            || memcmp(&ins, &saved, sizeof(ins)) != 0) {
            fprintf(stderr, "[evex32_w_boundaries] FAIL: 16B 32-bit EVEX did not return TOO_LONG with rollback\n");
            return 1;
        }
    }

    /* Verify mem_flags VSIB vs broadcast/element_width mutual exclusion. */
    uint8_t vsib_f = pno_mem_flags_pack_vsib(64, 4, 256);
    if (pno_mem_flags_vsib(vsib_f) != 1 || pno_mem_flags_vsib_width(vsib_f) != 256
        || pno_mem_flags_broadcast(vsib_f) != 0 || pno_mem_flags_element_width(vsib_f) != 0
        || pno_mem_flags_broadcast((uint8_t)(vsib_f | 0x40u)) != 0) {
        fprintf(stderr, "[evex32_w_boundaries] FAIL: mem_flags VSIB/broadcast mutual exclusion violated\n");
        return 1;
    }

    return pno_test_run_suite("evex32_w_boundaries", cases, sizeof(cases) / sizeof(cases[0]));
}

static int test_onebyte_truncation_vs_unsupported(void) {
    static const pno_test_case_t cases[] = {
        /* Unmapped one-byte opcodes at end of buffer must return UNSUPPORTED, not TRUNCATED. */
        { .name = "16 unmapped 0x27 at EOF", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x27 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x27 at EOF", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x27 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "64 unmapped 0x27 at EOF", .mode = PNO_DEC_MODE_64,
          .bytes = { 0x27 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x27 with trailing byte", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x27, 0x90 }, .len = 2, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x2f at EOF", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x2f }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "16 unmapped 0x37 at EOF", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x37 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x3f at EOF", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x3f }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x60 at EOF", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x60 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 unmapped 0x61 at EOF", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x61 }, .len = 1, .expected_rc = PNO_DEC_UNSUPPORTED },

        /* Group opcodes that require a ModRM byte must still return TRUNCATED at EOF. */
        { .name = "32 x87 group 0xd8 truncated", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xd8 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "16 x87 group 0xd9 truncated", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xd9 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "64 x87 group 0xdb truncated", .mode = PNO_DEC_MODE_64,
          .bytes = { 0xdb }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
    };
    return pno_test_run_suite("onebyte_trunc_vs_unsup", cases,
        sizeof(cases) / sizeof(cases[0]));
}

static int test_legacy_inc_dec_reg(void) {
    pno_test_case_t cases[16 * 4 + 6];
    size_t n = 0;

    for (uint8_t op = 0x40; op <= 0x4f; op++) {
        pno_reg_t reg = (pno_reg_t)(PNO_REG_RAX + (op & 7));
        int is_dec = op >= 0x48;

        /* 16-bit default -> 16-bit form */
        cases[n++] = (pno_test_case_t){
            .name = is_dec ? "16 dec r16" : "16 inc r16",
            .mode = PNO_DEC_MODE_16, .bytes = { op }, .len = 1,
            .expected_rc = 1,
            .expected_form = is_dec ? PNO_FORM_DEC_R16 : PNO_FORM_INC_R16,
            .expected_cc = PNO_CC_NONE, .opd_count = 1,
            .opd = { OPD_REG(reg) },
        };
        /* 16-bit with 0x66 -> 32-bit form */
        cases[n++] = (pno_test_case_t){
            .name = is_dec ? "16 66 dec r32" : "16 66 inc r32",
            .mode = PNO_DEC_MODE_16, .bytes = { 0x66, op }, .len = 2,
            .expected_rc = 2,
            .expected_form = is_dec ? PNO_FORM_DEC_R32 : PNO_FORM_INC_R32,
            .expected_cc = PNO_CC_NONE, .opd_count = 1,
            .opd = { OPD_REG(reg) },
        };
        /* 32-bit default -> 32-bit form */
        cases[n++] = (pno_test_case_t){
            .name = is_dec ? "32 dec r32" : "32 inc r32",
            .mode = PNO_DEC_MODE_32, .bytes = { op }, .len = 1,
            .expected_rc = 1,
            .expected_form = is_dec ? PNO_FORM_DEC_R32 : PNO_FORM_INC_R32,
            .expected_cc = PNO_CC_NONE, .opd_count = 1,
            .opd = { OPD_REG(reg) },
        };
        /* 32-bit with 0x66 -> 16-bit form */
        cases[n++] = (pno_test_case_t){
            .name = is_dec ? "32 66 dec r16" : "32 66 inc r16",
            .mode = PNO_DEC_MODE_32, .bytes = { 0x66, op }, .len = 2,
            .expected_rc = 2,
            .expected_form = is_dec ? PNO_FORM_DEC_R16 : PNO_FORM_INC_R16,
            .expected_cc = PNO_CC_NONE, .opd_count = 1,
            .opd = { OPD_REG(reg) },
        };
    }

    /* LOCK is invalid on register-only INC/DEC. */
    cases[n++] = (pno_test_case_t){
        .name = "32 lock inc eax invalid", .mode = PNO_DEC_MODE_32,
        .bytes = { 0xf0, 0x40 }, .len = 2, .expected_rc = PNO_DEC_INVALID,
    };
    cases[n++] = (pno_test_case_t){
        .name = "16 lock dec ax invalid", .mode = PNO_DEC_MODE_16,
        .bytes = { 0xf0, 0x48 }, .len = 2, .expected_rc = PNO_DEC_INVALID,
    };

    /* 64-bit mode still consumes 0x40-0x4F as REX prefixes. */
    cases[n++] = (pno_test_case_t){
        .name = "64 bare 0x40 rex truncated", .mode = PNO_DEC_MODE_64,
        .bytes = { 0x40 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED,
    };
    cases[n++] = (pno_test_case_t){
        .name = "64 bare 0x48 rex truncated", .mode = PNO_DEC_MODE_64,
        .bytes = { 0x48 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED,
    };
    cases[n++] = (pno_test_case_t){
        .name = "64 rex.w add rax,rcx", .mode = PNO_DEC_MODE_64,
        .bytes = { 0x48, 0x01, 0xc8 }, .len = 3,
        .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM64_R64, .expected_cc = PNO_CC_NONE,
        .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) },
    };
    cases[n++] = (pno_test_case_t){
        .name = "64 rex.b inc r8d via ff/0", .mode = PNO_DEC_MODE_64,
        .bytes = { 0x41, 0xff, 0xc0 }, .len = 3,
        .expected_rc = 3, .expected_form = PNO_FORM_INC_RM32, .expected_cc = PNO_CC_NONE,
        .opd_count = 1, .opd = { OPD_REG(PNO_REG_R8) },
    };

    return pno_test_run_suite("legacy_inc_dec_reg", cases, n);
}

static int test_legacy_les_lds(void) {
    static const pno_test_case_t cases[] = {
        { .name = "32 les eax,[eax]", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4, 0x00 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_LES_R32_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
        { .name = "32 66 les ax,[eax]", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x66, 0xc4, 0x00 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_LES_R16_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
        { .name = "16 les ax,[bx+si]", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xc4, 0x00 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_LES_R16_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
        { .name = "16 66 les eax,[bx+si]", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x66, 0xc4, 0x00 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_LES_R32_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
        { .name = "32 lds eax,[eax]", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc5, 0x00 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_LDS_R32_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
        { .name = "32 66 lds ax,[eax+8]", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x66, 0xc5, 0x40, 0x08 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_LDS_R16_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 8, 32) } },
        { .name = "16 lds ax,[bx+si]", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xc5, 0x00 }, .len = 2,
          .expected_rc = 2, .expected_form = PNO_FORM_LDS_R16_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
        { .name = "16 66 lds eax,[bx+si]", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x66, 0xc5, 0x00 }, .len = 3,
          .expected_rc = 3, .expected_form = PNO_FORM_LDS_R32_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
        { .name = "32 fs lds ecx,[edx+4]", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x64, 0xc5, 0x4a, 0x04 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_LDS_R32_M, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_MEM_SEG(PNO_REG_RDX, PNO_REG_NONE, 1, 4, 32, PNO_REG_FS) } },
        /* LOCK is invalid on LES/LDS. */
        { .name = "32 lock les invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xf0, 0xc4, 0x00 }, .len = 3, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 lock lds invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xf0, 0xc5, 0x00 }, .len = 3, .expected_rc = PNO_DEC_INVALID },
        { .name = "16 lock les invalid", .mode = PNO_DEC_MODE_16,
          .bytes = { 0xf0, 0xc4, 0x00 }, .len = 3, .expected_rc = PNO_DEC_INVALID },
        /* Truncation on LES/LDS. */
        { .name = "32 les truncated disp8", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4, 0x40 }, .len = 2, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32 bare 0xc4 truncated", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc4 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32 bare 0xc5 truncated", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc5 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        /* mod == 11 in 16/32-bit mode remains VEX. */
        { .name = "32 c5 vex vmovdqa ymm0,ymm1", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xc5, 0xfd, 0x6f, 0xc1 }, .len = 4,
          .expected_rc = 4, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
    };
    return pno_test_run_suite("legacy_les_lds", cases,
        sizeof(cases) / sizeof(cases[0]));
}

static int test_evex_32bit_and_bound(void) {
    static const pno_test_case_t cases[] = {
        /* Valid 32-bit EVEX instructions (mod == 11 in p0, V' == 1 in p2). */
        { .name = "32 evex vmovdqa64 ymm0,ymm1", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA64_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        /* High register bits B=0 (0xd1), R'=0 (0xe1), both=0 (0xc1) must be ignored in 32-bit mode. */
        { .name = "32 evex B=0 stays xmm0..7", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xd1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA64_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        { .name = "32 evex R'=0 stays xmm0..7", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xe1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA64_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        { .name = "32 evex B=0 R'=0 stays xmm0..7", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xc1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA64_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        /* 32-bit EVEX 3-operand with vvvv bit 3 set (p1=0xbd -> vvvv=8) must mask to xmm0. */
        { .name = "32 evex vpxorq zmm0,zmm0,zmm1 (vvvv masked)", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1, 0xbd, 0x48, 0xef, 0xc1 }, .len = 6,
          .expected_rc = 6, .expected_form = PNO_FORM_VEC_VPXORQ_RV_VV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 3, .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
        /* 32-bit EVEX memory + compressed disp8 (512-bit: 1 * 64 = 0x40). */
        { .name = "32 evex compressed disp8", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1, 0x7e, 0x48, 0x6f, 0x40, 0x01 }, .len = 7,
          .expected_rc = 7, .expected_form = PNO_FORM_VEC_VMOVDQU32_RV_MV, .expected_cc = PNO_CC_NONE,
          .opd_count = 2, .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0x40, 32) } },
        /* 32-bit EVEX V'=0 in p2 (bit 3 == 0) is #UD / INVALID. */
        { .name = "32 evex V'=0 invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1, 0xfd, 0x20, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 evex broadcast V'=0 invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf3, 0x7d, 0x50, 0x1f, 0x40, 0x01, 0x01 }, .len = 8, .expected_rc = PNO_DEC_INVALID },
        /* Reserved bits, unsupported FP16 maps, and forbidden legacy prefixes before 32-bit EVEX. */
        { .name = "32 evex p0 reserved bit3 invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf9, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 evex fp16 map 5 unsupported", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf5, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 evex p1 bit2=0 invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1, 0xf9, 0x28, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 evex 66 prefix invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x66, 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 7, .expected_rc = PNO_DEC_INVALID },
        { .name = "32 evex lock prefix invalid", .mode = PNO_DEC_MODE_32,
          .bytes = { 0xf0, 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 7, .expected_rc = PNO_DEC_INVALID },
        /* 32-bit BOUND (mod != 11) stays UNSUPPORTED, never mis-decoded as EVEX or TRUNCATED. */
        { .name = "32 bound [eax] unsupported", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0x00 }, .len = 2, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 bound [ebp+8] unsupported", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0x45, 0x08 }, .len = 3, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "32 bound mod=10 unsupported", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0x80, 0x01, 0x02, 0x03, 0x04 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        /* Truncation boundaries for 32-bit 0x62. */
        { .name = "32 bare 0x62 truncated", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62 }, .len = 1, .expected_rc = PNO_DEC_TRUNCATED },
        { .name = "32 evex truncated after p0", .mode = PNO_DEC_MODE_32,
          .bytes = { 0x62, 0xf1 }, .len = 2, .expected_rc = PNO_DEC_TRUNCATED },
        /* 16-bit mode always rejects 0x62 (both EVEX-like and BOUND). */
        { .name = "16 evex rejected", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x62, 0xf1, 0xfd, 0x28, 0x6f, 0xc1 }, .len = 6, .expected_rc = PNO_DEC_UNSUPPORTED },
        { .name = "16 bound rejected", .mode = PNO_DEC_MODE_16,
          .bytes = { 0x62, 0x00 }, .len = 2, .expected_rc = PNO_DEC_UNSUPPORTED },
    };

    int failures = pno_test_run_suite("evex_32bit_and_bound", cases,
        sizeof(cases) / sizeof(cases[0]));
    if (failures)
        return failures;

    /* Verify EVEX metadata (mask, zero, vec_width, register bounds 0..7) in 32-bit mode. */
    pno_dec_t dec;
    pno_ins_t ins;
    {
        static const uint8_t masked32[] = { 0x62, 0xe1, 0x7f, 0xaa, 0x6f, 0x16 };
        if (!pno_dec_init(&dec, masked32, sizeof(masked32), 0, PNO_DEC_MODE_32)
            || pno_dec_decode(&dec, &ins) != 6
            || ins.vec_width != 256 || ins.mask != 2 || ins.zero != 1
            || pno_ins_opd_reg(&ins, 0) != PNO_REG_XMM2
            || pno_ins_mem_base(&ins) != PNO_REG_RSI) {
            fprintf(stderr, "[evex_32bit_and_bound] FAIL: 32-bit EVEX mask/reg bounds\n");
            return 1;
        }
    }
    {
        static const uint8_t bcast32[] = { 0x62, 0xf3, 0x7d, 0x58, 0x1f, 0x40, 0x01, 0x01 };
        if (!pno_dec_init(&dec, bcast32, sizeof(bcast32), 0, PNO_DEC_MODE_32)
            || pno_dec_decode(&dec, &ins) != 8
            || ins.vec_width != 512 || ins.evex_b != 1
            || !pno_ins_mem_broadcast(&ins)
            || pno_ins_mem_element_width(&ins) != 32
            || pno_ins_opd_reg(&ins, 0) != PNO_REG_K0
            || pno_ins_opd_reg(&ins, 1) != PNO_REG_XMM0) {
            fprintf(stderr, "[evex_32bit_and_bound] FAIL: 32-bit EVEX broadcast\n");
            return 1;
        }
    }
    /* Sweep all combinations of P0 high bits (B/R'), P1 vvvv[3], and ModRM reg/rm
     * in 32-bit mode and confirm no decoded vector register ever escapes XMM0..XMM7. */
    unsigned sweep = 0;
    for (unsigned b_bit = 0; b_bit < 2; b_bit++) {
        for (unsigned rp_bit = 0; rp_bit < 2; rp_bit++) {
            uint8_t p0 = (uint8_t)(0xc1u | (b_bit << 5) | (rp_bit << 4));
            for (unsigned v3 = 0; v3 < 2; v3++) {
                uint8_t p1 = (uint8_t)(0xbdu | (v3 << 6));
                for (unsigned reg = 0; reg < 8; reg++) {
                    for (unsigned rm = 0; rm < 8; rm++) {
                        uint8_t modrm = (uint8_t)(0xc0u | (reg << 3) | rm);
                        uint8_t buf[6] = { 0x62, p0, p1, 0x48, 0xef, modrm };
                        if (!pno_dec_init(&dec, buf, sizeof(buf), 0, PNO_DEC_MODE_32)
                            || pno_dec_decode(&dec, &ins) != 6) {
                            fprintf(stderr, "[evex_32bit_and_bound] FAIL: sweep decode\n");
                            return 1;
                        }
                        for (unsigned k = 0; k < 3; k++) {
                            pno_reg_t r = pno_ins_opd_reg(&ins, k);
                            if (r < PNO_REG_XMM0 || r > PNO_REG_XMM7) {
                                fprintf(stderr, "[evex_32bit_and_bound] FAIL: reg %u out of 0..7\n",
                                        (unsigned)r);
                                return 1;
                            }
                        }
                        sweep++;
                    }
                }
            }
        }
    }
    printf("  [PASS] %-28s (%u register-bound sweeps)\n", "evex_32bit_sweep", sweep);
    return 0;
}

static int test_legacy_0f_rexw_and_fast_slow_parity(void) {
    static const struct {
        const char *name;
        pno_dec_mode_t mode;
        uint8_t bytes[16];
        size_t len;
        pno_form_t expected_form;
        pno_op_t expected_op;
        uint8_t expected_width;
    } cases[] = {
        /* MOVD/MOVQ 64-bit fast path (mod=3, no seg) vs slow path (seg 3E or mem) */
        { "64 movd fast 660f7ec1", PNO_DEC_MODE_64, { 0x66, 0x0f, 0x7e, 0xc1 }, 4,
          PNO_FORM_VEC_MOVD_MG_RV, PNO_OP_MOVD, 32 },
        { "64 movd slow seg 3e660f7ec1", PNO_DEC_MODE_64, { 0x3e, 0x66, 0x0f, 0x7e, 0xc1 }, 5,
          PNO_FORM_VEC_MOVD_MG_RV, PNO_OP_MOVD, 32 },
        { "64 movd slow mem 660f7e00", PNO_DEC_MODE_64, { 0x66, 0x0f, 0x7e, 0x00 }, 4,
          PNO_FORM_VEC_MOVD_MG_RV, PNO_OP_MOVD, 32 },
        { "64 movq fast 66480f7ec1", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0x7e, 0xc1 }, 5,
          PNO_FORM_VEC_MOVQ_MG_RV, PNO_OP_MOVQ, 64 },
        { "64 movq slow seg 3e66480f7ec1", PNO_DEC_MODE_64, { 0x3e, 0x66, 0x48, 0x0f, 0x7e, 0xc1 }, 6,
          PNO_FORM_VEC_MOVQ_MG_RV, PNO_OP_MOVQ, 64 },
        { "64 movq slow mem 66480f7e00", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0x7e, 0x00 }, 5,
          PNO_FORM_VEC_MOVQ_MG_RV, PNO_OP_MOVQ, 64 },
        { "64 movd fast 660f6ec1", PNO_DEC_MODE_64, { 0x66, 0x0f, 0x6e, 0xc1 }, 4,
          PNO_FORM_VEC_MOVD_RV_MG, PNO_OP_MOVD, 32 },
        { "64 movd slow seg 3e660f6ec1", PNO_DEC_MODE_64, { 0x3e, 0x66, 0x0f, 0x6e, 0xc1 }, 5,
          PNO_FORM_VEC_MOVD_RV_MG, PNO_OP_MOVD, 32 },
        { "64 movq fast 66480f6ec1", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0x6e, 0xc1 }, 5,
          PNO_FORM_VEC_MOVQ_RV_MG, PNO_OP_MOVQ, 64 },
        { "64 movq slow mem 66480f6e00", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0x6e, 0x00 }, 5,
          PNO_FORM_VEC_MOVQ_RV_MG, PNO_OP_MOVQ, 64 },
        /* 16/32-bit modes always select W=0 32-bit forms */
        { "32 movd 660f7ec1", PNO_DEC_MODE_32, { 0x66, 0x0f, 0x7e, 0xc1 }, 4,
          PNO_FORM_VEC_MOVD_MG_RV, PNO_OP_MOVD, 32 },
        { "16 movd 660f7ec1", PNO_DEC_MODE_16, { 0x66, 0x0f, 0x7e, 0xc1 }, 4,
          PNO_FORM_VEC_MOVD_MG_RV, PNO_OP_MOVD, 32 },
        /* PINSRW / PEXTRW explicit 32/64-bit forms */
        { "64 pinsrw32", PNO_DEC_MODE_64, { 0x66, 0x0f, 0xc4, 0xc1, 0x01 }, 5,
          PNO_FORM_VEC_PINSRW_RV_MG_II, PNO_OP_PINSRW, 32 },
        { "64 pinsrw64", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0xc4, 0xc1, 0x01 }, 6,
          PNO_FORM_VEC_PINSRW_RV_MG64_II, PNO_OP_PINSRW, 64 },
        { "64 pextrw32", PNO_DEC_MODE_64, { 0x66, 0x0f, 0xc5, 0xc1, 0x01 }, 5,
          PNO_FORM_VEC_PEXTRW_RG_O_NONE_II, PNO_OP_PEXTRW, 32 },
        { "64 pextrw64", PNO_DEC_MODE_64, { 0x66, 0x48, 0x0f, 0xc5, 0xc1, 0x01 }, 6,
          PNO_FORM_VEC_PEXTRW_RG64_O_NONE_II, PNO_OP_PEXTRW, 64 },
        /* CVTSI2SS / CVTTSS2SI / CVTSI2SD explicit 32/64-bit forms */
        { "64 cvtsi2ss32", PNO_DEC_MODE_64, { 0xf3, 0x0f, 0x2a, 0xc1 }, 4,
          PNO_FORM_VEC_CVTSI2SS_RV_MG, PNO_OP_CVTSI2SS, 32 },
        { "64 cvtsi2ss64", PNO_DEC_MODE_64, { 0xf3, 0x48, 0x0f, 0x2a, 0xc1 }, 5,
          PNO_FORM_VEC_CVTSI2SS_RV_MG64, PNO_OP_CVTSI2SS, 64 },
        { "64 cvttss2si32", PNO_DEC_MODE_64, { 0xf3, 0x0f, 0x2c, 0xc1 }, 4,
          PNO_FORM_VEC_CVTTSS2SI_RG_MV, PNO_OP_CVTTSS2SI, 32 },
        { "64 cvttss2si64", PNO_DEC_MODE_64, { 0xf3, 0x48, 0x0f, 0x2c, 0xc1 }, 5,
          PNO_FORM_VEC_CVTTSS2SI_RG64_MV, PNO_OP_CVTTSS2SI, 64 },
        { "64 cvtsi2sd32", PNO_DEC_MODE_64, { 0xf2, 0x0f, 0x2a, 0xc1 }, 4,
          PNO_FORM_VEC_CVTSI2SD_RV_MG, PNO_OP_CVTSI2SD, 32 },
        { "64 cvtsi2sd64", PNO_DEC_MODE_64, { 0xf2, 0x48, 0x0f, 0x2a, 0xc1 }, 5,
          PNO_FORM_VEC_CVTSI2SD_RV_MG64, PNO_OP_CVTSI2SD, 64 },
        /* CET RDSSPD/RDSSPQ and INCSSPD/INCSSPQ across 16/32/64-bit */
        { "64 rdsspd", PNO_DEC_MODE_64, { 0xf3, 0x0f, 0x1e, 0xc8 }, 4,
          PNO_FORM_VEC_RDSSPD_MG, PNO_OP_RDSSPD, 32 },
        { "32 rdsspd", PNO_DEC_MODE_32, { 0xf3, 0x0f, 0x1e, 0xc8 }, 4,
          PNO_FORM_VEC_RDSSPD_MG, PNO_OP_RDSSPD, 32 },
        { "16 rdsspd", PNO_DEC_MODE_16, { 0xf3, 0x0f, 0x1e, 0xc8 }, 4,
          PNO_FORM_VEC_RDSSPD_MG, PNO_OP_RDSSPD, 32 },
        { "64 rdsspq", PNO_DEC_MODE_64, { 0xf3, 0x48, 0x0f, 0x1e, 0xc8 }, 5,
          PNO_FORM_VEC_RDSSPQ_MG, PNO_OP_RDSSPQ, 64 },
        { "64 incsspd", PNO_DEC_MODE_64, { 0xf3, 0x0f, 0xae, 0xe8 }, 4,
          PNO_FORM_VEC_INCSSPD_MG, PNO_OP_INCSSPD, 32 },
        { "32 incsspd", PNO_DEC_MODE_32, { 0xf3, 0x0f, 0xae, 0xe8 }, 4,
          PNO_FORM_VEC_INCSSPD_MG, PNO_OP_INCSSPD, 32 },
        { "16 incsspd", PNO_DEC_MODE_16, { 0xf3, 0x0f, 0xae, 0xe8 }, 4,
          PNO_FORM_VEC_INCSSPD_MG, PNO_OP_INCSSPD, 32 },
        { "64 incsspq", PNO_DEC_MODE_64, { 0xf3, 0x48, 0x0f, 0xae, 0xe8 }, 5,
          PNO_FORM_VEC_INCSSPQ_MG, PNO_OP_INCSSPQ, 64 },
    };
    const size_t n = sizeof(cases) / sizeof(cases[0]);
    for (size_t i = 0; i < n; i++) {
        pno_dec_t d1, d2;
        pno_ins_t ins;
        pno_view_t view;
        pno_dec_init(&d1, cases[i].bytes, cases[i].len, 0x1000, cases[i].mode);
        pno_dec_init(&d2, cases[i].bytes, cases[i].len, 0x1000, cases[i].mode);
        int rc = pno_dec_decode(&d1, &ins);
        int prc = pno_dec_probe(&d2, &view);
        if (rc != (int)cases[i].len || prc != rc || ins.form != cases[i].expected_form
            || view.form != ins.form || view.len != ins.len) {
            fprintf(stderr, "[legacy_0f_rexw] FAIL [%s]: rc=%d prc=%d form=%u exp=%u\n",
                    cases[i].name, rc, prc, (unsigned)ins.form, (unsigned)cases[i].expected_form);
            return 1;
        }
        const pno_form_desc_t *fd = pno_form_info(ins.form);
        if (!fd || fd->op != cases[i].expected_op || fd->width != cases[i].expected_width) {
            fprintf(stderr, "[legacy_0f_rexw] FAIL [%s]: op=%u width=%u exp_op=%u exp_w=%u\n",
                    cases[i].name, fd ? (unsigned)fd->op : 0u, fd ? (unsigned)fd->width : 0u,
                    (unsigned)cases[i].expected_op, (unsigned)cases[i].expected_width);
            return 1;
        }
        pno_test_form_seen[ins.form] = 1;
    }
    printf("  [PASS] %-28s (%zu cases)\n", "legacy_0f_rexw_parity", n);
    return 0;
}

static int test_legacy_mandatory_prefix_priority(void) {
    static const struct {
        const char *name;
        pno_dec_mode_t mode;
        uint8_t bytes[16];
        size_t len;
        int expected_rc;
        pno_form_t expected_form;
    } cases[] = {
        /* 0F 6F / 0F 7F: F2 invalid, F3 overrides 66 -> MOVDQU */
        { "64 66f20f6fc1 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x6f, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 f2660f6fc1 invalid", PNO_DEC_MODE_64, { 0xf2, 0x66, 0x0f, 0x6f, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "32 66f20f6fc1 invalid", PNO_DEC_MODE_32, { 0x66, 0xf2, 0x0f, 0x6f, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f30f6fc1 movdqu", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x6f, 0xc1 }, 5, 5, PNO_FORM_VEC_MOVDQU_RV_MV },
        { "64 f3660f7fc1 movdqu", PNO_DEC_MODE_64, { 0xf3, 0x66, 0x0f, 0x7f, 0xc1 }, 5, 5, PNO_FORM_VEC_MOVDQU_MV_RV },
        { "64 66f20f7fc1 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x7f, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        /* 0F 28: F2/F3 invalid even with 66 */
        { "64 f2660f28c0 invalid", PNO_DEC_MODE_64, { 0xf2, 0x66, 0x0f, 0x28, 0xc0 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        /* 0F 7E: F3 overrides 66 -> MOVQ xmm, xmm/m64; F2 invalid */
        { "64 66f30f7ec1 movq load", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x7e, 0xc1 }, 5, 5, PNO_FORM_VEC_MOVQ_RV_MV },
        { "32 f3660f7ec1 movq load", PNO_DEC_MODE_32, { 0xf3, 0x66, 0x0f, 0x7e, 0xc1 }, 5, 5, PNO_FORM_VEC_MOVQ_RV_MV },
        { "64 66f20f7ec1 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x7e, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        /* 0F 12 / 0F 16 / 0F D6: F2/F3 are valid x86 ops (unsupported, not invalid/wrong-form) */
        { "64 66f20f12c1 movddup unsup", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x12, 0xc1 }, 5, PNO_DEC_UNSUPPORTED, PNO_FORM_INVALID },
        { "64 66f30f12c1 movsldup unsup", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x12, 0xc1 }, 5, PNO_DEC_UNSUPPORTED, PNO_FORM_INVALID },
        { "64 66f30f16c1 movshdup unsup", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x16, 0xc1 }, 5, PNO_DEC_UNSUPPORTED, PNO_FORM_INVALID },
        { "64 66f20fd6c1 movdq2q unsup", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0xd6, 0xc1 }, 5, PNO_DEC_UNSUPPORTED, PNO_FORM_INVALID },
        { "64 66f30fd6c1 movq2dq unsup", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0xd6, 0xc1 }, 5, PNO_DEC_UNSUPPORTED, PNO_FORM_INVALID },
        /* 0F 58/59/5A/5C/5E/70/E6: F2/F3 override 66 */
        { "64 66f30f58c1 addss", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x58, 0xc1 }, 5, 5, PNO_FORM_VEC_ADDSS_RV_MV },
        { "64 66f20f59c1 mulsd", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x59, 0xc1 }, 5, 5, PNO_FORM_VEC_MULSD_RV_MV },
        { "64 66f20f5ac1 cvtsd2ss", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x5a, 0xc1 }, 5, 5, PNO_FORM_VEC_CVTSD2SS_RV_MV },
        { "64 66f30f5cc1 subss", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x5c, 0xc1 }, 5, 5, PNO_FORM_VEC_SUBSS_RV_MV },
        { "64 66f20f5ec1 divsd", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x5e, 0xc1 }, 5, 5, PNO_FORM_VEC_DIVSD_RV_MV },
        { "64 66f20f70c101 pshuflw", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x70, 0xc1, 0x01 }, 6, 6, PNO_FORM_VEC_PSHUFLW_RV_MV_II },
        { "64 66f30fe6c1 cvtdq2pd", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0xe6, 0xc1 }, 5, 5, PNO_FORM_VEC_CVTDQ2PD_RV_MV },
        /* POPCNT (0F B8), CRC32/MOVBE (0F 38 F0/F1), ADCX/ADOX (0F 38 F6), 0F 3A */
        { "64 66f30fb8c1 popcnt16", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0xb8, 0xc1 }, 5, 5, PNO_FORM_VEC_POPCNT_RG16_MG },
        { "32 66f30fb8c1 popcnt16", PNO_DEC_MODE_32, { 0x66, 0xf3, 0x0f, 0xb8, 0xc1 }, 5, 5, PNO_FORM_VEC_POPCNT_RG16_MG },
        { "64 66f20fb8c1 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0xb8, 0xc1 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f20f38f1c1 crc32_16", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x38, 0xf1, 0xc1 }, 6, 6, PNO_FORM_VEC_CRC32_RG32_MG16 },
        { "32 66f20f38f1c1 crc32_16", PNO_DEC_MODE_32, { 0x66, 0xf2, 0x0f, 0x38, 0xf1, 0xc1 }, 6, 6, PNO_FORM_VEC_CRC32_RG32_MG16 },
        { "64 66f20f38f0c1 crc32_8", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x38, 0xf0, 0xc1 }, 6, 6, PNO_FORM_VEC_CRC32_RG32_MG8 },
        { "64 660f38f000 movbe16", PNO_DEC_MODE_64, { 0x66, 0x0f, 0x38, 0xf0, 0x00 }, 5, 5, PNO_FORM_MOVBE_R16_M16 },
        { "64 f30f38f000 invalid", PNO_DEC_MODE_64, { 0xf3, 0x0f, 0x38, 0xf0, 0x00 }, 5, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f30f38f100 invalid", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x38, 0xf1, 0x00 }, 6, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f30f38f6c1 adox32", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x38, 0xf6, 0xc1 }, 6, 6, PNO_FORM_VEC_ADOX_RG32_MG },
        { "32 66f30f38f6c1 adox32", PNO_DEC_MODE_32, { 0x66, 0xf3, 0x0f, 0x38, 0xf6, 0xc1 }, 6, 6, PNO_FORM_VEC_ADOX_RG32_MG },
        { "64 66f20f38f6c1 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x38, 0xf6, 0xc1 }, 6, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f20f3a0fc101 invalid", PNO_DEC_MODE_64, { 0x66, 0xf2, 0x0f, 0x3a, 0x0f, 0xc1, 0x01 }, 7, PNO_DEC_INVALID, PNO_FORM_INVALID },
        { "64 66f30f3a0fc101 invalid", PNO_DEC_MODE_64, { 0x66, 0xf3, 0x0f, 0x3a, 0x0f, 0xc1, 0x01 }, 7, PNO_DEC_INVALID, PNO_FORM_INVALID },
    };
    const size_t n = sizeof(cases) / sizeof(cases[0]);
    for (size_t i = 0; i < n; i++) {
        pno_dec_t d1, d2;
        pno_ins_t ins;
        pno_view_t view;
        memset(&ins, 0, sizeof(ins));
        memset(&view, 0, sizeof(view));
        pno_dec_init(&d1, cases[i].bytes, cases[i].len, 0x1000, cases[i].mode);
        pno_dec_init(&d2, cases[i].bytes, cases[i].len, 0x1000, cases[i].mode);
        int rc = pno_dec_decode(&d1, &ins);
        int prc = pno_dec_probe(&d2, &view);
        if (rc != cases[i].expected_rc || prc != rc
            || (rc > 0 && (ins.form != cases[i].expected_form || view.form != ins.form || view.len != ins.len))) {
            fprintf(stderr, "[legacy_pfx_priority] FAIL [%s]: rc=%d prc=%d exp_rc=%d form=%u exp_form=%u\n",
                    cases[i].name, rc, prc, cases[i].expected_rc,
                    (unsigned)ins.form, (unsigned)cases[i].expected_form);
            return 1;
        }
    }
    printf("  [PASS] %-28s (%zu cases)\n", "legacy_pfx_priority", n);
    return 0;
}

int main(void) {
    int failures = 0;

    failures += pno_test_run_suite("simd_forms", SUITE_SIMD, SUITE_SIMD_N);
    failures += test_vsib_forms();
    failures += test_evex32_and_extended_vec_forms();
    failures += test_evex32_and_w_mismatch_boundaries();
    failures += test_legacy_0f_rexw_and_fast_slow_parity();
    failures += test_legacy_mandatory_prefix_priority();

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
    failures += pno_test_run_suite("lock_validation", SUITE_LOCK_VALIDATION,
        sizeof(SUITE_LOCK_VALIDATION) / sizeof(SUITE_LOCK_VALIDATION[0]));
    failures += test_group2_shift_forms();
    failures += test_group3_integer_forms();
    failures += test_bit_scan_forms();
    failures += test_accumulator_immediate_forms();
    failures += test_stack_short_xchg_signext_bswap();
    failures += test_bit_atomic_system_forms();
    failures += test_intel_extension_forms();
    failures += test_isa_metadata();
    failures += test_vector_metadata();
    failures += test_evex_disp8_scale_and_broadcast();
    failures += test_fused_vector_width_sequence();
    failures += test_x87_operand_order();
    failures += test_movq_register_class();
    failures += test_onebyte_truncation_vs_unsupported();
    failures += test_legacy_inc_dec_reg();
    failures += test_legacy_les_lds();
    failures += test_evex_32bit_and_bound();
    failures += pno_test_verify_all_forms();
    failures += test_truncation_rollback();
    failures += test_fused_truncation_rollback();
    failures += test_sequential_cursor();
    failures += test_invalid_mode();
    failures += test_x87_selector_limit();
    failures += test_decoder_regressions();
    failures += test_probe_fast_paths_parity();
    failures += test_ins_flat_layout_and_accessors();
    failures += test_mtx_truncated_mem_operands();
    failures += test_random_boundary_fuzz();

    if (failures != 0) {
        fprintf(stderr, "\n%d suite(s) FAILED\n", failures);
        return 1;
    }
    printf("\nall decoder suites passed\n");
    return 0;
}
