#include "dec_internal.h"
#include <string.h>

bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, pno_dec_mode_t mode) {
    const uint8_t *bytes;

    if (!d || !buf)
        return false;

    bytes = (const uint8_t *)buf;
    d->p = bytes;
    d->end = bytes + sz;
    d->ip = ip;
    d->mode = mode;
    d->flg = 0;
    return true;
}

static inline int pno_tx_need(const pno_dec_tx_t *tx, size_t n) {
    if ((size_t)(tx->cur - tx->start) + n > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < n)
        return PNO_DEC_TRUNCATED;
    return 0;
}


#include "dec_read.h"

#include "dec_prefix.h"

static pno_reg_t pno_reg8(const pno_pfx_t *pfx, uint8_t n, uint8_t rex_bit) {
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


/*
 * Normalize an immediate value to its operand width. The dynamic value is
 * always stored zero-extended within that width, so consumers can treat it
 * as an unsigned value of `width` bits.
 */
static uint64_t pno_imm_normalize(uint64_t value, uint8_t width) {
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

#include "dec_mem.h"

static inline int pno_probe_skip_mem(pno_dec_tx_t *tx, uint8_t mod, uint8_t rm) {
    const uint8_t *cur = tx->cur;
    const uint8_t *end = tx->end;
    int disp32 = 0;
    if (rm == 4) {
        if (cur >= end) return PNO_DEC_TRUNCATED;
        uint8_t sib = *cur++;
        if ((sib & 7) == 5 && mod == 0) disp32 = 1;
    } else if (rm == 5 && mod == 0) {
        disp32 = 1;
    }
    if (mod == 1) {
        if (cur >= end) return PNO_DEC_TRUNCATED;
        cur++;
    } else if (mod == 2 || disp32) {
        if ((size_t)(end - cur) < 4) return PNO_DEC_TRUNCATED;
        cur += 4;
    }
    tx->cur = cur;
    return 0;
}

/*
 * Resolve the r/m operand separately from the opcode's data width.  The
 * register case inlines at every call site; only the address decode is a
 * real call.
 */
static inline int pno_modrm_rm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t reg_width, uint8_t addr_width, pno_opd_t *opd) {
    if (mod == 3) {
        opd->kind = PNO_OPD_REG;
        opd->value.reg = reg_width == 8 ? pno_reg8(pfx, rm, pfx->rex & PNO_REX_B)
                                        : pno_gpr(pfx->rex & PNO_REX_B, rm);
        return 0;
    }
    return pno_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
}



/* Addressing wrappers for dec_vec.c; keep implementations with scalar decode. */
pno_reg_t pno_aux_gpr(uint8_t rex_bit, uint8_t n) { return pno_gpr(rex_bit, n); }
int pno_aux_modrm_rm(pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
                     uint8_t mod, uint8_t rm, uint8_t reg_width, uint8_t addr_width,
                     pno_opd_t *opd) {
    return pno_modrm_rm(tx, pfx, mode, mod, rm, reg_width, addr_width, opd);
}
int pno_aux_modrm_mem(pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
                      uint8_t mod, uint8_t rm, uint8_t addr_width, pno_opd_t *opd) {
    return pno_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
}
static int pno_decode_vex(pno_dec_tx_t *tx, pno_dec_mode_t mode,
                          const pno_pfx_t *pfx, uint8_t addr_width, uint8_t opcode,
                          pno_ins_t *out);

int pno_aux_decode_vex(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                       uint8_t addr_width, uint8_t opcode, pno_ins_t *out) {
    return pno_decode_vex(tx, mode, pfx, addr_width, opcode, out);
}

static int pno_decode_rel(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_form_t form, pno_enc_kind_t kind,
    uint8_t rel_width, pno_dec_mode_t mode, pno_ins_t *out) {
    int64_t disp;
    int rc;

    if (kind == PNO_ENC_REL8 || kind == PNO_ENC_JCC_REL8) {
        int8_t value;

        rc = pno_tx_read_i8(tx, &value);
        if (rc)
            return rc;
        disp = value;
    } else if (rel_width == 16) {
        int16_t value;

        rc = pno_tx_read_i16(tx, &value);
        if (rc)
            return rc;
        disp = value;
    } else {
        int32_t value;

        rc = pno_tx_read_i32(tx, &value);
        if (rc)
            return rc;
        disp = value;
    }

    out->form = form;
    out->len = (uint8_t)(tx->cur - tx->start);
    out->opd[0].kind = PNO_OPD_REL;
    out->opd[0].value.rel = pno_wrap_ip(start_ip + out->len + (uint64_t)disp, mode);
    return (int)out->len;
}

static pno_form_t pno_select_width_form(
    const pno_opcode_entry_t *entry, pno_form_t form16, uint8_t width) {
    if (width == 16)
        return form16;
    return width == 64 ? entry->form_w : entry->form;
}

static uint8_t pno_width_index(uint8_t width) {
    switch (width) {
    case 8: return 0;
    case 16: return 1;
    case 32: return 2;
    case 64: return 3;
    default: return 0xff;
    }
}

static pno_form_t pno_group2_form(uint8_t digit, uint8_t count_kind, uint8_t width) {
    static const pno_form_t base[8] = {
        PNO_FORM_ROL_RM8_1, PNO_FORM_ROR_RM8_1, PNO_FORM_RCL_RM8_1, PNO_FORM_RCR_RM8_1,
        PNO_FORM_SHL_RM8_1, PNO_FORM_SHR_RM8_1, PNO_FORM_SHL_RM8_1, PNO_FORM_SAR_RM8_1,
    };
    uint8_t width_index = pno_width_index(width);

    if (digit >= 8 || count_kind >= 3 || width_index == 0xff)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[digit] + count_kind * 4 + width_index);
}

static pno_form_t pno_group3_form(uint8_t digit, uint8_t width) {
    static const pno_form_t base[8] = {
        PNO_FORM_INVALID, PNO_FORM_INVALID, PNO_FORM_NOT_RM8, PNO_FORM_NEG_RM8,
        PNO_FORM_MUL_RM8, PNO_FORM_IMUL_RM8, PNO_FORM_DIV_RM8, PNO_FORM_IDIV_RM8,
    };
    uint8_t width_index = pno_width_index(width);

    if (digit < 2 || digit >= 8 || width_index == 0xff)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[digit] + width_index);
}

static pno_form_t pno_bit_register_form(uint8_t digit, uint8_t width) {
    static const pno_form_t base[4] = {
        PNO_FORM_BT_R16_R16, PNO_FORM_BTS_R16_R16,
        PNO_FORM_BTR_R16_R16, PNO_FORM_BTC_R16_R16,
    };
    uint8_t width_index = pno_width_index(width);

    if (digit >= 4 || width_index < 1 || width_index > 3)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[digit] + width_index - 1);
}

static pno_form_t pno_bit_immediate_form(uint8_t operation, uint8_t width) {
    static const pno_form_t base[4] = {
        PNO_FORM_BT_RM16_IMM8, PNO_FORM_BTS_RM16_IMM8,
        PNO_FORM_BTR_RM16_IMM8, PNO_FORM_BTC_RM16_IMM8,
    };
    uint8_t width_index = pno_width_index(width);

    if (operation >= 4 || width_index < 1 || width_index > 3)
        return PNO_FORM_INVALID;
    return (pno_form_t)(base[operation] + width_index - 1);
}


static pno_form_t pno_double_shift_form(uint8_t opcode, uint8_t width, int immediate) {
    uint8_t width_index = pno_width_index(width);
    pno_form_t base;

    if (width_index < 1 || width_index > 3)
        return PNO_FORM_INVALID;
    if (opcode == PNO_OPCODE_SHLD_CL || opcode == PNO_OPCODE_SHLD_IMM8)
        base = immediate ? PNO_FORM_SHLD_RM16_R16_IMM8 : PNO_FORM_SHLD_RM16_R16_CL;
    else if (opcode == PNO_OPCODE_SHRD_CL || opcode == PNO_OPCODE_SHRD_IMM8)
        base = immediate ? PNO_FORM_SHRD_RM16_R16_IMM8 : PNO_FORM_SHRD_RM16_R16_CL;
    else
        return PNO_FORM_INVALID;
    return (pno_form_t)(base + width_index - 1);
}

/*
 * VEX-encoded BMI1/BMI2 scalar forms. vvvv is the non-destructive source and
 * ModRM.reg the destination; ModRM.rm selects the register or memory source.
 */
enum {
    PNO_VEX_ANDN = 0xF2,
    PNO_VEX_BEXTR = 0xF7,
    PNO_VEX_BLS = 0xF3,
    PNO_VEX_BZHI = 0xF5,
    PNO_VEX_MULX = 0xF6,
    PNO_VEX_PDEP_PEXT = 0xF5,
    PNO_VEX_RORX = 0xF0,
    PNO_VEX_SHIFTX = 0xF7,
};
/*
 * VEX-encoded BMI1/BMI2 scalar forms. In VEX, ModRM.reg is the destination,
 * vvvv the first source, and ModRM.rm the second source. The R/X/B bits in the
 * VEX prefix are inverted, so a clear bit means "extended register".
 */
static int pno_decode_vex(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t addr_width,
    uint8_t opcode, pno_ins_t *out) {
    uint8_t modrm, mod, reg, rm;
    pno_opd_t rmopd = { 0 };
    pno_form_t form;
    pno_op_t op;
    uint8_t width;
    uint8_t pp = pfx->vex_pp;
    uint8_t vvvv = pfx->vex_vvvv;
    int rc;

    /* Every VEX BMI form here is LZ: L must be 0. */
    if (pfx->vex_l)
        return PNO_DEC_UNSUPPORTED;
    if (mode != PNO_DEC_MODE_64)
        vvvv &= 7;
    width = (pfx->rex & PNO_REX_W) ? 64 : 32;
    if (pfx->vex_map == 3) {
        /* 0F3A: RORX; VEX.vvvv is reserved and must be 1111b. */
        if (pp != 3 || opcode != PNO_VEX_RORX)
            return PNO_DEC_UNSUPPORTED;
        if (pfx->vex_vvvv != 0)
            return PNO_DEC_INVALID;
        op = PNO_OP_RORX;
    } else if (pfx->vex_map == 2) {
        /* 0F38 map; pp selects the prefix: 0 none, 1 66, 2 F3, 3 F2. */
        if (pp == 0 && opcode == PNO_VEX_BLS)
            op = PNO_OP_BLSI; /* ModRM.reg /1-/3 refines this below. */
        else if (pp == 0 && opcode == PNO_VEX_ANDN)
            op = PNO_OP_ANDN;
        else if (pp == 0 && opcode == PNO_VEX_BEXTR)
            op = PNO_OP_BEXTR;
        else if (pp == 0 && opcode == PNO_VEX_BZHI)
            op = PNO_OP_BZHI;
        else if (pp == 3 && opcode == PNO_VEX_MULX)
            op = PNO_OP_MULX;
        else if (pp == 3 && opcode == PNO_VEX_PDEP_PEXT)
            op = PNO_OP_PDEP;
        else if (pp == 2 && opcode == PNO_VEX_PDEP_PEXT)
            op = PNO_OP_PEXT;
        else if (pp == 1 && opcode == PNO_VEX_SHIFTX)
            op = PNO_OP_SHLX;
        else if (pp == 2 && opcode == PNO_VEX_SHIFTX)
            op = PNO_OP_SARX;
        else if (pp == 3 && opcode == PNO_VEX_SHIFTX)
            op = PNO_OP_SHRX;
        else
            return PNO_DEC_UNSUPPORTED;
    } else {
        return PNO_DEC_UNSUPPORTED;
    }

    rc = pno_tx_read_u8(tx, &modrm);
    if (rc)
        return rc;
    mod = (uint8_t)(modrm >> 6);
    reg = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    if (op == PNO_OP_BLSI) {
        /* BLS* encode the destination in vvvv and /1-/3 the operation. */
        if (reg == 1)
            op = PNO_OP_BLSR;
        else if (reg == 2)
            op = PNO_OP_BLSMSK;
        else if (reg != 3)
            return PNO_DEC_UNSUPPORTED;
    }
    rc = pno_modrm_rm(tx, pfx, mode, mod, rm, width, addr_width, &rmopd);
    if (rc)
        return rc;

    switch (op) {
    case PNO_OP_ANDN:
        form = width == 64 ? PNO_FORM_ANDN_R64_R64_RM64 : PNO_FORM_ANDN_R32_R32_RM32;
        break;
    case PNO_OP_BEXTR:
        form = width == 64 ? PNO_FORM_BEXTR_R64_RM64_R64 : PNO_FORM_BEXTR_R32_RM32_R32;
        break;
    case PNO_OP_BLSI:
        form = width == 64 ? PNO_FORM_BLSI_R64_RM64 : PNO_FORM_BLSI_R32_RM32;
        break;
    case PNO_OP_BLSMSK:
        form = width == 64 ? PNO_FORM_BLSMSK_R64_RM64 : PNO_FORM_BLSMSK_R32_RM32;
        break;
    case PNO_OP_BLSR:
        form = width == 64 ? PNO_FORM_BLSR_R64_RM64 : PNO_FORM_BLSR_R32_RM32;
        break;
    case PNO_OP_BZHI:
        form = width == 64 ? PNO_FORM_BZHI_R64_RM64_R64 : PNO_FORM_BZHI_R32_RM32_R32;
        break;
    case PNO_OP_MULX:
        form = width == 64 ? PNO_FORM_MULX_R64_R64_RM64 : PNO_FORM_MULX_R32_R32_RM32;
        break;
    case PNO_OP_PDEP:
        form = width == 64 ? PNO_FORM_PDEP_R64_R64_RM64 : PNO_FORM_PDEP_R32_R32_RM32;
        break;
    case PNO_OP_PEXT:
        form = width == 64 ? PNO_FORM_PEXT_R64_R64_RM64 : PNO_FORM_PEXT_R32_R32_RM32;
        break;
    case PNO_OP_SARX:
        form = width == 64 ? PNO_FORM_SARX_R64_RM64_R64 : PNO_FORM_SARX_R32_RM32_R32;
        break;
    case PNO_OP_SHLX:
        form = width == 64 ? PNO_FORM_SHLX_R64_RM64_R64 : PNO_FORM_SHLX_R32_RM32_R32;
        break;
    case PNO_OP_SHRX:
        form = width == 64 ? PNO_FORM_SHRX_R64_RM64_R64 : PNO_FORM_SHRX_R32_RM32_R32;
        break;
    default:
        form = width == 64 ? PNO_FORM_RORX_R64_RM64_IMM8 : PNO_FORM_RORX_R32_RM32_IMM8;
        break;
    }

    if (op == PNO_OP_RORX) {
        uint8_t imm;

        rc = pno_tx_read_u8(tx, &imm);
        if (rc)
            return rc;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx->rex & PNO_REX_R, reg);
        out->opd[1] = rmopd;
        out->opd[2].kind = PNO_OPD_IMM;
        out->opd[2].value.imm = imm;
    } else if (op == PNO_OP_BLSI || op == PNO_OP_BLSMSK || op == PNO_OP_BLSR) {
        /* Destination comes from vvvv; ModRM.reg only selected the operation. */
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(0, vvvv);
        out->opd[1] = rmopd;
    } else if (op == PNO_OP_BEXTR || op == PNO_OP_BZHI || op == PNO_OP_SARX
               || op == PNO_OP_SHLX || op == PNO_OP_SHRX) {
        /* ModRM.reg is the destination; vvvv is the last source. */
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx->rex & PNO_REX_R, reg);
        out->opd[1] = rmopd;
        out->opd[2].kind = PNO_OPD_REG;
        out->opd[2].value.reg = pno_gpr(0, vvvv);
    } else {
        /* ANDN/MULX/PDEP/PEXT: destination in ModRM.reg, sources vvvv and r/m. */
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx->rex & PNO_REX_R, reg);
        out->opd[1].kind = PNO_OPD_REG;
        out->opd[1].value.reg = pno_gpr(0, vvvv);
        out->opd[2] = rmopd;
    }

    out->form = form;
    return (int)(tx->cur - tx->start);
}


/* Resolve an IP-relative displacement the way `finish:` in the general path
 * does: RIP keeps the full 64-bit value, EIP truncates to 32 bits. One helper
 * so the two paths cannot disagree. */
void pno_fixup_ip_rel(pno_mem_t *mem, uint64_t start_ip, uint8_t len) {
    if (mem->base == PNO_REG_RIP)
        mem->disp = pno_ip_rel_disp(start_ip, len, mem->disp, PNO_REG_RIP);
    else if (mem->base == PNO_REG_EIP)
        mem->disp = pno_ip_rel_disp(start_ip, len, mem->disp, PNO_REG_EIP);
}

/* Keep the transactional copy, but produce whole blocks so its wide loads
 * can forward. memcpy preserves the existing eight-byte output alignment. */
_Static_assert(offsetof(pno_ins_t, ip) == 0 && offsetof(pno_ins_t, len) == 8
               && offsetof(pno_ins_t, cc) == 9 && offsetof(pno_ins_t, lock) == 10
               && offsetof(pno_ins_t, code_size) == 11 && offsetof(pno_ins_t, form) == 12
               && offsetof(pno_ins_t, mask) == 14 && offsetof(pno_ins_t, zero) == 15
               && offsetof(pno_ins_t, vec_width) == 16 && offsetof(pno_ins_t, evex_b) == 18,
               "SSE block stores require the instruction header layout");
