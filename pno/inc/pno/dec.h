#ifndef PNO_DEC_H
#define PNO_DEC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Semantic family. Encoding-specific details belong to pno_form_t. */
typedef enum pno_op {
    PNO_OP_INVALID = 0,
    PNO_OP_NOP,
    PNO_OP_INT3,
    PNO_OP_RET,
    PNO_OP_JMP,
    PNO_OP_JCC,
    PNO_OP_CALL,
    PNO_OP_PUSH,
    PNO_OP_POP,
    PNO_OP_ADD,
    PNO_OP_SUB,
    PNO_OP_MOV,
    PNO_OP_OR,
    PNO_OP_ADC,
    PNO_OP_SBB,
    PNO_OP_AND,
    PNO_OP_XOR,
    PNO_OP_CMP,
    PNO_OP_LEA,
    PNO_OP_TEST,
    PNO_OP_ENDBR,
    PNO_OP_LEAVE,
    PNO_OP_MOVZX,
    PNO_OP_MOVSX,
    PNO_OP_MOVSXD,
    PNO_OP_INC,
    PNO_OP_DEC,
    PNO_OP_ROL,
    PNO_OP_ROR,
    PNO_OP_RCL,
    PNO_OP_RCR,
    PNO_OP_SHL,
    PNO_OP_SHR,
    PNO_OP_SAR,
    PNO_OP_NOT,
    PNO_OP_NEG,
    PNO_OP_MUL,
    PNO_OP_IMUL,
    PNO_OP_DIV,
    PNO_OP_IDIV,
    PNO_OP_BSF,
    PNO_OP_BSR,
    PNO_OP_XCHG,
    PNO_OP_CMPXCHG,
    PNO_OP_CMOV,
    PNO_OP_SETCC,
    PNO_OP_SIGNEXT,
    PNO_OP_BSWAP,
    PNO_OP_BT,
    PNO_OP_BTS,
    PNO_OP_BTR,
    PNO_OP_BTC,
    PNO_OP_SHLD,
    PNO_OP_SHRD,
    PNO_OP_XADD,
    PNO_OP_TZCNT,
    PNO_OP_LZCNT,
    PNO_OP_SYSCALL,
    PNO_OP_SYSENTER,
    PNO_OP_SYSEXIT,
    PNO_OP_UD2,
    PNO_OP_MOVBE,
    PNO_OP_JCXZ,
    PNO_OP_ANDN,
    PNO_OP_BEXTR,
    PNO_OP_BLSI,
    PNO_OP_BLSMSK,
    PNO_OP_BLSR,
    PNO_OP_BZHI,
    PNO_OP_MULX,
    PNO_OP_PDEP,
    PNO_OP_PEXT,
    PNO_OP_RORX,
    PNO_OP_SARX,
    PNO_OP_SHLX,
    PNO_OP_SHRX,
    PNO_OP_PAUSE,
    PNO_OP_LES,
    PNO_OP_LDS,
    PNO_OP_XABORT,
    PNO_OP_XBEGIN,
    PNO_OP_CPUID,
    PNO_OP_RDRAND,
    PNO_OP_RDSEED,

    /*
     * Vector/SIMD semantic families, one per instruction mnemonic. The names
     * live in vec_ops.def, generated from the Intel SDM instruction list;
     * vec_tab.def maps the opcodes that reach them.
     */
#define PNO_OP(name) PNO_OP_##name,
#include "pno/vec_ops.def"
#undef PNO_OP
} pno_op_t;

/* Static instruction form identifier. */
typedef uint16_t pno_form_t;

#define PNO_SHIFT_FORM_SET(name) \
    PNO_FORM_##name##_RM8_1, PNO_FORM_##name##_RM16_1, PNO_FORM_##name##_RM32_1, PNO_FORM_##name##_RM64_1, \
    PNO_FORM_##name##_RM8_CL, PNO_FORM_##name##_RM16_CL, PNO_FORM_##name##_RM32_CL, PNO_FORM_##name##_RM64_CL, \
    PNO_FORM_##name##_RM8_IMM8, PNO_FORM_##name##_RM16_IMM8, PNO_FORM_##name##_RM32_IMM8, PNO_FORM_##name##_RM64_IMM8

#define PNO_GRP3_FORM_SET(name) \
    PNO_FORM_##name##_RM8, PNO_FORM_##name##_RM16, PNO_FORM_##name##_RM32, PNO_FORM_##name##_RM64
enum {
    PNO_FORM_INVALID = 0,
    PNO_FORM_NOP,
    PNO_FORM_INT3,
    PNO_FORM_RET,
    PNO_FORM_RET_IMM16,
    PNO_FORM_JMP_REL8,
    PNO_FORM_JMP_REL16,
    PNO_FORM_JMP_REL32,
    PNO_FORM_JCC_REL8,
    PNO_FORM_JCC_REL16,
    PNO_FORM_JCC_REL32,
    PNO_FORM_CALL_REL16,
    PNO_FORM_CALL_REL32,
    PNO_FORM_PUSH_R16,
    PNO_FORM_PUSH_R32,
    PNO_FORM_PUSH_R64,
    PNO_FORM_POP_R16,
    PNO_FORM_POP_R32,
    PNO_FORM_POP_R64,
    PNO_FORM_MOV_R16_IMM16,
    PNO_FORM_MOV_R32_IMM32,
    PNO_FORM_ADD_AX_IMM16,
    PNO_FORM_ADD_EAX_IMM32,
    PNO_FORM_SUB_AX_IMM16,
    PNO_FORM_SUB_EAX_IMM32,
    PNO_FORM_CMP_AX_IMM16,
    PNO_FORM_CMP_EAX_IMM32,

    /* 16-bit variants for existing ALU forms. */
    PNO_FORM_ADD_RM16_R16,
    PNO_FORM_ADD_R16_RM16,
    PNO_FORM_OR_RM16_R16,
    PNO_FORM_OR_R16_RM16,
    PNO_FORM_ADC_RM16_R16,
    PNO_FORM_ADC_R16_RM16,
    PNO_FORM_SBB_RM16_R16,
    PNO_FORM_SBB_R16_RM16,
    PNO_FORM_AND_RM16_R16,
    PNO_FORM_AND_R16_RM16,
    PNO_FORM_SUB_RM16_R16,
    PNO_FORM_SUB_R16_RM16,
    PNO_FORM_XOR_RM16_R16,
    PNO_FORM_XOR_R16_RM16,
    PNO_FORM_CMP_RM16_R16,
    PNO_FORM_CMP_R16_RM16,

