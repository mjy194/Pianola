/*
 * Orthogonal decoder test cases.
 *
 * Expected values are the authoritative results produced by iced-x86 1.21
 * (research/decoder/iced-check, `probe` mode) and cross-checked against the
 * Intel SDM. Each suite covers one orthogonal axis of the encoding space
 * rather than individual instructions.
 */
#ifndef PNO_DEC_TEST_CASES_H
#define PNO_DEC_TEST_CASES_H

#include "dec_test_framework.h"

/* ------------------------------------------------------------------ */
/* 1. Register encoding: widths, REX extension, 8-bit high registers.   */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_REG[] = {
    { .name = "16 add ax,cx",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x01, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_RM16_R16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "16 66 add eax,ecx",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x66, 0x01, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "32 add eax,ecx",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x01, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "32 66 add ax,cx",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x66, 0x01, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM16_R16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "64 add eax,ecx",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x01, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "64 rex.w add rax,rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x01, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM64_R64, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "64 mov al,ah",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x88, 0xe0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_RM8_R8, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_AH) } },

    { .name = "64 rex mov al,spl",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x40, 0x88, 0xe0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_RM8_R8, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_SPL) } },

    { .name = "64 rex.r add eax,r8d",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x44, 0x01, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_R8) } },

    { .name = "64 rex.rb add r8d,r8d",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x45, 0x01, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_R8), OPD_REG(PNO_REG_R8) } },

    { .name = "64 lea r64,[rax]",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x8d, 0x18 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_LEA_R64_M, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RBX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },

    { .name = "64 nop",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x90 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_NOP, .expected_cc = PNO_CC_NONE },

    { .name = "64 ret",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xc3 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_RET, .expected_cc = PNO_CC_NONE },

    { .name = "64 ret imm16",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xc2, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_RET_IMM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_IMM(0x1234) } },

    { .name = "64 int3",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xcc }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_INT3, .expected_cc = PNO_CC_NONE },

    /*
     * A REX byte still counts toward the instruction length for the fixed
     * single-byte forms; an earlier fused-path revision returned 1 here.
     * iced-x86 reports 2 for all four.
     */
    { .name = "64 rex.b int3",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x41, 0xcc }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_INT3, .expected_cc = PNO_CC_NONE },

    { .name = "64 rex.b ret",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x41, 0xc3 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_RET, .expected_cc = PNO_CC_NONE },

    { .name = "64 rex.w int3",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0xcc }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_INT3, .expected_cc = PNO_CC_NONE },

    { .name = "64 rex.w ret",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0xc3 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_RET, .expected_cc = PNO_CC_NONE },

    { .name = "64 rex.w nop",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x90 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_NOP, .expected_cc = PNO_CC_NONE },
};

/* ------------------------------------------------------------------ */
/* 2. 16-bit addressing: all eight base/index combinations + disp.     */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_ADDR16[] = {
    { .name = "16 [bx+si]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x00 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },

    { .name = "16 [bx+di]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x01 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RDI, 1, 0, 16) } },

    { .name = "16 [bp+si]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x02 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBP, PNO_REG_RSI, 1, 0, 16) } },

    { .name = "16 [bp+di]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x03 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBP, PNO_REG_RDI, 1, 0, 16) } },

    { .name = "16 [si]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x04 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RSI, PNO_REG_NONE, 1, 0, 16) } },

    { .name = "16 [di]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x05 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RDI, PNO_REG_NONE, 1, 0, 16) } },

    { .name = "16 [disp16]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x06, 0x34, 0x12 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x1234, 16) } },

    { .name = "16 [bx]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x07 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_NONE, 1, 0, 16) } },

    { .name = "16 [bx+si+0x7f]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x40, 0x7f }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0x7f, 16) } },

    { .name = "16 [bp+0x5678]",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x86, 0x78, 0x56 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBP, PNO_REG_NONE, 1, 0x5678, 16) } },

    { .name = "16 [bp-1] disp16 negative",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x86, 0xff, 0xff }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBP, PNO_REG_NONE, 1, -1, 16) } },

    { .name = "16 [bx+si-0x80] disp8 negative",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x8b, 0x40, 0x80 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, -128, 16) } },
};

/* ------------------------------------------------------------------ */
/* 3. 32/64-bit addressing: SIB special cases and absolute disp32.     */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_ADDR32_64[] = {
    { .name = "32 [esp] sib no-index",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x8b, 0x04, 0x24 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 0, 32) } },

    { .name = "32 [ecx*4+0x12345678] sib no-base",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x8b, 0x0c, 0x8d, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_MEM(PNO_REG_NONE, PNO_REG_RCX, 4, 0x12345678, 32) } },

    { .name = "64 [rsp] sib no-index",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x8b, 0x04, 0x24 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RSP, PNO_REG_NONE, 1, 0, 64) } },

    { .name = "64 [rcx*4+0x12345678] sib no-base",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x8b, 0x0c, 0x8d, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_MEM(PNO_REG_NONE, PNO_REG_RCX, 4, 0x12345678, 64) } },

    { .name = "64 [0x12345678] sib no-base no-index",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x8b, 0x0c, 0x25, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x12345678, 64) } },

    { .name = "64 rex.w [0x12345678] rex.x promotes index",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x4a, 0x8b, 0x0c, 0x25, 0x78, 0x56, 0x34, 0x12 }, .len = 8,
      .expected_rc = 8, .expected_form = PNO_FORM_MOV_R64_RM64, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RCX), OPD_MEM(PNO_REG_NONE, PNO_REG_R12, 1, 0x12345678, 64) } },

    { .name = "32 [0x12345678] absolute disp32",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0x8b, 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x12345678, 32) } },

    { .name = "16 67 [0x12345678] addr32 override",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0x67, 0x8b, 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x12345678, 32) } },

    { .name = "32 67 [disp16] addr16 override",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x67, 0x8b, 0x06, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_NONE, PNO_REG_NONE, 1, 0x1234, 16) } },
};

