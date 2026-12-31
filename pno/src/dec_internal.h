#ifndef PNO_DEC_INTERNAL_H
#define PNO_DEC_INTERNAL_H

#include <pno/dec.h>

#include <stddef.h>
#include <stdint.h>
#include <string.h>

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
    uint8_t has_mem;
} pno_dec_tx_t;

static inline int pno_tx_read_u8(pno_dec_tx_t *tx, uint8_t *out) {
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (tx->cur >= tx->end)
        return PNO_DEC_TRUNCATED;
    *out = *tx->cur++;
    return 0;
}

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
    uint8_t vex;   /* 1 when a C4/C5 VEX prefix was decoded */
    uint8_t vex_map;   /* VEX: 1=0F, 2=0F38, 3=0F3A; EVEX 3-bit mmm: 1-3, 5-6=FP16 */
    uint8_t vex_pp;    /* 0 none, 1 66, 2 F3, 3 F2 */
    uint8_t vex_vvvv;  /* non-inverted vvvv register field, 0-31 */

    /*
     * VEX/EVEX fields that select the vector form. vex_l is the vector length
     * code: 0 = 128, 1 = 256, 2 = 512. evex_hi carries EVEX.R' (bit 0)
     * and EVEX.B' (bit 1), the high register bits for ModRM.reg/rm.
     */
    uint8_t vex_w;
    uint8_t vex_l;
    uint8_t evex;      /* 1 when a 62 EVEX prefix was decoded */
    uint8_t evex_aaa;  /* write-mask k0-k7 */
    uint8_t evex_z;    /* {z}: zero masked lanes */
    uint8_t evex_b;    /* broadcast / rounding control */
    uint8_t evex_hi;   /* bit0 = R', bit1 = B' */
} pno_pfx_t;

/* GPR number with one REX extension bit (B, X or R). */
static inline pno_reg_t pno_gpr(uint8_t rex_bit, uint8_t n) {
    return (pno_reg_t)(PNO_REG_RAX + n + (rex_bit ? 8 : 0));
}

static inline pno_reg_t pno_reg8(const pno_pfx_t *pfx, uint8_t n, uint8_t rex_bit) {
    if (pfx->rex)
        return (pno_reg_t)(PNO_REG_AL + n + (rex_bit ? 8 : 0));
    if (n < 4)
        return (pno_reg_t)(PNO_REG_AL + n);
    return (pno_reg_t)(PNO_REG_AH + (n - 4));
}

static inline uint8_t pno_operand_width(pno_dec_mode_t mode, const pno_pfx_t *pfx) {
    if (mode == PNO_DEC_MODE_64) {
        if (pfx->rex & PNO_REX_W)
            return 64;
        return pfx->opsz ? 16 : 32;
    }
    if (mode == PNO_DEC_MODE_32)
        return pfx->opsz ? 16 : 32;
    return pfx->opsz ? 32 : 16;
}

static inline uint8_t pno_stack_width(pno_dec_mode_t mode, const pno_pfx_t *pfx) {
    if (mode == PNO_DEC_MODE_64) {
        if (pfx->rex & PNO_REX_W)
            return 64;
        return pfx->opsz ? 16 : 64;
    }
    return pno_operand_width(mode, pfx);
}

static inline __attribute__((always_inline)) uint8_t pno_address_width(
    pno_dec_mode_t mode, const pno_pfx_t *pfx) {
    if (mode == PNO_DEC_MODE_64)
        return pfx->adrsz ? 32 : 64;
    if (mode == PNO_DEC_MODE_32)
        return pfx->adrsz ? 16 : 32;
    return pfx->adrsz ? 32 : 16;
}

/*
 * Normalize an immediate value to its operand width. The dynamic value is
 * always stored zero-extended within that width, so consumers can treat it
 * as an unsigned value of `width` bits.
 */
static inline uint64_t pno_imm_normalize(uint64_t value, uint8_t width) {
    if (width == 8)
        return (uint8_t)value;
    if (width == 16)
        return (uint16_t)value;
    if (width == 32)
        return (uint32_t)value;
    return value;
}

static inline uint64_t pno_wrap_ip(uint64_t ip, pno_dec_mode_t mode) {
    if (mode == PNO_DEC_MODE_64)
        return ip;
    if (mode == PNO_DEC_MODE_32)
        return (uint32_t)ip;
    return (uint16_t)ip;
}