    /* Group 81 / 83 / 80: rm,imm16/32 / rm,imm8 (sign-extended). */
    PNO_FORM_ADD_RM16_IMM16,
    PNO_FORM_ADD_RM16_IMM8,
    PNO_FORM_OR_RM16_IMM16,
    PNO_FORM_OR_RM16_IMM8,
    PNO_FORM_ADC_RM16_IMM16,
    PNO_FORM_ADC_RM16_IMM8,
    PNO_FORM_SBB_RM16_IMM16,
    PNO_FORM_SBB_RM16_IMM8,
    PNO_FORM_AND_RM16_IMM16,
    PNO_FORM_AND_RM16_IMM8,
    PNO_FORM_SUB_RM16_IMM16,
    PNO_FORM_SUB_RM16_IMM8,
    PNO_FORM_XOR_RM16_IMM16,
    PNO_FORM_XOR_RM16_IMM8,
    PNO_FORM_CMP_RM16_IMM16,
    PNO_FORM_CMP_RM16_IMM8,

    /* MOV r/m forms. */
    PNO_FORM_MOV_RM16_R16,
    PNO_FORM_MOV_R16_RM16,
    PNO_FORM_MOV_RM16_IMM16,

    /* LEA r, m. */
    PNO_FORM_LEA_R16_M,

    /* ALU rm,r / r,rm rows; 32-bit default, REX.W promotes to 64-bit. */
    PNO_FORM_ADD_RM32_R32,
    PNO_FORM_ADD_RM64_R64,
    PNO_FORM_ADD_R32_RM32,
    PNO_FORM_ADD_R64_RM64,
    PNO_FORM_OR_RM32_R32,
    PNO_FORM_OR_RM64_R64,
    PNO_FORM_OR_R32_RM32,
    PNO_FORM_OR_R64_RM64,
    PNO_FORM_ADC_RM32_R32,
    PNO_FORM_ADC_RM64_R64,
    PNO_FORM_ADC_R32_RM32,
    PNO_FORM_ADC_R64_RM64,
    PNO_FORM_SBB_RM32_R32,
    PNO_FORM_SBB_RM64_R64,
    PNO_FORM_SBB_R32_RM32,
    PNO_FORM_SBB_R64_RM64,
    PNO_FORM_AND_RM32_R32,
    PNO_FORM_AND_RM64_R64,
    PNO_FORM_AND_R32_RM32,
    PNO_FORM_AND_R64_RM64,
    PNO_FORM_SUB_RM32_R32,
    PNO_FORM_SUB_RM64_R64,
    PNO_FORM_SUB_R32_RM32,
    PNO_FORM_SUB_R64_RM64,
    PNO_FORM_XOR_RM32_R32,
    PNO_FORM_XOR_RM64_R64,
    PNO_FORM_XOR_R32_RM32,
    PNO_FORM_XOR_R64_RM64,
    PNO_FORM_CMP_RM32_R32,
    PNO_FORM_CMP_RM64_R64,
    PNO_FORM_CMP_R32_RM32,
    PNO_FORM_CMP_R64_RM64,

    /* Group 81 / 83 / 80: rm,imm32 / rm,imm8 (sign-extended) / rm8,imm8. */
    PNO_FORM_ADD_RM32_IMM32,
    PNO_FORM_ADD_RM64_IMM32,
    PNO_FORM_ADD_RM32_IMM8,
    PNO_FORM_ADD_RM64_IMM8,
    PNO_FORM_ADD_RM8_IMM8,
    PNO_FORM_OR_RM32_IMM32,
    PNO_FORM_OR_RM64_IMM32,
    PNO_FORM_OR_RM32_IMM8,
    PNO_FORM_OR_RM64_IMM8,
    PNO_FORM_OR_RM8_IMM8,
    PNO_FORM_ADC_RM32_IMM32,
    PNO_FORM_ADC_RM64_IMM32,
    PNO_FORM_ADC_RM32_IMM8,
    PNO_FORM_ADC_RM64_IMM8,
    PNO_FORM_ADC_RM8_IMM8,
    PNO_FORM_SBB_RM32_IMM32,
    PNO_FORM_SBB_RM64_IMM32,
    PNO_FORM_SBB_RM32_IMM8,
    PNO_FORM_SBB_RM64_IMM8,
    PNO_FORM_SBB_RM8_IMM8,
    PNO_FORM_AND_RM32_IMM32,
    PNO_FORM_AND_RM64_IMM32,
    PNO_FORM_AND_RM32_IMM8,
    PNO_FORM_AND_RM64_IMM8,
    PNO_FORM_AND_RM8_IMM8,
    PNO_FORM_SUB_RM32_IMM32,
    PNO_FORM_SUB_RM64_IMM32,
    PNO_FORM_SUB_RM32_IMM8,
    PNO_FORM_SUB_RM64_IMM8,
    PNO_FORM_SUB_RM8_IMM8,
    PNO_FORM_XOR_RM32_IMM32,
    PNO_FORM_XOR_RM64_IMM32,
    PNO_FORM_XOR_RM32_IMM8,
    PNO_FORM_XOR_RM64_IMM8,
    PNO_FORM_XOR_RM8_IMM8,
    PNO_FORM_CMP_RM32_IMM32,
    PNO_FORM_CMP_RM64_IMM32,
    PNO_FORM_CMP_RM32_IMM8,
    PNO_FORM_CMP_RM64_IMM8,
    PNO_FORM_CMP_RM8_IMM8,