/* ------------------------------------------------------------------ */
/* 4. IP-relative addressing: RIP vs EIP (64-bit + 67).                */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_IP_REL[] = {
    { .name = "64 [rip+0x1006]",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x8b, 0x05, 0x00, 0x00, 0x00, 0x00 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, 0x1006, 64) } },

    { .name = "64 rip-relative wraps past 2^64",
      .mode = PNO_DEC_MODE_64, .ip = UINT64_C(0x8000000000000000),
      .bytes = { 0x8b, 0x05, 0x00, 0x00, 0x00, 0x80 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, UINT64_C(0x7fffffff80000006), 64) } },

    { .name = "64 67 [eip+disp32] -> 32-bit effective address",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x67, 0x8b, 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_EIP, PNO_REG_NONE, 1, 0x1234667f, 32) } },

    { .name = "64 67 [eip+disp32] truncates to 32 bits",
      .mode = PNO_DEC_MODE_64, .ip = UINT64_C(0xffffffff00001000),
      .bytes = { 0x67, 0x8b, 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R32_RM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_EIP, PNO_REG_NONE, 1, 0x1234667f, 32) } },

    { .name = "64 66 [rip+disp32] opsz does not affect addressing",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x66, 0x8b, 0x05, 0x00, 0x00, 0x00, 0x00 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RIP, PNO_REG_NONE, 1, 0x1007, 64) } },
};

/* ------------------------------------------------------------------ */
/* 5. Immediates: width selection and sign/zero extension.             */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_IMM[] = {
    { .name = "16 mov ax,0x1234",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0xb8, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R16_IMM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },

    { .name = "32 mov eax,0x12345678",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0xb8, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_MOV_R32_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "64 mov eax,imm32 zero-extends",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xb8, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_MOV_R32_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "64 rex.w mov rax,imm64",
      .mode = PNO_DEC_MODE_64, .ip = 0,
      .bytes = { 0x48, 0xb8, 0x78, 0x56, 0x34, 0x12, 0x00, 0x00, 0x00, 0x00 }, .len = 10,
      .expected_rc = 10, .expected_form = PNO_FORM_MOV_R64_IMM64, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "16 c7 mov ax,0x1234",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0xc7, 0xc0, 0x34, 0x12 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOV_RM16_IMM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },

    { .name = "32 c7 mov eax,imm32",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0xc7, 0xc0, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_MOV_RM32_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "64 c7 mov rax,imm32 sign-extends",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0xc7, 0xc0, 0x00, 0x00, 0x00, 0x80 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_MOV_RM64_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_C(0xffffffff80000000)) } },

    { .name = "16 add ax,0x1234 accumulator",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x05, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_AX_IMM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },

    { .name = "64 rex.w add rax,-1 simm32",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x05, 0xff, 0xff, 0xff, 0xff }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_ADD_RAX_IMM64, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX) } },

    { .name = "16 83 add ax,-1 imm8 sign-extended",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x83, 0xc0, 0xff }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM16_IMM8, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0xffff) } },

    { .name = "32 83 add eax,-1 imm8 sign-extended",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x83, 0xc0, 0xff }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM32_IMM8, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_C(0xffffffff)) } },

    { .name = "64 83 add rax,-1 imm8 sign-extended",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x83, 0xc0, 0xff }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ADD_RM64_IMM8, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX) } },

    { .name = "16 81 add ax,0x1234",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x81, 0xc0, 0x34, 0x12 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ADD_RM16_IMM16, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },

    { .name = "32 81 add eax,imm32",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x81, 0xc0, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_ADD_RM32_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "64 81 add rax,imm32 sign-extended",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x48, 0x81, 0xc0, 0x00, 0x00, 0x00, 0x80 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_ADD_RM64_IMM32, .expected_cc = PNO_CC_NONE,
      .opd_count = 2, .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_C(0xffffffff80000000)) } },
};

/* ------------------------------------------------------------------ */
/* 6. Relative control flow: rel8/rel16/rel32 and IP wrapping.         */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_REL[] = {
    { .name = "16 jmp rel16",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xe9, 0x02, 0x00 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_JMP_REL16, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1005) } },

    { .name = "32 jmp rel32",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xe9, 0x02, 0x00, 0x00, 0x00 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_JMP_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1007) } },

    { .name = "64 jmp rel32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xe9, 0x02, 0x00, 0x00, 0x00 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_JMP_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1007) } },

    { .name = "64 jmp rel8",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xeb, 0x02 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JMP_REL8, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1004) } },

    { .name = "16 jmp rel8 wraps at 16 bits",
      .mode = PNO_DEC_MODE_16, .ip = 0xfffe, .bytes = { 0xeb, 0x02 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JMP_REL8, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x0002) } },

    { .name = "32 jmp rel32 wraps at 32 bits",
      .mode = PNO_DEC_MODE_32, .ip = UINT64_C(0xfffffffe), .bytes = { 0xe9, 0x02, 0x00, 0x00, 0x00 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_JMP_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x00000005) } },

    { .name = "16 jne rel16",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0x0f, 0x85, 0x02, 0x00 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_JCC_REL16, .expected_cc = PNO_CC_NE,
      .opd_count = 1, .opd = { OPD_REL(0x1006) } },

    { .name = "32 jne rel32",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0x0f, 0x85, 0x02, 0x00, 0x00, 0x00 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_JCC_REL32, .expected_cc = PNO_CC_NE,
      .opd_count = 1, .opd = { OPD_REL(0x1008) } },

    { .name = "64 jne rel32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x0f, 0x85, 0x02, 0x00, 0x00, 0x00 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_JCC_REL32, .expected_cc = PNO_CC_NE,
      .opd_count = 1, .opd = { OPD_REL(0x1008) } },

    { .name = "64 jne rel8",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x75, 0x02 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JCC_REL8, .expected_cc = PNO_CC_NE,
      .opd_count = 1, .opd = { OPD_REL(0x1004) } },

    { .name = "32 call rel32",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xe8, 0x02, 0x00, 0x00, 0x00 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_CALL_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1007) } },

    { .name = "64 call rel32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xe8, 0x02, 0x00, 0x00, 0x00 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_CALL_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1007) } },

    { .name = "64 66 jmp rel32 stays rel32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x66, 0xe9, 0x02, 0x00, 0x00, 0x00 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_JMP_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1008) } },

    { .name = "64 66 jne rel32 stays rel32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x66, 0x0f, 0x85, 0x02, 0x00, 0x00, 0x00 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_JCC_REL32, .expected_cc = PNO_CC_NE,
      .opd_count = 1, .opd = { OPD_REL(0x1009) } },

    { .name = "32 66 jmp rel16",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0x66, 0xe9, 0x02, 0x00 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_JMP_REL16, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1006) } },

    { .name = "16 66 jmp rel32",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0x66, 0xe9, 0x02, 0x00, 0x00, 0x00 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_JMP_REL32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REL(0x1008) } },
};

