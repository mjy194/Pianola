#ifndef PNO_DEC_INTERNAL_H
#define PNO_DEC_INTERNAL_H

#include <pno/dec.h>

#include <stddef.h>
#include <stdint.h>

#define PNO_MAX_INSN_LEN 15u
#define PNO_MAP_SIZE 256u
#define PNO_GRP_SIZE 8u

/* REX flag bits (low nibble of the 0x40-0x4F prefix byte). */
#define PNO_REX_B 0x01u
#define PNO_REX_X 0x02u
#define PNO_REX_R 0x04u
#define PNO_REX_W 0x08u

/* Prefix byte encodings, named once and used by pno_collect_pfx(). */
typedef enum pno_pfx_byte {
    PNO_PFX_LOCK = 0xF0,
    PNO_PFX_REPNE = 0xF2,
    PNO_PFX_REP = 0xF3,
    PNO_PFX_ES = 0x26,
    PNO_PFX_CS = 0x2E,
    PNO_PFX_SS = 0x36,
    PNO_PFX_DS = 0x3E,
    PNO_PFX_FS = 0x64,
    PNO_PFX_GS = 0x65,
    PNO_PFX_OPSZ = 0x66,
    PNO_PFX_ADRSZ = 0x67,
    PNO_PFX_REX_FIRST = 0x40,
    PNO_PFX_REX_LAST = 0x4F,
} pno_pfx_byte_t;

typedef struct pno_dec_tx {
    const uint8_t *cur;
    const uint8_t *start;
    const uint8_t *end;
} pno_dec_tx_t;

/*
 * Prefix state collected for one instruction. A REX byte is only kept
 * when it is the last prefix before the opcode; any later legacy
 * prefix clears it (SDM rule).
 */
typedef struct pno_pfx {
    pno_reg_t seg; /* PNO_REG_NONE without segment override */
    uint8_t lock;  /* F0 */
    uint8_t rep;   /* 0 none, 1 F2, 2 F3 */
    uint8_t opsz;  /* 66 */
    uint8_t adrsz; /* 67 */
    uint8_t rex;   /* 0 without a valid REX, else 0x40-0x4F */
} pno_pfx_t;

typedef enum pno_enc_kind {
    PNO_ENC_NONE = 0,
    PNO_ENC_FIXED,
    PNO_ENC_REL8,
    PNO_ENC_REL32,
    PNO_ENC_IMM16,
    PNO_ENC_IMM32_ACC,
    PNO_ENC_REG_IMM32,
    PNO_ENC_REG_ONLY,
    PNO_ENC_JCC_REL8,
    PNO_ENC_JCC_REL32,
    PNO_ENC_MAP_TWOBYTE,
    PNO_ENC_RM_R,        /* rm{32,64}, r */
    PNO_ENC_R_RM,        /* r, rm{32,64} */
    PNO_ENC_LEA,         /* r, m; mod=11 is invalid */
    PNO_ENC_RM8_R8,      /* rm8, r8 */
    PNO_ENC_R8_RM8,      /* r8, rm8 */
    PNO_ENC_GRP1_IMM8,   /* 80: /digit rm8, imm8 */
    PNO_ENC_GRP1_IMM32,  /* 81: /digit rm{32,64}, imm32 */
    PNO_ENC_GRP1_IMM8S,  /* 83: /digit rm{32,64}, imm8 sign-extended */
    PNO_ENC_MOV_RM_IMM8, /* C6 /0 rm8, imm8 */
    PNO_ENC_MOV_RM_IMM32, /* C7 /0 rm{32,64}, imm32 */
    PNO_ENC_IMM8_ACC,    /* A8: TEST AL, imm8 */
    PNO_ENC_TEST_RM_IMM8, /* F6 /0, /1: TEST rm8, imm8 */
    PNO_ENC_TEST_RM_IMM,  /* F7 /0, /1: TEST rm, imm */
    PNO_ENC_NOP_RM,      /* 0F 1F /0: NOP rm */
    PNO_ENC_ENDBR,       /* 0F 1E: ENDBR64/32 */
    PNO_ENC_LEAVE,       /* C9: LEAVE */
    PNO_ENC_EXT_RM8,     /* 0F B6 / 0F BE: MOVZX / MOVSX r, rm8 */
    PNO_ENC_EXT_RM16,    /* 0F B7 / 0F BF: MOVZX / MOVSX r, rm16 */
    PNO_ENC_MOVSXD,      /* 63: MOVSXD r, rm32 (64-bit mode) */
    PNO_ENC_GRP4,        /* FE: /0 INC rm8, /1 DEC rm8 */
    PNO_ENC_GRP5,        /* FF: INC/DEC/CALL/JMP/PUSH rm */
    PNO_ENC_GRP2_ONE,    /* C0/C1/D0/D1: rotate/shift by implicit one */
    PNO_ENC_GRP2_CL,     /* D2/D3: rotate/shift by CL */
    PNO_ENC_GRP2_IMM8,   /* C0/C1: rotate/shift by imm8 */
    PNO_ENC_BITSCAN,
    PNO_ENC_IMUL_R_RM,
    PNO_ENC_IMUL_R_RM_IMM32,
    PNO_ENC_IMUL_R_RM_IMM8,
    PNO_ENC_CMPXCHG,
    PNO_ENC_CMOVCC,
    PNO_ENC_SETCC,
    PNO_ENC_PUSH_IMM8,
    PNO_ENC_PUSH_IMM,
    PNO_ENC_XCHG_ACC,
    PNO_ENC_SIGNEXT,
    PNO_ENC_BSWAP,
    PNO_ENC_BIT_R_RM,
    PNO_ENC_BIT_RM_IMM8,
    PNO_ENC_DOUBLE_SHIFT_CL,
    PNO_ENC_DOUBLE_SHIFT_IMM8,
    PNO_ENC_XADD,
    PNO_ENC_SYSTEM
} pno_enc_kind_t;

