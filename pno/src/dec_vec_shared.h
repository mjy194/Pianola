/* Private vector emitter helpers shared by the established and extension
 * translation units. Address parsing and error precedence remain centralized. */
#ifndef PNO_DEC_VEC_SHARED_H
#define PNO_DEC_VEC_SHARED_H
#include "dec_internal.h"
#include "dec_mem.h"

/*
 * Register for a vector form operand. The vector, mask, MMX and x87 register
 * files each occupy a contiguous run of pno_reg_t; GPR operands go through
 * pno_gpr/pno_reg8 at the call site so the width-specific name is right.
 */
static pno_reg_t pno_vec_reg(uint8_t cls, unsigned n) {
    switch (cls) {
    case PNO_RC_VEC:
        return (pno_reg_t)(PNO_REG_XMM0 + (n & 31));
    case PNO_RC_MASK:
        return (pno_reg_t)(PNO_REG_K0 + (n & 7));
    case PNO_RC_MMX:
        return (pno_reg_t)(PNO_REG_MM0 + (n & 7));
    case PNO_RC_X87:
        return (pno_reg_t)(PNO_REG_ST0 + (n & 7));
    default:
        return PNO_REG_NONE;
    }
}


static inline uint8_t pno_evex_disp8_scale(
    uint8_t tt, uint16_t vec_width, uint8_t evex_b) {
    uint8_t vw_bytes = (uint8_t)(vec_width >> 3);
    switch (tt) {
    case PNO_TT_N1:    return 1u;
    case PNO_TT_N2:    return 2u;
    case PNO_TT_N4:    return 4u;
    case PNO_TT_N8:    return 8u;
    case PNO_TT_N16:   return 16u;
    case PNO_TT_N32:   return 32u;
    case PNO_TT_N64:   return 64u;
    case PNO_TT_FV:    return vw_bytes ? vw_bytes : 1u;
    case PNO_TT_HV:    return (uint8_t)(vw_bytes >= 2u ? (vw_bytes >> 1) : 1u);
    case PNO_TT_QV:    return (uint8_t)(vw_bytes >= 4u ? (vw_bytes >> 2) : 1u);
    case PNO_TT_OV:    return (uint8_t)(vw_bytes >= 8u ? (vw_bytes >> 3) : 1u);
    case PNO_TT_FV_B2: return evex_b ? 2u : (vw_bytes ? vw_bytes : 1u);
    case PNO_TT_FV_B4: return evex_b ? 4u : (vw_bytes ? vw_bytes : 1u);
    case PNO_TT_FV_B8: return evex_b ? 8u : (vw_bytes ? vw_bytes : 1u);
    case PNO_TT_HV_B2: return evex_b ? 2u : (uint8_t)(vw_bytes >= 2u ? (vw_bytes >> 1) : 1u);
    case PNO_TT_HV_B4: return evex_b ? 4u : (uint8_t)(vw_bytes >= 2u ? (vw_bytes >> 1) : 1u);
    case PNO_TT_HV_B8: return evex_b ? 8u : (uint8_t)(vw_bytes >= 2u ? (vw_bytes >> 1) : 1u);
    case PNO_TT_MOVDDUP: return vec_width == 128u ? 8u : (vw_bytes ? vw_bytes : 1u);
    default:           return vw_bytes ? vw_bytes : 1u;
    }
}

static inline void pno_vec_scale_disp(
    const pno_pfx_t *pfx, uint8_t mod, uint8_t scale, uint8_t broadcast_width,
    pno_ins_t *out) {
    if (__builtin_expect(pfx->evex, 0)) {
        if (mod == 1 && scale > 1)
            out->mem_disp *= scale;
        if (pfx->evex_b) {
            uint16_t ew_bits = broadcast_width
                ? (uint16_t)broadcast_width : (uint16_t)(scale * 8u);
            uint8_t ew = (uint8_t)(((ew_bits >> 4) - (ew_bits >> 6)) & 3u);
            out->mem_flags = (uint8_t)((out->mem_flags & 0x0Fu) | (ew << 4) | 0x40u);
        }
    }
}