/* ------------------------------------------------------------------ */
/* 7. Stack width: PUSH/POP per mode and 66 override.                  */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_STACK[] = {
    { .name = "16 push ax",
      .mode = PNO_DEC_MODE_16, .ip = 0, .bytes = { 0x50 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_PUSH_R16, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "32 push eax",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x50 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_PUSH_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 push rax",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x50 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_PUSH_R64, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 66 push ax",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x66, 0x50 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_R16, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 rex.b push r8",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x41, 0x50 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_R64, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_R8) } },

    { .name = "32 pop eax",
      .mode = PNO_DEC_MODE_32, .ip = 0, .bytes = { 0x58 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_POP_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 rex.b pop r8",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x41, 0x58 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_POP_R64, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_R8) } },
};

/* ------------------------------------------------------------------ */
/* 8. Negative: unsupported and invalid encodings.                     */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_NEGATIVE[] = {
    { .name = "64 syscall trap", .mode = PNO_DEC_MODE_64, .ip = 0x7000, .bytes = { 0x0f, 0x05 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_SYSCALL, .expected_cc = PNO_CC_NONE, .opd_count = 0 },

    { .name = "64 imul rcx,rax", .mode = PNO_DEC_MODE_64, .ip = 0x8000, .bytes = { 0x48, 0x0f, 0xaf, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_IMUL_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

    { .name = "64 push imm8 sign extends", .mode = PNO_DEC_MODE_64, .ip = 0x9000, .bytes = { 0x6a, 0x01 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(1) } },

    { .name = "64 lea with mod=11 invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0xa000, .bytes = { 0x8d, 0xc0 }, .len = 2,
      .expected_rc = PNO_DEC_INVALID },

    { .name = "64 c6 with non-zero /digit invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0xb000, .bytes = { 0xc6, 0xc8, 0x00 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },

    { .name = "32 40 (legacy inc eax)",
      .mode = PNO_DEC_MODE_32, .ip = 0x2000, .bytes = { 0x40, 0x90 }, .len = 2,
      .expected_rc = 1, .expected_form = PNO_FORM_INC_R32, .expected_cc = PNO_CC_NONE,
      .opd_count = 1, .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 f3 90 pause hint",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xf3, 0x90 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PAUSE, .expected_cc = PNO_CC_NONE,
      .opd_count = 0 },

    { .name = "64 f3 0f 1e fa stays endbr64",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xf3, 0x0f, 0x1e, 0xfa }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ENDBR64, .expected_cc = PNO_CC_NONE,
      .opd_count = 0 },

    { .name = "64 f2 prefix unsupported",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xf2, 0x90 }, .len = 2,
      .expected_rc = PNO_DEC_UNSUPPORTED },

    { .name = "64 truncated mov imm32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1234, .bytes = { 0xb8, 0x34, 0x12 }, .len = 3,
      .expected_rc = PNO_DEC_TRUNCATED },

    { .name = "16 truncated mov imm16",
      .mode = PNO_DEC_MODE_16, .ip = 0x1234, .bytes = { 0xb8, 0x34 }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },

    { .name = "64 truncated rip-relative disp32",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0x8b, 0x05, 0x00, 0x00 }, .len = 4,
      .expected_rc = PNO_DEC_TRUNCATED },

    { .name = "64 truncated sib",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0x8b, 0x04 }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
};

/*
 * Direct form coverage for every width variant of the eight ALU families.
 * iced reference vectors use mod=11 (register-direct) to isolate direction
 * and width selection from addressing semantics.
 */
#define TEST_ALU_FORMS(tag, op_rm_r, op_r_rm, rm16, rm32, rm64, r16, r32, r64) \
    { .name = #tag " rm,r 16", .mode = PNO_DEC_MODE_16, .bytes = { op_rm_r, 0xc8 }, .len = 2, \
      .expected_rc = 2, .expected_form = rm16, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } }, \
    { .name = #tag " rm,r 32", .mode = PNO_DEC_MODE_32, .bytes = { op_rm_r, 0xc8 }, .len = 2, \
      .expected_rc = 2, .expected_form = rm32, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } }, \
    { .name = #tag " rm,r 64", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, op_rm_r, 0xc8 }, .len = 3, \
      .expected_rc = 3, .expected_form = rm64, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } }, \
    { .name = #tag " r,rm 16", .mode = PNO_DEC_MODE_16, .bytes = { op_r_rm, 0xc8 }, .len = 2, \
      .expected_rc = 2, .expected_form = r16, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } }, \
    { .name = #tag " r,rm 32", .mode = PNO_DEC_MODE_32, .bytes = { op_r_rm, 0xc8 }, .len = 2, \
      .expected_rc = 2, .expected_form = r32, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } }, \
    { .name = #tag " r,rm 64", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, op_r_rm, 0xc8 }, .len = 3, \
      .expected_rc = 3, .expected_form = r64, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

#define TEST_GRP1_FORMS(tag, digit, rm8_imm8, rm16_imm16, rm16_imm8, rm32_imm32, rm32_imm8, rm64_imm32, rm64_imm8) \
    { .name = #tag " 80 rm8,imm8", .mode = PNO_DEC_MODE_64, .bytes = { 0x80, 0xc0 | ((digit) << 3), 0x5a }, .len = 3, \
      .expected_rc = 3, .expected_form = rm8_imm8, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0x5a) } }, \
    { .name = #tag " 81 rm16,imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x81, 0xc0 | ((digit) << 3), 0x34, 0x12 }, .len = 4, \
      .expected_rc = 4, .expected_form = rm16_imm16, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } }, \
    { .name = #tag " 83 rm16,imm8", .mode = PNO_DEC_MODE_16, .bytes = { 0x83, 0xc0 | ((digit) << 3), 0xff }, .len = 3, \
      .expected_rc = 3, .expected_form = rm16_imm8, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0xffff) } }, \
    { .name = #tag " 81 rm32,imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x81, 0xc0 | ((digit) << 3), 0x78, 0x56, 0x34, 0x12 }, .len = 6, \
      .expected_rc = 6, .expected_form = rm32_imm32, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } }, \
    { .name = #tag " 83 rm32,imm8", .mode = PNO_DEC_MODE_32, .bytes = { 0x83, 0xc0 | ((digit) << 3), 0xff }, .len = 3, \
      .expected_rc = 3, .expected_form = rm32_imm8, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT32_MAX) } }, \
    { .name = #tag " 81 rm64,imm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x81, 0xc0 | ((digit) << 3), 0x78, 0x56, 0x34, 0x12 }, .len = 7, \
      .expected_rc = 7, .expected_form = rm64_imm32, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } }, \
    { .name = #tag " 83 rm64,imm8", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x83, 0xc0 | ((digit) << 3), 0xff }, .len = 4, \
      .expected_rc = 4, .expected_form = rm64_imm8, .expected_cc = PNO_CC_NONE, .opd_count = 2, \
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX) } },

