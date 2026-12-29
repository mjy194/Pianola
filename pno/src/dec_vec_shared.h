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


static inline void pno_vec_scale_disp(
    const pno_pfx_t *pfx, uint8_t mod, uint8_t scale, uint8_t broadcast_width,
    uint8_t allow_broadcast, pno_ins_t *out) {
    if (__builtin_expect(pfx->evex, 0)) {
        uint8_t disp_scale = (pfx->evex_b && allow_broadcast && broadcast_width)
            ? (uint8_t)(broadcast_width / 8u) : scale;
        if (mod == 1 && disp_scale > 1)
            out->mem_disp *= disp_scale;
        if (pfx->evex_b && allow_broadcast) {
            uint8_t ew = broadcast_width == 16u ? 1u
                       : broadcast_width == 32u ? 2u
                       : broadcast_width == 64u ? 3u : 0u;
            out->mem_flags = (uint8_t)((out->mem_flags & 0x0Fu) | (ew << 4) | 0x40u);
        }
    }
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