_Static_assert(offsetof(pno_opd_t, kind) == 0 && PNO_OPD_NONE == 0,
               "SSE block stores require a zero NONE operand tag");
typedef uint64_t pno_sse_block_t __attribute__((vector_size(16)));
static inline void pno_sse_write_block(pno_ins_t *out, size_t offset,
                                         uint64_t lo, uint64_t hi) {
    pno_sse_block_t block = { lo, hi };
    memcpy((uint8_t *)out + offset, &block, sizeof(block));
}
static inline void pno_movaps_store_result(pno_ins_t *out, uint64_t ip,
                                         uint8_t len, pno_reg_t reg,
                                         const pno_mem_t *mem) {
    _Static_assert(sizeof(pno_ins_t) == 152 && offsetof(pno_ins_t, opd) == 24,
                   "SSE block stores require the instruction layout");
    _Static_assert(sizeof(pno_opd_t) == 32 && offsetof(pno_opd_t, value) == 8
                   && sizeof(pno_mem_t) == 24 && offsetof(pno_mem_t, disp) == 16,
                   "SSE block stores require the operand layout");
    uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
        | ((uint64_t)PNO_DEC_MODE_64 << 24) | ((uint64_t)PNO_FORM_VEC_MOVAPS_MV_RV << 32)
        | ((uint64_t)PNO_MASK_NONE << 48);
    pno_sse_write_block(out, 0, ip, header);
    pno_sse_write_block(out, 16, 128, PNO_OPD_MEM);
    _Static_assert(offsetof(pno_mem_t, base) == 0 && offsetof(pno_mem_t, index) == 2
                   && offsetof(pno_mem_t, segment) == 4 && offsetof(pno_mem_t, addr_width) == 6
                   && offsetof(pno_mem_t, scale) == 7 && offsetof(pno_mem_t, element_width) == 8
                   && offsetof(pno_mem_t, broadcast) == 10,
                   "SSE block stores require the address layout");
    /* Named fields allow scalar replacement of rmopd; a wide read of its
     * metadata would force a local memory temporary before the outer copy. */
    uint64_t address = mem->base | ((uint64_t)mem->index << 16)
        | ((uint64_t)mem->segment << 32) | ((uint64_t)mem->addr_width << 48)
        | ((uint64_t)mem->scale << 56);
    uint64_t attributes = mem->element_width | ((uint64_t)mem->broadcast << 16);
    pno_sse_write_block(out, 32, address, attributes);
    pno_sse_write_block(out, 48, (uint64_t)mem->disp, PNO_OPD_REG);
    pno_sse_write_block(out, 64, reg, 0);
    pno_sse_write_block(out, 80, 0, 0);
    pno_sse_write_block(out, 112, 0, 0);
}

/* Register MOVAPS shares the staged copy with the memory form. Coalesce its
 * payloads too, but retain ordinary vector metadata/tag stores: forcing that
 * extra constant block perturbs allocation/layout of unrelated hot paths. */
static inline void pno_movaps_reg_result(pno_ins_t *out, uint64_t ip,
                                        uint8_t len, pno_form_t form,
                                        pno_reg_t dst, pno_reg_t src) {
    uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
        | ((uint64_t)PNO_DEC_MODE_64 << 24) | ((uint64_t)form << 32)
        | ((uint64_t)PNO_MASK_NONE << 48);
    pno_sse_write_block(out, 0, ip, header);
    out->vec_width = 128;
    out->evex_b = 0;
    out->opd[0].kind = PNO_OPD_REG;
    pno_sse_write_block(out, 32, dst, 0);
    pno_sse_write_block(out, 48, 0, PNO_OPD_REG);
    pno_sse_write_block(out, 64, src, 0);
    pno_sse_write_block(out, 80, 0, 0);
    pno_sse_write_block(out, 112, 0, 0);
}

static inline void pno_set_vec_attrs(void *dst, uint16_t width, uint8_t evex_b) {
    uint32_t attrs = (uint32_t)width | ((uint32_t)evex_b << 16);

    memcpy((uint8_t *)dst + offsetof(pno_ins_t, vec_width), &attrs, sizeof(attrs));
}

_Static_assert(offsetof(pno_ins_t, vec_width) == offsetof(pno_view_t, vec_width),
    "pno_view_t vector metadata must match pno_ins_t");



static int pno_decode_f3_0f64(pno_dec_tx_t *tx, uint64_t ip,
    pno_ins_t *out, uint8_t rex, uint8_t opcode);

/* Decode the checked memory form before assigning the operand. */
static inline __attribute__((always_inline)) int pno_decode_nop_mem64(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t ip,
    uint8_t mod, uint8_t rm, uint8_t width, pno_opd_t *scratch, pno_ins_t *out) {
    int rc = pno_modrm_rm(tx, pfx, PNO_DEC_MODE_64, mod, rm, width, 64, scratch);
    if (rc)
        return rc;
    pno_fixup_ip_rel(&scratch->value.mem, ip, (uint8_t)(tx->cur - tx->start));
    out->opd[0] = *scratch;
    return 0;
}

/* Address and immediate parsing must succeed before this writeback. */
static inline __attribute__((always_inline)) void pno_write_mem_imm8(
    pno_ins_t *out, pno_opd_t *memop, uint64_t ip, uint8_t len, uint8_t imm8) {
    pno_fixup_ip_rel(&memop->value.mem, ip, len);
    out->opd[0] = *memop;
    out->opd[1].kind = PNO_OPD_IMM;
    out->opd[1].value.imm = imm8;
}

/* The caller has checked the immediate byte. */
static inline __attribute__((always_inline)) void pno_write_reg8_imm8(
    pno_ins_t *out, const pno_pfx_t *pfx, uint8_t rex, uint8_t rm,
    const uint8_t *encoded_imm) {
    uint8_t imm8 = *encoded_imm;
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_reg8(pfx, rm, rex & PNO_REX_B);
    out->opd[1].kind = PNO_OPD_IMM;
    out->opd[1].value.imm = imm8;
}

static inline __attribute__((always_inline)) void pno_write_gpr_imm(
    pno_ins_t *out, uint8_t rex, uint8_t rm, uint64_t imm) {
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_gpr(rex & PNO_REX_B, rm);
    out->opd[1].kind = PNO_OPD_IMM;
    out->opd[1].value.imm = imm;
}

/* The caller has checked and consumed the complete rel32 encoding. */
static inline __attribute__((always_inline)) void pno_write_rel32(
    pno_ins_t *out, const uint8_t *encoded_disp, uint64_t start_ip,
    uint8_t len, pno_dec_mode_t mode) {
    int32_t disp;
    memcpy(&disp, encoded_disp, sizeof(disp));
    out->opd[0].kind = PNO_OPD_REL;
    out->opd[0].value.rel = pno_wrap_ip(start_ip + len + (uint64_t)(int64_t)disp, mode);
}

/* Register-only legacy SSE forms with opcode-selected operand order. */
static inline __attribute__((always_inline)) void pno_write_sse_regs(
    pno_ins_t *out, uint8_t rex, uint8_t reg, uint8_t rm, int reg_first) {
    uint8_t reg_idx = (uint8_t)(reg + ((rex & PNO_REX_R) ? 8 : 0));
    uint8_t rm_idx = (uint8_t)(rm + ((rex & PNO_REX_B) ? 8 : 0));
    pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
    pno_reg_t xmm_rm = (pno_reg_t)(PNO_REG_XMM0 + rm_idx);
    out->mask = PNO_MASK_NONE;
    out->zero = 0;
    out->opd[reg_first ? 0 : 1] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = xmm_reg };
    out->opd[reg_first ? 1 : 0] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = xmm_rm };
}

static inline __attribute__((always_inline)) void pno_write_extend_regs(
    pno_ins_t *out, const pno_pfx_t *pfx, uint8_t rex, uint8_t reg, uint8_t rm, uint8_t src_width) {
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg);
    out->opd[1].kind = PNO_OPD_REG;
    out->opd[1].value.reg = src_width == 8 ? pno_reg8(pfx, rm, rex & PNO_REX_B)
                                          : pno_gpr(rex & PNO_REX_B, rm);
}

/* Family results retain classified errors and zero for decline. An already
 * committed result carries its computed length above a disjoint tag; other
 * successes select the shared finish tail. No instruction-sized temporary. */
typedef enum {
    PNO_SIMPLE_COMMITTED = 256,
    PNO_SIMPLE_0 = PNO_MAX_INSN_LEN + 1,
    PNO_SIMPLE_1, PNO_SIMPLE_2,
    PNO_SIMPLE_VZERO, PNO_SIMPLE_SSE2, PNO_SIMPLE_SSE3
} pno_simple_finish_t;

static inline __attribute__((always_inline)) int pno_commit_simple_header(
    uint8_t len, pno_dec_mode_t mode, uint64_t start_ip,
    pno_view_t *view, pno_form_t form, pno_cc_t cc) {
    uint64_t meta = (uint64_t)len
                  | ((uint64_t)(uint8_t)cc << 8)
                  | ((uint64_t)(uint8_t)mode << 24)
                  | ((uint64_t)(uint16_t)form << 32)
                  | ((uint64_t)(uint8_t)PNO_MASK_NONE << 48);
    view->ip = start_ip;
    memcpy((char *)view + 8, &meta, sizeof(meta));
    return (int)len;
}

/* Transaction, operand output, and scalar result slots are distinct objects.
 * Preserve the core no-alias contract across the extracted family boundary. */