    /* MOV r/m forms. */
    PNO_FORM_MOV_RM8_R8,
    PNO_FORM_MOV_R8_RM8,
    PNO_FORM_MOV_RM32_R32,
    PNO_FORM_MOV_RM64_R64,
    PNO_FORM_MOV_R32_RM32,
    PNO_FORM_MOV_R64_RM64,
    PNO_FORM_MOV_RM8_IMM8,
    PNO_FORM_MOV_RM32_IMM32,
    PNO_FORM_MOV_RM64_IMM32,
    PNO_FORM_MOV_R64_IMM64,

    /* LEA r, m. */
    PNO_FORM_LEA_R32_M,
    PNO_FORM_LEA_R64_M,

    /* Accumulator immediate with REX.W (sign-extended imm32). */
    PNO_FORM_ADD_RAX_IMM64,
    PNO_FORM_SUB_RAX_IMM64,
    PNO_FORM_CMP_RAX_IMM64,

    /* TEST forms. */
    PNO_FORM_TEST_RM8_R8,
    PNO_FORM_TEST_RM16_R16,
    PNO_FORM_TEST_RM32_R32,
    PNO_FORM_TEST_RM64_R64,
    PNO_FORM_TEST_AL_IMM8,
    PNO_FORM_TEST_AX_IMM16,
    PNO_FORM_TEST_EAX_IMM32,
    PNO_FORM_TEST_RAX_IMM64,
    PNO_FORM_TEST_RM8_IMM8,
    PNO_FORM_TEST_RM16_IMM16,
    PNO_FORM_TEST_RM32_IMM32,
    PNO_FORM_TEST_RM64_IMM32,

    /* Multi-byte NOP (0F 1F /0) forms. */
    PNO_FORM_NOP_RM16,
    PNO_FORM_NOP_RM32,
    PNO_FORM_NOP_RM64,

    /* CET ENDBR forms. */
    PNO_FORM_ENDBR64,
    PNO_FORM_ENDBR32,

    /* LEAVE forms. */
    PNO_FORM_LEAVE16,
    PNO_FORM_LEAVE32,
    PNO_FORM_LEAVE64,

    /* MOVZX forms. */
    PNO_FORM_MOVZX_R16_RM8,
    PNO_FORM_MOVZX_R32_RM8,
    PNO_FORM_MOVZX_R64_RM8,
    PNO_FORM_MOVZX_R16_RM16,
    PNO_FORM_MOVZX_R32_RM16,
    PNO_FORM_MOVZX_R64_RM16,

    /* MOVSX forms. */
    PNO_FORM_MOVSX_R16_RM8,
    PNO_FORM_MOVSX_R32_RM8,
    PNO_FORM_MOVSX_R64_RM8,
    PNO_FORM_MOVSX_R16_RM16,
    PNO_FORM_MOVSX_R32_RM16,
    PNO_FORM_MOVSX_R64_RM16,

    /* MOVSXD forms. */
    PNO_FORM_MOVSXD_R16_RM16,
    PNO_FORM_MOVSXD_R32_RM32,
    PNO_FORM_MOVSXD_R64_RM32,

    /* INC / DEC forms (Group 4 and Group 5). */
    PNO_FORM_INC_RM8,
    PNO_FORM_INC_RM16,
    PNO_FORM_INC_RM32,
    PNO_FORM_INC_RM64,
    PNO_FORM_DEC_RM8,
    PNO_FORM_DEC_RM16,
    PNO_FORM_DEC_RM32,
    PNO_FORM_DEC_RM64,

    /* Indirect CALL / JMP forms (Group 5). */
    PNO_FORM_CALL_RM16,
    PNO_FORM_CALL_RM32,
    PNO_FORM_CALL_RM64,
    PNO_FORM_JMP_RM16,
    PNO_FORM_JMP_RM32,
    PNO_FORM_JMP_RM64,

    /* PUSH rm forms (Group 5). */
    PNO_FORM_PUSH_RM16,
    PNO_FORM_PUSH_RM32,
    PNO_FORM_PUSH_RM64,
    PNO_SHIFT_FORM_SET(ROL),
    PNO_SHIFT_FORM_SET(ROR),
    PNO_SHIFT_FORM_SET(RCL),
    PNO_SHIFT_FORM_SET(RCR),
    PNO_SHIFT_FORM_SET(SHL),
    PNO_SHIFT_FORM_SET(SHR),
    PNO_SHIFT_FORM_SET(SAR),

    PNO_GRP3_FORM_SET(NOT),
    PNO_GRP3_FORM_SET(NEG),
    PNO_GRP3_FORM_SET(MUL),
    PNO_GRP3_FORM_SET(IMUL),
    PNO_GRP3_FORM_SET(DIV),
    PNO_GRP3_FORM_SET(IDIV),

    PNO_FORM_BSF_R16_RM16,
    PNO_FORM_BSF_R32_RM32,
    PNO_FORM_BSF_R64_RM64,
    PNO_FORM_BSR_R16_RM16,
    PNO_FORM_BSR_R32_RM32,
    PNO_FORM_BSR_R64_RM64,
    PNO_FORM_ADD_RM8_R8,
    PNO_FORM_ADD_R8_RM8,
    PNO_FORM_OR_RM8_R8,
    PNO_FORM_OR_R8_RM8,
    PNO_FORM_ADC_RM8_R8,
    PNO_FORM_ADC_R8_RM8,
    PNO_FORM_SBB_RM8_R8,
    PNO_FORM_SBB_R8_RM8,
    PNO_FORM_AND_RM8_R8,
    PNO_FORM_AND_R8_RM8,
    PNO_FORM_SUB_RM8_R8,
    PNO_FORM_SUB_R8_RM8,
    PNO_FORM_XOR_RM8_R8,
    PNO_FORM_XOR_R8_RM8,
    PNO_FORM_CMP_RM8_R8,
    PNO_FORM_CMP_R8_RM8,

    PNO_FORM_XCHG_RM8_R8,
    PNO_FORM_XCHG_RM16_R16,
    PNO_FORM_XCHG_RM32_R32,
    PNO_FORM_XCHG_RM64_R64,

    PNO_FORM_IMUL_R16_RM16,
    PNO_FORM_IMUL_R32_RM32,
    PNO_FORM_IMUL_R64_RM64,
    PNO_FORM_IMUL_R16_RM16_IMM16,
    PNO_FORM_IMUL_R32_RM32_IMM32,
    PNO_FORM_IMUL_R64_RM64_IMM32,
    PNO_FORM_IMUL_R16_RM16_IMM8,
    PNO_FORM_IMUL_R32_RM32_IMM8,
    PNO_FORM_IMUL_R64_RM64_IMM8,

