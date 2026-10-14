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
    { .name = "64 syscall unsupported",
      .mode = PNO_DEC_MODE_64, .ip = 0x7000, .bytes = { 0x0f, 0x05 }, .len = 2,
      .expected_rc = PNO_DEC_UNSUPPORTED },

    { .name = "64 imul rm,r unsupported",
      .mode = PNO_DEC_MODE_64, .ip = 0x8000, .bytes = { 0x0f, 0xaf, 0xc1 }, .len = 3,
      .expected_rc = PNO_DEC_UNSUPPORTED },

    { .name = "64 push imm8 unsupported",
      .mode = PNO_DEC_MODE_64, .ip = 0x9000, .bytes = { 0x6a, 0x01 }, .len = 2,
      .expected_rc = PNO_DEC_UNSUPPORTED },

    { .name = "64 lea with mod=11 invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0xa000, .bytes = { 0x8d, 0xc0 }, .len = 2,
      .expected_rc = PNO_DEC_INVALID },

    { .name = "64 c6 with non-zero /digit invalid",
      .mode = PNO_DEC_MODE_64, .ip = 0xb000, .bytes = { 0xc6, 0xc8, 0x00 }, .len = 3,
      .expected_rc = PNO_DEC_INVALID },

    { .name = "32 40 (legacy inc) unsupported",
      .mode = PNO_DEC_MODE_32, .ip = 0x2000, .bytes = { 0x40, 0x90 }, .len = 2,
      .expected_rc = PNO_DEC_UNSUPPORTED },

    { .name = "64 f3 prefix unsupported",
      .mode = PNO_DEC_MODE_64, .ip = 0, .bytes = { 0xf3, 0x90 }, .len = 2,
      .expected_rc = PNO_DEC_UNSUPPORTED },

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

#endif /* PNO_DEC_TEST_CASES_H */