static inline __attribute__((always_inline)) int pno_parse_f3(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    const uint8_t *start = tx->start;
    if (mode == PNO_DEC_MODE_64 && (size_t)(tx->end - p) >= 4) {
        if (p[1] == 0x0F && p[2] == 0x1E && p[3] == 0xFA) {
            (*form) = PNO_FORM_ENDBR64;
            tx->cur = p + 4;
            return PNO_SIMPLE_0;
        }
        const uint8_t *sp = p + 1;
        uint8_t s_rex = 0;
        if (*sp >= PNO_PFX_REX_FIRST && *sp <= PNO_PFX_REX_LAST) {
            s_rex = *sp++;
        }
        if ((size_t)(tx->end - sp) >= 3 && sp[0] == 0x0F) {
            uint8_t op2 = sp[1];
            if (op2 == 0x6F || op2 == 0x7F) {
                uint8_t modrm2 = sp[2];
                uint8_t mod2 = (uint8_t)(modrm2 >> 6);
                uint8_t reg2 = (uint8_t)((modrm2 >> 3) & 7);
                uint8_t rm2 = (uint8_t)(modrm2 & 7);
                int reg_first = (op2 == 0x6F);

                (*form) = reg_first ? PNO_FORM_VEC_MOVDQU_RV_MV : PNO_FORM_VEC_MOVDQU_MV_RV;
                tx->cur = sp + 3;
                if (mod2 == 3) {
                    if (!is_probe) {
                        pno_write_sse_regs(out, s_rex, reg2, rm2, reg_first);
                    }
                    return PNO_SIMPLE_SSE2;
                } else {
                    if (is_probe) {
                        int rc = pno_probe_skip_mem(tx, mod2, rm2);
                        if (rc)
                            return rc;
                    } else {
                        uint8_t reg_idx = (uint8_t)(reg2 + ((s_rex & PNO_REX_R) ? 8 : 0));
                        pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
                        pno_pfx_t s_pfx = { .rex = s_rex, .seg = PNO_REG_NONE };
                        int rc = pno_modrm_rm(tx, &s_pfx, mode, mod2, rm2, 128, 64, &rmopd);
                        if (rc)
                            return rc;
                        pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - start));
                        out->mask = PNO_MASK_NONE;
                        out->zero = 0;
                        out->opd[reg_first ? 0 : 1] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = xmm_reg };
                        out->opd[reg_first ? 1 : 0] = rmopd;
                    }
                    return PNO_SIMPLE_SSE2;
                }
            }
            if (!is_probe) {
                tx->cur = sp + 2;
                int rc = pno_decode_f3_0f64(tx, start_ip, out, s_rex, op2);
                return rc > 0 ? PNO_SIMPLE_COMMITTED + rc : rc;
            }
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_vzero(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form) {
    if (mode == PNO_DEC_MODE_64 && (size_t)(tx->end - p) >= 3 && p[1] == 0xFC && p[2] == 0x77) {
        (*form) = PNO_FORM_VEC_VZEROALL;
        tx->cur = p + 3;
        return PNO_SIMPLE_VZERO;
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_addr_call(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    const uint8_t *start = tx->start;
    if (mode == PNO_DEC_MODE_64 && (size_t)(tx->end - p) >= 6 && p[1] == 0xE8) {
        (*form) = PNO_FORM_CALL_REL32;
        tx->cur = p + 6;
        if (!is_probe) {
            pno_write_rel32(out, p + 2, start_ip, (uint8_t)(tx->cur - start), mode);
        }
        return PNO_SIMPLE_1;
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_opsize(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    /* The entry test already identified the first prefix. Consume it
     * once, then scan only additional operand/CS prefixes. */
    if ((size_t)(p - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    const uint8_t *cur_p = p + 1;
    uint8_t has_66 = *p == 0x66;
    pno_reg_t seg = has_66 ? PNO_REG_NONE : PNO_REG_CS;
    while (cur_p < tx->end && (*cur_p == 0x66 || *cur_p == 0x2E)) {
        if ((size_t)(cur_p - tx->start) >= PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        if (*cur_p == 0x66)
            has_66 = 1;
        if (*cur_p == 0x2E)
            seg = PNO_REG_CS;
        cur_p++;
    }
    if ((size_t)(cur_p - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (has_66 && cur_p < tx->end && *cur_p == 0x90) {
        (*form) = PNO_FORM_NOP;
        tx->cur = cur_p + 1;
        return PNO_SIMPLE_0;
    }
    if (mode == PNO_DEC_MODE_64 && has_66 && (size_t)(tx->end - cur_p) >= 3
        && cur_p[0] == 0x0F && cur_p[1] == 0x1F) {
        uint8_t modrm2 = cur_p[2];
        uint8_t digit2 = (uint8_t)((modrm2 >> 3) & 7);
        if (digit2 == 0) {
            uint8_t mod2 = (uint8_t)(modrm2 >> 6);
            uint8_t rm2 = (uint8_t)(modrm2 & 7);
            tx->cur = cur_p + 3;
            if (mod2 == 3) {
                (*form) = PNO_FORM_NOP_RM16;
                if (!is_probe) {
                    pno_pfx_t nop_pfx = { .seg = seg, .opsz = 1 };
                    pno_modrm_rm(tx, &nop_pfx, mode, mod2, rm2, 16, 64, &rmopd);
                    out->opd[0] = rmopd;
                }
                return PNO_SIMPLE_1;
            } else {
                if (is_probe) {
                    int rc = pno_probe_skip_mem(tx, mod2, rm2);
                    if (rc)
                        return rc;
                } else {
                    pno_pfx_t nop_pfx = { .seg = seg, .opsz = 1 };
                    int rc = pno_decode_nop_mem64(tx, &nop_pfx, start_ip, mod2, rm2,
                                                  16, &rmopd, out);
                    if (rc)
                        return rc;
                }
                (*form) = PNO_FORM_NOP_RM16;
                return PNO_SIMPLE_1;
            }
        }
    }
    if (mode == PNO_DEC_MODE_64 && has_66) {
        const uint8_t *sp = cur_p;
        uint8_t s_rex = 0;
        if (sp < tx->end && *sp >= PNO_PFX_REX_FIRST && *sp <= PNO_PFX_REX_LAST) {
            s_rex = *sp++;
        }
        if ((size_t)(tx->end - sp) >= 3 && sp[0] == 0x0F) {
            uint8_t op2 = sp[1];
            uint8_t modrm2 = sp[2];
            uint8_t mod2 = (uint8_t)(modrm2 >> 6);
            uint8_t reg2 = (uint8_t)((modrm2 >> 3) & 7);
            uint8_t rm2 = (uint8_t)(modrm2 & 7);

            if (op2 == 0xD7 && mod2 == 3) {
                /* PMOVMSKB rg, rv */
                (*form) = PNO_FORM_VEC_PMOVMSKB_RG_RV;
                tx->cur = sp + 3;
                if (!is_probe) {
                    uint8_t reg_idx = (uint8_t)(reg2 + ((s_rex & PNO_REX_R) ? 8 : 0));
                    uint8_t rm_idx = (uint8_t)(rm2 + ((s_rex & PNO_REX_B) ? 8 : 0));
                    out->mask = PNO_MASK_NONE;
                    out->zero = 0;
                    out->opd[0] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = pno_gpr(0, reg_idx) };
                    out->opd[1] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = (pno_reg_t)(PNO_REG_XMM0 + rm_idx) };
                }
                return PNO_SIMPLE_SSE2;
            }
            if ((op2 == 0x6E || op2 == 0x7E) && mod2 == 3) {
                /* MOVD/MOVQ xmm<->r32/r64; REX.W promotes to 64-bit. */
                int w64 = (s_rex & PNO_REX_W) != 0;
                int xmm_first = (op2 == 0x6E);
                (*form) = w64
                    ? (xmm_first ? PNO_FORM_VEC_MOVQ_RV_MG : PNO_FORM_VEC_MOVQ_MG_RV)
                    : (xmm_first ? PNO_FORM_VEC_MOVD_RV_MG : PNO_FORM_VEC_MOVD_MG_RV);
                tx->cur = sp + 3;
                if (!is_probe) {
                    /* Both opcodes: XMM from ModRM.reg, GPR from ModRM.rm;
                     * only the operand order differs. Constant indices let
                     * both stores be addressed directly. */
                    out->mask = PNO_MASK_NONE;
                    out->zero = 0;
                    pno_opd_t *xo = &out->opd[xmm_first ? 0 : 1];
                    pno_opd_t *go = &out->opd[xmm_first ? 1 : 0];
                    xo->kind = PNO_OPD_REG;
                    xo->value.reg = (pno_reg_t)(PNO_REG_XMM0 + reg2
                            + ((s_rex & PNO_REX_R) ? 8 : 0));
                    go->kind = PNO_OPD_REG;
                    go->value.reg = pno_gpr(s_rex & PNO_REX_B, rm2);
                }
                return PNO_SIMPLE_SSE2;
            }
            if (op2 == 0x70 && mod2 == 3) {
                /* PSHUFD xmm, xmm, imm8 */
                if ((size_t)(tx->end - sp) >= 4) {
                    (*form) = PNO_FORM_VEC_PSHUFD_RV_MV_II;
                    tx->cur = sp + 4;
                    if (!is_probe) {
                        /* The shared success header supplies mask and zero. */
                        out->opd[0] = (pno_opd_t){ .kind = PNO_OPD_REG,
                            .value.reg = (pno_reg_t)(PNO_REG_XMM0 + reg2
                                + ((s_rex & PNO_REX_R) ? 8 : 0)) };
                        out->opd[1] = (pno_opd_t){ .kind = PNO_OPD_REG,
                            .value.reg = (pno_reg_t)(PNO_REG_XMM0 + rm2
                                + ((s_rex & PNO_REX_B) ? 8 : 0)) };
                        out->opd[2] = (pno_opd_t){ .kind = PNO_OPD_IMM,
                            .value.imm = sp[3] };
                    }
                    return PNO_SIMPLE_SSE3;
                }
                return PNO_DEC_TRUNCATED;
            }

            uint16_t sse_ent = pno_fast_sse2_tab[op2];
            if (sse_ent) {
                (*form) = (pno_form_t)(sse_ent & 0x7FFF);
                int reg_first = (sse_ent >> 15);
                tx->cur = sp + 3;
                if (mod2 == 3) {
                    if (!is_probe) {
                        uint8_t reg_idx = (uint8_t)(reg2 + ((s_rex & PNO_REX_R) ? 8 : 0));
                        uint8_t rm_idx = (uint8_t)(rm2 + ((s_rex & PNO_REX_B) ? 8 : 0));
                        pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
                        pno_reg_t xmm_rm = (pno_reg_t)(PNO_REG_XMM0 + rm_idx);
                        out->mask = PNO_MASK_NONE;
                        out->zero = 0;
                        /* Direction selects values, keeping output addresses fixed. */
                        out->opd[0].kind = PNO_OPD_REG;
                        out->opd[1].kind = PNO_OPD_REG;
                        out->opd[0].value.reg = reg_first ? xmm_reg : xmm_rm;
                        out->opd[1].value.reg = reg_first ? xmm_rm : xmm_reg;
                    }
                    return PNO_SIMPLE_SSE2;
                } else {
                    if (is_probe) {
                        int rc = pno_probe_skip_mem(tx, mod2, rm2);
                        if (rc)
                            return rc;
                    } else {
                        uint8_t reg_idx = (uint8_t)(reg2 + ((s_rex & PNO_REX_R) ? 8 : 0));
                        pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
                        pno_pfx_t s_pfx = { .rex = s_rex, .seg = seg, .opsz = 1 };
                        int rc = pno_modrm_rm(tx, &s_pfx, mode, mod2, rm2, 128, 64, &rmopd);
                        if (rc)
                            return rc;
                        pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                        out->mask = PNO_MASK_NONE;
                        out->zero = 0;
                        out->opd[reg_first ? 0 : 1] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = xmm_reg };
                        const pno_mem_t *mem = &rmopd.value.mem;
                        /* Read the temporary's narrow fields individually, then
                         * combine stores for direct and staged output buffers. */
                        uint64_t address = mem->base | ((uint64_t)mem->index << 16)
                            | ((uint64_t)mem->segment << 32)
                            | ((uint64_t)mem->addr_width << 48)
                            | ((uint64_t)mem->scale << 56);
                        _Static_assert(sizeof(pno_opd_t) == 32
                            && offsetof(pno_opd_t, kind) == 0
                            && offsetof(pno_opd_t, value) == 8
                            && sizeof(pno_mem_t) == 24
                            && offsetof(pno_mem_t, base) == 0 && offsetof(pno_mem_t, index) == 2
                            && offsetof(pno_mem_t, segment) == 4 && offsetof(pno_mem_t, addr_width) == 6
                            && offsetof(pno_mem_t, scale) == 7 && offsetof(pno_mem_t, element_width) == 8
                            && offsetof(pno_mem_t, broadcast) == 10 && offsetof(pno_mem_t, disp) == 16,
                            "packed SSE2 stores require the memory operand layout");
                        pno_opd_t *memout = &out->opd[reg_first ? 1 : 0];
                        memout->kind = PNO_OPD_MEM;
                        memcpy(&memout->value.mem, &address, sizeof(address));
                        pno_sse_block_t tail = { 0, (uint64_t)mem->disp };
                        memcpy((uint8_t *)&memout->value.mem + sizeof(address), &tail, sizeof(tail));
                    }
                    return PNO_SIMPLE_SSE2;
                }
            }
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_0f_rel32(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    uint8_t opcode2, pno_form_t *PNO_RESTRICT form, pno_cc_t *PNO_RESTRICT cc) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    if ((size_t)(tx->end - p) < 6)
        return 0;
    (*cc) = (pno_cc_t)(opcode2 - 0x80);
    (*form) = PNO_FORM_JCC_REL32;
    tx->cur = p + 6;
    if (!is_probe) {
        pno_write_rel32(out, p + 2, start_ip, (uint8_t)(tx->cur - tx->start), mode);
    }
    return PNO_SIMPLE_1;
}

static inline __attribute__((always_inline)) int pno_parse_0f_nop(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    uint8_t rex = pfx->rex;
    if ((size_t)(tx->end - p) >= 3) {
        uint8_t modrm2 = p[2];
        uint8_t digit2 = (uint8_t)((modrm2 >> 3) & 7);
        if (digit2 == 0) {
            uint8_t mod2 = (uint8_t)(modrm2 >> 6);
            uint8_t rm2 = (uint8_t)(modrm2 & 7);
            uint8_t op_w = (rex & PNO_REX_W) ? 64 : 32;
            (*form) = (op_w == 64) ? PNO_FORM_NOP_RM64 : PNO_FORM_NOP_RM32;
            tx->cur = p + 3;
            if (mod2 == 3) {
                if (!is_probe) {
                    pno_modrm_rm(tx, pfx, mode, mod2, rm2, op_w, 64, &rmopd);
                    out->opd[0] = rmopd;
                }
                return PNO_SIMPLE_1;
            } else {
                if (is_probe) {
                    int rc = pno_probe_skip_mem(tx, mod2, rm2);
                    if (rc)
                        return rc;
                } else {
                    int rc = pno_decode_nop_mem64(tx, pfx, start_ip, mod2, rm2,
                                                  op_w, &rmopd, out);
                    if (rc)
                        return rc;
                }
                return PNO_SIMPLE_1;
            }
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_0f_rm_reg(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t opcode2, pno_form_t *PNO_RESTRICT form,
    pno_cc_t *PNO_RESTRICT cc) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    uint8_t rex = pfx->rex;
    if ((size_t)(tx->end - p) >= 3) {
        uint8_t modrm2 = p[2];
        uint8_t mod2 = (uint8_t)(modrm2 >> 6);
        uint8_t reg2 = (uint8_t)((modrm2 >> 3) & 7);
        uint8_t rm2 = (uint8_t)(modrm2 & 7);
        uint8_t op_w = (rex & PNO_REX_W) ? 64 : 32;
        if (opcode2 == 0xAF) {
            (*form) = (op_w == 64) ? PNO_FORM_IMUL_R64_RM64 : PNO_FORM_IMUL_R32_RM32;
        } else if (opcode2 == 0xBC) {
            (*form) = (op_w == 64) ? PNO_FORM_BSF_R64_RM64 : PNO_FORM_BSF_R32_RM32;
        } else if (opcode2 == 0xBD) {
            (*form) = (op_w == 64) ? PNO_FORM_BSR_R64_RM64 : PNO_FORM_BSR_R32_RM32;
        } else {
            (*form) = (op_w == 64) ? PNO_FORM_CMOV_R64_RM64 : PNO_FORM_CMOV_R32_RM32;
            (*cc) = (pno_cc_t)(opcode2 - 0x40);
        }
        tx->cur = p + 3;
        if (mod2 == 3) {
            if (!is_probe) {
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg2);
                out->opd[1].kind = PNO_OPD_REG;
                out->opd[1].value.reg = pno_gpr(rex & PNO_REX_B, rm2);
            }
            return PNO_SIMPLE_2;
        } else {
            if (is_probe) {
                int rc = pno_probe_skip_mem(tx, mod2, rm2);
                if (rc)
                    return rc;
            } else {
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg2);
                int rc = pno_modrm_rm(tx, pfx, mode, mod2, rm2, op_w, 64, &rmopd);
                if (rc)
                    return rc;
                pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                out->opd[1] = rmopd;
            }
            return PNO_SIMPLE_2;
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_0f_moves(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t opcode2, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    uint8_t rex = pfx->rex;
    if ((size_t)(tx->end - p) >= 3) {
        uint8_t modrm2 = p[2];
        uint8_t mod2 = (uint8_t)(modrm2 >> 6);
        uint8_t reg2 = (uint8_t)((modrm2 >> 3) & 7);
        uint8_t rm2 = (uint8_t)(modrm2 & 7);
        int reg_first = (opcode2 == 0x10 || opcode2 == 0x28);

        if (opcode2 == 0x28) (*form) = PNO_FORM_VEC_MOVAPS_RV_MV;
        else if (opcode2 == 0x29) (*form) = PNO_FORM_VEC_MOVAPS_MV_RV;
        else if (opcode2 == 0x10) (*form) = PNO_FORM_VEC_MOVUPS_RV_MV;
        else (*form) = PNO_FORM_VEC_MOVUPS_MV_RV;

        tx->cur = p + 3;
        if (mod2 == 3) {
            if (!is_probe) {
                uint8_t reg_idx = (uint8_t)(reg2 + ((rex & PNO_REX_R) ? 8 : 0));
                uint8_t rm_idx = (uint8_t)(rm2 + ((rex & PNO_REX_B) ? 8 : 0));
                pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
                pno_reg_t xmm_rm = (pno_reg_t)(PNO_REG_XMM0 + rm_idx);
                if (opcode2 == 0x28 || opcode2 == 0x29) {
                    uint8_t len = (uint8_t)(tx->cur - tx->start);
                    pno_movaps_reg_result(out, start_ip, len, (*form),
                        reg_first ? xmm_reg : xmm_rm,
                        reg_first ? xmm_rm : xmm_reg);
                    return PNO_SIMPLE_COMMITTED + len;
                }
                pno_write_sse_regs(out, rex, reg2, rm2, reg_first);
            }
            return PNO_SIMPLE_SSE2;
        } else {
            if (is_probe) {
                int rc = pno_probe_skip_mem(tx, mod2, rm2);
                if (rc)
                    return rc;
            } else {
                uint8_t reg_idx = (uint8_t)(reg2 + ((rex & PNO_REX_R) ? 8 : 0));
                pno_reg_t xmm_reg = (pno_reg_t)(PNO_REG_XMM0 + reg_idx);
                out->mask = PNO_MASK_NONE;
                out->zero = 0;
                int rc = pno_modrm_rm(tx, pfx, mode, mod2, rm2, 128, 64, &rmopd);
                if (rc)
                    return rc;
                pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                if (opcode2 == 0x29) {
                    uint8_t len = (uint8_t)(tx->cur - tx->start);
                    pno_movaps_store_result(out, start_ip, len, xmm_reg, &rmopd.value.mem);
                    return PNO_SIMPLE_COMMITTED + len;
                }
                out->opd[reg_first ? 0 : 1] = (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = xmm_reg };
                pno_opd_t *memout = &out->opd[reg_first ? 1 : 0];
                memout->kind = PNO_OPD_MEM;
                memout->value.mem.base = rmopd.value.mem.base;
                memout->value.mem.index = rmopd.value.mem.index;
                memout->value.mem.segment = rmopd.value.mem.segment;
                memout->value.mem.addr_width = rmopd.value.mem.addr_width;
                memout->value.mem.scale = rmopd.value.mem.scale;
                memout->value.mem.element_width = 0;
                memout->value.mem.broadcast = 0;
                memout->value.mem.disp = rmopd.value.mem.disp;
            }
            return PNO_SIMPLE_SSE2;
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_0f_setcc(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t opcode2, pno_form_t *PNO_RESTRICT form,
    pno_cc_t *PNO_RESTRICT cc) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    uint8_t rex = pfx->rex;
    if ((size_t)(tx->end - p) >= 3) {
        uint8_t modrm2 = p[2];
        uint8_t mod2 = (uint8_t)(modrm2 >> 6);
        uint8_t rm2 = (uint8_t)(modrm2 & 7);
        (*form) = PNO_FORM_SETCC_RM8;
        (*cc) = (pno_cc_t)(opcode2 - 0x90);
        tx->cur = p + 3;
        if (mod2 == 3) {
            if (!is_probe) {
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = pno_reg8(pfx, rm2, rex & PNO_REX_B);
            }
            return PNO_SIMPLE_1;
        } else {
            if (is_probe) {
                int rc = pno_probe_skip_mem(tx, mod2, rm2);
                if (rc)
                    return rc;
            } else {
                int rc = pno_modrm_rm(tx, pfx, mode, mod2, rm2, 8, 64, &rmopd);
                if (rc)
                    return rc;
                pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                out->opd[0] = rmopd;
            }
            return PNO_SIMPLE_1;
        }
    }
    return 0;
}

static inline __attribute__((always_inline)) int pno_parse_0f_extend(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t opcode2, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_opd_t rmopd;
    uint8_t rex = pfx->rex;
    if ((size_t)(tx->end - p) >= 3) {
        uint8_t modrm2 = p[2];
        uint8_t mod2 = (uint8_t)(modrm2 >> 6);
        uint8_t reg2 = (uint8_t)((modrm2 >> 3) & 7);
        uint8_t rm2 = (uint8_t)(modrm2 & 7);
        uint8_t src_w = (opcode2 == PNO_OPCODE_MOVZX_RM8 || opcode2 == PNO_OPCODE_MOVSX_RM8) ? 8 : 16;
        uint8_t op_w = (rex & PNO_REX_W) ? 64 : 32;
        pno_form_t f;

        if (opcode2 == PNO_OPCODE_MOVZX_RM8)
            f = (op_w == 64) ? PNO_FORM_MOVZX_R64_RM8 : PNO_FORM_MOVZX_R32_RM8;
        else if (opcode2 == PNO_OPCODE_MOVZX_RM16)
            f = (op_w == 64) ? PNO_FORM_MOVZX_R64_RM16 : PNO_FORM_MOVZX_R32_RM16;
        else if (opcode2 == PNO_OPCODE_MOVSX_RM8)
            f = (op_w == 64) ? PNO_FORM_MOVSX_R64_RM8 : PNO_FORM_MOVSX_R32_RM8;
        else
            f = (op_w == 64) ? PNO_FORM_MOVSX_R64_RM16 : PNO_FORM_MOVSX_R32_RM16;

        (*form) = f;
        tx->cur = p + 3;
        if (mod2 == 3) {
            if (!is_probe)
                pno_write_extend_regs(out, pfx, rex, reg2, rm2, src_w);
            return PNO_SIMPLE_2;
        } else {
            if (is_probe) {
                int rc = pno_probe_skip_mem(tx, mod2, rm2);
                if (rc)
                    return rc;
            } else {
                int rc = pno_modrm_rm(tx, pfx, mode, mod2, rm2, src_w, 64, &rmopd);
                if (rc)
                    return rc;
                pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                out->opd[0] = rmopd;
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg2);
                out->opd[1] = rmopd;
            }
            return PNO_SIMPLE_2;
        }
    }
    return 0;
}

/* Route disjoint opcode families before reading their ModRM or immediates. */
static inline __attribute__((always_inline)) int pno_parse_0f(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form, const pno_pfx_t *PNO_RESTRICT pfx, pno_cc_t *PNO_RESTRICT cc) {
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 2)
        return 0;
    uint8_t opcode2 = p[1];
    switch (opcode2 >> 4) {
    case 0:
        if (opcode2 == PNO_OPCODE_SYSCALL) {
            *form = PNO_FORM_SYSCALL;
            tx->cur = p + 2;
            return PNO_SIMPLE_0;
        }
        return 0;
    case 1:
        if (opcode2 == PNO_OPCODE_NOP_RM)
            return pno_parse_0f_nop(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, form);
        if (opcode2 == 0x10 || opcode2 == 0x11)
            return pno_parse_0f_moves(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form);
        return 0;
    case 2:
        if (opcode2 == 0x28 || opcode2 == 0x29)
            return pno_parse_0f_moves(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form);
        return 0;
    case 4:
        return pno_parse_0f_rm_reg(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form, cc);
    case 8:
        return pno_parse_0f_rel32(tx, mode, start_ip, dst_ptr, is_probe, p, opcode2, form, cc);
    case 9:
        return pno_parse_0f_setcc(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form, cc);
    case 10:
        if (opcode2 == 0xAF)
            return pno_parse_0f_rm_reg(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form, cc);
        return 0;
    case 11:
        if (opcode2 == 0xBC || opcode2 == 0xBD)
            return pno_parse_0f_rm_reg(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form, cc);
        if (opcode2 == PNO_OPCODE_MOVZX_RM8 || opcode2 == PNO_OPCODE_MOVZX_RM16
            || opcode2 == PNO_OPCODE_MOVSX_RM8 || opcode2 == PNO_OPCODE_MOVSX_RM16)
            return pno_parse_0f_extend(tx, mode, start_ip, dst_ptr, is_probe, p, pfx, opcode2, form);
        return 0;
    default:
        return 0;
    }
}


static inline __attribute__((always_inline)) int pno_parse_rm_reg(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t dispatch,
    const pno_opcode_entry_t *PNO_RESTRICT entry, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    uint8_t reg_width;
    int reg_first;
    uint8_t modrm, mod, reg, rm;
    if ((size_t)(tx->end - p) < 2)
        return 0;
    reg_first = (dispatch == 2);
    reg_width = (entry->kind == PNO_ENC_RM8_R8 || entry->kind == PNO_ENC_R8_RM8)
        ? 8 : pno_operand_width(mode, pfx);
    (*form) = (reg_width == 8) ? entry->form
         : pno_select_width_form(entry, PNO_FORM_INVALID, reg_width);
    if ((*form) == PNO_FORM_INVALID)
        return 0;

    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    reg = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    tx->cur = p + 2;

    if (mod == 3) {
        if (!is_probe) {
            pno_reg_t rm_reg = (reg_width == 8) ? pno_reg8(pfx, rm, rex & PNO_REX_B)
                                                : pno_gpr(rex & PNO_REX_B, rm);
            pno_reg_t reg_reg = (reg_width == 8) ? pno_reg8(pfx, reg, rex & PNO_REX_R)
                                                 : pno_gpr(rex & PNO_REX_R, reg);
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[0].value.reg = reg_first ? reg_reg : rm_reg;
            out->opd[1].value.reg = reg_first ? rm_reg : reg_reg;
        }
        return PNO_SIMPLE_2;
    } else {
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
        } else {
            pno_reg_t reg_reg;
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, reg_width, addr_width, &rmopd);
            if (rc)
                return rc;
            pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
            reg_reg = (reg_width == 8) ? pno_reg8(pfx, reg, rex & PNO_REX_R)
                                       : pno_gpr(rex & PNO_REX_R, reg);
            out->opd[0] = reg_first ? (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = reg_reg } : rmopd;
            out->opd[1] = reg_first ? rmopd : (pno_opd_t){ .kind = PNO_OPD_REG, .value.reg = reg_reg };
        }
        return PNO_SIMPLE_2;
    }
}

static inline __attribute__((always_inline)) int pno_parse_stack_reg(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, void *PNO_RESTRICT dst_ptr,
    const bool is_probe, const uint8_t *PNO_RESTRICT p, uint8_t opcode,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    /* Push r64 or Pop r64 - ~8% frequency */
    if (mode != PNO_DEC_MODE_64)
        return 0;
    (*form) = (opcode < PNO_OPCODE_POP_R64_BASE) ? PNO_FORM_PUSH_R64 : PNO_FORM_POP_R64;
    tx->cur = p + 1;
    if (!is_probe) {
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(rex & PNO_REX_B, (uint8_t)(opcode & 7));
    }
    return PNO_SIMPLE_1;
}

static inline __attribute__((always_inline)) int pno_parse_rel8(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p, uint8_t opcode,
    uint8_t dispatch, pno_form_t *PNO_RESTRICT form, pno_cc_t *PNO_RESTRICT cc) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    /* Jcc rel8 or Jmp rel8 - ~10% frequency */
    (*cc) = (dispatch == 5) ? (pno_cc_t)(opcode - PNO_OPCODE_JCC_REL8_BASE) : PNO_CC_NONE;
    (*form) = (dispatch == 5) ? PNO_FORM_JCC_REL8 : PNO_FORM_JMP_REL8;
    if ((size_t)(tx->end - p) < 2)
        return 0;
    tx->cur = p + 2;
    if (!is_probe) {
        int8_t disp = (int8_t)p[1];
        out->opd[0].kind = PNO_OPD_REL;
        out->opd[0].value.rel = pno_wrap_ip(start_ip + (uint8_t)(tx->cur - tx->start) + (uint64_t)(int64_t)disp, mode);
    }
    return PNO_SIMPLE_1;
}

static inline __attribute__((always_inline)) int pno_parse_group1_simm8(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* Group 1: rm, imm8s - ~6% frequency */
    uint8_t modrm, mod, digit, rm, op_width;
    const pno_opcode_entry_t *g;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 3)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    g = &pno_grp1_imm8s[digit];
    op_width = (rex & PNO_REX_W) ? 64 : 32;
    (*form) = (op_width == 64) ? g->form_w : g->form;

    if (mod == 3) {
        if (!is_probe) {
            int8_t imm8 = (int8_t)p[2];
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(rex & PNO_REX_B, rm);
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = pno_imm_normalize((uint64_t)(int64_t)imm8, op_width);
        }
        tx->cur = p + 3;
        return PNO_SIMPLE_2;
    } else {
        tx->cur = p + 2;
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            tx->cur++;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            int8_t imm8 = (int8_t)*tx->cur++;
            pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = pno_imm_normalize((uint64_t)(int64_t)imm8, op_width);
        }
        return PNO_SIMPLE_2;
    }
}

static inline __attribute__((always_inline)) int pno_parse_reg_imm(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, void *PNO_RESTRICT dst_ptr,
    const bool is_probe, const uint8_t *PNO_RESTRICT p, uint8_t opcode,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    /* Mov r, imm - ~5% frequency */
    size_t imm_sz;
    if (mode != PNO_DEC_MODE_64)
        return 0;
    if (rex & PNO_REX_W) {
        imm_sz = 8;
        if ((size_t)(tx->end - p) < 1 + imm_sz)
            return 0;
        (*form) = PNO_FORM_MOV_R64_IMM64;
        if (!is_probe) {
            uint64_t val;
            memcpy(&val, p + 1, sizeof(val));
            out->opd[1].value.imm = val;
        }
    } else {
        imm_sz = 4;
        if ((size_t)(tx->end - p) < 1 + imm_sz)
            return 0;
        (*form) = PNO_FORM_MOV_R32_IMM32;
        if (!is_probe) {
            uint32_t val;
            memcpy(&val, p + 1, sizeof(val));
            out->opd[1].value.imm = val;
        }
    }
    tx->cur = p + 1 + imm_sz;
    if (!is_probe) {
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(
            rex & PNO_REX_B, (uint8_t)(opcode - PNO_OPCODE_MOV_R32_IMM32_BASE));
        out->opd[1].kind = PNO_OPD_IMM;
    }
    return PNO_SIMPLE_2;
}

static inline __attribute__((always_inline)) int pno_parse_rm_imm32(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t dispatch, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* Mov/Grp1 rm, imm32 - ~4% frequency */
    uint8_t modrm, mod, digit, rm, op_width;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 6)
        return 0; /* at least opcode + modrm + imm32 */
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    op_width = (rex & PNO_REX_W) ? 64 : 32;

    if (dispatch == 12) {
        if (digit != 0)
            return 0;
        (*form) = (op_width == 64) ? PNO_FORM_MOV_RM64_IMM32 : PNO_FORM_MOV_RM32_IMM32;
    } else {
        const pno_opcode_entry_t *g = &pno_grp1_imm32[digit];
        (*form) = (op_width == 64) ? g->form_w : g->form;
    }

    if (mod == 3) {
        if (!is_probe) {
            uint32_t val32;
            memcpy(&val32, p + 2, sizeof(val32));
            uint64_t imm = (op_width == 64) ? (uint64_t)(int64_t)(int32_t)val32 : val32;
            pno_write_gpr_imm(out, rex, rm, imm);
        }
        tx->cur = p + 6;
        return PNO_SIMPLE_2;
    } else {
        tx->cur = p + 2;
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
            if ((size_t)(tx->end - tx->cur) < 4)
                return 0;
            tx->cur += 4;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if ((size_t)(tx->end - tx->cur) < 4)
                return 0;
            uint32_t val32;
            memcpy(&val32, tx->cur, sizeof(val32));
            tx->cur += 4;
            uint64_t imm = (op_width == 64) ? (uint64_t)(int64_t)(int32_t)val32 : val32;
            pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = imm;
        }
        return PNO_SIMPLE_2;
    }
}

static inline __attribute__((always_inline)) int pno_parse_rel32(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p, uint8_t opcode,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    /* Call rel32 or Jmp rel32 - ~3% frequency */
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 5)
        return 0;
    (*form) = (opcode == PNO_OPCODE_CALL_REL32) ? PNO_FORM_CALL_REL32 : PNO_FORM_JMP_REL32;
    tx->cur = p + 5;
    if (!is_probe) {
        pno_write_rel32(out, p + 1, start_ip, (uint8_t)(tx->cur - tx->start), mode);
    }
    return PNO_SIMPLE_1;
}

static inline __attribute__((always_inline)) int pno_parse_fixed(
    pno_dec_tx_t *PNO_RESTRICT tx, const uint8_t *PNO_RESTRICT p, uint8_t opcode,
    const pno_opcode_entry_t *PNO_RESTRICT entry, const pno_pfx_t *PNO_RESTRICT pfx,
    pno_form_t *PNO_RESTRICT form) {
    uint8_t rex = pfx->rex;
    /* NOP / INT3 / RET - ~3% frequency */
    if (opcode == PNO_OPCODE_NOP && rex)
        return 0;
    (*form) = entry->form;
    tx->cur = p + 1;
    return PNO_SIMPLE_0;
}

static inline __attribute__((always_inline)) int pno_parse_lea(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t opcode,
    const pno_opcode_entry_t *PNO_RESTRICT entry, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    uint8_t reg_width;
    uint8_t modrm, mod, reg, rm;
    /* LEA r, m - ~2.5% frequency */
    if ((size_t)(tx->end - p) < 2)
        return 0;
    if ((p[1] >> 6) == 3)
        return 0;
    reg_width = pno_operand_width(mode, pfx);
    (*form) = (reg_width == 16) ? pno_map_onebyte_16[opcode]
         : pno_select_width_form(entry, PNO_FORM_INVALID, reg_width);
    if ((*form) == PNO_FORM_INVALID)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    reg = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    tx->cur = p + 2;
    if (is_probe) {
        int rc = pno_probe_skip_mem(tx, mod, rm);
        if (rc)
            return rc;
    } else {
        uint8_t addr_width = pno_address_width(mode, pfx);
        int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, reg_width, addr_width, &rmopd);
        if (rc)
            return rc;
        pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg);
        out->opd[1] = rmopd;
    }
    return PNO_SIMPLE_2;
}

static inline __attribute__((always_inline)) int pno_parse_group5(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* Group 5: INC/DEC/CALL/JMP/PUSH rm (0xFF /digit) - ~2.3% frequency */
    uint8_t modrm, mod, digit, rm, rm_width;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 2)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);

    if (digit == 0 || digit == 1) {
        rm_width = (rex & PNO_REX_W) ? 64 : 32;
        if (digit == 0)
            (*form) = (rm_width == 64) ? PNO_FORM_INC_RM64 : PNO_FORM_INC_RM32;
        else
            (*form) = (rm_width == 64) ? PNO_FORM_DEC_RM64 : PNO_FORM_DEC_RM32;
    } else if (digit == 2) {
        rm_width = 64;
        (*form) = PNO_FORM_CALL_RM64;
    } else if (digit == 4) {
        rm_width = 64;
        (*form) = PNO_FORM_JMP_RM64;
    } else if (digit == 6) {
        rm_width = 64;
        (*form) = PNO_FORM_PUSH_RM64;
    } else {
        return 0;
    }

    tx->cur = p + 2;
    if (mod == 3) {
        if (!is_probe) {
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(rex & PNO_REX_B, rm);
        }
        return PNO_SIMPLE_1;
    } else {
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
            if (rc)
                return rc;
            pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
            out->opd[0] = rmopd;
        }
        return PNO_SIMPLE_1;
    }
}