    PNO_FORM_CMPXCHG_RM8_R8,
    PNO_FORM_CMPXCHG_RM16_R16,
    PNO_FORM_CMPXCHG_RM32_R32,
    PNO_FORM_CMPXCHG_RM64_R64,

    PNO_FORM_CMOV_R16_RM16,
    PNO_FORM_CMOV_R32_RM32,
    PNO_FORM_CMOV_R64_RM64,
    PNO_FORM_SETCC_RM8,
    PNO_FORM_ADD_AL_IMM8,
    PNO_FORM_OR_AL_IMM8,
    PNO_FORM_ADC_AL_IMM8,
    PNO_FORM_SBB_AL_IMM8,
    PNO_FORM_AND_AL_IMM8,
    PNO_FORM_SUB_AL_IMM8,
    PNO_FORM_XOR_AL_IMM8,
    PNO_FORM_CMP_AL_IMM8,
    PNO_FORM_OR_AX_IMM16,
    PNO_FORM_ADC_AX_IMM16,
    PNO_FORM_SBB_AX_IMM16,
    PNO_FORM_AND_AX_IMM16,
    PNO_FORM_XOR_AX_IMM16,
    PNO_FORM_OR_EAX_IMM32,
    PNO_FORM_OR_RAX_IMM64,
    PNO_FORM_ADC_EAX_IMM32,
    PNO_FORM_ADC_RAX_IMM64,
    PNO_FORM_SBB_EAX_IMM32,
    PNO_FORM_SBB_RAX_IMM64,
    PNO_FORM_AND_EAX_IMM32,
    PNO_FORM_AND_RAX_IMM64,
    PNO_FORM_XOR_EAX_IMM32,
    PNO_FORM_XOR_RAX_IMM64,
    PNO_FORM_PUSH_IMM8_16,
    PNO_FORM_PUSH_IMM8_32,
    PNO_FORM_PUSH_IMM8_64,
    PNO_FORM_PUSH_IMM16,
    PNO_FORM_PUSH_IMM32,
    PNO_FORM_PUSH_IMM64,
    PNO_FORM_XCHG_RAX_R16,
    PNO_FORM_XCHG_RAX_R32,
    PNO_FORM_XCHG_RAX_R64,
    PNO_FORM_CBW,
    PNO_FORM_CWDE,
    PNO_FORM_CDQE,
    PNO_FORM_CWD,
    PNO_FORM_CDQ,
    PNO_FORM_CQO,
    PNO_FORM_BSWAP_R16,
    PNO_FORM_BSWAP_R32,
    PNO_FORM_BSWAP_R64,
    PNO_FORM_BT_R16_R16,
    PNO_FORM_BT_R32_R32,
    PNO_FORM_BT_R64_R64,
    PNO_FORM_BTS_R16_R16,
    PNO_FORM_BTS_R32_R32,
    PNO_FORM_BTS_R64_R64,
    PNO_FORM_BTR_R16_R16,
    PNO_FORM_BTR_R32_R32,
    PNO_FORM_BTR_R64_R64,
    PNO_FORM_BTC_R16_R16,
    PNO_FORM_BTC_R32_R32,
    PNO_FORM_BTC_R64_R64,
    PNO_FORM_BT_RM16_IMM8,
    PNO_FORM_BT_RM32_IMM8,
    PNO_FORM_BT_RM64_IMM8,
    PNO_FORM_BTS_RM16_IMM8,
    PNO_FORM_BTS_RM32_IMM8,
    PNO_FORM_BTS_RM64_IMM8,
    PNO_FORM_BTR_RM16_IMM8,
    PNO_FORM_BTR_RM32_IMM8,
    PNO_FORM_BTR_RM64_IMM8,
    PNO_FORM_BTC_RM16_IMM8,
    PNO_FORM_BTC_RM32_IMM8,
    PNO_FORM_BTC_RM64_IMM8,
    PNO_FORM_SHLD_RM16_R16_CL,
    PNO_FORM_SHLD_RM32_R32_CL,
    PNO_FORM_SHLD_RM64_R64_CL,
    PNO_FORM_SHLD_RM16_R16_IMM8,
    PNO_FORM_SHLD_RM32_R32_IMM8,
    PNO_FORM_SHLD_RM64_R64_IMM8,
    PNO_FORM_SHRD_RM16_R16_CL,
    PNO_FORM_SHRD_RM32_R32_CL,
    PNO_FORM_SHRD_RM64_R64_CL,
    PNO_FORM_SHRD_RM16_R16_IMM8,
    PNO_FORM_SHRD_RM32_R32_IMM8,
    PNO_FORM_SHRD_RM64_R64_IMM8,
    PNO_FORM_XADD_RM8_R8,
    PNO_FORM_XADD_RM16_R16,
    PNO_FORM_XADD_RM32_R32,
    PNO_FORM_XADD_RM64_R64,
    PNO_FORM_TZCNT_R16_RM16,
    PNO_FORM_TZCNT_R32_RM32,
    PNO_FORM_TZCNT_R64_RM64,
    PNO_FORM_LZCNT_R16_RM16,
    PNO_FORM_LZCNT_R32_RM32,
    PNO_FORM_LZCNT_R64_RM64,
    PNO_FORM_SYSCALL,
    PNO_FORM_SYSENTER,
    PNO_FORM_SYSEXIT,
    PNO_FORM_UD2,
    PNO_FORM_MOVBE_R16_M16,
    PNO_FORM_MOVBE_R32_M32,
    PNO_FORM_MOVBE_R64_M64,
    PNO_FORM_MOVBE_M16_R16,
    PNO_FORM_MOVBE_M32_R32,
    PNO_FORM_MOVBE_M64_R64,
    PNO_FORM_JCXZ_REL8,
    PNO_FORM_JECXZ_REL8,
    PNO_FORM_JRCXZ_REL8,
    PNO_FORM_ANDN_R32_R32_RM32,
    PNO_FORM_ANDN_R64_R64_RM64,
    PNO_FORM_BEXTR_R32_RM32_R32,
    PNO_FORM_BEXTR_R64_RM64_R64,
    PNO_FORM_BLSI_R32_RM32,
    PNO_FORM_BLSI_R64_RM64,
    PNO_FORM_BLSMSK_R32_RM32,
    PNO_FORM_BLSMSK_R64_RM64,
    PNO_FORM_BLSR_R32_RM32,
    PNO_FORM_BLSR_R64_RM64,
    PNO_FORM_BZHI_R32_RM32_R32,
    PNO_FORM_BZHI_R64_RM64_R64,
    PNO_FORM_MULX_R32_R32_RM32,
    PNO_FORM_MULX_R64_R64_RM64,
    PNO_FORM_PDEP_R32_R32_RM32,
    PNO_FORM_PDEP_R64_R64_RM64,
    PNO_FORM_PEXT_R32_R32_RM32,
    PNO_FORM_PEXT_R64_R64_RM64,
    PNO_FORM_RORX_R32_RM32_IMM8,
    PNO_FORM_RORX_R64_RM64_IMM8,
    PNO_FORM_SARX_R32_RM32_R32,
    PNO_FORM_SARX_R64_RM64_R64,
    PNO_FORM_SHLX_R32_RM32_R32,
    PNO_FORM_SHLX_R64_RM64_R64,
    PNO_FORM_SHRX_R32_RM32_R32,
    PNO_FORM_SHRX_R64_RM64_R64,
    PNO_FORM_PAUSE,

