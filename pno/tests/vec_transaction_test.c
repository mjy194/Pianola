#define _GNU_SOURCE
#include "dec_test_cases_simd.h"

#include <sys/mman.h>
#include <unistd.h>

/* iced_check probe, 64-bit, IP=0x1000, confirmed before adding these cases. */
static const pno_test_case_t transaction_cases[] = {
    { .name = "VEX SIB disp32 then immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88, 0x78, 0x56, 0x34, 0x12, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RAX, PNO_REG_RCX, 4, 0x12345678, 64), OPD_IMM(0x0b) } },
    { .name = "VEX RIP-relative with trailing immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 1, 0, 0, 0, 0x0b }, .len = 10,
      .expected_rc = 10, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, 0x100b, 64), OPD_IMM(0x0b) } },
    { .name = "VEX EIP-relative with trailing immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x67, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 1, 0, 0, 0, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_EIP, PNO_REG_NONE, 1, 0x100c, 32), OPD_IMM(0x0b) } },
    { .name = "VEX FS memory then immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x64, 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 8, 0x0b }, .len = 9,
      .expected_rc = 9, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM_SEG(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64, PNO_REG_FS), OPD_IMM(0x0b) } },
    { .name = "VEX register then immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0xd8, 0x0b }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM0), OPD_IMM(0x0b) } },
    { .name = "EVEX compressed disp8 then immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 1, 0xfe }, .len = 9,
      .expected_rc = 9, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3),
               OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 32, 64), OPD_IMM(0xfe) } },
    { .name = "C5 memory without immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc5, 0xfd, 0x6f, 0x44, 0x24, 8 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64) } },
    { .name = "BMI fallback memory", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe2, 0x70, 0xf2, 0x42, 8 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_ANDN_R32_R32_RM32,
      .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX), OPD_MEM(PNO_REG_RDX, PNO_REG_NONE, 1, 8, 64) } },
    { .name = "vex_invalid_modrm", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc5, 0xfd, 0xe7, 0xc0 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "bmi_reserved_vvvv", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x73, 0xf0, 0xc0, 0x01 }, .len = 6,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "bmi_reserved_l", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe2, 0x74, 0xf2, 0x42, 0x08 }, .len = 6,
      .expected_rc = PNO_DEC_UNSUPPORTED /* Existing rejection class; iced is INVALID. */ },
    { .name = "evex_invalid_zero_mask", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0xa8, 0x25, 0xe2, 0xfe }, .len = 7,
      .expected_rc = PNO_DEC_INVALID },

    { .name = "exact 15-byte EVEX with address prefixes", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 0x01, 0xfe }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3),
               OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 32, 32), OPD_IMM(0xfe) } },
    { .name = "EVEX immediate would exceed 15 bytes", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x67, 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 0x01 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },

    { .name = "SSE repeated operand prefixes", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x66, 0x0f, 0xef, 0xc1 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_VEC_PXOR_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
    { .name = "SSE mixed CS and operand prefixes with REX", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x66, 0x2e, 0x66, 0x45, 0x0f, 0xef, 0xc1 }, .len = 8,
      .expected_rc = 8, .expected_form = PNO_FORM_VEC_PXOR_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM8), OPD_REG(PNO_REG_XMM9) } },
    { .name = "SSE reversed register operands with REX", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x45, 0x0f, 0x7f, 0xc1 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_VEC_MOVDQA_MV_RV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM9), OPD_REG(PNO_REG_XMM8) } },
    { .name = "SSE exact 15-byte prefix sequence", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x0f, 0xef, 0xc1 }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_PXOR_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_REG(PNO_REG_XMM1) } },
    { .name = "SSE ModRM would exceed 15 bytes", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x66, 0x0f, 0xef }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },

    { .name = "SSE initial CS prefix retained in memory", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x66, 0x0f, 0x6f, 0x44, 0x24, 8 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_VEC_MOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM_SEG(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64, PNO_REG_CS) } },
    { .name = "SSE later CS prefix retained in memory", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x2e, 0x0f, 0x6f, 0x44, 0x24, 8 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_VEC_MOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM_SEG(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64, PNO_REG_CS) } },

    /* Address parser sharing: probed with iced_check before adding cases. */
    { .name = "VEX 16-bit BX SI signed disp8", .mode = PNO_DEC_MODE_16, .ip = 0x1000,
      .bytes = { 0xc5, 0xf9, 0x6f, 0x40, 0x80 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, -128, 16) } },
    { .name = "VEX 32-bit address override to BX SI", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
      .bytes = { 0x67, 0xc5, 0xf9, 0x6f, 0x40, 0x80 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, -128, 16) } },
    { .name = "VEX 32-bit absolute disp32", .mode = PNO_DEC_MODE_32, .ip = 0x1000,
      .bytes = { 0xc5, 0xf9, 0x6f, 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 8,
      .expected_rc = 8, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x12345678, 32) } },
    { .name = "VEX extended SIB base with signed disp8", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0x41, 0x7d, 0x6f, 0x44, 0xac, 0x80 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM8), OPD_MEM(PNO_REG_R12, PNO_REG_RBP, 4, -128, 64) } },
    { .name = "VEX SIB without base with extended index", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xa1, 0x7d, 0x6f, 0x04, 0xe5, 0x78, 0x56, 0x34, 0x12 }, .len = 10,
      .expected_rc = 10, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_NONE, PNO_REG_R12, 8, 0x12345678, 64) } },
    { .name = "EVEX negative compressed disp8", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x54, 0x24, 0xff, 0xfe }, .len = 9,
      .expected_rc = 9, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, -32, 64), OPD_IMM(0xfe) } },
    { .name = "VEX RIP target beyond 32-bit boundary", .mode = PNO_DEC_MODE_64, .ip = 0xfffffff8,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0xff, 0xff, 0xff, 0xff, 0x0b }, .len = 10,
      .expected_rc = 10, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, 0x100000001ULL, 64), OPD_IMM(0x0b) } },
    { .name = "VEX EIP target wraps after trailing immediate", .mode = PNO_DEC_MODE_64, .ip = 0xfffffff8,
      .bytes = { 0x67, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0xff, 0xff, 0xff, 0xff, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_EIP, PNO_REG_NONE, 1, 2, 32), OPD_IMM(0x0b) } },
    { .name = "VEX 16-bit absolute disp16", .mode = PNO_DEC_MODE_16, .ip = 0x1000,
      .bytes = { 0xc5, 0xf9, 0x6f, 0x06, 0x78, 0x56 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_VEC_VMOVDQA_RV_MV,
      .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_XMM0), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x5678, 16) } },
    /* Compact-address range boundaries, confirmed with iced_check probe. */
    { .name = "VEX SIB minimum signed disp32 before immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88, 0, 0, 0, 0x80, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RAX, PNO_REG_RCX, 4, -INT64_C(2147483648), 64), OPD_IMM(0x0b) } },
    { .name = "VEX SIB maximum signed disp32 before immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88, 0xff, 0xff, 0xff, 0x7f, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RAX, PNO_REG_RCX, 4, INT64_C(2147483647), 64), OPD_IMM(0x0b) } },
    { .name = "VEX 16-bit maximum absolute disp16 before immediate", .mode = PNO_DEC_MODE_16, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1e, 0xff, 0xff, 0x0b }, .len = 8,
      .expected_rc = 8, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 65535, 16), OPD_IMM(0x0b) } },
    { .name = "EVEX 512-bit minimum compressed disp8 before immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x48, 0x25, 0x54, 0x24, 0x80, 0xfe }, .len = 9,
      .expected_rc = 9, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3),
               OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, -8192, 64), OPD_IMM(0xfe) } },
    { .name = "VEX RIP minimum disp32 with trailing immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0, 0, 0, 0x80, 0x0b }, .len = 10,
      .expected_rc = 10, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, -INT64_C(2147479542), 64), OPD_IMM(0x0b) } },

    /* Iced-probed length boundaries; Pno error classes checked against the baseline. */
    { .name = "SIB disp8 exact 15-byte instruction", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 0x08, 0x0b }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM_SEG(PNO_REG_RSP, PNO_REG_NONE, 1, 8, 64, PNO_REG_CS), OPD_IMM(0x0b) } },
    { .name = "SIB missing at offset14", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c }, .len = 14,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "SIB at offset14 makes disp8 too long", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "SIB present but disp8 missing at offset14", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24 }, .len = 14,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "SIB disp8 fits but immediate exceeds15", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c, 0x24, 0x08 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "SIB itself would start at offset15", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x5c }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "SIB disp32 exact 15-byte instruction", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88, 0x78, 0x56, 0x34, 0x12, 0x0b }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM_SEG(PNO_REG_RAX, PNO_REG_RCX, 4, 0x12345678, 64, PNO_REG_CS), OPD_IMM(0x0b) } },
    { .name = "SIB present makes disp32 exceed15", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x9c, 0x88 }, .len = 12,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "SIB missing before oversized disp32", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x9c }, .len = 11,
      .expected_rc = PNO_DEC_TRUNCATED },

    /* Paired RIP tails: iced-probed, then baseline-classified before adding. */
    { .name = "RIP exact15 after paired tail", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0x01, 0x00, 0x00, 0x00, 0x0b }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM_SEG(PNO_REG_RIP, PNO_REG_NONE, 1, 0x1010, 64, PNO_REG_CS), OPD_IMM(0x0b) } },
    { .name = "EIP exact15 after paired tail", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x67, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0x01, 0x00, 0x00, 0x00, 0x0b }, .len = 15,
      .expected_rc = 15, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM_SEG(PNO_REG_EIP, PNO_REG_NONE, 1, 0x1010, 32, PNO_REG_CS), OPD_IMM(0x0b) } },
    { .name = "RIP partial disp32 within15", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0x01, 0x00 }, .len = 12,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "RIP complete disp32 makes immediate too long", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x1d, 0x01, 0x00, 0x00, 0x00 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "RIP missing disp32 before oversized immediate", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x1d }, .len = 11,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "RIP displacement itself exceeds15", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xc4, 0xe3, 0x79, 0x0a, 0x1d }, .len = 12,
      .expected_rc = PNO_DEC_TOO_LONG },



    /* Prefix-order cases: iced-probed, then classified with the frozen baseline. */
    { .name = "C4 payload absent before map check", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe0 }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "C4 map rejection before missing opcode", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe0, 0x79 }, .len = 3,
      .expected_rc = PNO_DEC_UNSUPPORTED },
    { .name = "C4 valid map missing opcode", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79 }, .len = 3,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "C5 missing opcode", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc5, 0xfd }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "EVEX missing opcode before fixed-bit rejection", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xff, 0x65, 0x28 }, .len = 4,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "EVEX reserved P0 bits", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xff, 0x65, 0x28, 0x25 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "EVEX reserved P1 bit", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x61, 0x28, 0x25 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "EVEX missing opcode before map rejection", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf0, 0x65, 0x28 }, .len = 4,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "EVEX map rejection before LL and zero checks", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf0, 0x65, 0xe0, 0x25 }, .len = 5,
      .expected_rc = PNO_DEC_UNSUPPORTED },
    { .name = "EVEX fixed-bit rejection before map rejection", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xfc, 0x65, 0x28, 0x25 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "EVEX reserved length code", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x68, 0x25 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "REX before C5 remains invalid", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x40, 0xc5, 0xfd, 0x6f, 0xc0 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "LOCK before C4 remains invalid", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xf0, 0xc4, 0xe3, 0x79, 0x0a, 0xd8, 0x0b }, .len = 7,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "Operand prefix before EVEX remains invalid", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x66, 0x62, 0xf3, 0x65, 0x28, 0x25, 0xe2, 0xfe }, .len = 8,
      .expected_rc = PNO_DEC_INVALID },


    /* SIB mod0 fallback coverage, probed with iced before adding. */
    { .name = "vex_sib_nodisp", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1c, 0x24, 0x0b }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 0, 64), OPD_IMM(0x0b) } },
    { .name = "evex_sib_nodisp", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x14, 0x24, 0xfe }, .len = 8,
      .expected_rc = 8, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3),
               OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 0, 64), OPD_IMM(0xfe) } },
    { .name = "vex_sib_no_base", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xc4, 0xe3, 0x79, 0x0a, 0x1c, 0x8d, 0x78, 0x56, 0x34, 0x12, 0x0b }, .len = 11,
      .expected_rc = 11, .expected_form = PNO_FORM_VEC_VROUNDSS_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM3), OPD_REG(PNO_REG_XMM0),
               OPD_MEM(PNO_REG_NONE, PNO_REG_RCX, 4, 0x12345678, 64), OPD_IMM(0x0b) } },
    { .name = "evex_sib_no_base", .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x62, 0xf3, 0x65, 0x28, 0x25, 0x14, 0x8d, 0x78, 0x56, 0x34, 0x12, 0xfe }, .len = 12,
      .expected_rc = 12, .expected_form = PNO_FORM_VEC_VPTERNLOGD_RV_VV_MV_II,
      .expected_cc = PNO_CC_NONE, .opd_count = 4,
      .opd = { OPD_REG(PNO_REG_XMM2), OPD_REG(PNO_REG_XMM3),
               OPD_MEM(PNO_REG_NONE, PNO_REG_RCX, 4, 0x12345678, 64), OPD_IMM(0xfe) } },

};