static inline __attribute__((always_inline)) int pno_parse_rm_imm8(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t dispatch, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* 14: GRP1 rm8, imm8; 15: MOV rm8, imm8 - ~1.9% frequency */
    uint8_t modrm, mod, digit, rm;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 3)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);

    if (dispatch == 15) {
        if (digit != 0)
            return 0;
        (*form) = PNO_FORM_MOV_RM8_IMM8;
    } else {
        (*form) = pno_grp1_imm8[digit].form;
    }

    if (mod == 3) {
        if (!is_probe) {
            pno_write_reg8_imm8(out, pfx, rex, rm, p + 2);
        }
        tx->cur = p + 3;
        return PNO_SIMPLE_2;
    } else {
        tx->cur = p + 2;
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            tx->cur++;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, 8, addr_width, &rmopd);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            uint8_t imm8 = *tx->cur++;
            pno_write_mem_imm8(out, &rmopd, start_ip, (uint8_t)(tx->cur - tx->start), imm8);
        }
        return PNO_SIMPLE_2;
    }
}

static inline __attribute__((always_inline)) int pno_parse_shift_imm8(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* 0xC1: Group 2 rm{32,64}, imm8 - ~0.43% frequency */
    uint8_t modrm, mod, digit, rm, op_width;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 3)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    op_width = (rex & PNO_REX_W) ? 64 : 32;
    (*form) = pno_group2_form(digit, 2, op_width);
    if ((*form) == PNO_FORM_INVALID)
        return 0;

    if (mod == 3) {
        if (!is_probe) {
            uint8_t imm8 = p[2];
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(rex & PNO_REX_B, rm);
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = imm8;
        }
        tx->cur = p + 3;
        return PNO_SIMPLE_2;
    } else {
        tx->cur = p + 2;
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            tx->cur++;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if (tx->cur == tx->end)
                return 0;
            uint8_t imm8 = *tx->cur++;
            pno_write_mem_imm8(out, &rmopd, start_ip, (uint8_t)(tx->cur - tx->start), imm8);
        }
        return PNO_SIMPLE_2;
    }
}

static inline __attribute__((always_inline)) int pno_parse_acc_imm8(
    pno_dec_tx_t *PNO_RESTRICT tx, void *PNO_RESTRICT dst_ptr, const bool is_probe,
    const uint8_t *PNO_RESTRICT p, const pno_opcode_entry_t *PNO_RESTRICT entry,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    /* IMM8_ACC: AL, imm8 (0x04, 0x0C, 0x14, 0x1C, 0x24, 0x2C, 0x34, 0x3C, 0xA8) - ~0.4% frequency */
    if ((size_t)(tx->end - p) < 2)
        return 0;
    (*form) = entry->form;
    tx->cur = p + 2;
    if (!is_probe) {
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = PNO_REG_AL;
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = p[1];
    }
    return PNO_SIMPLE_2;
}

static inline __attribute__((always_inline)) int pno_parse_acc_imm32(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, void *PNO_RESTRICT dst_ptr,
    const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_opcode_entry_t *PNO_RESTRICT entry, const pno_pfx_t *PNO_RESTRICT pfx,
    pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    /* IMM32_ACC: EAX/RAX, imm32 - ~0.3% frequency */
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 5)
        return 0;
    (*form) = (rex & PNO_REX_W) ? entry->form_w : entry->form;
    tx->cur = p + 5;
    if (!is_probe) {
        uint32_t val32;
        memcpy(&val32, p + 1, sizeof(val32));
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = PNO_REG_RAX;
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = (rex & PNO_REX_W) ? (uint64_t)(int64_t)(int32_t)val32 : val32;
    }
    return PNO_SIMPLE_2;
}