    /* Vector/SIMD static forms; names in vec_forms.def. */
#define PNO_VFORM(name) PNO_FORM_VEC_##name,
#include "pno/vec_forms.def"
#undef PNO_VFORM
#define PNO_FORM_VEC_FIRST PNO_FORM_VEC_MOVDQA_RV_MV

    /* REX.W form of SYSEXIT in 64-bit code. */
    PNO_FORM_SYSEXIT64,
    PNO_FORM_MOV_R8_IMM8,
    PNO_FORM_INC_R16,
    PNO_FORM_INC_R32,
    PNO_FORM_DEC_R16,
    PNO_FORM_DEC_R32,
    PNO_FORM_LES_R16_M,
    PNO_FORM_LES_R32_M,
    PNO_FORM_LDS_R16_M,
    PNO_FORM_LDS_R32_M,
    PNO_FORM_XABORT_IMM8,
    PNO_FORM_XBEGIN_REL16,
    PNO_FORM_XBEGIN_REL32,
    PNO_FORM_CPUID,
    PNO_FORM_RDRAND_R16,
    PNO_FORM_RDRAND_R32,
    PNO_FORM_RDRAND_R64,
    PNO_FORM_RDSEED_R16,
    PNO_FORM_RDSEED_R32,
    PNO_FORM_RDSEED_R64,
    PNO_FORM_COUNT,
};

#undef PNO_SHIFT_FORM_SET
#undef PNO_GRP3_FORM_SET

/* Non-positive pno_dec_decode() results. */
typedef enum pno_dec_error {
    PNO_DEC_ERROR = 0,
    PNO_DEC_END = -1,
    PNO_DEC_TRUNCATED = -2,
    /* An encoding constraint of an implemented instruction was violated. */
    PNO_DEC_INVALID = -3,
    PNO_DEC_TOO_LONG = -4,
    /* The mode, prefix, or opcode is outside the implemented decoder subset. */
    PNO_DEC_UNSUPPORTED = -5,
} pno_dec_error_t;

/* Compact mode value; the named enumerators are its supported values. */
typedef uint8_t pno_dec_mode_t;

enum {
    PNO_DEC_MODE_16 = 16,
    PNO_DEC_MODE_32 = 32,
    PNO_DEC_MODE_64 = 64,
};

typedef uint16_t pno_reg_t;

enum {
    PNO_REG_RAX = 0,
    PNO_REG_RCX,
    PNO_REG_RDX,
    PNO_REG_RBX,
    PNO_REG_RSP,
    PNO_REG_RBP,
    PNO_REG_RSI,
    PNO_REG_RDI,
    PNO_REG_R8,
    PNO_REG_R9,
    PNO_REG_R10,
    PNO_REG_R11,
    PNO_REG_R12,
    PNO_REG_R13,
    PNO_REG_R14,
    PNO_REG_R15,

    /*
     * RIP as the base of RIP-relative memory operands (mod=00 rm=101).
     * After the decoder fixup, mem.disp holds the absolute target
     * (instruction end + disp32).
     */
    PNO_REG_RIP,

    /*
     * EIP as the base of IP-relative memory operands in 64-bit mode with a
     * 67 (address-size) prefix: (EIP + disp32) truncated to 32 bits.
     */
    PNO_REG_EIP,

    /* 8-bit low registers: regs 0-3, or any of 0-15 with a REX prefix. */
    PNO_REG_AL,
    PNO_REG_CL,
    PNO_REG_DL,
    PNO_REG_BL,
    PNO_REG_SPL,
    PNO_REG_BPL,
    PNO_REG_SIL,
    PNO_REG_DIL,
    PNO_REG_R8B,
    PNO_REG_R9B,
    PNO_REG_R10B,
    PNO_REG_R11B,
    PNO_REG_R12B,
    PNO_REG_R13B,
    PNO_REG_R14B,
    PNO_REG_R15B,

    /* 8-bit high registers: regs 4-7 without a REX prefix. */
    PNO_REG_AH,
    PNO_REG_CH,
    PNO_REG_DH,
    PNO_REG_BH,

    /* Segment registers (from segment-override prefixes). */
    PNO_REG_ES,
    PNO_REG_CS,
    PNO_REG_SS,
    PNO_REG_DS,
    PNO_REG_FS,
    PNO_REG_GS,