/*
 * One opcode-map or group slot. form_w is selected when REX.W is set;
 * it equals form for kinds with a fixed width.
 */
typedef struct pno_opcode_entry {
    pno_form_t form;
    pno_form_t form_w;
    pno_enc_kind_t kind;
} pno_opcode_entry_t;

/* Numeric encodings used by the decoder and its table source. */
typedef enum pno_opcode {
    PNO_OPCODE_ADD_EAX_IMM32 = 0x05,
    PNO_OPCODE_ADD_RM_R = 0x01,
    PNO_OPCODE_ADD_R_RM = 0x03,
    PNO_OPCODE_OR_RM_R = 0x09,
    PNO_OPCODE_OR_R_RM = 0x0B,
    PNO_OPCODE_ADC_RM_R = 0x11,
    PNO_OPCODE_ADC_R_RM = 0x13,
    PNO_OPCODE_SBB_RM_R = 0x19,
    PNO_OPCODE_SBB_R_RM = 0x1B,
    PNO_OPCODE_AND_RM_R = 0x21,
    PNO_OPCODE_AND_R_RM = 0x23,
    PNO_OPCODE_SUB_RM_R = 0x29,
    PNO_OPCODE_SUB_R_RM = 0x2B,
    PNO_OPCODE_XOR_RM_R = 0x31,
    PNO_OPCODE_XOR_R_RM = 0x33,
    PNO_OPCODE_CMP_RM_R = 0x39,
    PNO_OPCODE_CMP_R_RM = 0x3B,
    PNO_OPCODE_PUSH_R64_BASE = 0x50,
    PNO_OPCODE_POP_R64_BASE = 0x58,
    PNO_OPCODE_JCC_REL8_BASE = 0x70,
    PNO_OPCODE_NOP = 0x90,
    PNO_OPCODE_MOV_R32_IMM32_BASE = 0xB8,
    PNO_OPCODE_GRP1_RM8_IMM8 = 0x80,
    PNO_OPCODE_GRP1_RM_IMM32 = 0x81,
    PNO_OPCODE_GRP1_RM_IMM8 = 0x83,
    PNO_OPCODE_MOV_RM8_R8 = 0x88,
    PNO_OPCODE_MOV_R8_RM8 = 0x8A,
    PNO_OPCODE_MOV_RM_R = 0x89,
    PNO_OPCODE_MOV_R_RM = 0x8B,
    PNO_OPCODE_LEA_R_M = 0x8D,
    PNO_OPCODE_MOV_RM_IMM8 = 0xC6,
    PNO_OPCODE_MOV_RM_IMM32 = 0xC7,
    PNO_OPCODE_RET_IMM16 = 0xC2,
    PNO_OPCODE_RET = 0xC3,
    PNO_OPCODE_INT3 = 0xCC,
    PNO_OPCODE_CALL_REL32 = 0xE8,
    PNO_OPCODE_JMP_REL32 = 0xE9,
    PNO_OPCODE_JMP_REL8 = 0xEB,
    PNO_OPCODE_ADD_AL_IMM8 = 0x04,
    PNO_OPCODE_OR_AL_IMM8 = 0x0C,
    PNO_OPCODE_ADC_AL_IMM8 = 0x14,
    PNO_OPCODE_SBB_AL_IMM8 = 0x1C,
    PNO_OPCODE_AND_AL_IMM8 = 0x24,
    PNO_OPCODE_SUB_AL_IMM8 = 0x2C,
    PNO_OPCODE_XOR_AL_IMM8 = 0x34,
    PNO_OPCODE_CMP_AL_IMM8 = 0x3C,
    PNO_OPCODE_OR_EAX_IMM32 = 0x0D,
    PNO_OPCODE_ADC_EAX_IMM32 = 0x15,
    PNO_OPCODE_SBB_EAX_IMM32 = 0x1D,
    PNO_OPCODE_AND_EAX_IMM32 = 0x25,
    PNO_OPCODE_XOR_EAX_IMM32 = 0x35,
    PNO_OPCODE_PUSH_IMM = 0x68,
    PNO_OPCODE_PUSH_IMM8 = 0x6A,
    PNO_OPCODE_XCHG_ACC_BASE = 0x90,
    PNO_OPCODE_SIGNEXT = 0x98,
    PNO_OPCODE_SIGNEXT_D = 0x99,
    PNO_OPCODE_SUB_EAX_IMM32 = 0x2D,
    PNO_OPCODE_CMP_EAX_IMM32 = 0x3D,
    PNO_OPCODE_JCC_REL32_BASE = 0x80,
    PNO_OPCODE_ESCAPE_0F = 0x0F,
    PNO_OPCODE_TEST_RM8_R8 = 0x84,
    PNO_OPCODE_TEST_RM_R = 0x85,
    PNO_OPCODE_TEST_AL_IMM8 = 0xA8,
    PNO_OPCODE_TEST_EAX_IMM32 = 0xA9,
    PNO_OPCODE_TEST_RM8_IMM8 = 0xF6,
    PNO_OPCODE_TEST_RM_IMM = 0xF7,
    PNO_OPCODE_ENDBR = 0x1E,
    PNO_OPCODE_NOP_RM = 0x1F,
    PNO_OPCODE_LEAVE = 0xC9,
    PNO_OPCODE_MOVSXD = 0x63,
    PNO_OPCODE_GRP4_RM8 = 0xFE,
    PNO_OPCODE_GRP5_RM = 0xFF,
    PNO_OPCODE_GRP2_RM8_IMM8 = 0xC0,
    PNO_OPCODE_GRP2_RM_IMM8 = 0xC1,
    PNO_OPCODE_GRP2_RM8_ONE = 0xD0,
    PNO_OPCODE_GRP2_RM_ONE = 0xD1,
    PNO_OPCODE_GRP2_RM8_CL = 0xD2,
    PNO_OPCODE_GRP2_RM_CL = 0xD3,
    PNO_OPCODE_BSF = 0xBC,
    PNO_OPCODE_BSR = 0xBD,
    PNO_OPCODE_MOVZX_RM8 = 0xB6,
    PNO_OPCODE_MOVZX_RM16 = 0xB7,
    PNO_OPCODE_MOVSX_RM8 = 0xBE,
    PNO_OPCODE_MOVSX_RM16 = 0xBF,
    PNO_OPCODE_IMUL_R_RM_IMM32 = 0x69,
    PNO_OPCODE_IMUL_R_RM_IMM8 = 0x6B,
    PNO_OPCODE_IMUL_R_RM = 0xAF,
    PNO_OPCODE_XCHG_RM8_R8 = 0x86,
    PNO_OPCODE_XCHG_RM_R = 0x87,
    PNO_OPCODE_CMOVCC_BASE = 0x40,
    PNO_OPCODE_CMPXCHG_RM8_R8 = 0xB0,
    PNO_OPCODE_CMPXCHG_RM_R = 0xB1,
    PNO_OPCODE_SETCC_BASE = 0x90,
    PNO_OPCODE_BSWAP_BASE = 0xC8,
    PNO_OPCODE_BT_R_RM = 0xA3,
    PNO_OPCODE_BTS_R_RM = 0xAB,
    PNO_OPCODE_BTR_R_RM = 0xB3,
    PNO_OPCODE_BTC_R_RM = 0xBB,
    PNO_OPCODE_BIT_IMM8 = 0xBA,
    PNO_OPCODE_SHLD_IMM8 = 0xA4,
    PNO_OPCODE_SHLD_CL = 0xA5,
    PNO_OPCODE_SHRD_IMM8 = 0xAC,
    PNO_OPCODE_SHRD_CL = 0xAD,
    PNO_OPCODE_XADD_RM8_R8 = 0xC0,
    PNO_OPCODE_XADD_RM_R = 0xC1,
    PNO_OPCODE_SYSCALL = 0x05,
    PNO_OPCODE_SYSENTER = 0x34,
    PNO_OPCODE_SYSEXIT = 0x35,
    PNO_OPCODE_UD2 = 0x0B,
} pno_opcode_t;

/* Opcode maps and group tables are private implementation data. */
extern const pno_opcode_entry_t pno_map_onebyte[PNO_MAP_SIZE];
extern const pno_opcode_entry_t pno_map_twobyte[PNO_MAP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm8[PNO_GRP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm32[PNO_GRP_SIZE];
extern const pno_form_t pno_map_onebyte_16[PNO_MAP_SIZE];
extern const pno_form_t pno_grp1_imm16[PNO_GRP_SIZE];
extern const pno_form_t pno_grp1_imm8s16[PNO_GRP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm8s[PNO_GRP_SIZE];

#endif /* PNO_DEC_INTERNAL_H */