static inline __attribute__((always_inline)) int pno_parse_group3(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, uint8_t dispatch, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* 18: TEST/GRP3 rm{32,64}; 19: TEST/GRP3 rm8 - ~1.5% frequency */
    uint8_t modrm, mod, digit, rm, op_width;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 2)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    digit = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    op_width = (dispatch == 19) ? 8 : ((rex & PNO_REX_W) ? 64 : 32);

    if (digit <= 1) {
        if (dispatch == 19) {
            (*form) = PNO_FORM_TEST_RM8_IMM8;
            if (mod == 3) {
                if ((size_t)(tx->end - p) < 3)
                    return 0;
                if (!is_probe) {
                    pno_write_reg8_imm8(out, pfx, rex, rm, p + 2);
                }
                tx->cur = p + 3;
                return PNO_SIMPLE_2;
            } else {
                tx->cur = p + 2;
                if (is_probe) {
                    int rc = pno_probe_skip_mem(tx, mod, rm);
                    if (rc)
                        return rc;
                    if (tx->cur == tx->end)
                        return 0;
                    tx->cur++;
                } else {
                    uint8_t addr_width = pno_address_width(mode, pfx);
                    int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, 8, addr_width, &rmopd);
                    if (rc)
                        return rc;
                    if (tx->cur == tx->end)
                        return 0;
                    uint8_t imm8 = *tx->cur++;
                    pno_write_mem_imm8(out, &rmopd, start_ip, (uint8_t)(tx->cur - tx->start), imm8);
                }
                return PNO_SIMPLE_2;
            }
        } else {
            (*form) = (op_width == 64) ? PNO_FORM_TEST_RM64_IMM32 : PNO_FORM_TEST_RM32_IMM32;
            if (mod == 3) {
                if ((size_t)(tx->end - p) < 6)
                    return 0;
                if (!is_probe) {
                    uint32_t val32;
                    memcpy(&val32, p + 2, sizeof(val32));
                    uint64_t imm = (op_width == 64) ? (uint64_t)(int64_t)(int32_t)val32 : val32;
                    pno_write_gpr_imm(out, rex, rm, imm);
                }
                tx->cur = p + 6;
                return PNO_SIMPLE_2;
            } else {
                tx->cur = p + 2;
                if (is_probe) {
                    int rc = pno_probe_skip_mem(tx, mod, rm);
                    if (rc)
                        return rc;
                    if ((size_t)(tx->end - tx->cur) < 4)
                        return 0;
                    tx->cur += 4;
                } else {
                    uint8_t addr_width = pno_address_width(mode, pfx);
                    int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, op_width, addr_width, &rmopd);
                    if (rc)
                        return rc;
                    if ((size_t)(tx->end - tx->cur) < 4)
                        return 0;
                    uint32_t val32;
                    memcpy(&val32, tx->cur, sizeof(val32));
                    tx->cur += 4;
                    uint64_t imm = (op_width == 64) ? (uint64_t)(int64_t)(int32_t)val32 : val32;
                    pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                    out->opd[0] = rmopd;
                    out->opd[1].kind = PNO_OPD_IMM;
                    out->opd[1].value.imm = imm;
                }
                return PNO_SIMPLE_2;
            }
        }
    } else {
        (*form) = pno_group3_form(digit, op_width);
        if ((*form) == PNO_FORM_INVALID)
            return 0;
        tx->cur = p + 2;
        if (mod == 3) {
            if (!is_probe) {
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = (op_width == 8)
                    ? pno_reg8(pfx, rm, rex & PNO_REX_B)
                    : pno_gpr(rex & PNO_REX_B, rm);
            }
            return PNO_SIMPLE_1;
        } else {
            if (is_probe) {
                int rc = pno_probe_skip_mem(tx, mod, rm);
                if (rc)
                    return rc;
            } else {
                uint8_t addr_width = pno_address_width(mode, pfx);
                int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, op_width, addr_width, &rmopd);
                if (rc)
                    return rc;
                pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
                out->opd[0] = rmopd;
            }
            return PNO_SIMPLE_1;
        }
    }
}

static inline __attribute__((always_inline)) int pno_parse_leave(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, const uint8_t *PNO_RESTRICT p,
    pno_form_t *PNO_RESTRICT form) {
    /* LEAVE: 64-bit mode only in simple path - ~0.9% frequency */
    if (mode != PNO_DEC_MODE_64)
        return 0;
    (*form) = PNO_FORM_LEAVE64;
    tx->cur = p + 1;
    return PNO_SIMPLE_0;
}

static inline __attribute__((always_inline)) int pno_parse_movsxd(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const uint8_t *PNO_RESTRICT p,
    const pno_pfx_t *PNO_RESTRICT pfx, pno_form_t *PNO_RESTRICT form) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    uint8_t rex = pfx->rex;
    pno_opd_t rmopd;
    /* MOVSXD r, rm32 - ~0.7% frequency */
    uint8_t modrm, mod, reg, rm;
    if (mode != PNO_DEC_MODE_64 || (size_t)(tx->end - p) < 2)
        return 0;
    modrm = p[1];
    mod = (uint8_t)(modrm >> 6);
    reg = (uint8_t)((modrm >> 3) & 7);
    rm = (uint8_t)(modrm & 7);
    (*form) = (rex & PNO_REX_W) ? PNO_FORM_MOVSXD_R64_RM32 : PNO_FORM_MOVSXD_R32_RM32;
    tx->cur = p + 2;
    if (mod == 3) {
        if (!is_probe)
            pno_write_extend_regs(out, pfx, rex, reg, rm, 32);
        return PNO_SIMPLE_2;
    } else {
        if (is_probe) {
            int rc = pno_probe_skip_mem(tx, mod, rm);
            if (rc)
                return rc;
        } else {
            uint8_t addr_width = pno_address_width(mode, pfx);
            int rc = pno_modrm_rm(tx, pfx, mode, mod, rm, 32, addr_width, &rmopd);
            if (rc)
                return rc;
            pno_fixup_ip_rel(&rmopd.value.mem, start_ip, (uint8_t)(tx->cur - tx->start));
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(rex & PNO_REX_R, reg);
            out->opd[1] = rmopd;
        }
        return PNO_SIMPLE_2;
    }
}

/* Compile-time eligibility only, never a per-instruction dispatch value.
 * Specialized policies require the public nonempty/mode checks and the
 * selected first-byte family; REX+0F also owns the bounded second-byte check.
 * Probe and legacy use ANY. */
typedef enum {
    PNO_CORE_ANY, PNO_CORE_DIRECT64,
    PNO_CORE_F3_64, PNO_CORE_C5_64, PNO_CORE_ADDR64, PNO_CORE_CS64,
    PNO_CORE_FS64, PNO_CORE_MAP0F64, PNO_CORE_REX0F64
} pno_core_policy_t;

/*
 * Entry routing for checked prefix/map and scalar-shape parsers. Families own
 * eligibility and input reads; only the shared success tail clears unused
 * operands and publishes the common header.
 *
 * Returning 0 means "not eligible" and the caller runs the general path
 * unchanged; returning a negative classified error means the instruction was
 * eligible but malformed, which the general path would report identically.
 *
 * Direct-output paths complete every fallible check before the first store
 * to `out`, so failure leaves the user's buffer untouched. Prefix-heavy
 * paths, including F3, retain the caller's transaction buffer, as selected
 * by pno_fast_needs_staging(). Adding a direct-output form here means
 * preserving the parse-before-write ordering.
 *
 * The parts that must agree with the general path are shared, not copied:
 * pno_operand_width / pno_address_width for the widths, pno_reg8 / pno_gpr for
 * register numbering, pno_select_width_form for the form, and
 * pno_fixup_ip_rel for IP-relative displacements. Eligibility and operand
 * order come from pno_simple_tab, generated from the same rows as the opcode
 * tables.
 * Address parsing must stay fused across family calls; intentional noinline
 * fallback helpers remain separate.
 */