    /*
     * Vector, mask, MMX and x87 registers. A vector register is named for its
     * architectural slot; the operand width (128/256/512) is the form's width.
     * Names live in vec_regs.def.
     */
#define PNO_VREG(i, name) PNO_REG_##name,
#define PNO_KREG(i, name) PNO_REG_##name,
#define PNO_MMREG(i, name) PNO_REG_##name,
#define PNO_STREG(i, name) PNO_REG_##name,
#include "pno/vec_regs.def"
#undef PNO_VREG
#undef PNO_KREG
#undef PNO_MMREG
#undef PNO_STREG

    /* Absent base / index / segment in a memory operand. */
    PNO_REG_NONE = 0xff,
};

typedef uint8_t pno_cc_t;

enum {
    PNO_CC_O = 0,
    PNO_CC_NO,
    PNO_CC_B,
    PNO_CC_AE,
    PNO_CC_E,
    PNO_CC_NE,
    PNO_CC_BE,
    PNO_CC_A,
    PNO_CC_S,
    PNO_CC_NS,
    PNO_CC_P,
    PNO_CC_NP,
    PNO_CC_L,
    PNO_CC_GE,
    PNO_CC_LE,
    PNO_CC_G,
    PNO_CC_COUNT,
    PNO_CC_NONE = 0xff,
};

/* Static operand role described by a form descriptor. */
typedef enum pno_op_role {
    PNO_ROLE_NONE = 0,
    PNO_ROLE_RM,
    PNO_ROLE_REG,
    PNO_ROLE_MEM,
    PNO_ROLE_IMM,
    PNO_ROLE_REL,
} pno_op_role_t;

/* Intel CPUID feature class of one static form (dec_isa.def). */
typedef enum pno_isa_ext {
    PNO_ISA_BASE = 0,
    PNO_ISA_CMOV,
    PNO_ISA_MOVBE,
    PNO_ISA_BMI1,
    PNO_ISA_BMI2,
    PNO_ISA_LZCNT,
    /* Vector/FP extension classes, per the SDM CPUID feature flag. */
    PNO_ISA_MMX,
    PNO_ISA_SSE,
    PNO_ISA_SSE2,
    PNO_ISA_SSE3,
    PNO_ISA_SSSE3,
    PNO_ISA_SSE4_1,
    PNO_ISA_SSE4_2,
    PNO_ISA_AVX,
    PNO_ISA_AVX2,
    PNO_ISA_AVX512F,
    PNO_ISA_AVX512VL,
    PNO_ISA_AVX512BW,
    PNO_ISA_AVX512DQ,
    PNO_ISA_FPU,
    PNO_ISA_PKU,
    PNO_ISA_CET,
    PNO_ISA_FMA,
    PNO_ISA_FMA4,
    PNO_ISA_F16C,
    PNO_ISA_AES,
    PNO_ISA_PCLMULQDQ,
    PNO_ISA_GFNI,
    PNO_ISA_SHA,
    PNO_ISA_AVX512CD,
    PNO_ISA_AVX512VBMI,
    PNO_ISA_AVX512VBMI2,
    PNO_ISA_AVX512BITALG,
    PNO_ISA_AVX512VPOPCNTDQ,
    PNO_ISA_AVX512VNNI,
    PNO_ISA_AVX512IFMA,
    PNO_ISA_AVX512BF16,
    PNO_ISA_AVX_VNNI,
} pno_isa_ext_t;

/*
 * Where a vector form's operand comes from in the encoding. Scalar forms
 * leave vec_src[]/vec_cls[] zero and use role[] instead.
 */
typedef enum pno_op_src {
    PNO_SRC_NONE = 0,
    PNO_SRC_REG,  /* ModRM.reg */
    PNO_SRC_RM,   /* ModRM.rm: a register or a memory operand */
    PNO_SRC_VVVV, /* VEX/EVEX.vvvv, the non-destructive source */
    PNO_SRC_IMM,  /* immediate */
    PNO_SRC_REL,  /* branch displacement */
    PNO_SRC_OPC,  /* register encoded in the opcode byte (x87 ST(i)) */
    PNO_SRC_DISCARD, /* ModRM addressing is consumed but yields no operand */
    PNO_SRC_IS4,  /* register in high nibble of trailing /is4 byte */
} pno_op_src_t;

/* Register file an operand belongs to. */
typedef enum pno_op_cls {
    PNO_RC_NONE = 0,
    PNO_RC_VEC,  /* xmm/ymm/zmm; width from the form */
    PNO_RC_GPR,
    PNO_RC_MASK, /* k0-k7 */
    PNO_RC_MMX,  /* mm0-mm7 */
    PNO_RC_X87,  /* st0-st7 */
    PNO_RC_MEM,  /* memory only */
    PNO_RC_IMPL, /* implicit operand (string ops) */
    PNO_RC_IMM,  /* immediate */
} pno_op_cls_t;

/* Static meaning shared by all instances of one form. */
typedef struct pno_form_desc {
    pno_op_t op;
    uint8_t width; /* Scalar width; new mixed conversion forms use GPR width. */
    uint8_t op_count;
    pno_op_role_t role[4];
    pno_isa_ext_t isa_ext;

    /* Vector operand description; zero for scalar forms. */
    uint8_t vec_src[4];
    uint8_t vec_cls[4];
    uint8_t vec_flags;           /* ModRM, vector operand, and vector width flags. */
    uint8_t vec_mem_width;       /* Fixed memory element width in bytes, else 0. */
    uint8_t vec_broadcast_width; /* Fixed EVEX broadcast element width in bits. */

} pno_form_desc_t;

const pno_form_desc_t *pno_form_info(pno_form_t form);

/* pno_ins_t.mask value when the instruction carries no EVEX write-mask. */
#define PNO_MASK_NONE 0xffu

/* Dynamic operand kind resolved from the current instruction encoding. */
typedef enum pno_opd_kind {
    PNO_OPD_NONE = 0,
    PNO_OPD_REG,
    PNO_OPD_MEM,
    PNO_OPD_IMM,
    PNO_OPD_REL,
} pno_opd_kind_t;