static inline uint64_t pno_wrap_rel_ip(
    uint64_t ip, pno_dec_mode_t mode, uint8_t op_width) {
    if (mode == PNO_DEC_MODE_64)
        return ip;
    return op_width == 16 ? (uint16_t)ip : (uint32_t)ip;
}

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
    PNO_ENC_SYSTEM,
    PNO_ENC_MOVBE,
    PNO_ENC_JCXZ,
    PNO_ENC_MAP_0F38,
    PNO_ENC_VEX,
    PNO_ENC_REG_IMM8,    /* B0-B7: MOV byte register, imm8 */
    PNO_ENC_INC_DEC_REG, /* 40-4F: INC/DEC r16/r32 (16/32-bit mode) */
    PNO_ENC_LOAD_FAR_PTR /* C4/C5: LES/LDS r16/r32, m (16/32-bit mode) */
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
    PNO_OPCODE_INC_R_BASE = 0x40,
    PNO_OPCODE_DEC_R_BASE = 0x48,
    PNO_OPCODE_PUSH_R64_BASE = 0x50,
    PNO_OPCODE_POP_R64_BASE = 0x58,
    PNO_OPCODE_JCC_REL8_BASE = 0x70,
    PNO_OPCODE_NOP = 0x90,
    PNO_OPCODE_MOV_R8_IMM8_BASE = 0xB0,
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
    PNO_OPCODE_LES = 0xC4,
    PNO_OPCODE_LDS = 0xC5,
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
    PNO_OPCODE_JCXZ_REL8 = 0xE3,
    PNO_OPCODE_ESCAPE_0F38 = 0x38,
    PNO_OPCODE_ESCAPE_0F3A = 0x3A,
    PNO_OPCODE_MOVBE_R_M = 0xF0,
    PNO_OPCODE_MOVBE_M_R = 0xF1,
} pno_opcode_t;

/* Opcode maps and group tables are private implementation data. */
extern const pno_opcode_entry_t pno_map_onebyte[PNO_MAP_SIZE];
/*
 * Fused-decoder dispatch per one-byte opcode: 0 = not eligible, 1 = rm,r,
 * 2 = r,rm, 3 = fixed (no operand bytes). Generated with the opcode tables
 * from dec_opcodes.def so eligibility and operand order have one source.
 */