static inline __attribute__((always_inline, flatten)) int pno_decode_core(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    void *PNO_RESTRICT dst_ptr, const bool is_probe, const pno_core_policy_t policy) {
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_view_t *view = (pno_view_t *)dst_ptr;
    const uint8_t *start = tx->start;
    const uint8_t *p = tx->cur;
    const pno_opcode_entry_t *entry;
    pno_reg_t seg = PNO_REG_NONE;
    uint8_t rex = 0;
    uint8_t opcode, dispatch;
    pno_form_t form;
    pno_cc_t cc = PNO_CC_NONE;
    int finish;

    if (policy == PNO_CORE_ANY && p == tx->end)
        return 0;
    switch (policy) {
    case PNO_CORE_F3_64: goto decode_f3;
    case PNO_CORE_C5_64: goto decode_c5;
    case PNO_CORE_ADDR64: goto decode_addr;
    case PNO_CORE_CS64: goto decode_opsize;
    case PNO_CORE_FS64: goto decode_fs;
    case PNO_CORE_MAP0F64: goto decode_0f;
    case PNO_CORE_REX0F64: goto decode_rex;
    default: break;
    }

    /* A bare NOP needs no prefix probes or operand parsing. */
    if ((policy == PNO_CORE_ANY || policy == PNO_CORE_DIRECT64) && *p == PNO_OPCODE_NOP) {
        form = pno_map_onebyte[PNO_OPCODE_NOP].form;
        tx->cur = p + 1;
        goto commit_0;
    }

    /* CET ENDBR64: f3 0f 1e fa; MOVDQU: f3 [rex] 0f 6f/7f */
    if (policy != PNO_CORE_DIRECT64 && *p == 0xF3) {
decode_f3:
        finish = pno_parse_f3(tx, mode, start_ip, dst_ptr, is_probe, p, &form);
        if (finish >= PNO_SIMPLE_COMMITTED)
            return finish - PNO_SIMPLE_COMMITTED;
        if (finish == PNO_SIMPLE_0)
            goto commit_0;
        if (finish == PNO_SIMPLE_SSE2)
            goto commit_sse_2;
        return finish;
    }

    /* VZEROALL: c5 fc 77 */
    if (policy != PNO_CORE_DIRECT64 && __builtin_expect(*p == 0xC5, 0)) {
decode_c5:
        finish = pno_parse_vzero(tx, mode, p, &form);
        if (finish == PNO_SIMPLE_VZERO)
            goto commit_vzero;
        return finish;
    }

    /* 67 E8: CALL rel32 with address-size override in 64-bit mode (common in libc) */
    if (policy != PNO_CORE_DIRECT64 && __builtin_expect(*p == 0x67, 0)) {
decode_addr:
        finish = pno_parse_addr_call(tx, mode, start_ip, dst_ptr, is_probe, p, &form);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        return finish;
    }

    if (((policy == PNO_CORE_ANY || policy == PNO_CORE_DIRECT64) && *p == 0x66)
        || (policy != PNO_CORE_DIRECT64 && mode == PNO_DEC_MODE_64 && *p == 0x2E)) {
decode_opsize:
        finish = pno_parse_opsize(tx, mode, start_ip, dst_ptr, is_probe, p, &form);
        if (finish == PNO_SIMPLE_0)
            goto commit_0;
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        if (finish == PNO_SIMPLE_SSE2)
            goto commit_sse_2;
        if (finish == PNO_SIMPLE_SSE3)
            goto commit_sse_3;
        return finish;
    }

    /* FS segment override prefix (e.g. stack canary / TLS) */
    if (policy != PNO_CORE_DIRECT64 && *p == PNO_PFX_FS) {
decode_fs:
        seg = PNO_REG_FS;
        p++;
        if (p == tx->end)
            return 0;
    }

    if (*p >= PNO_PFX_REX_FIRST && *p <= PNO_PFX_REX_LAST) {
decode_rex:
        if (mode != PNO_DEC_MODE_64)
            return 0;
        rex = *p++;
        if (policy != PNO_CORE_REX0F64 && p == tx->end)
            return 0;
    }
    if (policy == PNO_CORE_REX0F64)
        goto decode_0f;
    opcode = *p;
    if (policy != PNO_CORE_DIRECT64 && opcode == PNO_OPCODE_ESCAPE_0F) {
decode_0f: ;
        pno_pfx_t pfx = { .seg = seg, .rex = rex };
        finish = pno_parse_0f(tx, mode, start_ip, dst_ptr, is_probe, p, &form, &pfx, &cc);
        if (finish >= PNO_SIMPLE_COMMITTED)
            return finish - PNO_SIMPLE_COMMITTED;
        if (finish == PNO_SIMPLE_0)
            goto commit_0;
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        if (finish == PNO_SIMPLE_SSE2)
            goto commit_sse_2;
        return finish;
    }
    dispatch = pno_simple_tab[opcode];
    if (dispatch == 0)
        return 0; /* ineligible, or a 0F/VEX escape: the general path */
    pno_pfx_t pfx = { .seg = seg, .rex = rex };
    entry = &pno_map_onebyte[opcode];

    /* 40.8% frequency: dispatch 1 & 2 */
    if (__builtin_expect(dispatch <= 2, 1)) {
        finish = pno_parse_rm_reg(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, dispatch, entry, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 8) {
        finish = pno_parse_stack_reg(tx, mode, dst_ptr, is_probe, p, opcode, &pfx, &form);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        return finish;
    }

    if (dispatch == 5 || dispatch == 6) {
        finish = pno_parse_rel8(tx, mode, start_ip, dst_ptr, is_probe, p, opcode, dispatch, &form, &cc);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        return finish;
    }

    if (dispatch == 10) {
        finish = pno_parse_group1_simm8(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 9) {
        finish = pno_parse_reg_imm(tx, mode, dst_ptr, is_probe, p, opcode, &pfx, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 12 || dispatch == 13) {
        finish = pno_parse_rm_imm32(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, dispatch, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 7) {
        finish = pno_parse_rel32(tx, mode, start_ip, dst_ptr, is_probe, p, opcode, &form);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        return finish;
    }

    if (dispatch == 3) {
        finish = pno_parse_fixed(tx, p, opcode, entry, &pfx, &form);
        if (finish == PNO_SIMPLE_0)
            goto commit_0;
        return finish;
    }

    if (dispatch == 4) {
        finish = pno_parse_lea(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, opcode, entry, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 17) {
        finish = pno_parse_group5(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, &form);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        return finish;
    }

    if (dispatch == 14 || dispatch == 15) {
        finish = pno_parse_rm_imm8(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, dispatch, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 20) {
        finish = pno_parse_shift_imm8(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 21) {
        finish = pno_parse_acc_imm8(tx, dst_ptr, is_probe, p, entry, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 22) {
        finish = pno_parse_acc_imm32(tx, mode, dst_ptr, is_probe, p, entry, &pfx, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 18 || dispatch == 19) {
        finish = pno_parse_group3(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, dispatch, &form);
        if (finish == PNO_SIMPLE_1)
            goto commit_1;
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    if (dispatch == 11) {
        finish = pno_parse_leave(tx, mode, p, &form);
        if (finish == PNO_SIMPLE_0)
            goto commit_0;
        return finish;
    }

    if (dispatch == 16) {
        finish = pno_parse_movsxd(tx, mode, start_ip, dst_ptr, is_probe, p, &pfx, &form);
        if (finish == PNO_SIMPLE_2)
            goto commit_2;
        return finish;
    }

    return 0;


commit_0:
    if (!is_probe) out->opd[0].kind = PNO_OPD_NONE;
commit_1:
    if (!is_probe) out->opd[1].kind = PNO_OPD_NONE;
commit_2:
    if (!is_probe) {
        out->opd[2].kind = PNO_OPD_NONE;
        out->opd[3].kind = PNO_OPD_NONE;
    }
    pno_set_vec_attrs(view, 0, 0);
    goto commit_header;

/* Keep vector-width selection off integer success paths, and do not carry
 * a width temporary through prefix and operand parsing. */
commit_vzero:
    pno_set_vec_attrs(view, 256, 0);
    if (!is_probe) {
        out->opd[0].kind = PNO_OPD_NONE;
        out->opd[1].kind = PNO_OPD_NONE;
    }
    goto commit_vector_2;
commit_sse_2:
    pno_set_vec_attrs(view, 128, 0);
commit_vector_2:
    if (!is_probe) {
        out->opd[2].kind = PNO_OPD_NONE;
        out->opd[3].kind = PNO_OPD_NONE;
    }
    goto commit_header;
commit_sse_3:
    pno_set_vec_attrs(view, 128, 0);
    if (!is_probe) out->opd[3].kind = PNO_OPD_NONE;
commit_header:
    return pno_commit_simple_header((uint8_t)(tx->cur - start), mode, start_ip, view, form, cc);
}

static inline __attribute__((always_inline)) int pno_decode_simple(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip,
    pno_ins_t *PNO_RESTRICT out, const pno_core_policy_t policy) {
    return pno_decode_core(tx, mode, start_ip, out, false, policy);
}

static inline __attribute__((always_inline)) int pno_probe_simple(
    pno_dec_tx_t *PNO_RESTRICT tx, pno_dec_mode_t mode, uint64_t start_ip, pno_view_t *PNO_RESTRICT out) {
    return pno_decode_core(tx, mode, start_ip, out, true, PNO_CORE_ANY);
}

/* Complete this small form outside the large slow-integer switch. */
static __attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_reg_imm8(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,
    pno_dec_mode_t mode, uint8_t opcode, pno_ins_t *out) {
    uint8_t imm;
    int rc = pno_tx_read_u8(tx, &imm);
    if (rc)
        return rc;
    if (pfx->lock)
        return PNO_DEC_INVALID;
    out->form = PNO_FORM_MOV_R8_IMM8;
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_reg8(pfx, opcode & 7, pfx->rex & PNO_REX_B);
    out->opd[1].kind = PNO_OPD_IMM;
    out->opd[1].value.imm = imm;
    pno_finish_ins(tx, pfx, PNO_CC_NONE, start_ip, mode, out);
    return (int)out->len;
}

static __attribute__((noinline)) int pno_decode_general(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_dec_mode_t mode, pno_ins_t *out) {
    const pno_opcode_entry_t *entry;
    pno_pfx_t pfx = { 0 };
    pno_form_t form16;
    uint8_t opcode;
    uint8_t op_width;
    uint8_t addr_width;
    int rc;
    pno_cc_t cc = PNO_CC_NONE;

    pfx.seg = PNO_REG_NONE;
    rc = pno_collect_pfx(tx, &pfx, &opcode, mode);
    if (rc)
        return rc;

    if (pfx.evex || pfx.vex) {
        rc = pno_vec_prefix_path(tx, mode, &pfx, opcode, start_ip, out);
        return rc; /* SIMD success is fully committed; BMI finished itself. */
    }

    pno_set_vec_attrs(out, 0, 0);
    out->mask = PNO_MASK_NONE;
    out->zero = 0;
    entry = &pno_map_onebyte[opcode];
    if (entry->kind == PNO_ENC_NONE) {
        /* x87, string ops and the remaining one-byte holes are table rows.
         * Success returns a fully committed instruction. */
        return pno_decode_vec_onebyte(tx, mode, &pfx, opcode, start_ip, out);
    }
    /*
     * A rep prefix is only meaningful before the 0F escape, PUSH/POP segment
     * pairs (not implemented) and the RET family, where the SDM makes it a
     * hint the decoder must tolerate: F3 C3 is REP RET, which the reference
     * decoder accepts as a two-byte near return.
     */
    if (pfx.rep && opcode != PNO_OPCODE_ESCAPE_0F
        && !(opcode == PNO_OPCODE_NOP && pfx.rep == 2)
        && opcode != PNO_OPCODE_RET && opcode != PNO_OPCODE_RET_IMM16)
        return PNO_DEC_UNSUPPORTED;

    if (__builtin_expect(entry->kind == PNO_ENC_REG_IMM8, 0))
        return pno_decode_reg_imm8(tx, &pfx, start_ip, mode, opcode, out);

    op_width = pno_operand_width(mode, &pfx);
    addr_width = pno_address_width(mode, &pfx);
    form16 = op_width == 16 ? pno_map_onebyte_16[opcode] : PNO_FORM_INVALID;

    switch (entry->kind) {
    case PNO_ENC_FIXED:
        if (opcode == PNO_OPCODE_NOP && pfx.rep == 2 && !(pfx.rex & PNO_REX_B)) {
            /* F3 90: PAUSE. Without F3 it stays NOP; REX.B selects XCHG. */
            out->form = PNO_FORM_PAUSE;
        } else if (opcode == PNO_OPCODE_NOP && (pfx.rex & PNO_REX_B)) {
            uint8_t width = (pfx.rex & PNO_REX_W) ? 64 : op_width;

            out->form = width == 16 ? PNO_FORM_XCHG_RAX_R16
                      : (width == 64 ? PNO_FORM_XCHG_RAX_R64 : PNO_FORM_XCHG_RAX_R32);
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_B, 0);
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = PNO_REG_RAX;
        } else {
            out->form = entry->form;
        }
        break;

    case PNO_ENC_REL8:
    case PNO_ENC_REL32: {
        uint8_t rel_width = entry->kind == PNO_ENC_REL8 ? 8 : (mode == PNO_DEC_MODE_64 ? 32 : op_width);
        pno_form_t form = entry->kind == PNO_ENC_REL8 ? entry->form
                                                      : pno_select_width_form(entry, form16, rel_width);

        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        rc = pno_decode_rel(tx, start_ip, form, entry->kind, rel_width, mode, out);
        if (rc <= 0)
            return rc;
        break;
    }

    case PNO_ENC_IMM16: {
        uint16_t value;

        rc = pno_tx_read_u16(tx, &value);
        if (rc)
            return rc;
        out->form = entry->form;
        out->opd[0].kind = PNO_OPD_IMM;
        out->opd[0].value.imm = value;
        break;
    }

    case PNO_ENC_IMM8_ACC: {
        uint8_t value;

        rc = pno_tx_read_u8(tx, &value);
        if (rc)
            return rc;
        out->form = entry->form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = PNO_REG_AL;
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = value;
        break;
    }

    case PNO_ENC_IMM32_ACC: {
        uint64_t value;
        pno_form_t form = pno_select_width_form(entry, form16, op_width);

        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        if (op_width == 16) {
            uint16_t value16;

            rc = pno_tx_read_u16(tx, &value16);
            if (rc)
                return rc;
            value = value16;
        } else {
            uint32_t value32;

            rc = pno_tx_read_u32(tx, &value32);
            if (rc)
                return rc;
            value = op_width == 64 ? (uint64_t)(int64_t)(int32_t)value32 : value32;
        }
        out->form = form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = PNO_REG_RAX;
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = value;
        break;
    }

    case PNO_ENC_REG_IMM32: {
        uint64_t imm;
        pno_form_t form = pno_select_width_form(entry, form16, op_width);

        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        if (op_width == 16) {
            uint16_t value;

            rc = pno_tx_read_u16(tx, &value);
            if (rc)
                return rc;
            imm = value;
        } else if (op_width == 64) {
            rc = pno_tx_read_u64(tx, &imm);
            if (rc)
                return rc;
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            imm = value;
        }
        out->form = form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(
            pfx.rex & PNO_REX_B, (uint8_t)(opcode - PNO_OPCODE_MOV_R32_IMM32_BASE));
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = imm;
        break;
    }

    case PNO_ENC_REG_ONLY: {
        uint8_t stack_width = mode == PNO_DEC_MODE_64 ? (pfx.opsz ? 16 : 64) : op_width;
        uint8_t base = entry->form == PNO_FORM_PUSH_R64 ? PNO_OPCODE_PUSH_R64_BASE
                                                        : PNO_OPCODE_POP_R64_BASE;

        if (stack_width == 16)
            out->form = entry->form == PNO_FORM_PUSH_R64 ? PNO_FORM_PUSH_R16 : PNO_FORM_POP_R16;
        else if (stack_width == 32)
            out->form = entry->form == PNO_FORM_PUSH_R64 ? PNO_FORM_PUSH_R32 : PNO_FORM_POP_R32;
        else
            out->form = entry->form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(
            pfx.rex & PNO_REX_B, (uint8_t)(opcode - base));
        break;
    }
    case PNO_ENC_PUSH_IMM8:
    case PNO_ENC_PUSH_IMM: {
        uint8_t stack_width = mode == PNO_DEC_MODE_64 ? (pfx.opsz ? 16 : 64) : op_width;
        int64_t value;

        if (entry->kind == PNO_ENC_PUSH_IMM8) {
            int8_t imm8;

            rc = pno_tx_read_i8(tx, &imm8);
            if (rc)
                return rc;
            value = imm8;
            out->form = stack_width == 16 ? PNO_FORM_PUSH_IMM8_16
                      : (stack_width == 64 ? PNO_FORM_PUSH_IMM8_64 : PNO_FORM_PUSH_IMM8_32);
        } else if (stack_width == 16) {
            int16_t imm16;

            rc = pno_tx_read_i16(tx, &imm16);
            if (rc)
                return rc;
            value = imm16;
            out->form = PNO_FORM_PUSH_IMM16;
        } else {
            int32_t imm32;

            rc = pno_tx_read_i32(tx, &imm32);
            if (rc)
                return rc;
            value = imm32;
            out->form = stack_width == 64 ? PNO_FORM_PUSH_IMM64 : PNO_FORM_PUSH_IMM32;
        }
        out->opd[0].kind = PNO_OPD_IMM;
        out->opd[0].value.imm = pno_imm_normalize((uint64_t)value, stack_width);
        break;
    }

    case PNO_ENC_XCHG_ACC: {
        uint8_t width = op_width;
        uint8_t index = (uint8_t)(opcode - PNO_OPCODE_XCHG_ACC_BASE);

        out->form = width == 16 ? PNO_FORM_XCHG_RAX_R16
                  : (width == 64 ? PNO_FORM_XCHG_RAX_R64 : PNO_FORM_XCHG_RAX_R32);
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_B, index);
        out->opd[1].kind = PNO_OPD_REG;
        out->opd[1].value.reg = PNO_REG_RAX;
        break;
    }
    case PNO_ENC_SIGNEXT:
        if (opcode == PNO_OPCODE_SIGNEXT) {
            if (mode == PNO_DEC_MODE_64)
                out->form = (pfx.rex & PNO_REX_W) ? PNO_FORM_CDQE : (pfx.opsz ? PNO_FORM_CBW : PNO_FORM_CWDE);
            else if (mode == PNO_DEC_MODE_32)
                out->form = pfx.opsz ? PNO_FORM_CBW : PNO_FORM_CWDE;
            else
                out->form = pfx.opsz ? PNO_FORM_CWDE : PNO_FORM_CBW;
        } else {
            if (mode == PNO_DEC_MODE_64)
                out->form = (pfx.rex & PNO_REX_W) ? PNO_FORM_CQO : (pfx.opsz ? PNO_FORM_CWD : PNO_FORM_CDQ);
            else if (mode == PNO_DEC_MODE_32)
                out->form = pfx.opsz ? PNO_FORM_CWD : PNO_FORM_CDQ;
            else
                out->form = pfx.opsz ? PNO_FORM_CDQ : PNO_FORM_CWD;
        }
        break;


    case PNO_ENC_JCC_REL8:
        cc = (pno_cc_t)(opcode - PNO_OPCODE_JCC_REL8_BASE);
        rc = pno_decode_rel(tx, start_ip, entry->form, entry->kind, 8, mode, out);
        if (rc <= 0)
            return rc;
        break;

    case PNO_ENC_JCXZ: {
        pno_form_t form = addr_width == 16 ? PNO_FORM_JCXZ_REL8
                         : (addr_width == 32 ? PNO_FORM_JECXZ_REL8 : PNO_FORM_JRCXZ_REL8);
        /* rel8 itself is unaffected by 66/67; the target wraps like any branch. */
        rc = pno_decode_rel(tx, start_ip, form, PNO_ENC_JCC_REL8, 8, mode, out);
        if (rc <= 0)
            return rc;
        break;
    }

    case PNO_ENC_MOVBE: {
        uint8_t modrm, mod, reg, rm;
        pno_opd_t rmopd = { 0 };
        pno_form_t form;
        int to_register = opcode == PNO_OPCODE_MOVBE_R_M;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        if (mod == 3)
            return PNO_DEC_INVALID;
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
        if (rc)
            return rc;
        if (to_register)
            form = op_width == 16 ? PNO_FORM_MOVBE_R16_M16
                 : (op_width == 64 ? PNO_FORM_MOVBE_R64_M64 : PNO_FORM_MOVBE_R32_M32);
        else
            form = op_width == 16 ? PNO_FORM_MOVBE_M16_R16
                 : (op_width == 64 ? PNO_FORM_MOVBE_M64_R64 : PNO_FORM_MOVBE_M32_R32);
        out->form = form;
        if (to_register) {
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            out->opd[1] = rmopd;
        } else {
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
        }
        break;
    }

    case PNO_ENC_MAP_TWOBYTE: {
        uint8_t opcode2;
        const pno_opcode_entry_t *entry2;

        rc = pno_tx_read_u8(tx, &opcode2);
        if (rc)
            return rc;
        entry2 = &pno_map_twobyte[opcode2];
        if (pfx.rep || pfx.opsz || opcode2 == PNO_OPCODE_ESCAPE_0F38
            || opcode2 == PNO_OPCODE_ESCAPE_0F3A || entry2->kind == PNO_ENC_NONE) {
            rc = pno_vec_try_legacy_0f(tx, mode, &pfx, opcode2, start_ip, out);
            if (rc > 0)
                return rc; /* committed by the generated emitters */
            if (rc < 0)
                return rc;
        }

        if (entry2->kind == PNO_ENC_NONE)
            return PNO_DEC_UNSUPPORTED;
        if (pfx.rep && entry2->kind != PNO_ENC_ENDBR
            && !(pfx.rep == 2 && (opcode2 == PNO_OPCODE_BSF || opcode2 == PNO_OPCODE_BSR)))
            return PNO_DEC_UNSUPPORTED;

        switch (entry2->kind) {
        case PNO_ENC_JCC_REL32: {
            uint8_t rel_width = mode == PNO_DEC_MODE_64 ? 32 : op_width;
            pno_form_t form = rel_width == 16 ? PNO_FORM_JCC_REL16 : entry2->form;
            cc = (pno_cc_t)(opcode2 - PNO_OPCODE_JCC_REL32_BASE);
            rc = pno_decode_rel(tx, start_ip, form, entry2->kind, rel_width, mode, out);
            if (rc <= 0)
                return rc;
            break;
        }
        case PNO_ENC_NOP_RM: {
            uint8_t modrm, mod, digit, rm;
            pno_opd_t rmopd = { 0 };

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            digit = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (digit != 0)
                return PNO_DEC_UNSUPPORTED;
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            out->form = op_width == 16 ? PNO_FORM_NOP_RM16
                                        : (op_width == 64 ? entry2->form_w : entry2->form);
            out->opd[0] = rmopd;
            break;
        }
        case PNO_ENC_ENDBR: {
            uint8_t modrm;

            if (pfx.rep != 2)
                return PNO_DEC_UNSUPPORTED;
            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            if (mode == PNO_DEC_MODE_64 && modrm == 0xfa) {
                out->form = PNO_FORM_ENDBR64;
            } else if (modrm == 0xfb || (mode != PNO_DEC_MODE_64 && modrm == 0xfa)) {
                out->form = PNO_FORM_ENDBR32;
            } else {
                return PNO_DEC_UNSUPPORTED;
            }
            break;
        }
        case PNO_ENC_EXT_RM8:
        case PNO_ENC_EXT_RM16: {
            uint8_t modrm, mod, reg, rm;
            uint8_t src_width = (entry2->kind == PNO_ENC_EXT_RM8) ? 8 : 16;
            pno_opd_t rmopd = { 0 };
            pno_form_t form;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);

            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, src_width, addr_width, &rmopd);
            if (rc)
                return rc;

            if (entry2->kind == PNO_ENC_EXT_RM8) {
                if (entry2->form == PNO_FORM_MOVZX_R32_RM8)
                    form = (op_width == 16) ? PNO_FORM_MOVZX_R16_RM8
                         : ((op_width == 64) ? PNO_FORM_MOVZX_R64_RM8 : PNO_FORM_MOVZX_R32_RM8);
                else
                    form = (op_width == 16) ? PNO_FORM_MOVSX_R16_RM8
                         : ((op_width == 64) ? PNO_FORM_MOVSX_R64_RM8 : PNO_FORM_MOVSX_R32_RM8);
            } else {
                if (entry2->form == PNO_FORM_MOVZX_R32_RM16)
                    form = (op_width == 16) ? PNO_FORM_MOVZX_R16_RM16
                         : ((op_width == 64) ? PNO_FORM_MOVZX_R64_RM16 : PNO_FORM_MOVZX_R32_RM16);
                else
                    form = (op_width == 16) ? PNO_FORM_MOVSX_R16_RM16
                         : ((op_width == 64) ? PNO_FORM_MOVSX_R64_RM16 : PNO_FORM_MOVSX_R32_RM16);
            }

            out->form = form;
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            out->opd[1] = rmopd;
            break;
        }
        case PNO_ENC_BITSCAN: {
            uint8_t modrm, mod, reg, rm;
            pno_opd_t rmopd = { 0 };
            pno_form_t form;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if (pfx.rep == 2 && opcode2 == PNO_OPCODE_BSF)
                form = (op_width == 16) ? PNO_FORM_TZCNT_R16_RM16
                     : ((op_width == 64) ? PNO_FORM_TZCNT_R64_RM64 : PNO_FORM_TZCNT_R32_RM32);
            else if (pfx.rep == 2 && opcode2 == PNO_OPCODE_BSR)
                form = (op_width == 16) ? PNO_FORM_LZCNT_R16_RM16
                     : ((op_width == 64) ? PNO_FORM_LZCNT_R64_RM64 : PNO_FORM_LZCNT_R32_RM32);
            else if (opcode2 == PNO_OPCODE_BSF)
                form = (op_width == 16) ? PNO_FORM_BSF_R16_RM16
                     : ((op_width == 64) ? PNO_FORM_BSF_R64_RM64 : PNO_FORM_BSF_R32_RM32);
            else
                form = (op_width == 16) ? PNO_FORM_BSR_R16_RM16
                     : ((op_width == 64) ? PNO_FORM_BSR_R64_RM64 : PNO_FORM_BSR_R32_RM32);
            out->form = form;
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            out->opd[1] = rmopd;
            break;
        }
        case PNO_ENC_IMUL_R_RM:
        case PNO_ENC_CMPXCHG:
        case PNO_ENC_CMOVCC:
        case PNO_ENC_SETCC: {
            uint8_t modrm, mod, reg, rm;
            pno_opd_t rmopd = { 0 };

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (entry2->kind == PNO_ENC_SETCC) {
                rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, 8, addr_width, &rmopd);
                if (rc)
                    return rc;
                out->form = PNO_FORM_SETCC_RM8;
                cc = (pno_cc_t)(opcode2 - PNO_OPCODE_SETCC_BASE);
                out->opd[0] = rmopd;
            } else {
                uint8_t rm_width = (entry2->kind == PNO_ENC_CMPXCHG && opcode2 == PNO_OPCODE_CMPXCHG_RM8_R8)
                    ? 8 : op_width;

                rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
                if (rc)
                    return rc;
                if (entry2->kind == PNO_ENC_IMUL_R_RM)
                    out->form = (op_width == 16) ? PNO_FORM_IMUL_R16_RM16
                              : ((op_width == 64) ? PNO_FORM_IMUL_R64_RM64 : PNO_FORM_IMUL_R32_RM32);
                else if (entry2->kind == PNO_ENC_CMPXCHG) {
                    if (opcode2 == PNO_OPCODE_CMPXCHG_RM8_R8)
                        out->form = PNO_FORM_CMPXCHG_RM8_R8;
                    else
                        out->form = op_width == 16 ? PNO_FORM_CMPXCHG_RM16_R16
                                  : (op_width == 64 ? PNO_FORM_CMPXCHG_RM64_R64 : PNO_FORM_CMPXCHG_RM32_R32);
                } else
                    out->form = (op_width == 16) ? PNO_FORM_CMOV_R16_RM16
                              : ((op_width == 64) ? PNO_FORM_CMOV_R64_RM64 : PNO_FORM_CMOV_R32_RM32);
                if (entry2->kind == PNO_ENC_CMOVCC)
                    cc = (pno_cc_t)(opcode2 - PNO_OPCODE_CMOVCC_BASE);
                if (entry2->kind == PNO_ENC_CMPXCHG) {
                    out->opd[0] = rmopd;
                    out->opd[1].kind = PNO_OPD_REG;
                    out->opd[1].value.reg = rm_width == 8
                        ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                        : pno_gpr(pfx.rex & PNO_REX_R, reg);
                } else {
                    out->opd[0].kind = PNO_OPD_REG;
                    out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
                    out->opd[1] = rmopd;
                }
            }
            break;
        }
        case PNO_ENC_BIT_R_RM: {
            uint8_t modrm, mod, reg, rm;
            pno_opd_t rmopd = { 0 };

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            out->form = pno_bit_register_form(opcode2 == PNO_OPCODE_BT_R_RM ? 0
                        : (opcode2 == PNO_OPCODE_BTS_R_RM ? 1
                           : (opcode2 == PNO_OPCODE_BTR_R_RM ? 2 : 3)), op_width);
            if (out->form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_BIT_RM_IMM8: {
            static const uint8_t operation[8] = { 0xff, 0xff, 0xff, 0xff, 0, 1, 2, 3 };
            uint8_t modrm, digit, rm, imm;
            pno_opd_t rmopd = { 0 };

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            digit = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (operation[digit] == 0xff)
                return PNO_DEC_UNSUPPORTED;
            rc = pno_modrm_rm(tx, &pfx, mode, (uint8_t)(modrm >> 6), rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            rc = pno_tx_read_u8(tx, &imm);
            if (rc)
                return rc;
            out->form = pno_bit_immediate_form(operation[digit], op_width);
            if (out->form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = imm;
            break;
        }
        case PNO_ENC_DOUBLE_SHIFT_CL:
        case PNO_ENC_DOUBLE_SHIFT_IMM8: {
            uint8_t modrm, mod, reg, rm;
            pno_opd_t rmopd = { 0 };
            pno_form_t form;
            uint8_t count;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            form = pno_double_shift_form(opcode2, op_width, entry2->kind == PNO_ENC_DOUBLE_SHIFT_IMM8);
            if (form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            if (entry2->kind == PNO_ENC_DOUBLE_SHIFT_IMM8) {
                rc = pno_tx_read_u8(tx, &count);
                if (rc)
                    return rc;
            }
            out->form = form;
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            if (entry2->kind == PNO_ENC_DOUBLE_SHIFT_CL) {
                out->opd[2].kind = PNO_OPD_REG;
                out->opd[2].value.reg = PNO_REG_CL;
            } else {
                out->opd[2].kind = PNO_OPD_IMM;
                out->opd[2].value.imm = count;
            }
            break;
        }
        case PNO_ENC_XADD: {
            uint8_t modrm, mod, reg, rm;
            uint8_t width = opcode2 == PNO_OPCODE_XADD_RM8_R8 ? 8 : op_width;
            pno_opd_t rmopd = { 0 };

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, width, addr_width, &rmopd);
            if (rc)
                return rc;
            out->form = width == 8 ? PNO_FORM_XADD_RM8_R8
                      : (width == 16 ? PNO_FORM_XADD_RM16_R16
                         : (width == 64 ? PNO_FORM_XADD_RM64_R64 : PNO_FORM_XADD_RM32_R32));
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = width == 8 ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                                                 : pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_MAP_0F38: {
            uint8_t opcode3, modrm, mod, reg, rm;
            const pno_opcode_entry_t *entry3;
            pno_opd_t rmopd = { 0 };
            pno_form_t form;
            int to_register;

            rc = pno_tx_read_u8(tx, &opcode3);
            if (rc)
                return rc;
            entry3 = &pno_map_0f38[opcode3];
            if (entry3->kind != PNO_ENC_MOVBE)
                return PNO_DEC_UNSUPPORTED;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (mod == 3)
                return PNO_DEC_INVALID;
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
            if (rc)
                return rc;
            to_register = opcode3 == PNO_OPCODE_MOVBE_R_M;
            if (to_register)
                form = op_width == 16 ? PNO_FORM_MOVBE_R16_M16
                     : (op_width == 64 ? PNO_FORM_MOVBE_R64_M64 : PNO_FORM_MOVBE_R32_M32);
            else
                form = op_width == 16 ? PNO_FORM_MOVBE_M16_R16
                     : (op_width == 64 ? PNO_FORM_MOVBE_M64_R64 : PNO_FORM_MOVBE_M32_R32);
            out->form = form;
            if (to_register) {
                out->opd[0].kind = PNO_OPD_REG;
                out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
                out->opd[1] = rmopd;
            } else {
                out->opd[0] = rmopd;
                out->opd[1].kind = PNO_OPD_REG;
                out->opd[1].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            }
            break;
        }
        case PNO_ENC_SYSTEM:
            if (opcode2 == PNO_OPCODE_SYSCALL && mode != PNO_DEC_MODE_64)
                return PNO_DEC_UNSUPPORTED;
            out->form = opcode2 == PNO_OPCODE_SYSEXIT && mode == PNO_DEC_MODE_64
                && (pfx.rex & PNO_REX_W) ? PNO_FORM_SYSEXIT64 : entry2->form;
            break;
        case PNO_ENC_VEX:
            return PNO_DEC_UNSUPPORTED;
        case PNO_ENC_BSWAP: {
            uint8_t reg = (uint8_t)(opcode2 - PNO_OPCODE_BSWAP_BASE);

            out->form = op_width == 16 ? PNO_FORM_BSWAP_R16
                      : (op_width == 64 ? PNO_FORM_BSWAP_R64 : PNO_FORM_BSWAP_R32);
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_B, reg);
            break;
        }
        default:
            return PNO_DEC_INVALID;
        }
        break;
    }

    case PNO_ENC_RM_R:
    case PNO_ENC_R_RM:
    case PNO_ENC_LEA:
    case PNO_ENC_RM8_R8:
    case PNO_ENC_R8_RM8: {
        uint8_t modrm, mod, reg, rm;
        uint8_t reg_width = entry->kind == PNO_ENC_RM8_R8 || entry->kind == PNO_ENC_R8_RM8
            ? 8 : op_width;
        pno_opd_t rmopd = { 0 };

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        if (entry->kind == PNO_ENC_LEA && mod == 3)
            return PNO_DEC_INVALID;

        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, reg_width, addr_width, &rmopd);
        if (rc)
            return rc;

        switch (entry->kind) {
        case PNO_ENC_RM_R:
        case PNO_ENC_RM8_R8:
            out->form = entry->kind == PNO_ENC_RM_R
                ? pno_select_width_form(entry, form16, op_width) : entry->form;
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = entry->kind == PNO_ENC_RM_R
                ? pno_gpr(pfx.rex & PNO_REX_R, reg)
                : pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R);
            break;
        case PNO_ENC_R_RM:
        case PNO_ENC_R8_RM8:
        case PNO_ENC_LEA:
            out->form = entry->kind == PNO_ENC_R8_RM8 ? entry->form
                : pno_select_width_form(entry, form16, op_width);
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = entry->kind == PNO_ENC_R8_RM8
                ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                : pno_gpr(pfx.rex & PNO_REX_R, reg);
            out->opd[1] = rmopd;
            break;
        default:
            return PNO_DEC_INVALID;
        }
        if (out->form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        break;
    }

    case PNO_ENC_GRP2_ONE:
    case PNO_ENC_GRP2_CL:
    case PNO_ENC_GRP2_IMM8: {
        uint8_t modrm, mod, digit, rm;
        uint8_t rm_width = (opcode == PNO_OPCODE_GRP2_RM8_IMM8
                            || opcode == PNO_OPCODE_GRP2_RM8_ONE
                            || opcode == PNO_OPCODE_GRP2_RM8_CL) ? 8 : op_width;
        uint8_t count_kind = entry->kind == PNO_ENC_GRP2_ONE ? 0
                           : (entry->kind == PNO_ENC_GRP2_CL ? 1 : 2);
        pno_opd_t rmopd = { 0 };
        pno_form_t form;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
        if (rc)
            return rc;
        form = pno_group2_form(digit, count_kind, rm_width);
        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;

        out->form = form;
        out->opd[0] = rmopd;
        if (count_kind == 0) {
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = 1;
        } else if (count_kind == 1) {
            out->opd[1].kind = PNO_OPD_REG;
            out->opd[1].value.reg = PNO_REG_CL;
        } else {
            uint8_t count;

            rc = pno_tx_read_u8(tx, &count);
            if (rc)
                return rc;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = count;
        }
        break;
    }

    case PNO_ENC_IMUL_R_RM_IMM32:
    case PNO_ENC_IMUL_R_RM_IMM8: {
        uint8_t modrm, mod, reg, rm;
        pno_opd_t rmopd = { 0 };
        pno_form_t form;
        uint64_t imm;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
        if (rc)
            return rc;
        if (entry->kind == PNO_ENC_IMUL_R_RM_IMM8) {
            int8_t value;

            rc = pno_tx_read_i8(tx, &value);
            if (rc)
                return rc;
            form = (op_width == 16) ? PNO_FORM_IMUL_R16_RM16_IMM8
                 : ((op_width == 64) ? PNO_FORM_IMUL_R64_RM64_IMM8 : PNO_FORM_IMUL_R32_RM32_IMM8);
            imm = pno_imm_normalize((uint64_t)(int64_t)value, op_width);
        } else if (op_width == 16) {
            uint16_t value;

            rc = pno_tx_read_u16(tx, &value);
            if (rc)
                return rc;
            form = PNO_FORM_IMUL_R16_RM16_IMM16;
            imm = value;
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            form = (op_width == 64) ? PNO_FORM_IMUL_R64_RM64_IMM32 : PNO_FORM_IMUL_R32_RM32_IMM32;
            imm = op_width == 64 ? (uint64_t)(int64_t)(int32_t)value : value;
        }
        out->form = form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
        out->opd[1] = rmopd;
        out->opd[2].kind = PNO_OPD_IMM;
        out->opd[2].value.imm = imm;
        break;
    }

    case PNO_ENC_GRP1_IMM8:
    case PNO_ENC_GRP1_IMM32:
    case PNO_ENC_GRP1_IMM8S:
    case PNO_ENC_MOV_RM_IMM8:
    case PNO_ENC_MOV_RM_IMM32: {
        uint8_t modrm, mod, digit, rm;
        const pno_opcode_entry_t *g = NULL;
        pno_form_t group_form16 = PNO_FORM_INVALID;
        pno_form_t form;
        pno_opd_t rmopd = { 0 };
        uint8_t rm_width;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        switch (entry->kind) {
        case PNO_ENC_GRP1_IMM8:
            g = &pno_grp1_imm8[digit];
            break;
        case PNO_ENC_GRP1_IMM32:
            g = &pno_grp1_imm32[digit];
            group_form16 = op_width == 16 ? pno_grp1_imm16[digit] : PNO_FORM_INVALID;
            break;
        case PNO_ENC_GRP1_IMM8S:
            g = &pno_grp1_imm8s[digit];
            group_form16 = op_width == 16 ? pno_grp1_imm8s16[digit] : PNO_FORM_INVALID;
            break;
        default:
            if (digit != 0)
                return PNO_DEC_INVALID;
            break;
        }

        rm_width = entry->kind == PNO_ENC_GRP1_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM8
            ? 8 : op_width;
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
        if (rc)
            return rc;

        if (entry->kind == PNO_ENC_GRP1_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM8) {
            uint8_t value;

            rc = pno_tx_read_u8(tx, &value);
            if (rc)
                return rc;
            form = g ? g->form : entry->form;
            out->opd[1].value.imm = value;
        } else if (entry->kind == PNO_ENC_GRP1_IMM8S) {
            int8_t value;

            rc = pno_tx_read_i8(tx, &value);
            if (rc)
                return rc;
            form = pno_select_width_form(g, group_form16, op_width);
            out->opd[1].value.imm = pno_imm_normalize((uint64_t)(int64_t)value, op_width);
        } else if (op_width == 16) {
            uint16_t value;

            rc = pno_tx_read_u16(tx, &value);
            if (rc)
                return rc;
            form = entry->kind == PNO_ENC_GRP1_IMM32
                ? pno_select_width_form(g, group_form16, op_width) : form16;
            out->opd[1].value.imm = value;
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            form = entry->kind == PNO_ENC_GRP1_IMM32 || entry->kind == PNO_ENC_MOV_RM_IMM32
                ? pno_select_width_form(g ? g : entry, PNO_FORM_INVALID, op_width)
                : pno_select_width_form(g, group_form16, op_width);
            out->opd[1].value.imm = op_width == 64 ? (uint64_t)(int64_t)(int32_t)value : value;
        }
        out->opd[0] = rmopd;
        out->opd[1].kind = PNO_OPD_IMM;
        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        out->form = form;
        break;
    }

    case PNO_ENC_TEST_RM_IMM8: {
        uint8_t modrm, mod, digit, rm;
        pno_opd_t rmopd = { 0 };

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, 8, addr_width, &rmopd);
        if (rc)
            return rc;
        out->opd[0] = rmopd;
        if (digit <= 1) {
            uint8_t value;

            rc = pno_tx_read_u8(tx, &value);
            if (rc)
                return rc;
            out->form = entry->form;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = value;
        } else {
            out->form = pno_group3_form(digit, 8);
        }
        break;
    }

    case PNO_ENC_TEST_RM_IMM: {
        uint8_t modrm, mod, digit, rm;
        pno_opd_t rmopd = { 0 };

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, op_width, addr_width, &rmopd);
        if (rc)
            return rc;
        out->opd[0] = rmopd;
        if (digit <= 1) {
            pno_form_t form;
            uint64_t imm;

            if (op_width == 16) {
                uint16_t value16;

                rc = pno_tx_read_u16(tx, &value16);
                if (rc)
                    return rc;
                form = form16;
                imm = value16;
            } else {
                uint32_t value32;

                rc = pno_tx_read_u32(tx, &value32);
                if (rc)
                    return rc;
                form = (op_width == 64) ? entry->form_w : entry->form;
                imm = (op_width == 64) ? (uint64_t)(int64_t)(int32_t)value32 : value32;
            }
            if (form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            out->form = form;
            out->opd[1].kind = PNO_OPD_IMM;
            out->opd[1].value.imm = imm;
        } else {
            out->form = pno_group3_form(digit, op_width);
            if (out->form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
        }
        break;
    }

    case PNO_ENC_LEAVE:
        if (mode == PNO_DEC_MODE_64)
            out->form = pfx.opsz ? PNO_FORM_LEAVE16 : PNO_FORM_LEAVE64;
        else
            out->form = (op_width == 16) ? PNO_FORM_LEAVE16 : PNO_FORM_LEAVE32;
        break;
    case PNO_ENC_MOVSXD: {
        uint8_t modrm, mod, reg, rm;
        uint8_t rm_width;
        pno_opd_t rmopd = { 0 };

        /* 63 is only MOVSXD in 64-bit mode; in 16/32-bit mode it is ARPL. */
        if (mode != PNO_DEC_MODE_64)
            return PNO_DEC_UNSUPPORTED;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        rm_width = (pfx.rex & PNO_REX_W) ? 32 : (pfx.opsz ? 16 : 32);
        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
        if (rc)
            return rc;

        out->form = (pfx.rex & PNO_REX_W) ? PNO_FORM_MOVSXD_R64_RM32
                   : (pfx.opsz ? PNO_FORM_MOVSXD_R16_RM16 : PNO_FORM_MOVSXD_R32_RM32);
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
        out->opd[1] = rmopd;
        break;
    }

    case PNO_ENC_GRP4: {
        uint8_t modrm, mod, digit, rm;
        pno_opd_t rmopd = { 0 };

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if (digit > 1)
            return PNO_DEC_UNSUPPORTED;

        rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, 8, addr_width, &rmopd);
        if (rc)
            return rc;

        out->form = (digit == 0) ? PNO_FORM_INC_RM8 : PNO_FORM_DEC_RM8;
        out->opd[0] = rmopd;
        break;
    }

    case PNO_ENC_GRP5: {
        uint8_t modrm, mod, digit, rm;
        uint8_t rm_width;
        pno_opd_t rmopd = { 0 };

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if (digit == 0 || digit == 1) {
            /* INC rm, DEC rm */
            rm_width = op_width;
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if (digit == 0)
                out->form = (op_width == 16) ? PNO_FORM_INC_RM16
                          : ((op_width == 64) ? PNO_FORM_INC_RM64 : PNO_FORM_INC_RM32);
            else
                out->form = (op_width == 16) ? PNO_FORM_DEC_RM16
                          : ((op_width == 64) ? PNO_FORM_DEC_RM64 : PNO_FORM_DEC_RM32);
        } else if (digit == 2 || digit == 4) {
            /* CALL rm, JMP rm */
            /* In 64-bit mode, operand size is forced to 64-bit regardless of 66. */
            rm_width = (mode == PNO_DEC_MODE_64) ? 64 : op_width;
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, rm_width, addr_width, &rmopd);
            if (rc)
                return rc;
            if (digit == 2)
                out->form = (rm_width == 16) ? PNO_FORM_CALL_RM16
                          : ((rm_width == 64) ? PNO_FORM_CALL_RM64 : PNO_FORM_CALL_RM32);
            else
                out->form = (rm_width == 16) ? PNO_FORM_JMP_RM16
                          : ((rm_width == 64) ? PNO_FORM_JMP_RM64 : PNO_FORM_JMP_RM32);
        } else if (digit == 6) {
            /* PUSH rm */
            uint8_t stack_width = (mode == PNO_DEC_MODE_64) ? (pfx.opsz ? 16 : 64) : op_width;
            rc = pno_modrm_rm(tx, &pfx, mode, mod, rm, stack_width, addr_width, &rmopd);
            if (rc)
                return rc;
            out->form = (stack_width == 16) ? PNO_FORM_PUSH_RM16
                      : ((stack_width == 64) ? PNO_FORM_PUSH_RM64 : PNO_FORM_PUSH_RM32);
        } else {
            return (digit == 7) ? PNO_DEC_INVALID : PNO_DEC_UNSUPPORTED;
        }

        out->opd[0] = rmopd;
        break;
    }

    case PNO_ENC_NONE:
    default:
        return PNO_DEC_INVALID;
    }

    pno_finish_ins(tx, &pfx, cc, start_ip, mode, out);
    return (int)out->len;
}

void pno_finish_ins(pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_cc_t cc,
                    uint64_t start_ip, pno_dec_mode_t mode, pno_ins_t *out) {
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    unsigned n = pno_nops_of(out->form);
    if (n > 4)
        n = 4;
    if (tx->has_mem) {
        for (unsigned i = 0; i < n; i++) {
            if (out->opd[i].kind == PNO_OPD_MEM) {
                pno_reg_t b = out->opd[i].value.mem.base;
                if (b == PNO_REG_RIP || b == PNO_REG_EIP)
                    pno_fixup_ip_rel(&out->opd[i].value.mem, start_ip, len);
            }
        }
    }
    for (unsigned i = n; i < 4; i++)
        out->opd[i].kind = PNO_OPD_NONE;

    out->lock = pfx->lock;
    out->cc = cc;
    out->ip = start_ip;
    out->code_size = mode;
    out->len = len;
}


/* Only prefix-heavy fast paths can decline after materialising an operand. */
static int pno_fast_needs_staging(const pno_dec_t *d) {
    const uint8_t *p = d->p;

    if (*p == PNO_OPCODE_ESCAPE_0F || *p == PNO_PFX_REP
        || *p == PNO_PFX_ADRSZ || *p == PNO_PFX_FS || *p == PNO_PFX_CS
        || *p == 0xC5)
        return 1;
    /* 66 alone is safe: its fused path stages into locals and declines
     * before the first store to the caller's buffer. */
    if (d->mode == PNO_DEC_MODE_64 && *p >= PNO_PFX_REX_FIRST
        && *p <= PNO_PFX_REX_LAST && p + 1 < d->end && p[1] == PNO_OPCODE_ESCAPE_0F)
        return 1;
    return 0;
}

/* Full decode after a leading F2. The scalar double move, add and multiply
 * emitters finish every fallible read before writing their operands. */
static __attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_f2_sd64(
    pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out) {
    const uint8_t *p = tx->start + 1;
    pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rep = 1 };
    if (p < tx->end && *p >= PNO_PFX_REX_FIRST && *p <= PNO_PFX_REX_LAST)
        pfx.rex = *p++;
    if ((size_t)(tx->end - p) < 2 || p[0] != PNO_OPCODE_ESCAPE_0F)
        return 0;
    uint8_t opcode = p[1];
    tx->cur = p + 2;
    if ((opcode & 0xfeu) == 0x10 || opcode == 0x58 || opcode == 0x59)
        return pno_decode_vec(tx, PNO_DEC_MODE_64, &pfx, PNO_VEC_FAM_LEGACY,
                              PNO_VEC_MAP_0F, 3, (pfx.rex & PNO_REX_W) != 0,
                              opcode, ip, out);

    /* Other mandatory-F2 vector forms reuse the prefix, with staging.
     * A scalar sibling or unknown row still goes through general decode. */
    pno_ins_t staged;
    int rc = pno_vec_try_legacy_0f(tx, PNO_DEC_MODE_64, &pfx, opcode, ip, &staged);
    if (rc > 0)
        *out = staged;
    else if (rc == 0)
        tx->cur = tx->start;
    return rc;
}

/* Canonical F3 [REX] 0F reuses the existing vector selector, except MOVSS:
 * its two forms need only addressing, followed by whole result block stores.
 * All forms retain the caller's transaction buffer and shared error ordering. */
static __attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_f3_0f64(
    pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out, uint8_t rex, uint8_t opcode) {
    if ((opcode & 0xfeu) != 0x10) {
        /* Reuse the canonical prefix for other vector forms. Scalar and
         * unrecognized opcodes decline to the caller's general fallback. */
        pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rep = 2, .rex = rex };
        return pno_vec_try_legacy_0f(tx, PNO_DEC_MODE_64, &pfx, opcode, ip, out);
    }
    uint8_t modrm;
    int rc = pno_tx_read_u8(tx, &modrm);
    if (rc)
        return rc;
    unsigned mod = modrm >> 6;
    pno_reg_t reg = (pno_reg_t)(PNO_REG_XMM0 + ((modrm >> 3) & 7)
        + ((rex & PNO_REX_R) ? 8 : 0));
    pno_reg_t rm = (pno_reg_t)(PNO_REG_XMM0 + (modrm & 7)
        + ((rex & PNO_REX_B) ? 8 : 0));
    pno_opd_t memop;
    if (mod != 3) {
        pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rex = rex };
        rc = pno_modrm_mem(tx, &pfx, PNO_DEC_MODE_64, mod, modrm & 7, 64, &memop);
        if (rc)
            return rc;
        pno_fixup_ip_rel(&memop.value.mem, ip, (uint8_t)(tx->cur - tx->start));
    }

    /* No input reads or classified failures remain. */
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    int load = opcode == 0x10;
    pno_form_t form = load ? PNO_FORM_VEC_MOVSS_RV_MV : PNO_FORM_VEC_MOVSS_MV_RV;
    uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
        | ((uint64_t)PNO_DEC_MODE_64 << 24) | ((uint64_t)form << 32)
        | ((uint64_t)PNO_MASK_NONE << 48);
    pno_sse_write_block(out, 0, ip, header);
    if (mod == 3) {
        pno_sse_write_block(out, 16, 128, PNO_OPD_REG);
        pno_sse_write_block(out, 32, load ? reg : rm, 0);
        pno_sse_write_block(out, 48, 0, PNO_OPD_REG);
        pno_sse_write_block(out, 64, load ? rm : reg, 0);
        pno_sse_write_block(out, 80, 0, PNO_OPD_NONE);
    } else {
        const pno_mem_t *mem = &memop.value.mem;
        uint64_t address = mem->base | ((uint64_t)mem->index << 16)
            | ((uint64_t)mem->segment << 32) | ((uint64_t)mem->addr_width << 48)
            | ((uint64_t)mem->scale << 56);
        if (load) {
            pno_sse_write_block(out, 16, 128, PNO_OPD_REG);
            pno_sse_write_block(out, 32, reg, 0);
            pno_sse_write_block(out, 48, 0, PNO_OPD_MEM);
            pno_sse_write_block(out, 64, address, 0);
            pno_sse_write_block(out, 80, (uint64_t)mem->disp, PNO_OPD_NONE);
        } else {
            pno_sse_write_block(out, 16, 128, PNO_OPD_MEM);
            pno_sse_write_block(out, 32, address, 0);
            pno_sse_write_block(out, 48, (uint64_t)mem->disp, PNO_OPD_REG);
            pno_sse_write_block(out, 64, reg, 0);
            pno_sse_write_block(out, 80, 0, PNO_OPD_NONE);
        }
    }
    pno_sse_write_block(out, 112, 0, PNO_OPD_NONE);
    return len;
}

/* Legacy modes have their own register/width state. The public entries route
 * here before creating a 64-bit transaction, allowing a tail call rather than
 * carrying legacy-mode state through every 64-bit encoding family. */
static __attribute__((noinline)) int pno_decode_legacy(
    pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out) {
    pno_dec_mode_t mode = d->mode;
    if (__builtin_expect(mode != PNO_DEC_MODE_16 && mode != PNO_DEC_MODE_32, 0))
        return PNO_DEC_UNSUPPORTED;

    pno_dec_tx_t tx = { .cur = d->p, .start = d->p, .end = d->end, .has_mem = 0 };
    const uint8_t *fast_cur = tx.cur;
    int rc;
    uint64_t start_ip = pno_wrap_ip(d->ip, mode);
    pno_ins_t fast_ins = { .mask = PNO_MASK_NONE };
    rc = pno_decode_simple(&tx, mode, start_ip, &fast_ins, PNO_CORE_ANY);
    if (rc == 0) {
        tx.cur = fast_cur;
        pno_ins_t general_ins = { .mask = PNO_MASK_NONE };
        rc = pno_decode_general(&tx, start_ip, mode, &general_ins);
        if (rc <= 0)
            return rc;
        *out = general_ins;
    } else if (rc > 0) {
        *out = fast_ins;
    }
    if (rc <= 0)
        return rc;

    d->p = tx.cur;
    d->ip = pno_wrap_ip(start_ip + (uint64_t)rc, mode);
    return rc;
}

static __attribute__((noinline)) int pno_probe_legacy(
    pno_dec_t *PNO_RESTRICT d, pno_view_t *PNO_RESTRICT out) {
    pno_dec_mode_t mode = d->mode;
    if (__builtin_expect(mode != PNO_DEC_MODE_16 && mode != PNO_DEC_MODE_32, 0))
        return PNO_DEC_UNSUPPORTED;

    pno_dec_tx_t tx = { .cur = d->p, .start = d->p, .end = d->end, .has_mem = 0 };
    const uint8_t *fast_cur = tx.cur;
    int rc;
    uint64_t start_ip = pno_wrap_ip(d->ip, mode);
    pno_ins_t full_ins = { .mask = PNO_MASK_NONE };
    rc = pno_decode_simple(&tx, mode, start_ip, &full_ins, PNO_CORE_ANY);
    if (rc == 0) {
        tx.cur = fast_cur;
        rc = pno_decode_general(&tx, start_ip, mode, &full_ins);
        if (rc <= 0)
            return rc;
    }
    if (rc <= 0)
        return rc;

    d->p = tx.cur;
    d->ip = pno_wrap_ip(start_ip + (uint64_t)rc, mode);
    memcpy(out, &full_ins, sizeof(pno_view_t));
    return rc;
}

/* Instantiate each staged transaction in the separate entry below, not in
 * the direct-output integer function. The public entry has validated a
 * nonempty 64-bit input belonging to this constant-policy family. */
static inline __attribute__((always_inline)) int pno_decode_staged_family64(
    pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out, const pno_core_policy_t policy) {
    pno_dec_tx_t tx = { .cur = d->p, .start = d->p, .end = d->end, .has_mem = 0 };
    const uint8_t *fast_cur = tx.cur;
    uint64_t start_ip = d->ip;
    int rc;
    {
        pno_ins_t fast_ins;
        rc = pno_decode_simple(&tx, PNO_DEC_MODE_64, start_ip, &fast_ins, policy);
        if (rc > 0) {
            *out = fast_ins;
            d->p += (uint64_t)rc;
            d->ip = start_ip + (uint64_t)rc;
            return rc;
        }
    }
    if (rc < 0)
        return rc;

    tx.cur = fast_cur;
    /* Only C5 among staged first bytes can enter the bare-vector fallback. */
    if (policy == PNO_CORE_C5_64) {
        rc = pno_vec_decode_bare64(&tx, start_ip, PNO_DEC_MODE_64, out);
    } else {
        pno_ins_t general_ins;
        rc = pno_decode_general(&tx, start_ip, PNO_DEC_MODE_64, &general_ins);
        if (rc > 0)
            *out = general_ins;
    }
    if (rc > 0) {
        d->p = tx.cur;
        d->ip = start_ip + (uint64_t)rc;
    }
    return rc;
}

/* One first-byte dispatch selects an inlined, constant-policy transaction.
 * Separate result objects keep opaque F3 emitters out of other families' data
 * flow. The only remaining staged first bytes are prechecked REX+0F. */
static __attribute__((noinline)) int pno_decode_staged64(
    pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out) {
    switch (*d->p) {
    case PNO_OPCODE_ESCAPE_0F:
        return pno_decode_staged_family64(d, out, PNO_CORE_MAP0F64);
    case PNO_PFX_REP:
        return pno_decode_staged_family64(d, out, PNO_CORE_F3_64);
    case 0xC5:
        return pno_decode_staged_family64(d, out, PNO_CORE_C5_64);
    case PNO_PFX_ADRSZ:
        return pno_decode_staged_family64(d, out, PNO_CORE_ADDR64);
    case PNO_PFX_CS:
        return pno_decode_staged_family64(d, out, PNO_CORE_CS64);
    case PNO_PFX_FS:
        return pno_decode_staged_family64(d, out, PNO_CORE_FS64);
    default:
        return pno_decode_staged_family64(d, out, PNO_CORE_REX0F64);
    }
}

int pno_dec_decode(pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out) {
    if (__builtin_expect(!d || !out, 0))
        return PNO_DEC_ERROR;
    if (__builtin_expect(!d->p || d->p >= d->end, 0))
        return PNO_DEC_END;
    if (__builtin_expect(d->mode != PNO_DEC_MODE_64, 0))
        return pno_decode_legacy(d, out);
    if (__builtin_expect(pno_fast_needs_staging(d), 0))
        return pno_decode_staged64(d, out);

    pno_dec_tx_t tx;
    int rc;

    tx.cur = d->p;
    tx.start = d->p;
    tx.end = d->end;
    tx.has_mem = 0;
    const uint8_t *fast_cur = tx.cur;


    uint64_t start_ip = d->ip;
    rc = pno_decode_simple(&tx, PNO_DEC_MODE_64, start_ip, out, PNO_CORE_DIRECT64);
    if (__builtin_expect(rc > 0, 1)) {
        d->p += (uint64_t)rc;
        d->ip = start_ip + (uint64_t)rc;
        return rc;
    }
    if (rc < 0)
        return rc;

    /* The fast path may probe past a partial form before declining it. */
    tx.cur = fast_cur;
    if (*fast_cur == PNO_PFX_REPNE) {
        rc = pno_decode_f2_sd64(&tx, start_ip, out);
        if (rc) {
            if (rc > 0) {
                d->p = tx.cur;
                d->ip = start_ip + (uint64_t)rc;
            }
            return rc;
        }
    }
    /* Bare vectors finish every fallible read before the first result
     * store. Other encodings retain their local transaction buffer. */
    if (__builtin_expect(*fast_cur == 0xc4 || *fast_cur == 0xc5 || *fast_cur == 0x62, 0)) {
        rc = pno_vec_decode_bare64(&tx, start_ip, PNO_DEC_MODE_64, out);
    } else {
        pno_ins_t general_ins;
        rc = pno_decode_general(&tx, start_ip, PNO_DEC_MODE_64, &general_ins);
        if (rc > 0)
            *out = general_ins;
    }
    if (rc > 0) {
        d->p = tx.cur;
        d->ip = start_ip + (uint64_t)rc;
    }
    return rc;

}

int pno_dec_probe(pno_dec_t *PNO_RESTRICT d, pno_view_t *PNO_RESTRICT out) {
    if (__builtin_expect(!d || !out, 0))
        return PNO_DEC_ERROR;
    if (__builtin_expect(!d->p || d->p >= d->end, 0))
        return PNO_DEC_END;
    if (__builtin_expect(d->mode != PNO_DEC_MODE_64, 0))
        return pno_probe_legacy(d, out);

    pno_dec_tx_t tx;
    int rc;

    tx.cur = d->p;
    tx.start = d->p;
    tx.end = d->end;
    tx.has_mem = 0;
    const uint8_t *fast_cur = tx.cur;

    uint64_t start_ip = d->ip;
    pno_view_t fast_view;
    rc = pno_probe_simple(&tx, PNO_DEC_MODE_64, start_ip, &fast_view);
    if (__builtin_expect(rc > 0, 1)) {
        *out = fast_view;
        d->p += (uint64_t)rc;
        d->ip = start_ip + (uint64_t)rc;
        return rc;
    }
    if (rc < 0)
        return rc;

    tx.cur = fast_cur;
    pno_ins_t full_ins = { .mask = PNO_MASK_NONE };
    rc = pno_decode_general(&tx, start_ip, PNO_DEC_MODE_64, &full_ins);
    if (rc > 0) {
        d->p = tx.cur;
        d->ip = start_ip + (uint64_t)rc;
        memcpy(out, &full_ins, sizeof(pno_view_t));
    }
    return rc;

}