/*
 * Dynamic memory addressing data decoded from one instruction instance.
 *
 * VSIB and EVEX memory broadcast are architecturally mutually exclusive in x86:
 *   - When vsib == 0: index is a GPR (or PNO_REG_NONE), vsib_width == 0,
 *     and broadcast / element_width describe any EVEX.b broadcast.
 *   - When vsib == 1: index is a vector register (PNO_REG_XMM0..XMM31),
 *     vsib_width is 128, 256, or 512 bits, and broadcast == element_width == 0.
 *
 * vsib and vsib_width occupy padding bytes before disp, keeping sizeof(pno_mem_t)
 * unchanged at 24 bytes and offsetof(pno_mem_t, disp) at 16.
 */
typedef struct pno_mem {
    pno_reg_t base;
    pno_reg_t index;
    pno_reg_t segment;
    uint8_t addr_width; /* Effective address size: 16, 32, or 64 bits. */
    uint8_t scale;
    uint16_t element_width; /* Broadcast element width in bits (0 when vsib==1). */
    uint8_t broadcast;      /* EVEX.b selects a memory broadcast (0 when vsib==1). */
    uint8_t vsib;           /* 1 when index is a vector register (VSIB). */
    uint16_t vsib_width;    /* VSIB index vector width in bits (128/256/512), else 0. */
    int64_t disp;
} pno_mem_t;

typedef struct pno_dec {
    const uint8_t *p;
    const uint8_t *end;

    uint64_t ip;

    pno_dec_mode_t mode;
    uint32_t flg;
} pno_dec_t;

/* Reusable 56-byte single-cache-line dynamic instance output shared by Decode and Lift. */
typedef struct pno_ins {
    /* Bytes 0..18: identical prefix to pno_view_t. */
    uint64_t ip;
    uint8_t len;
    pno_cc_t cc;
    uint8_t lock;             /* F0 seen */
    pno_dec_mode_t code_size; /* Code bitness when decoded: 16/32/64. */

    pno_form_t form;

    /* EVEX write-mask. PNO_MASK_NONE without one, else k0-k7 index. */
    uint8_t mask;
    uint8_t zero; /* EVEX {z}: merge (0) or zero (1) the masked lanes */

    /* Dynamic vector width: 0 for non-vector, otherwise 128/256/512 bits. */
    uint16_t vec_width;
    uint8_t evex_b; /* EVEX.b: broadcast or rounding/SAE encoding bit */

    /* Bytes 19..22: dynamic operand kinds (pno_opd_kind_t values). */
    uint8_t opd_kind[4];

    /*
     * Byte 23: bit-packed memory operand attributes (use pno_mem_flags_* helpers):
     *   bits 0..1: addr_width    (0=16, 1=32, 2=64)
     *   bits 2..3: scale         (0=1,  1=2,  2=4,  3=8)
     *   bits 4..5: mutually exclusive width field selected by bit 7 (vsib):
     *                when vsib==0: element_width (0=0, 1=16, 2=32, 3=64 bits)
     *                when vsib==1: vsib_width    (1=128, 2=256, 3=512 bits)
     *   bit  6:    broadcast     (0/1; architecturally 0 whenever vsib==1)
     *   bit  7:    vsib          (0/1; 1 = vector SIB index register)
     */
    uint8_t mem_flags;

    /* Bytes 24..31: per-operand register IDs (valid when opd_kind[i] == PNO_OPD_REG). */
    pno_reg_t reg[4];

    /* Bytes 32..39: memory registers and secondary immediate (dual-imm forms). */
    pno_reg_t mem_base;
    pno_reg_t mem_index;
    pno_reg_t mem_segment;
    uint16_t imm2;

    /* Bytes 40..47: memory displacement (absolute target for RIP/EIP-relative). */
    int64_t mem_disp;

    /* Bytes 48..55: primary immediate or branch target (PNO_OPD_IMM / PNO_OPD_REL). */
    uint64_t imm;
} pno_ins_t;

/*
 * Initialize a decoder cursor; does not decode an instruction.
 * Returns true on success; false if d or buf is NULL, in which case
 * *d is left unmodified. sz == 0 is valid: the next pno_dec_decode()
 * then returns PNO_DEC_END.
 */
bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, pno_dec_mode_t mode);

#if defined(__cplusplus)
#define PNO_RESTRICT __restrict__
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 199901L
#define PNO_RESTRICT restrict
#else
#define PNO_RESTRICT __restrict__
#endif

/* Lightweight instruction view for fast CFG probe, boundary sweep, and scanner. */
typedef struct pno_view {
    uint64_t ip;
    uint8_t len;
    pno_cc_t cc;
    uint8_t lock;
    pno_dec_mode_t code_size;
    pno_form_t form;
    uint8_t mask;
    uint8_t zero;
    uint16_t vec_width;
    uint8_t evex_b;
} pno_view_t;

#if defined(__cplusplus)
static_assert(sizeof(pno_ins_t) == 56, "pno_ins_t must be 56 bytes");
static_assert(alignof(pno_ins_t) == 8, "pno_ins_t must be 8-byte aligned");
static_assert(offsetof(pno_ins_t, mem_flags) == 23, "pno_ins_t.mem_flags must stay at byte 23");
static_assert(offsetof(pno_ins_t, vec_width) == offsetof(pno_view_t, vec_width),
              "pno_ins_t prefix must match pno_view_t");
static_assert(offsetof(pno_ins_t, evex_b) == offsetof(pno_view_t, evex_b),
              "pno_ins_t prefix must match pno_view_t");
static_assert(sizeof(pno_mem_t) == 24, "pno_mem_t must remain 24 bytes");
static_assert(offsetof(pno_mem_t, disp) == 16, "pno_mem_t.disp offset must remain 16");
#elif defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(pno_ins_t) == 56, "pno_ins_t must be 56 bytes");
_Static_assert(_Alignof(pno_ins_t) == 8, "pno_ins_t must be 8-byte aligned");
_Static_assert(offsetof(pno_ins_t, mem_flags) == 23, "pno_ins_t.mem_flags must stay at byte 23");
_Static_assert(offsetof(pno_ins_t, vec_width) == offsetof(pno_view_t, vec_width),
               "pno_ins_t prefix must match pno_view_t");
_Static_assert(offsetof(pno_ins_t, evex_b) == offsetof(pno_view_t, evex_b),
               "pno_ins_t prefix must match pno_view_t");