static const pno_test_case_t SUITE_ALU_ALL_FORMS[] = {
    TEST_ALU_FORMS(add, 0x01, 0x03,
        PNO_FORM_ADD_RM16_R16, PNO_FORM_ADD_RM32_R32, PNO_FORM_ADD_RM64_R64,
        PNO_FORM_ADD_R16_RM16, PNO_FORM_ADD_R32_RM32, PNO_FORM_ADD_R64_RM64)
    TEST_ALU_FORMS(or, 0x09, 0x0b,
        PNO_FORM_OR_RM16_R16, PNO_FORM_OR_RM32_R32, PNO_FORM_OR_RM64_R64,
        PNO_FORM_OR_R16_RM16, PNO_FORM_OR_R32_RM32, PNO_FORM_OR_R64_RM64)
    TEST_ALU_FORMS(adc, 0x11, 0x13,
        PNO_FORM_ADC_RM16_R16, PNO_FORM_ADC_RM32_R32, PNO_FORM_ADC_RM64_R64,
        PNO_FORM_ADC_R16_RM16, PNO_FORM_ADC_R32_RM32, PNO_FORM_ADC_R64_RM64)
    TEST_ALU_FORMS(sbb, 0x19, 0x1b,
        PNO_FORM_SBB_RM16_R16, PNO_FORM_SBB_RM32_R32, PNO_FORM_SBB_RM64_R64,
        PNO_FORM_SBB_R16_RM16, PNO_FORM_SBB_R32_RM32, PNO_FORM_SBB_R64_RM64)
    TEST_ALU_FORMS(and, 0x21, 0x23,
        PNO_FORM_AND_RM16_R16, PNO_FORM_AND_RM32_R32, PNO_FORM_AND_RM64_R64,
        PNO_FORM_AND_R16_RM16, PNO_FORM_AND_R32_RM32, PNO_FORM_AND_R64_RM64)
    TEST_ALU_FORMS(sub, 0x29, 0x2b,
        PNO_FORM_SUB_RM16_R16, PNO_FORM_SUB_RM32_R32, PNO_FORM_SUB_RM64_R64,
        PNO_FORM_SUB_R16_RM16, PNO_FORM_SUB_R32_RM32, PNO_FORM_SUB_R64_RM64)
    TEST_ALU_FORMS(xor, 0x31, 0x33,
        PNO_FORM_XOR_RM16_R16, PNO_FORM_XOR_RM32_R32, PNO_FORM_XOR_RM64_R64,
        PNO_FORM_XOR_R16_RM16, PNO_FORM_XOR_R32_RM32, PNO_FORM_XOR_R64_RM64)
    TEST_ALU_FORMS(cmp, 0x39, 0x3b,
        PNO_FORM_CMP_RM16_R16, PNO_FORM_CMP_RM32_R32, PNO_FORM_CMP_RM64_R64,
        PNO_FORM_CMP_R16_RM16, PNO_FORM_CMP_R32_RM32, PNO_FORM_CMP_R64_RM64)
};

static const pno_test_case_t SUITE_GRP1_ALL_FORMS[] = {
    TEST_GRP1_FORMS(add, 0, PNO_FORM_ADD_RM8_IMM8, PNO_FORM_ADD_RM16_IMM16, PNO_FORM_ADD_RM16_IMM8,
        PNO_FORM_ADD_RM32_IMM32, PNO_FORM_ADD_RM32_IMM8, PNO_FORM_ADD_RM64_IMM32, PNO_FORM_ADD_RM64_IMM8)
    TEST_GRP1_FORMS(or, 1, PNO_FORM_OR_RM8_IMM8, PNO_FORM_OR_RM16_IMM16, PNO_FORM_OR_RM16_IMM8,
        PNO_FORM_OR_RM32_IMM32, PNO_FORM_OR_RM32_IMM8, PNO_FORM_OR_RM64_IMM32, PNO_FORM_OR_RM64_IMM8)
    TEST_GRP1_FORMS(adc, 2, PNO_FORM_ADC_RM8_IMM8, PNO_FORM_ADC_RM16_IMM16, PNO_FORM_ADC_RM16_IMM8,
        PNO_FORM_ADC_RM32_IMM32, PNO_FORM_ADC_RM32_IMM8, PNO_FORM_ADC_RM64_IMM32, PNO_FORM_ADC_RM64_IMM8)
    TEST_GRP1_FORMS(sbb, 3, PNO_FORM_SBB_RM8_IMM8, PNO_FORM_SBB_RM16_IMM16, PNO_FORM_SBB_RM16_IMM8,
        PNO_FORM_SBB_RM32_IMM32, PNO_FORM_SBB_RM32_IMM8, PNO_FORM_SBB_RM64_IMM32, PNO_FORM_SBB_RM64_IMM8)
    TEST_GRP1_FORMS(and, 4, PNO_FORM_AND_RM8_IMM8, PNO_FORM_AND_RM16_IMM16, PNO_FORM_AND_RM16_IMM8,
        PNO_FORM_AND_RM32_IMM32, PNO_FORM_AND_RM32_IMM8, PNO_FORM_AND_RM64_IMM32, PNO_FORM_AND_RM64_IMM8)
    TEST_GRP1_FORMS(sub, 5, PNO_FORM_SUB_RM8_IMM8, PNO_FORM_SUB_RM16_IMM16, PNO_FORM_SUB_RM16_IMM8,
        PNO_FORM_SUB_RM32_IMM32, PNO_FORM_SUB_RM32_IMM8, PNO_FORM_SUB_RM64_IMM32, PNO_FORM_SUB_RM64_IMM8)
    TEST_GRP1_FORMS(xor, 6, PNO_FORM_XOR_RM8_IMM8, PNO_FORM_XOR_RM16_IMM16, PNO_FORM_XOR_RM16_IMM8,
        PNO_FORM_XOR_RM32_IMM32, PNO_FORM_XOR_RM32_IMM8, PNO_FORM_XOR_RM64_IMM32, PNO_FORM_XOR_RM64_IMM8)
    TEST_GRP1_FORMS(cmp, 7, PNO_FORM_CMP_RM8_IMM8, PNO_FORM_CMP_RM16_IMM16, PNO_FORM_CMP_RM16_IMM8,
        PNO_FORM_CMP_RM32_IMM32, PNO_FORM_CMP_RM32_IMM8, PNO_FORM_CMP_RM64_IMM32, PNO_FORM_CMP_RM64_IMM8)
};