static inline void pno_vec_scale_disp_form(
    const pno_pfx_t *pfx, uint8_t mod, uint16_t form, uint16_t vec_width,
    pno_ins_t *out) {
    if (__builtin_expect(pfx->evex, 0)) {
        const pno_form_desc_t *fd = &pno_form_descs[form];
        uint8_t scale = pno_evex_disp8_scale(fd->vec_tuple_type, vec_width, pfx->evex_b);
        if (mod == 1 && scale > 1)
            out->mem_disp *= scale;
        if (pfx->evex_b) {
            uint16_t ew_bits = fd->vec_broadcast_width
                ? (uint16_t)fd->vec_broadcast_width : (uint16_t)(scale * 8u);
            uint8_t ew = (uint8_t)(((ew_bits >> 4) - (ew_bits >> 6)) & 3u);
            out->mem_flags = (uint8_t)((out->mem_flags & 0x0Fu) | (ew << 4) | 0x40u);
        }
    }
}

/*
 * VSIB memory operand decoder (VGATHER*, VPGATHER*, VSCATTER*, VPSCATTER*).
 * Requires mod != 3, rm == 4 (SIB present), and 32/64-bit addressing.
 * Index register is XMM0..31 (idx == 4 is valid; 64-bit extends via REX.X
 * and EVEX.V'). Commits directly to `out` only after all fallible reads pass.
 */
static __attribute__((noinline)) int pno_vec_modrm_vsib(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, uint16_t vsib_width,
    uint8_t *out_vidx, pno_ins_t *out) {
    uint8_t sib = 0, idx, base, scale;
    unsigned vidx;
    pno_reg_t m_base = PNO_REG_NONE;
    int64_t m_disp = 0;
    int disp32 = 0;
    int rc;

    if (mod == 3 || rm != 4 || addr_width == 16)
        return PNO_DEC_INVALID;

    rc = pno_tx_read_u8(tx, &sib);
    if (rc)
        return rc;

    scale = (uint8_t)(1u << (sib >> 6));
    idx = (uint8_t)((sib >> 3) & 7u);
    base = (uint8_t)(sib & 7u);

    vidx = idx;
    if (mode == PNO_DEC_MODE_64) {
        if (pfx->rex & PNO_REX_X)
            vidx |= 8u;
        if (pfx->evex && (pfx->vex_vvvv & 0x10u))
            vidx |= 16u;
    }

    if (base == 5 && mod == 0)
        disp32 = 1;
    else
        m_base = pno_gpr(pfx->rex & PNO_REX_B, base);

    if (mod == 1) {
        int8_t disp;
        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
        m_disp = disp;
    } else if (mod == 2 || disp32) {
        int32_t disp;
        rc = pno_tx_read_i32(tx, &disp);
        if (rc)
            return rc;
        m_disp = disp;
    }

    tx->has_mem = 1;
    out->mem_base = m_base;
    out->mem_index = (pno_reg_t)(PNO_REG_XMM0 + (vidx & 31u));
    out->mem_segment = pfx->seg;
    out->mem_flags = pno_mem_flags_pack_vsib(addr_width, scale, vsib_width);
    out->mem_disp = m_disp;
    if (out_vidx)
        *out_vidx = (uint8_t)vidx;
    return 0;
}
/* General memory-capable emitters call this shared out-of-line helper so
 * address parsing is not duplicated across every emitter body. Short
 * two-operand 64-bit vector shapes use pno_modrm_mem directly on their
 * flattened fast path. Both paths preserve original read/error ordering. */
static __attribute__((noinline)) int pno_vec_modrm_mem(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, pno_ins_t *out) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_aux_modrm_mem(tx, pfx, mode, mod, rm, addr_width, out);
    return pno_modrm_mem(tx, pfx, mode, mod, rm, addr_width, out);
}


/* ModRM field extractors and VEX/EVEX extensions, shared by the emitters. */
static inline uint8_t pno_mod(uint8_t modrm) { return (uint8_t)(modrm >> 6); }
static inline uint8_t pno_reg(uint8_t modrm) { return (uint8_t)((modrm >> 3) & 7); }
static inline uint8_t pno_rm(uint8_t modrm) { return (uint8_t)(modrm & 7); }
static inline unsigned pno_reg_ext(const pno_pfx_t *pfx) {
    return ((pfx->rex & PNO_REX_R) ? 8u : 0u) + ((pfx->evex_hi & 1u) ? 16u : 0u);
}
static inline unsigned pno_rm_ext(const pno_pfx_t *pfx) {
    return ((pfx->rex & PNO_REX_B) ? 8u : 0u) + ((pfx->evex_hi & 2u) ? 16u : 0u);
}
static inline unsigned pno_vvvv(const pno_pfx_t *pfx, pno_dec_mode_t mode) {
    return mode == PNO_DEC_MODE_64 ? pfx->vex_vvvv : (unsigned)(pfx->vex_vvvv & 7);
}

#endif