_Static_assert(sizeof(pno_mem_t) == 24, "pno_mem_t must remain 24 bytes");
_Static_assert(offsetof(pno_mem_t, disp) == 16, "pno_mem_t.disp offset must remain 16");
#endif

/* Bit-packing helpers for pno_ins_t.mem_flags. */
static inline uint8_t pno_mem_flags_pack(
    uint8_t addr_width, uint8_t scale, uint16_t element_width, uint8_t broadcast) {
    uint8_t aw = (uint8_t)((addr_width >> 5) & 3u);
    uint8_t sc = (uint8_t)(((scale >> 1) - (scale >> 3)) & 3u);
    uint8_t ew = (uint8_t)(((element_width >> 4) - (element_width >> 6)) & 3u);
    uint8_t bc = broadcast ? 1u : 0u;
    return (uint8_t)(aw | (sc << 2) | (ew << 4) | (bc << 6));
}

static inline uint8_t pno_mem_flags_addr_width(uint8_t flags) {
    return (uint8_t)(16u << (flags & 3u));
}

static inline uint8_t pno_mem_flags_scale(uint8_t flags) {
    return (uint8_t)(1u << ((flags >> 2) & 3u));
}

static inline uint16_t pno_mem_flags_element_width(uint8_t flags) {
    if (flags & 0x80u)
        return 0u;
    unsigned ew = (flags >> 4) & 3u;
    return ew ? (uint16_t)(8u << ew) : 0u;
}

static inline uint8_t pno_mem_flags_broadcast(uint8_t flags) {
    return (flags & 0x80u) ? 0u : (uint8_t)((flags >> 6) & 1u);
}

static inline uint8_t pno_mem_flags_vsib(uint8_t flags) {
    return (uint8_t)((flags >> 7) & 1u);
}

static inline uint16_t pno_mem_flags_vsib_width(uint8_t flags) {
    if (!(flags & 0x80u))
        return 0u;
    unsigned vw = (flags >> 4) & 3u;
    return vw ? (uint16_t)(64u << vw) : 0u;
}

static inline uint8_t pno_mem_flags_pack_vsib(
    uint8_t addr_width, uint8_t scale, uint16_t vsib_width) {
    uint8_t aw = (uint8_t)((addr_width >> 5) & 3u);
    uint8_t sc = (uint8_t)(((scale >> 1) - (scale >> 3)) & 3u);
    uint8_t vw = vsib_width == 512u ? 3u
        : (vsib_width == 256u ? 2u : (vsib_width == 128u ? 1u : 0u));
    return (uint8_t)(aw | (sc << 2) | (vw << 4) | 0x80u);
}

/* Inline operand accessors for the flat 56-byte pno_ins_t layout. */
static inline pno_opd_kind_t pno_ins_opd_kind(const pno_ins_t *ins, unsigned idx) {
    return idx < 4u ? (pno_opd_kind_t)ins->opd_kind[idx] : PNO_OPD_NONE;
}

static inline pno_reg_t pno_ins_opd_reg(const pno_ins_t *ins, unsigned idx) {
    return idx < 4u ? ins->reg[idx] : (pno_reg_t)PNO_REG_NONE;
}

static inline uint64_t pno_ins_opd_imm(const pno_ins_t *ins, unsigned idx) {
    if (idx >= 4u)
        return 0;
    for (unsigned i = 0; i < idx; i++) {
        if (ins->opd_kind[i] == PNO_OPD_IMM)
            return (uint64_t)ins->imm2;
    }
    return ins->imm;
}

static inline uint64_t pno_ins_opd_rel(const pno_ins_t *ins, unsigned idx) {
    return idx < 4u ? ins->imm : 0;
}

static inline pno_reg_t pno_ins_mem_base(const pno_ins_t *ins) {
    return ins->mem_base;
}

static inline pno_reg_t pno_ins_mem_index(const pno_ins_t *ins) {
    return ins->mem_index;
}

static inline pno_reg_t pno_ins_mem_segment(const pno_ins_t *ins) {
    return ins->mem_segment;
}

static inline int64_t pno_ins_mem_disp(const pno_ins_t *ins) {
    return ins->mem_disp;
}

static inline uint8_t pno_ins_mem_addr_width(const pno_ins_t *ins) {
    return pno_mem_flags_addr_width(ins->mem_flags);
}

static inline uint8_t pno_ins_mem_scale(const pno_ins_t *ins) {
    return pno_mem_flags_scale(ins->mem_flags);
}

static inline uint16_t pno_ins_mem_element_width(const pno_ins_t *ins) {
    return pno_mem_flags_element_width(ins->mem_flags);
}

static inline uint8_t pno_ins_mem_broadcast(const pno_ins_t *ins) {
    return pno_mem_flags_broadcast(ins->mem_flags);
}

static inline uint8_t pno_ins_mem_vsib(const pno_ins_t *ins) {
    return pno_mem_flags_vsib(ins->mem_flags);
}

static inline uint16_t pno_ins_mem_vsib_width(const pno_ins_t *ins) {
    return pno_mem_flags_vsib_width(ins->mem_flags);
}

static inline pno_mem_t pno_ins_mem(const pno_ins_t *ins) {
    pno_mem_t mem;
    mem.base = ins->mem_base;
    mem.index = ins->mem_index;
    mem.segment = ins->mem_segment;
    mem.addr_width = pno_mem_flags_addr_width(ins->mem_flags);
    mem.scale = pno_mem_flags_scale(ins->mem_flags);
    mem.element_width = pno_mem_flags_element_width(ins->mem_flags);
    mem.broadcast = pno_mem_flags_broadcast(ins->mem_flags);
    mem.vsib = pno_mem_flags_vsib(ins->mem_flags);
    mem.vsib_width = pno_mem_flags_vsib_width(ins->mem_flags);
    mem.disp = ins->mem_disp;
    return mem;
}

/* Decode one instruction; returns 1..15 on success, non-positive on failure. */
int pno_dec_decode(pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out);

/* Lightweight probe; returns 1..15 on success, non-positive on failure. */
int pno_dec_probe(pno_dec_t *PNO_RESTRICT d, pno_view_t *PNO_RESTRICT out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PNO_DEC_H */