extern const uint8_t pno_simple_tab[PNO_MAP_SIZE];
extern const pno_opcode_entry_t pno_map_twobyte[PNO_MAP_SIZE];
extern const pno_opcode_entry_t pno_map_0f38[PNO_MAP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm8[PNO_GRP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm32[PNO_GRP_SIZE];
extern const pno_form_t pno_map_onebyte_16[PNO_MAP_SIZE];
extern const pno_form_t pno_grp1_imm16[PNO_GRP_SIZE];
extern const pno_form_t pno_grp1_imm8s16[PNO_GRP_SIZE];
extern const pno_opcode_entry_t pno_grp1_imm8s[PNO_GRP_SIZE];

/*
 * SIMD/vector dispatch. A compact encoding key selects one 256-entry table;
 * the table yields the static form, and the form's vec_src/vec_cls describe
 * how to build the operands. All three tables are generated from vec_*.def.
 */
#include <pno/vec_count.h>

enum {
    PNO_VEC_FAM_LEGACY = 0,
    PNO_VEC_FAM_VEX = 1,
    PNO_VEC_FAM_EVEX = 2,
};
enum {
    PNO_VEC_MAP_ONE = 0,
    PNO_VEC_MAP_0F = 1,
    PNO_VEC_MAP_0F38 = 2,
    PNO_VEC_MAP_0F3A = 3,
};
enum {
    PNO_VEC_HAS_MODRM = 1u,
    PNO_VEC_HAS_VEC = 2u,
    PNO_VEC_WIDTH_FIXED128 = 4u,
};

/* EVEX compressed disp8 tuple types (matches iced-x86 TupleType semantics). */
typedef enum pno_tuple_type {
    PNO_TT_NONE = 0,
    PNO_TT_N1,
    PNO_TT_N2,
    PNO_TT_N4,
    PNO_TT_N8,
    PNO_TT_N16,
    PNO_TT_N32,
    PNO_TT_N64,
    PNO_TT_FV,     /* vec_width / 8 */
    PNO_TT_HV,     /* vec_width / 16 */
    PNO_TT_QV,     /* vec_width / 32 */
    PNO_TT_OV,     /* vec_width / 64 */
    PNO_TT_FV_B2,  /* evex_b ? 2 : vec_width / 8 */
    PNO_TT_FV_B4,  /* evex_b ? 4 : vec_width / 8 */
    PNO_TT_FV_B8,  /* evex_b ? 8 : vec_width / 8 */
    PNO_TT_HV_B2,  /* evex_b ? 2 : vec_width / 16 */
    PNO_TT_HV_B4,  /* evex_b ? 4 : vec_width / 16 */
    PNO_TT_HV_B8,  /* evex_b ? 8 : vec_width / 16 */
    PNO_TT_MOVDDUP,/* vec_width == 128 ? 8 : vec_width / 8 */
} pno_tuple_type_t;

/* Per-form vector validation and addressing metadata flags. */
enum {
    PNO_VM_CAN_BCAST       = 1u << 0,  /* EVEX.b=1 valid with mod!=3 */
    PNO_VM_CAN_ER          = 1u << 1,  /* EVEX.b=1 valid with mod==3 (rounding) */
    PNO_VM_CAN_SAE         = 1u << 2,  /* EVEX.b=1 valid with mod==3 (SAE) */
    PNO_VM_CAN_MASK        = 1u << 3,  /* EVEX aaa!=0 valid */
    PNO_VM_CAN_ZERO        = 1u << 4,  /* EVEX z=1 valid */
    PNO_VM_REQ_MASK        = 1u << 5,  /* EVEX aaa==0 invalid (k1..k7 required) */
    PNO_VM_VVVV_ZERO       = 1u << 6,  /* VEX/EVEX vvvv[3:0] must be 0 */
    PNO_VM_MODE64          = 1u << 7,  /* Valid only in 64-bit mode */
    PNO_VM_MOD3_ONLY       = 1u << 8,  /* ModRM mod!=3 invalid */
    PNO_VM_VSIB            = 1u << 9,  /* Memory operand uses VSIB */
    PNO_VM_GATHER_NO_ALIAS = 1u << 10, /* Gather dest!=idx (and VEX mask!=dest/idx) */
    PNO_VM_NO_LOCK         = 1u << 11, /* Legacy LOCK prefix invalid */
    PNO_VM_ER_512          = 1u << 12, /* EVEX ER/SAE forces 512-bit width */
    PNO_VM_VSIB_HALF       = 1u << 13, /* VSIB index width = max(128, vec_width/2) */
    PNO_VM_NO_ZERO_MEM     = 1u << 14, /* EVEX z=1 invalid with mod!=3 (mem dest) */
    PNO_VM_MEM_ONLY        = 1u << 15, /* ModRM mod==3 invalid */
};

/* Allowed VEX/EVEX L values and vvvv mask flag in pno_vec_meta_t.l_mask. */
enum {
    PNO_LM_128       = 1u << 0,
    PNO_LM_256       = 1u << 1,
    PNO_LM_512       = 1u << 2,
    PNO_LM_LIG       = 1u << 3,
    PNO_LM_ALL       = 0x0fu,
    PNO_LM_VVVV_MASK = 1u << 4, /* VEX/EVEX vvvv encodes k0..k7 (vvvv >= 8 invalid) */
};

typedef struct pno_vec_meta {
    uint8_t tuple_type;
    uint8_t l_mask;
    uint16_t vflags;
} pno_vec_meta_t;

enum { PNO_VEC_FORM_COUNT = PNO_FORM_SYSEXIT64 - PNO_FORM_VEC_FIRST };
extern const pno_vec_meta_t pno_vec_meta[PNO_VEC_FORM_COUNT];

static inline const pno_vec_meta_t *pno_vec_meta_of(pno_form_t form) {
    return &pno_vec_meta[form - PNO_FORM_VEC_FIRST];
}

/* Dispatch-row hints in unused flag bits. They do not change the emitter
 * index or the common ModRM/vector-width flags. */
enum {
    PNO_VEC_DISPATCH_X87_REG = 1u << 27,
    PNO_VEC_DISPATCH_X87_EXCHANGE = 1u << 28,
    PNO_VEC_GROUP16_FLAG = 1u << 31,
};

/* Pack a family/map/pp/W (w in 0..1) key into the index of pno_vec_keyid[]. */
static inline unsigned pno_vec_key(
    unsigned fam, unsigned map, unsigned pp, unsigned w) {
    return ((fam * 4u + map) * 4u + pp) * 2u + w;
}

/* Out-of-line EVEX compressed disp8 scaling and broadcast flag helper. */
void pno_vec_scale_disp_evex(const pno_pfx_t *pfx, uint8_t mod, uint16_t form,
                             uint16_t vec_width, pno_ins_t *out);

/*
 * Bridge to the addressing helpers in dec.c. They stay `static inline` so the
 * fused path keeps its inlining; the vector decoder (dec_vec.c) reaches them
 * through these cold-path wrappers instead of forcing them extern.
 */
pno_reg_t pno_aux_gpr(uint8_t rex_bit, uint8_t n);
int pno_aux_modrm_mem(pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
                      uint8_t mod, uint8_t rm, uint8_t addr_width, pno_ins_t *out);

/* Mandatory-prefix index for a legacy encoding: 0 none, 1 66, 2 F3, 3 F2. */
static inline unsigned pno_vec_pp(const pno_pfx_t *pfx) {
    if (pfx->opsz)
        return 1;
    if (pfx->rep == 2)
        return 2;
    if (pfx->rep == 1)
        return 3;
    return 0;
}

/* VEX scalar forms (BMI1/BMI2), reached through the vector prefix path. */
int pno_aux_decode_vex(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                       uint8_t addr_width, uint8_t opcode, pno_ins_t *out);

/* Cold vector paths, out of line so the scalar dispatcher stays small.
 * On success the SIMD paths return a fully committed instruction (the
 * generated emitters write len/ip/lock/... themselves); the BMI fallback
 * inside pno_vec_prefix_path still needs the shared finish helper. */
void pno_finish_ins(pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_cc_t cc,
                    uint64_t start_ip, pno_dec_mode_t mode, pno_ins_t *out);
int pno_vec_try_legacy_0f(pno_dec_tx_t *tx, pno_dec_mode_t mode,
                          const pno_pfx_t *pfx, uint8_t opcode2,
                          uint64_t start_ip, pno_ins_t *out);
int pno_vec_try_legacy_0f_probe(pno_dec_tx_t *tx, pno_dec_mode_t mode,
                                const pno_pfx_t *pfx, uint8_t opcode2,
                                uint64_t start_ip, pno_view_t *out);
/* Only the existing bare C4/C5/62 full64 fallback calls this entry. */
int pno_vec_decode_bare64(pno_dec_tx_t *tx, uint64_t start_ip,
                          pno_dec_mode_t mode, pno_ins_t *out);
int pno_vec_probe_bare64(pno_dec_tx_t *tx, uint64_t start_ip,
                         pno_dec_mode_t mode, pno_view_t *out);
int pno_vec_prefix_path(pno_dec_tx_t *tx, pno_dec_mode_t mode,
                        const pno_pfx_t *pfx, uint8_t opcode,
                        uint64_t start_ip, pno_ins_t *out);

/* One-byte legacy rows in the generated vector tables. */
int pno_decode_vec_onebyte(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                           uint8_t opcode, uint64_t start_ip, pno_ins_t *out);

int pno_decode_vec(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                   unsigned fam, unsigned map, unsigned pp, unsigned w,
                   uint8_t opcode, uint64_t start_ip, pno_ins_t *out);
int pno_probe_vec(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                  unsigned fam, unsigned map, unsigned pp, unsigned w,
                  uint8_t opcode, uint64_t start_ip, pno_view_t *out);

extern const uint8_t pno_vec_keyid[PNO_VEC_KEY_PACKED];
/* Low 16 bits: form; high 16 bits: emitter+flags, or group+1 if form=0. */
extern const uint32_t pno_vec_tab[PNO_VEC_KEY_COUNT][PNO_MAP_SIZE];

/*
 * ModRM-selected rows: x87 (D8-DF) and the SSE group shifts pick the form
 * from ModRM.reg and from mod (register ST(i) versus a memory operand).
 */
#include <pno/vec_emit_count.h>
/* A selector-specific emitter: FLD/FSTP's form ids also describe m32/m64. */
enum { PNO_VEC_EMIT_X87_M80 = PNO_VEC_EMIT_COUNT + 1 };
_Static_assert(PNO_VEC_EMIT_X87_M80 <= 255, "emitter id must fit dispatch byte");
int pno_x87_m80(pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t ip,
                pno_ins_t *out, uint8_t modrm, uint64_t info);

extern const uint32_t pno_vec_groups16[PNO_VEC_GROUP16_COUNT][16];
extern const uint32_t pno_vec_groups72[PNO_VEC_GROUP72_COUNT][72];


extern const uint8_t pno_form_nops[PNO_FORM_COUNT];
extern const uint8_t pno_form_lockable[PNO_FORM_COUNT];
extern const pno_form_desc_t pno_form_descs[PNO_FORM_COUNT];
extern const uint16_t pno_fast_sse2_tab[256];

/* Keep the transactional copy, but produce whole blocks so its wide loads
 * can forward. memcpy preserves the existing eight-byte output alignment. */
_Static_assert(offsetof(pno_ins_t, ip) == 0 && offsetof(pno_ins_t, len) == 8
               && offsetof(pno_ins_t, cc) == 9 && offsetof(pno_ins_t, lock) == 10
               && offsetof(pno_ins_t, code_size) == 11 && offsetof(pno_ins_t, form) == 12
               && offsetof(pno_ins_t, mask) == 14 && offsetof(pno_ins_t, zero) == 15
               && offsetof(pno_ins_t, vec_width) == 16 && offsetof(pno_ins_t, evex_b) == 18
               && offsetof(pno_ins_t, opd_kind) == 19 && offsetof(pno_ins_t, mem_flags) == 23
               && offsetof(pno_ins_t, reg) == 24 && offsetof(pno_ins_t, mem_base) == 32
               && offsetof(pno_ins_t, mem_index) == 34 && offsetof(pno_ins_t, mem_segment) == 36
               && offsetof(pno_ins_t, imm2) == 38 && offsetof(pno_ins_t, mem_disp) == 40
               && offsetof(pno_ins_t, imm) == 48 && PNO_OPD_NONE == 0,
               "SSE block stores require the 56-byte flat instruction layout");
typedef uint64_t pno_sse_block_t __attribute__((vector_size(16)));
static inline void pno_sse_write_block(pno_ins_t *out, size_t offset,
                                       uint64_t lo, uint64_t hi) {
    pno_sse_block_t block = { lo, hi };
    memcpy((uint8_t *)out + offset, &block, sizeof(block));
}

static inline void pno_set_vec_attrs(void *dst, uint16_t width, uint8_t evex_b) {
    /* Write only bytes 16..18 so opd_kind[0] at byte 19 of pno_ins_t is preserved. */
    memcpy((uint8_t *)dst + offsetof(pno_ins_t, vec_width), &width, sizeof(width));
    ((uint8_t *)dst)[offsetof(pno_ins_t, evex_b)] = evex_b;
}

_Static_assert(offsetof(pno_ins_t, vec_width) == offsetof(pno_view_t, vec_width),
               "pno_view_t vector metadata must match pno_ins_t");

static inline pno_form_t pno_select_width_form(
    const pno_opcode_entry_t *entry, pno_form_t form16, uint8_t width) {
    if (width == 16)
        return form16;
    return width == 64 ? entry->form_w : entry->form;
}

static inline uint8_t pno_width_index(uint8_t width) {
    switch (width) {
    case 8: return 0;
    case 16: return 1;
    case 32: return 2;
    case 64: return 3;
    default: return 0xff;
    }
}

static inline pno_form_t pno_group2_form(uint8_t digit, uint8_t count_kind, uint8_t width) {
    static const pno_form_t base[8] = {
        PNO_FORM_ROL_RM8_1, PNO_FORM_ROR_RM8_1, PNO_FORM_RCL_RM8_1, PNO_FORM_RCR_RM8_1,
        PNO_FORM_SHL_RM8_1, PNO_FORM_SHR_RM8_1, PNO_FORM_SHL_RM8_1, PNO_FORM_SAR_RM8_1,
    };
    uint8_t width_index = pno_width_index(width);

    if (digit >= 8 || count_kind >= 3 || width_index == 0xff)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[digit] + count_kind * 4 + width_index);
}

static inline pno_form_t pno_group3_form(uint8_t digit, uint8_t width) {
    static const pno_form_t base[8] = {
        PNO_FORM_INVALID, PNO_FORM_INVALID, PNO_FORM_NOT_RM8, PNO_FORM_NEG_RM8,
        PNO_FORM_MUL_RM8, PNO_FORM_IMUL_RM8, PNO_FORM_DIV_RM8, PNO_FORM_IDIV_RM8,
    };
    uint8_t width_index = pno_width_index(width);

    if (digit < 2 || digit >= 8 || width_index == 0xff)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[digit] + width_index);
}

/* Cold and general decode paths implemented in dec_general.c. */
int pno_decode_general(pno_dec_tx_t *tx, uint64_t start_ip,
                       pno_dec_mode_t mode, pno_ins_t *out);
int pno_decode_f2_sd64(pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out);
int pno_probe_f2_sd64(pno_dec_tx_t *tx, uint64_t ip, pno_view_t *out);
int pno_decode_f3_0f64(pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out,
                       uint8_t rex, uint8_t opcode);
int pno_probe_f3_0f64(pno_dec_tx_t *tx, uint64_t ip, pno_view_t *out,
                      uint8_t rex, uint8_t opcode);
int pno_decode_legacy(pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out);

/* Operand count for a form, without the pno_form_info() bounds check. */
static inline unsigned pno_nops_of(pno_form_t form) {
    return form < PNO_FORM_COUNT ? pno_form_nops[form] : 0u;
}

#endif /* PNO_DEC_INTERNAL_H */
