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
} pno_op_t;

/* Static instruction form identifier. */
typedef uint16_t pno_form_t;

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
    PNO_FORM_COUNT,
};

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

/* Static meaning shared by all instances of one form. */
typedef struct pno_form_desc {
    pno_op_t op;
    uint8_t width;
    uint8_t op_count;
    pno_op_role_t role[4];
} pno_form_desc_t;

const pno_form_desc_t *pno_form_info(pno_form_t form);

/* Dynamic operand kind resolved from the current instruction encoding. */
typedef enum pno_opd_kind {
    PNO_OPD_NONE = 0,
    PNO_OPD_REG,
    PNO_OPD_MEM,
    PNO_OPD_IMM,
    PNO_OPD_REL,
} pno_opd_kind_t;

/* Dynamic memory addressing data for one instruction instance. */
typedef struct pno_mem {
    pno_reg_t base;
    pno_reg_t index;
    pno_reg_t segment;
    uint8_t addr_width; /* Effective address size: 16, 32, or 64 bits. */
    uint8_t scale;
    int64_t disp;
} pno_mem_t;

/* Dynamic value of one operand. Its interpretation is selected by kind. */
typedef struct pno_opd {
    pno_opd_kind_t kind;

    union {
        pno_reg_t reg;
        pno_mem_t mem;
        uint64_t imm;
        uint64_t rel;
    } value;
} pno_opd_t;

typedef struct pno_dec {
    const uint8_t *p;
    const uint8_t *end;

    uint64_t ip;

    pno_dec_mode_t mode;
    uint32_t flg;
} pno_dec_t;

/* Reusable dynamic instance output shared by Decode and Lift. */
typedef struct pno_ins {
    uint64_t ip;
    uint8_t len;
    pno_cc_t cc;
    uint8_t lock;        /* F0 seen */
    pno_dec_mode_t code_size; /* Code bitness when decoded: 16/32/64. */

    pno_form_t form;
    pno_opd_t opd[4];
} pno_ins_t;

/*
 * Initialize a decoder cursor; does not decode an instruction.
 * Returns true on success; false if d or buf is NULL, in which case
 * *d is left unmodified. sz == 0 is valid: the next pno_dec_decode()
 * then returns PNO_DEC_END.
 */
bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, pno_dec_mode_t mode);

/* Decode one instruction; returns 1..15 on success, non-positive on failure. */
int pno_dec_decode(pno_dec_t *d, pno_ins_t *out);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* PNO_DEC_H */