static int check_boundary(const pno_test_case_t *tc, uint8_t *edge, unsigned *checks) {
    size_t length = tc->expected_rc > 0 ? (size_t)tc->expected_rc : tc->len;
    for (size_t n = 0; n <= length; n++) {
        uint8_t *bytes = edge - n;
        pno_dec_t dec, probe;
        struct { uint64_t lead; pno_ins_t ins; uint64_t tail; } full, saved;
        struct { uint64_t lead; pno_view_t view; uint64_t tail; } light, light_saved;
        memcpy(bytes, tc->bytes, n);
        memset(&full, 0xa5, sizeof(full));
        memset(&light, 0x5a, sizeof(light));
        saved = full;
        light_saved = light;
        if (!pno_dec_init(&dec, bytes, n, tc->ip, tc->mode)
            || !pno_dec_init(&probe, bytes, n, tc->ip, tc->mode))
            return 1;
        int rc = pno_dec_decode(&dec, &full.ins);
        int pr = pno_dec_probe(&probe, &light.view);
        if (rc != pr || full.lead != saved.lead || full.tail != saved.tail
            || light.lead != light_saved.lead || light.tail != light_saved.tail)
            goto fail;
        if (tc->expected_rc <= 0 || n < length) {
            if (rc > 0 || (n == length && rc != tc->expected_rc)
                || dec.p != bytes || probe.p != bytes
                || dec.ip != tc->ip || probe.ip != tc->ip
                || memcmp(&full, &saved, sizeof(full))
                || memcmp(&light, &light_saved, sizeof(light)))
                goto fail;
        } else {
            const pno_ins_t *ins = &full.ins;
            const pno_view_t *view = &light.view;
            if (rc != tc->expected_rc || ins->form != tc->expected_form
                || ins->len != rc || view->len != rc || dec.p != edge || probe.p != edge
                || dec.ip != probe.ip || ins->ip != view->ip || ins->cc != view->cc
                || ins->lock != view->lock || ins->code_size != view->code_size
                || ins->form != view->form || ins->mask != view->mask
                || ins->zero != view->zero || ins->vec_width != view->vec_width
                || ins->evex_b != view->evex_b)
                goto fail;
        }
        (*checks)++;
        continue;
fail:
        fprintf(stderr, "[vector transaction] FAIL: %s at byte %zu rc=%d probe=%d\n", tc->name, n, rc, pr);
        return 1;
    }
    return 0;
}

int main(void) {
    long page = sysconf(_SC_PAGESIZE);
    if (page <= 0)
        return 1;
    uint8_t *mapping = mmap(NULL, (size_t)page * 2, PROT_READ | PROT_WRITE,
                            MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (mapping == MAP_FAILED)
        return 1;
    if (mprotect(mapping + page, (size_t)page, PROT_NONE)) {
        munmap(mapping, (size_t)page * 2);
        return 1;
    }
    unsigned checks = 0;
    int failed = pno_test_run_suite("transaction_operands", transaction_cases,
                                   sizeof(transaction_cases) / sizeof(transaction_cases[0]));
    for (size_t i = 0; !failed && i < sizeof(SUITE_SIMD) / sizeof(SUITE_SIMD[0]); i++)
        failed = check_boundary(&SUITE_SIMD[i], mapping + page, &checks);
    for (size_t i = 0; !failed && i < sizeof(transaction_cases) / sizeof(transaction_cases[0]); i++)
        failed = check_boundary(&transaction_cases[i], mapping + page, &checks);
    munmap(mapping, (size_t)page * 2);
    if (!failed)
        printf("[PASS] vector guarded boundaries: %u full/probe pairs\n", checks);
    return failed;
}