#undef TEST_ALU_FORMS
#undef TEST_GRP1_FORMS

/* Remaining distinct encoding forms not covered by the ALU/group matrices. */
static const pno_test_case_t SUITE_MISC_FORMS[] = {
    { .name = "32 add eax,imm32 accumulator", .mode = PNO_DEC_MODE_32, .bytes = { 0x05, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_ADD_EAX_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "16 sub ax,imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x2d, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_SUB_AX_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "32 sub eax,imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x2d, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_SUB_EAX_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "64 sub rax,-1 imm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x2d, 0xff, 0xff, 0xff, 0xff }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_SUB_RAX_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX) } },
    { .name = "16 cmp ax,imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x3d, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMP_AX_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "32 cmp eax,imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x3d, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_CMP_EAX_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "64 cmp rax,-1 imm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x3d, 0xff, 0xff, 0xff, 0xff }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_CMP_RAX_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX) } },
    { .name = "16 call rel16", .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xe8, 0x02, 0x00 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CALL_REL16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REL(0x1005) } },
    { .name = "16 pop ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x58 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_POP_R16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 mov cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x8a, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "64 mov al,imm8", .mode = PNO_DEC_MODE_64, .bytes = { 0xc6, 0xc0, 0x5a }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_RM8_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0x5a) } },

    { .name = "16 mov ax,cx register-direct", .mode = PNO_DEC_MODE_16, .bytes = { 0x89, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_RM16_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "32 mov [eax],ecx register-direct", .mode = PNO_DEC_MODE_32, .bytes = { 0x89, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 mov [rax],rcx register-direct", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x89, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "16 mov ax,cx register-direct", .mode = PNO_DEC_MODE_16, .bytes = { 0x8b, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOV_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 mov rcx,rax register-direct", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x8b, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOV_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

    { .name = "16 lea ax,[bx+si]", .mode = PNO_DEC_MODE_16, .bytes = { 0x8d, 0x00 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_LEA_R16_M, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
    { .name = "32 lea eax,[eax]", .mode = PNO_DEC_MODE_32, .bytes = { 0x8d, 0x00 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_LEA_R32_M, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
};

/* TEST, multi-byte NOP, and ENDBR form coverage suite. */
static const pno_test_case_t SUITE_TEST_NOP_ENDBR_FORMS[] = {
    { .name = "64 test al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x84, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_TEST_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "16 test ax,cx", .mode = PNO_DEC_MODE_16, .bytes = { 0x85, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_TEST_RM16_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "32 test eax,ecx", .mode = PNO_DEC_MODE_32, .bytes = { 0x85, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_TEST_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 test rax,rcx", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x85, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_TEST_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "64 test al,0xa5", .mode = PNO_DEC_MODE_64, .bytes = { 0xa8, 0xa5 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_TEST_AL_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0xa5) } },
    { .name = "16 test ax,0x1234", .mode = PNO_DEC_MODE_16, .bytes = { 0xa9, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_TEST_AX_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "32 test eax,0x12345678", .mode = PNO_DEC_MODE_32, .bytes = { 0xa9, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_TEST_EAX_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "64 test rax,simm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0xa9, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_TEST_RAX_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "64 test al,0x5a (f6)", .mode = PNO_DEC_MODE_64, .bytes = { 0xf6, 0xc0, 0x5a }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_TEST_RM8_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0x5a) } },
    { .name = "16 test ax,0x1234 (f7)", .mode = PNO_DEC_MODE_16, .bytes = { 0xf7, 0xc0, 0x34, 0x12 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_TEST_RM16_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "32 test eax,0x12345678 (f7)", .mode = PNO_DEC_MODE_32, .bytes = { 0xf7, 0xc0, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_TEST_RM32_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "64 test rax,simm32 (f7)", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0xf7, 0xc0, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_TEST_RM64_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "16 nop ax (0f 1f)", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0x1f, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_NOP_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 nop eax (0f 1f)", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x1f, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_NOP_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 nop rax (48 0f 1f)", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0x1f, 0xc0 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_NOP_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 endbr64", .mode = PNO_DEC_MODE_64, .bytes = { 0xf3, 0x0f, 0x1e, 0xfa }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ENDBR64, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "64 endbr32", .mode = PNO_DEC_MODE_64, .bytes = { 0xf3, 0x0f, 0x1e, 0xfb }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ENDBR32, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
};

/* Control flow (LEAVE, indirect CALL/JMP), MOVZX/MOVSX/MOVSXD, and Group 4/5 forms suite. */
static const pno_test_case_t SUITE_SCALAR_EXT_FORMS[] = {
    { .name = "16 leave", .mode = PNO_DEC_MODE_16, .bytes = { 0xc9 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_LEAVE16, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "32 leave", .mode = PNO_DEC_MODE_32, .bytes = { 0xc9 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_LEAVE32, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "64 leave", .mode = PNO_DEC_MODE_64, .bytes = { 0xc9 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_LEAVE64, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "64 66 leave", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0xc9 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_LEAVE16, .expected_cc = PNO_CC_NONE, .opd_count = 0 },

    { .name = "16 movzx cx,al", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xb6, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVZX_R16_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },
    { .name = "64 movzx ecx,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0xb6, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVZX_R32_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },
    { .name = "64 movzx rcx,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xb6, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOVZX_R64_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },

    { .name = "16 movzx cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xb7, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVZX_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movzx ecx,ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0xb7, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVZX_R32_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movzx rcx,ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xb7, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOVZX_R64_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

    { .name = "16 movsx cx,al", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xbe, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSX_R16_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },
    { .name = "64 movsx ecx,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0xbe, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSX_R32_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },
    { .name = "64 movsx rcx,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xbe, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOVSX_R64_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_AL) } },

    { .name = "16 movsx cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xbf, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSX_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movsx ecx,ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0xbf, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSX_R32_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movsx rcx,ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xbf, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOVSX_R64_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

    { .name = "64 66 movsxd cx,ax", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x63, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSXD_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 66 rexw movsxd rcx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x66, 0x48, 0x63, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_MOVSXD_R64_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movsxd ecx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x63, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_MOVSXD_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "64 movsxd rcx,eax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x63, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_MOVSXD_R64_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },

    { .name = "64 inc al", .mode = PNO_DEC_MODE_64, .bytes = { 0xfe, 0xc0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_INC_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_AL) } },
    { .name = "16 inc ax", .mode = PNO_DEC_MODE_16, .bytes = { 0xff, 0xc0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_INC_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 inc eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xff, 0xc0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_INC_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 inc rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0xff, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_INC_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "64 dec al", .mode = PNO_DEC_MODE_64, .bytes = { 0xfe, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_DEC_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_AL) } },
    { .name = "16 dec ax", .mode = PNO_DEC_MODE_16, .bytes = { 0xff, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_DEC_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 dec eax", .mode = PNO_DEC_MODE_64, .bytes = { 0xff, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_DEC_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 dec rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0xff, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_DEC_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "16 call ax", .mode = PNO_DEC_MODE_16, .bytes = { 0xff, 0xd0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CALL_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "32 call eax", .mode = PNO_DEC_MODE_32, .bytes = { 0xff, 0xd0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CALL_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 call rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xff, 0xd0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CALL_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "16 jmp ax", .mode = PNO_DEC_MODE_16, .bytes = { 0xff, 0xe0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JMP_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "32 jmp eax", .mode = PNO_DEC_MODE_32, .bytes = { 0xff, 0xe0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JMP_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 jmp rax", .mode = PNO_DEC_MODE_64, .bytes = { 0xff, 0xe0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_JMP_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },

    { .name = "16 push [ax]", .mode = PNO_DEC_MODE_16, .bytes = { 0xff, 0xf0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "32 push [eax]", .mode = PNO_DEC_MODE_32, .bytes = { 0xff, 0xf0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "64 push [rax]", .mode = PNO_DEC_MODE_64, .bytes = { 0xff, 0xf0 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
};

static const pno_test_case_t SUITE_SCALAR_BASIC_FORMS[] = {
    { .name = "add al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x00, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "add cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x02, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "or al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x08, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_OR_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "or cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x0a, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_OR_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "adc al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x10, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADC_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "adc cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x12, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADC_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "sbb al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x18, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_SBB_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "sbb cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x1a, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_SBB_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "and al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x20, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_AND_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "and cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x22, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_AND_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "sub al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x28, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_SUB_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "sub cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x2a, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_SUB_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "xor al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x30, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XOR_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "xor cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x32, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XOR_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },
    { .name = "cmp al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x38, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CMP_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "cmp cl,al", .mode = PNO_DEC_MODE_64, .bytes = { 0x3a, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CMP_R8_RM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_CL), OPD_REG(PNO_REG_AL) } },

    { .name = "xchg al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x86, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "xchg ax,cx", .mode = PNO_DEC_MODE_16, .bytes = { 0x87, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RM16_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "xchg eax,ecx", .mode = PNO_DEC_MODE_32, .bytes = { 0x87, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "xchg rax,rcx", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x87, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_XCHG_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "imul cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xaf, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_IMUL_R16_RM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "imul ecx,eax", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xaf, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_IMUL_R32_RM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "imul rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xaf, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_IMUL_R64_RM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "imul cx,ax,imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x69, 0xc8, 0x34, 0x12 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_IMUL_R16_RM16_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "imul ecx,eax,imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x69, 0xc8, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_IMUL_R32_RM32_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "imul rcx,rax,imm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x69, 0xc8, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_IMUL_R64_RM64_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "imul cx,ax,imm8", .mode = PNO_DEC_MODE_16, .bytes = { 0x6b, 0xc8, 0xfe }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_IMUL_R16_RM16_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(0xfffe) } },
    { .name = "imul ecx,eax,imm8", .mode = PNO_DEC_MODE_32, .bytes = { 0x6b, 0xc8, 0xfe }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_IMUL_R32_RM32_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(UINT32_MAX - 1) } },
    { .name = "imul rcx,rax,imm8", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x6b, 0xc8, 0xfe }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_IMUL_R64_RM64_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 3,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX), OPD_IMM(UINT64_MAX - 1) } },

    { .name = "cmpxchg al,cl", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0xb0, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMPXCHG_RM8_R8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_REG(PNO_REG_CL) } },
    { .name = "cmpxchg ax,cx", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xb1, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMPXCHG_RM16_R16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "cmpxchg eax,ecx", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xb1, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMPXCHG_RM32_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },
    { .name = "cmpxchg rax,rcx", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xb1, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_CMPXCHG_RM64_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_REG(PNO_REG_RCX) } },

    { .name = "cmove cx,ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0x44, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMOV_R16_RM16, .expected_cc = PNO_CC_E, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "cmove ecx,eax", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0x44, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_CMOV_R32_RM32, .expected_cc = PNO_CC_E, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "cmove rcx,rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0x44, 0xc8 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_CMOV_R64_RM64, .expected_cc = PNO_CC_E, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "sete al", .mode = PNO_DEC_MODE_64, .bytes = { 0x0f, 0x94, 0xc0 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_SETCC_RM8, .expected_cc = PNO_CC_E, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_AL) } },
    { .name = "add al,imm8", .mode = PNO_DEC_MODE_64, .bytes = { 0x04, 0xfe }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_ADD_AL_IMM8, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_AL), OPD_IMM(0xfe) } },
    { .name = "or ax,imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x0d, 0x34, 0x12 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_OR_AX_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x1234) } },
    { .name = "or eax,imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x0d, 0x78, 0x56, 0x34, 0x12 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_OR_EAX_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },
    { .name = "or rax,imm32", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0d, 0x78, 0x56, 0x34, 0x12 }, .len = 6,
      .expected_rc = 6, .expected_form = PNO_FORM_OR_RAX_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RAX), OPD_IMM(0x12345678) } },

    { .name = "push imm8 -2 64", .mode = PNO_DEC_MODE_64, .bytes = { 0x6a, 0xfe }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(UINT64_MAX - 1) } },
    { .name = "push imm8 -2 16", .mode = PNO_DEC_MODE_16, .bytes = { 0x6a, 0xfe }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(0xfffe) } },
    { .name = "push imm8 -2 32", .mode = PNO_DEC_MODE_32, .bytes = { 0x6a, 0xfe }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_PUSH_IMM8_32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(UINT32_MAX - 1) } },
    { .name = "push imm16", .mode = PNO_DEC_MODE_16, .bytes = { 0x68, 0xfe, 0xff }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_PUSH_IMM16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(0xfffe) } },
    { .name = "push imm32", .mode = PNO_DEC_MODE_32, .bytes = { 0x68, 0xfe, 0xff, 0xff, 0xff }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_PUSH_IMM32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(UINT32_MAX - 1) } },
    { .name = "push imm32 signextends", .mode = PNO_DEC_MODE_64, .bytes = { 0x68, 0xfe, 0xff, 0xff, 0xff }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_PUSH_IMM64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_IMM(UINT64_MAX - 1) } },

    { .name = "xchg ecx,eax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x91 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_XCHG_RAX_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_RCX), OPD_REG(PNO_REG_RAX) } },
    { .name = "xchg r9d,eax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x41, 0x91 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RAX_R32, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_R9), OPD_REG(PNO_REG_RAX) } },
    { .name = "xchg r8,rax short", .mode = PNO_DEC_MODE_64, .bytes = { 0x49, 0x90 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_XCHG_RAX_R64, .expected_cc = PNO_CC_NONE, .opd_count = 2,
      .opd = { OPD_REG(PNO_REG_R8), OPD_REG(PNO_REG_RAX) } },

    { .name = "cbw", .mode = PNO_DEC_MODE_16, .bytes = { 0x98 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_CBW, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "cwde", .mode = PNO_DEC_MODE_32, .bytes = { 0x98 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_CWDE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "cdqe", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x98 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CDQE, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "cwd", .mode = PNO_DEC_MODE_16, .bytes = { 0x99 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_CWD, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "cdq", .mode = PNO_DEC_MODE_32, .bytes = { 0x99 }, .len = 1,
      .expected_rc = 1, .expected_form = PNO_FORM_CDQ, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "cqo", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x99 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_CQO, .expected_cc = PNO_CC_NONE, .opd_count = 0 },
    { .name = "bswap eax", .mode = PNO_DEC_MODE_32, .bytes = { 0x0f, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_BSWAP_R32, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "bswap rax", .mode = PNO_DEC_MODE_64, .bytes = { 0x48, 0x0f, 0xc8 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_BSWAP_R64, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
    { .name = "bswap ax", .mode = PNO_DEC_MODE_16, .bytes = { 0x0f, 0xc8 }, .len = 2,
      .expected_rc = 2, .expected_form = PNO_FORM_BSWAP_R16, .expected_cc = PNO_CC_NONE, .opd_count = 1,
      .opd = { OPD_REG(PNO_REG_RAX) } },
};

/* ------------------------------------------------------------------ */
/* LOCK (0xF0) prefix legality, 16/32/64-bit, and error precedence.   */
/* ------------------------------------------------------------------ */
static const pno_test_case_t SUITE_LOCK_VALIDATION[] = {
    /* Legal memory-destination RMW instructions (must set out->lock == 1). */
    { .name = "64 lock add [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x01, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ADD_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "32 lock add [eax],ecx",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x01, 0x08 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM32_R32, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_REG(PNO_REG_RCX) } },
    { .name = "16 lock add [bx+si],cx",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x01, 0x08 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_ADD_RM16_R16, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock adc [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x11, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ADC_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock sbb [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x19, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_SBB_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock and [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x21, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_AND_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock xor [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x31, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_XOR_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock add byte [rax],1 (grp1 80 /0)",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x80, 0x00, 0x01 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_ADD_RM8_IMM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_IMM(1) } },
    { .name = "32 lock or dword [eax],0x12345678 (grp1 81 /1)",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000,
      .bytes = { 0xf0, 0x81, 0x08, 0x78, 0x56, 0x34, 0x12 }, .len = 7,
      .expected_rc = 7, .expected_form = PNO_FORM_OR_RM32_IMM32, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_IMM(0x12345678) } },
    { .name = "16 lock sub word [bx+si],1 (grp1 83 /5)",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x83, 0x28, 0x01 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_SUB_RM16_IMM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16), OPD_IMM(1) } },
    { .name = "64 lock cmpxchg [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xb1, 0x08 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_CMPXCHG_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "32 lock cmpxchg [eax],ecx",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xb1, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_CMPXCHG_RM32_R32, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock xchg [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x87, 0x08 }, .len = 4,
      .expected_rc = 4, .expected_form = PNO_FORM_XCHG_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "16 lock xchg [bx+si],cx",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x87, 0x08 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_XCHG_RM16_R16, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock xadd [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xc1, 0x08 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_XADD_RM64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock inc dword [rax] (grp5 ff /0)",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xff, 0x00 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_INC_RM32, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 1,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },
    { .name = "32 lock dec byte [eax] (grp4 fe /1)",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0xfe, 0x08 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_DEC_RM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 1,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32) } },
    { .name = "64 lock not dword [rax] (grp3 f7 /2)",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xf7, 0x10 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_NOT_RM32, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 1,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64) } },
    { .name = "16 lock neg byte [bx+si] (grp3 f6 /3)",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0xf6, 0x18 }, .len = 3,
      .expected_rc = 3, .expected_form = PNO_FORM_NEG_RM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 1,
      .opd = { OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16) } },
    { .name = "64 lock bts [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xab, 0x08 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTS_R64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock btr [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xb3, 0x08 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTR_R64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock btc [rax],rcx",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xbb, 0x08 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTC_R64_R64, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_REG(PNO_REG_RCX) } },
    { .name = "64 lock bts dword [rax],1 (0f ba /5)",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xba, 0x28, 0x01 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTS_RM32_IMM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 64), OPD_IMM(1) } },
    { .name = "32 lock btr dword [eax],1 (0f ba /6)",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xba, 0x30, 0x01 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTR_RM32_IMM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RAX, PNO_REG_NONE, 1, 0, 32), OPD_IMM(1) } },
    { .name = "16 lock btc word [bx+si],1 (0f ba /7)",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xba, 0x38, 0x01 }, .len = 5,
      .expected_rc = 5, .expected_form = PNO_FORM_BTC_RM16_IMM8, .expected_cc = PNO_CC_NONE,
      .expected_lock = 1, .opd_count = 2,
      .opd = { OPD_MEM(PNO_REG_RBX, PNO_REG_RSI, 1, 0, 16), OPD_IMM(1) } },

    /* Boundary probe illegal LOCK encodings (must return PNO_DEC_INVALID). */
    { .name = "64 lock add rax,rcx invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x01, 0xc8 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock add rax,[rcx] invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x03, 0x01 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock mov [rax],rcx invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x89, 0x08 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock nop invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x90 }, .len = 2,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock jmp rel8 invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xeb, 0x00 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },

    /* Additional illegal LOCK cases across 16/32/64-bit modes and all groups. */
    { .name = "32 lock add eax,ecx invalid",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x01, 0xc8 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "16 lock add ax,cx invalid",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x01, 0xc8 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "32 lock add eax,[ecx] invalid",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x03, 0x01 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "16 lock add ax,[bx+si] invalid",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x03, 0x00 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock xchg eax,ecx (87 reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x87, 0xc8 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock xchg ecx,eax (91 short) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x91 }, .len = 2,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock xchg r8,rax (49 90) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x49, 0x90 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock cmp [rax],rcx invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x39, 0x08 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock cmp byte [rax],1 (grp1 80 /7) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x80, 0x38, 0x01 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "32 lock cmp dword [eax],1 (grp1 83 /7) invalid",
      .mode = PNO_DEC_MODE_32, .ip = 0x1000, .bytes = { 0xf0, 0x83, 0x38, 0x01 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "16 lock cmp word [bx+si],1 (grp1 81 /7) invalid",
      .mode = PNO_DEC_MODE_16, .ip = 0x1000, .bytes = { 0xf0, 0x81, 0x38, 0x01, 0x00 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock test dword [rax],1 (grp3 f7 /0) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0xf0, 0xf7, 0x00, 0x01, 0x00, 0x00, 0x00 }, .len = 7,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock mul dword [rax] (grp3 f7 /4) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xf7, 0x20 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock not eax (grp3 f7 /2 reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xf7, 0xd0 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock inc eax (grp5 ff /0 reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xff, 0xc0 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock call [rax] (grp5 ff /2) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xff, 0x10 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock jmp [rax] (grp5 ff /4) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xff, 0x20 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock push [rax] (grp5 ff /6) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xff, 0x30 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock bt [rax],rcx invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x0f, 0xa3, 0x08 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock bt dword [rax],1 (0f ba /4) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xba, 0x20, 0x01 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock bts eax,1 (0f ba /5 reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xba, 0xe8, 0x01 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock cmpxchg eax,ecx (reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xb1, 0xc8 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock xadd eax,ecx (reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0xc1, 0xc8 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock mov al,1 (reg_imm8) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xb0, 0x01 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock movbe [rax],eax invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0x38, 0xf1, 0x00 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock endbr64 invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xf3, 0x0f, 0x1e, 0xfa }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock fadd dword [rax] (x87 mem) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xd8, 0x00 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock fxch st(1) (x87 packed reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xd9, 0xc9 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock fstp st(1) (x87 packed reg) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xdd, 0xd9 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock movsb (onebyte string) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xa4 }, .len = 2,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock movaps xmm0,[rax] (legacy sse) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0x28, 0x00 }, .len = 4,
      .expected_rc = PNO_DEC_INVALID },
    { .name = "64 lock movdqa xmm0,[rax] (legacy 66 sse) invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x66, 0x0f, 0x6f, 0x00 }, .len = 5,
      .expected_rc = PNO_DEC_INVALID },

    /* Error precedence: TRUNCATED and TOO_LONG must precede INVALID on LOCK. */
    { .name = "64 lock mov truncated before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x48, 0x89 }, .len = 3,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "64 lock jmp rel8 truncated before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xeb }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "64 lock mov al,imm8 truncated before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xb0 }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "64 lock x87 truncated before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0xd8 }, .len = 2,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "64 lock movaps truncated before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000, .bytes = { 0xf0, 0x0f, 0x28 }, .len = 3,
      .expected_rc = PNO_DEC_TRUNCATED },
    { .name = "64 lock mov too long before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xf0, 0x89 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "64 lock jmp rel8 too long before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xf0, 0xeb }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "64 lock mov al,imm8 too long before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0xf0, 0xb0 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
    { .name = "64 lock x87 too long before invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0x1000,
      .bytes = { 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e, 0x2e,
                 0x2e, 0x2e, 0x2e, 0x2e, 0xf0, 0xd8, 0x40 }, .len = 15,
      .expected_rc = PNO_DEC_TOO_LONG },
};
#endif /* PNO_DEC_TEST_CASES_H */
