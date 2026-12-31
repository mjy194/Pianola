/*
 * SIMD/vector decode. Kept out of dec.c so the scalar decoder's code stays the
 * size it was before the vector families landed: the fused path in dec.c is
 * sensitive to how the whole translation unit is laid out.
 *
 * Checked address parsing is shared through dec_mem.h so the emitters can
 * fold the common memory path. Scalar fallback helpers use the pno_aux_*
 * bridge declared in dec_internal.h.
 */
#include "dec_internal.h"
#include "dec_mem.h"
#include "dec_prefix.h"
#include "dec_vec_shared.h"

static uint8_t pno_evex_disp8_scale(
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

__attribute__((noinline)) void pno_vec_scale_disp_evex(
    const pno_pfx_t *pfx, uint8_t mod, uint16_t form, uint16_t vec_width,
    pno_ins_t *out) {
    const pno_vec_meta_t *m = pno_vec_meta_of(form);
    uint8_t bcast = (uint8_t)(pfx->evex_b && (m->vflags & PNO_VM_CAN_BCAST));
    uint8_t scale = pno_evex_disp8_scale(m->tuple_type, vec_width, bcast);
    if (mod == 1 && scale > 1)
        out->mem_disp *= scale;
    if (bcast) {
        uint8_t bw = pno_form_descs[form].vec_broadcast_width;
        uint8_t ew = bw == 16u ? 1u
                   : bw == 32u ? 2u
                   : bw == 64u ? 3u : 0u;
        out->mem_flags = (uint8_t)((out->mem_flags & 0x0Fu) | (ew << 4) | 0x40u);
    }
}

static inline uint32_t pno_vec_group_row(uint32_t group, unsigned modrm) {
    if (group & PNO_VEC_GROUP16_FLAG) {
        unsigned idx = ((group & ~PNO_VEC_GROUP16_FLAG) >> 16) - 1u;
        unsigned slot = (modrm >= 0xc0 ? 8u : 0u) + ((modrm >> 3) & 7u);
        return pno_vec_groups16[idx][slot];
    }
    unsigned idx = (group >> 16) - 1u;
    unsigned slot = modrm >= 0xc0 ? 8u + (modrm & 63u) : ((modrm >> 3) & 7u);
    return pno_vec_groups72[idx][slot];
}

static int pno_vec_group_all_populated(uint32_t group) {
    if (group & PNO_VEC_GROUP16_FLAG) {
        const uint32_t *grp = pno_vec_groups16[((group & ~PNO_VEC_GROUP16_FLAG) >> 16) - 1u];
        for (unsigned i = 0; i < 16u; i++) {
            if (!grp[i])
                return 0;
        }
        return 1;
    }
    const uint32_t *grp = pno_vec_groups72[(group >> 16) - 1u];
    return grp[0] && grp[1] && grp[2] && grp[3] && grp[4] && grp[5] && grp[6] && grp[7]
        && grp[8] && grp[16] && grp[24] && grp[32] && grp[40] && grp[48] && grp[56] && grp[64];
}

static __attribute__((noinline)) int pno_vec_lookup_slow(
    const pno_dec_tx_t *tx, unsigned fam, unsigned map, unsigned pp,
    unsigned w, uint8_t opcode, uint32_t dispatch, uint32_t *out_dispatch) {
    if (!dispatch) {
        if (fam != PNO_VEC_FAM_LEGACY) {
            uint8_t alt = pno_vec_keyid[pno_vec_key(fam, map, pp, w ^ 1u)];
            if (alt != 0xff && pno_vec_tab[alt][opcode])
                return PNO_DEC_INVALID;
        }
        return PNO_DEC_UNSUPPORTED;
    }
    if (tx->cur >= tx->end) {
        if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN
            && pno_vec_group_all_populated(dispatch))
            return PNO_DEC_TOO_LONG;
        return PNO_DEC_TRUNCATED;
    }
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    unsigned modrm = *tx->cur;
    uint32_t row = pno_vec_group_row(dispatch, modrm);
    if (!row) {
        if (fam != PNO_VEC_FAM_LEGACY) {
            uint8_t alt = pno_vec_keyid[pno_vec_key(fam, map, pp, w ^ 1u)];
            if (alt != 0xff) {
                uint32_t alt_d = pno_vec_tab[alt][opcode];
                if (alt_d && ((pno_form_t)alt_d != PNO_FORM_INVALID
                              || pno_vec_group_row(alt_d, modrm) != 0))
                    return PNO_DEC_INVALID;
            }
        }
        return PNO_DEC_UNSUPPORTED;
    }
    *out_dispatch = row;
    return 0;
}

/* WIG fallback is baked into vec_keyid at generation time: one load. */
static inline int pno_vec_lookup(
    const pno_dec_tx_t *tx, unsigned fam, unsigned map, unsigned pp,
    unsigned w, uint8_t opcode, uint32_t *out_dispatch) {
    uint8_t kid = pno_vec_keyid[pno_vec_key(fam, map, pp, w)];
    uint32_t dispatch = kid == 0xff ? 0u : pno_vec_tab[kid][opcode];

    if (__builtin_expect((pno_form_t)dispatch != PNO_FORM_INVALID, 1)) {
        *out_dispatch = dispatch;
        return 0;
    }
    return pno_vec_lookup_slow(tx, fam, map, pp, w, opcode, dispatch, out_dispatch);
}


static uint16_t pno_vec_width(const pno_pfx_t *pfx, unsigned fam, uint8_t flags) {
    if (fam == PNO_VEC_FAM_LEGACY || (flags & PNO_VEC_WIDTH_FIXED128))
        return 128;
    if (pfx->vex_l == 0)
        return 128;
    if (pfx->vex_l == 1)
        return 256;
    return 512;
}

static __attribute__((noinline)) int pno_vec_validate_meta_slow(
    pno_dec_mode_t mode, const pno_pfx_t *pfx, unsigned fam,
    uint8_t modrm, pno_form_t form, uint16_t *io_vec_width) {
    const pno_vec_meta_t *m = pno_vec_meta_of(form);
    uint16_t vf = m->vflags;
    if ((vf & PNO_VM_NO_LOCK) && pfx->lock)
        return PNO_DEC_INVALID;
    if (vf & PNO_VM_MOD3_ONLY) {
        if (pno_mod(modrm) != 3)
            return PNO_DEC_INVALID;
    } else if (vf & PNO_VM_MEM_ONLY) {
        if (pno_mod(modrm) == 3)
            return PNO_DEC_INVALID;
    }
    if (fam == PNO_VEC_FAM_LEGACY)
        return ((vf & PNO_VM_MODE64) && mode != PNO_DEC_MODE_64) ? PNO_DEC_UNSUPPORTED : 0;
    if (vf & PNO_VM_VVVV_ZERO) {
        if (fam == PNO_VEC_FAM_EVEX && (vf & PNO_VM_VSIB)) {
            if ((pfx->vex_vvvv & 0x0fu) != 0)
                return PNO_DEC_INVALID;
        } else if (pfx->vex_vvvv != 0) {
            return PNO_DEC_INVALID;
        }
    }
    if ((m->l_mask & PNO_LM_VVVV_MASK) && (pno_vvvv(pfx, mode) & ~7u) != 0)
        return PNO_DEC_INVALID;
    if ((m->l_mask & PNO_LM_REG_MASK) && pno_reg_ext(pfx) != 0)
        return PNO_DEC_INVALID;
    if (fam == PNO_VEC_FAM_EVEX) {
        if ((m->l_mask & PNO_LM_REG_NO_RPRIME) && (pfx->evex_hi & 1u))
            return PNO_DEC_INVALID;
        int is_reg = pno_mod(modrm) == 3;
        if (pfx->evex_aaa) {
            if (!(vf & PNO_VM_CAN_MASK))
                return PNO_DEC_INVALID;
        } else if (vf & PNO_VM_REQ_MASK) {
            return PNO_DEC_INVALID;
        }
        if (pfx->evex_z && (!(vf & PNO_VM_CAN_ZERO)
                            || (!is_reg && (vf & PNO_VM_NO_ZERO_MEM))))
            return PNO_DEC_INVALID;
        if (pfx->evex_b) {
            if (is_reg) {
                if (!(vf & (PNO_VM_CAN_ER | PNO_VM_CAN_SAE)))
                    return PNO_DEC_INVALID;
                if (vf & PNO_VM_ER_512)
                    *io_vec_width = 512;
                return ((vf & PNO_VM_MODE64) && mode != PNO_DEC_MODE_64)
                    ? PNO_DEC_UNSUPPORTED : 0; /* L'L is rounding mode / ignored for ER/SAE */
            } else {
                if (pfx->vex_l == 3 || !(vf & PNO_VM_CAN_BCAST))
                    return PNO_DEC_INVALID;
            }
        }
    }
    {
        uint8_t lm = m->l_mask & PNO_LM_ALL;
        if (lm && !(lm & PNO_LM_LIG)) {
            if (pfx->vex_l >= 3 || !(lm & (1u << pfx->vex_l)))
                return PNO_DEC_INVALID;
        }
    }
    if ((vf & PNO_VM_MODE64) && mode != PNO_DEC_MODE_64)
        return PNO_DEC_UNSUPPORTED;
    return 0;
}

static inline int pno_vec_validate_meta(
    pno_dec_mode_t mode, const pno_pfx_t *pfx, unsigned fam,
    uint8_t modrm, pno_form_t form, uint16_t *io_vec_width) {
    const pno_vec_meta_t *m = pno_vec_meta_of(form);
    if (__builtin_expect(!m->vflags && m->l_mask == PNO_LM_ALL, 1))
        return 0;
    return pno_vec_validate_meta_slow(mode, pfx, fam, modrm, form, io_vec_width);
}

static uint8_t pno_vec_operand_width(pno_dec_mode_t mode, const pno_pfx_t *pfx) {
    if (mode == PNO_DEC_MODE_64) {
        if (pfx->rex & PNO_REX_W)
            return 64;
        return pfx->opsz ? 16 : 32;
    }
    if (mode == PNO_DEC_MODE_32)
        return pfx->opsz ? 16 : 32;
    return pfx->opsz ? 32 : 16;
}

static pno_form_t pno_string_form(
    pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode) {
    uint8_t width = pno_vec_operand_width(mode, pfx);

    if (opcode == 0xa5) {
        return width == 16 ? PNO_FORM_VEC_MOVSW_NONEE_NONEE
             : (width == 64 ? PNO_FORM_VEC_MOVSQ_NONEE_NONEE
                             : PNO_FORM_VEC_MOVSD_NONEE_NONEE);
    }
    return width == 16 ? PNO_FORM_VEC_STOSW_NONEE_NONEG
         : (width == 64 ? PNO_FORM_VEC_STOSQ_NONEE_NONEG
                         : PNO_FORM_VEC_STOSD_NONEE_NONEG);
}

/* Precondition: the checked two-byte span was rejected. Once the first
 * byte fits, the second must fail. Preserve both error precedence and the
 * transaction's one-byte advance without a fictitious success/output edge. */
static __attribute__((cold, noinline)) int pno_vec_sib_disp8_error(pno_dec_tx_t *tx) {
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (tx->cur >= tx->end)
        return PNO_DEC_TRUNCATED;
    tx->cur++;
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    return PNO_DEC_TRUNCATED;
}

static inline int pno_vec_read_sib_disp8(pno_dec_tx_t *tx, uint16_t *out) {
    if (__builtin_expect((size_t)(tx->cur - tx->start) + 2 <= PNO_MAX_INSN_LEN
                         && tx->end - tx->cur >= 2, 1)) {
        memcpy(out, tx->cur, 2);
        tx->cur += 2;
        return 0;
    }
    return pno_vec_sib_disp8_error(tx);
}

/* Precondition: the complete SIB+disp32 span was rejected. Preserve the
 * scalar reader's SIB-before-disp32 errors and internal cursor advance. */
static __attribute__((cold, noinline)) int pno_vec_sib_disp32_error(pno_dec_tx_t *tx) {
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (tx->cur >= tx->end)
        return PNO_DEC_TRUNCATED;
    tx->cur++;
    if ((size_t)(tx->cur - tx->start) + 4 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    return PNO_DEC_TRUNCATED;
}

/* Read exactly 1 + 4 bytes only after both full-span guards pass. */
static inline int pno_vec_read_sib_disp32(
    pno_dec_tx_t *tx, uint8_t *sib, int32_t *disp) {
    if (__builtin_expect((size_t)(tx->cur - tx->start) + 5 <= PNO_MAX_INSN_LEN
                         && tx->end - tx->cur >= 5, 1)) {
        *sib = tx->cur[0];
        memcpy(disp, tx->cur + 1, 4);
        tx->cur += 5;
        return 0;
    }
    return pno_vec_sib_disp32_error(tx);
}

#define PNO_ADDR32_FN pno_vec_addr32_sib
#define PNO_SIB_PAIR8 1
#define PNO_SIB_PAIR32 1
#include "dec_addr32_64.def"
#undef PNO_SIB_PAIR32
#undef PNO_SIB_PAIR8
#undef PNO_ADDR32_FN

static __attribute__((noinline)) int pno_vec_modrm_mem_sib(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, pno_ins_t *out) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_aux_modrm_mem(tx, pfx, mode, mod, rm, addr_width, out);
    return pno_vec_addr32_sib(tx, pfx, mode, mod, rm, addr_width, out);
}


/* Private h28 entry: modrm >= 0xc0. No addressing temporary or IP fixup. */
static __attribute__((noinline)) int pno_vec_emit_reg_imm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,
    pno_ins_t *out, uint8_t modrm, uint64_t info) {
    uint8_t imm;
    int rc = pno_tx_read_u8(tx, &imm);
    if (rc)
        return rc;
    pno_dec_mode_t mode = (pno_dec_mode_t)((info >> 16) & 255u);
    (void)start_ip;
    out->opd_kind[0] = PNO_OPD_REG;
    out->reg[0] = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd_kind[1] = PNO_OPD_REG;
    out->reg[1] = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, mode));
    out->opd_kind[2] = PNO_OPD_REG;
    out->reg[2] = pno_vec_reg(PNO_RC_VEC, pno_rm(modrm) + pno_rm_ext(pfx));
    out->opd_kind[3] = PNO_OPD_IMM;
    out->imm = imm;
    return (int)(tx->cur - tx->start);
}

/* Called only after rejecting a complete five-byte tail. Preserve the
 * disp32-before-imm8 checks and private cursor advance; no success exit. */
static __attribute__((noinline)) int pno_vec_disp_imm_error(pno_dec_tx_t *tx) {
    if ((size_t)(tx->cur - tx->start) + 4 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if (tx->end - tx->cur < 4)
        return PNO_DEC_TRUNCATED;
    tx->cur += 4;
    if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    return PNO_DEC_TRUNCATED;
}

/* Private h28 entry: mode64, mod=0/rm=5, vector width 128/256/512 and the
 * REG/VVVV/RM/IMM layout with no fixed/broadcast-width override. All fallible
 * input reads precede the first output store. The caller commits the header. */
static inline __attribute__((always_inline)) int pno_vec_emit_ip_imm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,
    pno_ins_t *out, uint8_t modrm, uint64_t info) {
    int32_t disp;
    uint8_t imm;
    tx->has_mem = 1;
    if (__builtin_expect((size_t)(tx->cur - tx->start) + 5 <= PNO_MAX_INSN_LEN
                         && tx->end - tx->cur >= 5, 1)) {
        memcpy(&disp, tx->cur, 4);
        imm = tx->cur[4];
        tx->cur += 5;
    } else {
        return pno_vec_disp_imm_error(tx);
    }
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    uint8_t addr_width = pno_address_width(PNO_DEC_MODE_64, pfx);
    pno_reg_t base = addr_width == 64 ? PNO_REG_RIP : PNO_REG_EIP;
    out->opd_kind[0] = PNO_OPD_REG;
    out->reg[0] = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd_kind[1] = PNO_OPD_REG;
    out->reg[1] = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, PNO_DEC_MODE_64));
    pno_modrm_mem_init(tx, pfx, addr_width, out);
    out->opd_kind[2] = PNO_OPD_MEM;
    out->mem_base = base;
    out->mem_disp = pno_ip_rel_disp(start_ip, len, disp, base);
    pno_vec_scale_disp_form(pfx, 0, (uint16_t)(info >> 40), (uint16_t)info, out);
    out->opd_kind[3] = PNO_OPD_IMM;
    out->imm = imm;
    return len;
}

/* Private h28 SIB commit: mode64, address width 32/64, mod 1/2. The
 * transaction and prefix are private objects, distinct from caller output.
 * Scope no-alias information to the commit after all fallible input reads;
 * use the same SIB field mapping as the checked generic parser. */
static inline __attribute__((always_inline)) int pno_vec_commit_sib_imm(
    pno_dec_tx_t *PNO_RESTRICT tx, const pno_pfx_t *PNO_RESTRICT pfx,
    pno_ins_t *PNO_RESTRICT out, uint8_t modrm, uint64_t info,
    uint8_t addr_width, uint8_t sib, int32_t disp, uint8_t imm, uint8_t len) {
    uint8_t mod = pno_mod(modrm), idx, base;
    int disp32 = 0;
    pno_dec_mode_t mode = PNO_DEC_MODE_64;
    /* All input reads and classified failures are complete. */
    /* Commit the raw immediate first so it need not survive address mapping. */
    out->opd_kind[3] = PNO_OPD_IMM;
    out->imm = imm;
    out->opd_kind[0] = PNO_OPD_REG;
    out->reg[0] = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd_kind[1] = PNO_OPD_REG;
    out->reg[1] = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, mode));
    pno_reg_t m_base = PNO_REG_NONE;
    pno_reg_t m_index = PNO_REG_NONE;
    uint8_t m_flags = (uint8_t)((addr_width >> 5) & 3u);
#include "dec_sib.def"
    (void)disp32;
    tx->has_mem = 1;
    out->opd_kind[2] = PNO_OPD_MEM;
    out->mem_base = m_base;
    out->mem_index = m_index;
    out->mem_segment = pfx->seg;
    out->mem_flags = m_flags;
    out->mem_disp = disp;
    pno_vec_scale_disp_form(pfx, mod, (uint16_t)(info >> 40), (uint16_t)info, out);
    return len;
}

static inline __attribute__((always_inline)) int pno_vec_emit_sib_imm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_ins_t *out,
    uint8_t modrm, uint64_t info, uint8_t addr_width) {
    uint8_t mod = pno_mod(modrm), sib = 0, imm;
    int32_t disp = 0;
    int rc;
    tx->has_mem = 1;
    if (mod == 1) {
        uint16_t pair = 0;
        rc = pno_vec_read_sib_disp8(tx, &pair);
        if (rc)
            return rc;
        sib = (uint8_t)pair;
        disp = (int8_t)(pair >> 8);
    } else {
        rc = pno_vec_read_sib_disp32(tx, &sib, &disp);
        if (rc)
            return rc;
    }
    rc = pno_tx_read_u8(tx, &imm);
    if (rc)
        return rc;
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    return pno_vec_commit_sib_imm(tx, pfx, out, modrm, info, addr_width,
                                  sib, disp, imm, len);
}

static __attribute__((noinline, section(".pno_probe_vec"))) int pno_vec_probe_skip_mem(
    pno_dec_tx_t *tx, uint8_t mod, uint8_t rm, uint8_t addr_width) {
    return pno_probe_skip_mem(tx, mod, rm, addr_width);
}

static __attribute__((noinline, section(".pno_probe_vec"))) int pno_vec_probe_skip_vsib(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, uint8_t *out_vidx) {
    uint8_t sib = 0;
    int rc;

    if (mod == 3 || rm != 4 || addr_width == 16)
        return PNO_DEC_INVALID;

    rc = pno_tx_read_u8(tx, &sib);
    if (rc)
        return rc;

    uint8_t base = (uint8_t)(sib & 7u);
    if (mod == 1) {
        int8_t disp;
        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
    } else if (mod == 2 || (mod == 0 && base == 5)) {
        int32_t disp;
        rc = pno_tx_read_i32(tx, &disp);
        if (rc)
            return rc;
    }
    if (out_vidx) {
        unsigned vidx = (unsigned)((sib >> 3) & 7u);
        if (mode == PNO_DEC_MODE_64) {
            if (pfx->rex & PNO_REX_X)
                vidx |= 8u;
            if (pfx->evex && (pfx->vex_vvvv & 0x10u))
                vidx |= 16u;
        }
        *out_vidx = (uint8_t)vidx;
    }
    return 0;
}

#include "vec_emitters.def"

/*
 * SIMD/vector decode driven entirely by the form's vec_src/vec_cls arrays.
 * Reads ModRM only when an operand needs it, then materialises each operand
 * from the register field, the r/m field, vvvv, or the immediate stream, and
 * records the EVEX write-mask on the instance.
 *
 * Specialize the known encoding family inside this translation unit. Without
 * an explicit inline core, GCC inlines VEX but sends EVEX through the generic
 * ten-argument entry, adding a stack frame and repeated family checks. The
 * external entry below keeps one implementation for dec.c's legacy fallback. */
static inline __attribute__((always_inline)) int pno_vec_probe_imm64(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t modrm) {
    if (modrm < 0xc0) {
        int rc = pno_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),
                                    pno_address_width(PNO_DEC_MODE_64, pfx));
        if (rc)
            return rc;
    }
    uint8_t imm;
    int rc = pno_tx_read_u8(tx, &imm);
    if (rc)
        return rc;
    return (int)(tx->cur - tx->start);
}

static inline __attribute__((always_inline)) int pno_decode_vec_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, void *dst_ptr, const bool is_probe) {
    pno_form_t form;
    uint8_t modrm = 0;
    uint16_t vec_width, emit;
    uint32_t dispatch;
    int rc;

    rc = pno_vec_lookup(tx, fam, map, pp, w, opcode, &dispatch);
    if (rc)
        return rc;


    form = (pno_form_t)dispatch;
    emit = (uint16_t)(dispatch >> 16);
    if (fam != PNO_VEC_FAM_LEGACY && mode != PNO_DEC_MODE_64 && w == 1u
        && (pno_vec_meta_of(form)->vflags & PNO_VM_MODE64)) {
        uint32_t w0_dispatch;
        if (pno_vec_lookup(tx, fam, map, pp, 0u, opcode, &w0_dispatch) == 0) {
            dispatch = w0_dispatch;
            form = (pno_form_t)dispatch;
            emit = (uint16_t)(dispatch >> 16);
        }
    }
    if (fam == PNO_VEC_FAM_VEX && map == PNO_VEC_MAP_0F && opcode == 0x77) {
        if (pfx->vex_pp != 0 || pfx->vex_vvvv != 0)
            return PNO_DEC_INVALID;
        form = pfx->vex_l ? PNO_FORM_VEC_VZEROALL : PNO_FORM_VEC_VZEROUPPER;
    } else if (fam == PNO_VEC_FAM_LEGACY && map == PNO_VEC_MAP_ONE
               && (opcode == 0xa5 || opcode == 0xab)) {
        form = pno_string_form(mode, pfx, opcode);
    } else if (fam == PNO_VEC_FAM_LEGACY) {
        if (form == PNO_FORM_VEC_POPCNT_RG32_MG) {
            uint8_t width = pno_vec_operand_width(mode, pfx);
            form = width == 16 ? PNO_FORM_VEC_POPCNT_RG16_MG
                 : (width == 64 ? PNO_FORM_VEC_POPCNT_RG64_MG : PNO_FORM_VEC_POPCNT_RG32_MG);
        } else if (form == PNO_FORM_VEC_CRC32_RG32_MG8) {
            if (mode == PNO_DEC_MODE_64 && (pfx->rex & PNO_REX_W))
                form = PNO_FORM_VEC_CRC32_RG64_MG8;
        } else if (form == PNO_FORM_VEC_CRC32_RG32_MG32) {
            uint8_t width = pno_vec_operand_width(mode, pfx);
            form = width == 16 ? PNO_FORM_VEC_CRC32_RG32_MG16
                 : (width == 64 ? PNO_FORM_VEC_CRC32_RG64_MG64 : PNO_FORM_VEC_CRC32_RG32_MG32);
        } else if (form == PNO_FORM_VEC_ADCX_RG32_MG) {
            if (mode == PNO_DEC_MODE_64 && (pfx->rex & PNO_REX_W))
                form = PNO_FORM_VEC_ADCX_RG64_MG;
        } else if (form == PNO_FORM_VEC_ADOX_RG32_MG) {
            if (mode == PNO_DEC_MODE_64 && (pfx->rex & PNO_REX_W))
                form = PNO_FORM_VEC_ADOX_RG64_MG;
        }
    }

    if (!(emit & 0xffu))
        return PNO_DEC_UNSUPPORTED;

    /* This generated shape always has ModRM and vector operands. Prepare it
     * before the generic flags/VZERO checks; fixed-128 width still uses the
     * shared width rule. VEX 0F (including C5) retains generic preparation
     * and the emitter table, avoiding a second inlined immediate body. */
    if ((fam != PNO_VEC_FAM_VEX || map != PNO_VEC_MAP_0F)
        && __builtin_constant_p(mode) && mode == PNO_DEC_MODE_64
        && (emit & 0xffu) == PNO_VEC_IMM_EMIT_ID) {
        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        vec_width = pno_vec_width(pfx, fam, (uint8_t)(emit >> 8));
        rc = pno_vec_validate_meta(mode, pfx, fam, modrm, form, &vec_width);
        if (rc)
            return rc;
        if (is_probe) {
            rc = pno_vec_probe_imm64(tx, pfx, modrm);
        } else {
            rc = PNO_VEC_IMM_EMITTER(tx, pfx, start_ip, (pno_ins_t *)dst_ptr, modrm,
                                    ((uint64_t)form << 40) | ((uint64_t)mode << 16) | vec_width);
        }
    } else {
        if (emit & (PNO_VEC_HAS_MODRM << 8)) {
            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
        }
        uint8_t vflags = (uint8_t)(emit >> 8);
        vec_width = (vflags & PNO_VEC_HAS_VEC)
            ? pno_vec_width(pfx, fam, vflags) : 0;
        if (form == PNO_FORM_VEC_VZEROUPPER || form == PNO_FORM_VEC_VZEROALL)
            vec_width = pno_vec_width(pfx, fam, vflags);
        rc = pno_vec_validate_meta(mode, pfx, fam, modrm, form, &vec_width);
        if (rc)
            return rc;

        /* info[15:0] is width, [23:16] mode, [31:24] family, [39:32] opcode, [55:40] form. */
        uint32_t tag = (uint32_t)mode | (fam << 8) | ((uint32_t)opcode << 16);
        if (is_probe) {
            rc = pno_vec_probe_fn[(emit & 0xffu) - 1](tx, pfx, modrm,
                                                      ((uint64_t)form << 40) | ((uint64_t)tag << 16) | vec_width);
        } else {
            rc = pno_vec_emit_fn[(emit & 0xffu) - 1](tx, pfx, start_ip,
                                                     (pno_ins_t *)dst_ptr, modrm,
                                                     ((uint64_t)form << 40) | ((uint64_t)tag << 16) | vec_width);
        }
    }
    if (rc <= 0)
        return rc;
    /* Prefix-core callers select this family from pfx->evex. Generic callers
     * keep the original guarded footer. No classified failure remains. */
    const int known_evex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_EVEX;
    const int known_vex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_VEX;
    if (!known_vex && !known_evex && __builtin_expect(pfx->lock, 0))
        return PNO_DEC_INVALID;
    uint8_t mask = PNO_MASK_NONE, zero = 0, evex_b = 0;
    if (known_evex) {
        if (pfx->evex_aaa)
            mask = pfx->evex_aaa;
        zero = pfx->evex_z;
        evex_b = pfx->evex_b;
    }
    /* VEX/EVEX reject LOCK during prefix collection; legacy vector forms reject it above. */
    if (is_probe) {
        pno_view_t *view = (pno_view_t *)dst_ptr;
        view->lock = 0;
        view->cc = PNO_CC_NONE;
        view->ip = start_ip;
        view->code_size = mode;
        view->len = (uint8_t)rc;
        view->form = form;
        if (known_evex) {
            view->mask = mask;
            view->zero = zero;
            view->vec_width = vec_width;
            view->evex_b = evex_b;
        } else {
            view->mask = PNO_MASK_NONE;
            view->zero = 0;
            view->vec_width = vec_width;
            view->evex_b = 0;
            if (!known_vex && pfx->evex) {
                if (pfx->evex_aaa)
                    view->mask = pfx->evex_aaa;
                view->zero = pfx->evex_z;
                view->evex_b = pfx->evex_b;
            }
        }
    } else {
        pno_ins_t *out = (pno_ins_t *)dst_ptr;
        out->lock = 0;
        out->cc = PNO_CC_NONE;
        out->ip = start_ip;
        out->code_size = mode;
        out->len = (uint8_t)rc;
        out->form = form;
        if (known_evex) {
            out->mask = mask;
            out->zero = zero;
            out->vec_width = vec_width;
            out->evex_b = evex_b;
        } else {
            out->mask = PNO_MASK_NONE;
            out->zero = 0;
            out->vec_width = vec_width;
            out->evex_b = 0;
            if (!known_vex && pfx->evex) {
                if (pfx->evex_aaa)
                    out->mask = pfx->evex_aaa;
                out->zero = pfx->evex_z;
                out->evex_b = pfx->evex_b;
            }
        }
    }
    return rc;
}

int pno_decode_vec(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, pno_ins_t *out) {
    return pno_decode_vec_core(tx, mode, pfx, fam, map, pp, w, opcode,
                               start_ip, out, false);
}

__attribute__((noinline, section(".pno_probe_vec"))) int pno_probe_vec(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, pno_view_t *out) {
    return pno_decode_vec_core(tx, mode, pfx, fam, map, pp, w, opcode,
                               start_ip, out, true);
}

/*
 * Out-of-line marker for the cold (vector) paths. The scalar dispatcher below
 * is on the hot path for every instruction pno_decode_simple rejects; keeping
 * the vector families physically out of it matters more than the call.
 */
#if defined(__GNUC__) || defined(__clang__)
#define PNO_NOINLINE __attribute__((noinline))
#else
#define PNO_NOINLINE
#endif

/*
 * Legacy 0F/0F 38/0F 3A vector forms, selected by the mandatory prefix.
 * Returns the length on success, 0 when the opcode is not a vector form (the
 * scalar handling continues), or a classified error.
 */
static inline __attribute__((always_inline)) int pno_vec_try_legacy_0f_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode2,
    uint64_t start_ip, void *dst_ptr, const bool is_probe) {
    unsigned vpp = pno_vec_pp(pfx);
    /* Scalar conversions, POPCNT, and 0F 38 extensions give F2/F3 priority over 66. */
    if ((opcode2 == 0x2d || opcode2 == 0xb8 || opcode2 == PNO_OPCODE_ESCAPE_0F38) && pfx->rep)
        vpp = pfx->rep == 2 ? 2u : 3u;
    unsigned vw = (pfx->rex & PNO_REX_W) ? 1u : 0u;
    const uint8_t *save = tx->cur;
    uint8_t op3 = opcode2;
    unsigned vmap = PNO_VEC_MAP_0F;
    int rc;

    if (opcode2 == PNO_OPCODE_ESCAPE_0F38 || opcode2 == PNO_OPCODE_ESCAPE_0F3A) {
        vmap = opcode2 == PNO_OPCODE_ESCAPE_0F38 ? PNO_VEC_MAP_0F38 : PNO_VEC_MAP_0F3A;
        rc = pno_tx_read_u8(tx, &op3);
        if (rc)
            return rc;
    } else if (opcode2 == PNO_OPCODE_ENDBR) {
        /*
         * 0F 1E is shared: ENDBR64/32 (F3 0F 1E FA/FB) sits beside CET
         * RDSSP/INCSPP (F3 0F 1E /1, /5). Try the table first; an ENDBR
         * ModRM matches no row and falls through to the scalar handling.
         */
        vmap = PNO_VEC_MAP_0F;
    } else if (pno_map_twobyte[opcode2].kind != PNO_ENC_NONE) {
        return 0; /* scalar two-byte opcode keeps priority */
    }

    /* F2/F3 override 66 for moves. Classify LOCK after the checked ModRM
     * read and before addressing; keep this outside prefix preparation. */
    if ((opcode2 & 0xfeu) == 0x10) {
        if (pfx->rep)
            vpp = pfx->rep == 2 ? 2u : 3u;
        if (__builtin_expect(pfx->lock, 0)) {
            uint8_t ignored;
            rc = pno_tx_read_u8(tx, &ignored);
            tx->cur = save;
            return rc ? rc : PNO_DEC_INVALID;
        }
    }

    rc = pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_LEGACY, vmap, vpp, vw, op3,
                        start_ip, dst_ptr, is_probe);
    if (rc > 0)
        return rc;
    tx->cur = save;
    return rc == PNO_DEC_UNSUPPORTED ? 0 : rc;
}

PNO_NOINLINE int pno_vec_try_legacy_0f(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode2,
    uint64_t start_ip, pno_ins_t *out) {
    return pno_vec_try_legacy_0f_core(tx, mode, pfx, opcode2, start_ip, out, false);
}

__attribute__((noinline, section(".pno_probe_vec"))) int pno_vec_try_legacy_0f_probe(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode2,
    uint64_t start_ip, pno_view_t *out) {
    return pno_vec_try_legacy_0f_core(tx, mode, pfx, opcode2, start_ip, out, true);
}

static PNO_NOINLINE int pno_vec_bmi_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_ins_t *out) {
    /* BMI reads the entire instruction before modifying the output. */
    int rc = pno_aux_decode_vex(tx, mode, pfx, pno_address_width(mode, pfx), opcode, out);
    if (rc > 0) {
        out->mask = PNO_MASK_NONE;
        out->zero = 0;
        out->vec_width = 0;
        out->evex_b = 0;
        pno_finish_ins(tx, pfx, PNO_CC_NONE, start_ip, mode, out);
    }
    return rc;
}

static __attribute__((noinline, section(".pno_probe_vec"))) int pno_vec_bmi_probe_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_view_t *out) {
    pno_ins_t ins = { .mask = PNO_MASK_NONE };
    int rc = pno_aux_decode_vex(tx, mode, pfx, pno_address_width(mode, pfx), opcode, &ins);
    if (rc > 0) {
        pno_finish_ins(tx, pfx, PNO_CC_NONE, start_ip, mode, &ins);
        memcpy(out, &ins, sizeof(pno_view_t));
    }
    return rc;
}

/* VEX/EVEX instruction, including the BMI scalars that share the prefix. */
static inline __attribute__((always_inline)) int pno_vec_prefix_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, void *dst_ptr, const bool is_probe) {
    int rc;

    if (pfx->evex) {
        return pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_EVEX, pfx->vex_map,
                              pfx->vex_pp, pfx->vex_w ? 1u : 0u, opcode,
                              start_ip, dst_ptr, is_probe);
    }

    rc = pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_VEX, pfx->vex_map,
                        pfx->vex_pp, pfx->vex_w ? 1u : 0u, opcode,
                        start_ip, dst_ptr, is_probe);
    if (rc > 0)
        return rc;
    if (rc != PNO_DEC_UNSUPPORTED)
        return rc;
    if (is_probe)
        return pno_vec_bmi_probe_path(tx, mode, pfx, opcode, start_ip, (pno_view_t *)dst_ptr);
    return pno_vec_bmi_path(tx, mode, pfx, opcode, start_ip, (pno_ins_t *)dst_ptr);
}


/* Legacy-prefix and non-64-bit callers keep the generic entry. */
PNO_NOINLINE int pno_vec_prefix_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_ins_t *out) {
    return pno_vec_prefix_core(tx, mode, pfx, opcode, start_ip, out, false);
}

/* Same checked prefix collector, without the scalar general decoder's frame.
 * Caller has already selected a bare vector prefix in 64-bit mode. Keep the
 * general entry's four-argument ABI so its existing call site can switch
 * targets without changing the scalar dispatcher's register/stack layout. */
PNO_NOINLINE int pno_vec_decode_bare64(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_dec_mode_t mode, pno_ins_t *out) {
    pno_pfx_t pfx = { .seg = PNO_REG_NONE };
    uint8_t opcode;
    int rc;
    (void)mode;
    rc = pno_collect_bare64_pfx(tx, &pfx, &opcode, PNO_DEC_MODE_64);
    if (rc)
        return rc;
    return pno_vec_prefix_core(tx, PNO_DEC_MODE_64, &pfx, opcode, start_ip, out, false);
}

__attribute__((noinline, section(".pno_probe_vec"))) int pno_vec_probe_bare64(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_dec_mode_t mode, pno_view_t *out) {
    pno_pfx_t pfx = { .seg = PNO_REG_NONE };
    uint8_t opcode;
    int rc;
    (void)mode;
    rc = pno_collect_bare64_pfx(tx, &pfx, &opcode, PNO_DEC_MODE_64);
    if (rc)
        return rc;
    return pno_vec_prefix_core(tx, PNO_DEC_MODE_64, &pfx, opcode, start_ip, out, true);
}


/* Match the wide loads in the caller's transactional copy. In particular,
 * copying a block after writing only its operand-kind tag cannot forward the
 * store. memcpy keeps these writes valid for an eight-byte-aligned result. */
typedef uint64_t pno_x87_block_t __attribute__((vector_size(16)));

static inline void pno_x87_store_block(pno_ins_t *out, size_t offset,
                                     uint64_t lo, uint64_t hi) {
    pno_x87_block_t block = { lo, hi };
    memcpy((uint8_t *)out + offset, &block, sizeof(block));
}

static inline void pno_x87_commit_regs(pno_ins_t *out, uint64_t ip, uint8_t len,
                                    pno_dec_mode_t mode, uint8_t lock,
                                    pno_form_t form, unsigned rm, unsigned exchange) {
    _Static_assert(sizeof(pno_ins_t) == 56 && offsetof(pno_ins_t, ip) == 0
                   && offsetof(pno_ins_t, len) == 8 && offsetof(pno_ins_t, cc) == 9
                   && offsetof(pno_ins_t, lock) == 10 && offsetof(pno_ins_t, code_size) == 11
                   && offsetof(pno_ins_t, form) == 12 && offsetof(pno_ins_t, mask) == 14
                   && offsetof(pno_ins_t, zero) == 15 && offsetof(pno_ins_t, vec_width) == 16
                   && offsetof(pno_ins_t, evex_b) == 18 && offsetof(pno_ins_t, opd_kind) == 19
                   && offsetof(pno_ins_t, mem_flags) == 23 && offsetof(pno_ins_t, reg) == 24
                   && offsetof(pno_ins_t, mem_base) == 32 && offsetof(pno_ins_t, mem_disp) == 40
                   && offsetof(pno_ins_t, imm) == 48 && PNO_OPD_NONE == 0,
                   "x87 block stores require the 56-byte flat instruction layout");
    uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
        | ((uint64_t)lock << 16) | ((uint64_t)mode << 24)
        | ((uint64_t)form << 32) | ((uint64_t)PNO_MASK_NONE << 48);
    uint64_t kinds = ((uint64_t)PNO_OPD_REG << 24)
        | ((uint64_t)(exchange ? PNO_OPD_REG : PNO_OPD_NONE) << 32);
    uint64_t reg = PNO_REG_ST0 + rm;
    uint64_t regs = (exchange ? (uint64_t)PNO_REG_ST0 : reg) | (reg << 16);
    pno_x87_store_block(out, 0, ip, header);
    pno_x87_store_block(out, 16, kinds, regs);
    pno_x87_store_block(out, 32, 0, 0);
    out->imm = 0;
}

/* The legacy one-byte map contains x87 selector groups and flat non-vector
 * rows. Share its selector cells, emitter validation and string width rules.
 * Suppress branch alignment padding here so the additional block stores do
 * not push the shared lookup tables across the following page boundary. */
__attribute__((noinline, section(".pno_decode_x87"),
               optimize("align-jumps=1", "align-labels=1")))
int pno_decode_vec_onebyte(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                           uint8_t opcode, uint64_t start_ip, pno_ins_t *out) {
    unsigned w = (pfx->rex & PNO_REX_W) != 0;
    unsigned key = pno_vec_key(PNO_VEC_FAM_LEGACY, PNO_VEC_MAP_ONE, 0, w);
    uint8_t kid = pno_vec_keyid[key];
    if (kid == 0xff)
        return PNO_DEC_UNSUPPORTED;
    uint32_t row = pno_vec_tab[kid][opcode];
    uint8_t modrm = 0;
    int rc;
    pno_form_t form = (pno_form_t)row;
    if (!form) {
        if (!row)
            return PNO_DEC_UNSUPPORTED;
        if (tx->cur >= tx->end)
            return PNO_DEC_TRUNCATED;
        modrm = *tx->cur;
        row = pno_vec_group_row(row, modrm);
        if (!row)
            return PNO_DEC_UNSUPPORTED;
        /* An unknown selector precedes the limit check on a present byte. */
        if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        ++tx->cur;
        form = (pno_form_t)row;
        if ((pno_vec_meta_of(form)->vflags & PNO_VM_NO_LOCK) && pfx->lock)
            return PNO_DEC_INVALID;
        /* Only register selector cells carry the packed-commit hint. */
        if (pno_mod(modrm) == 3 && (row & PNO_VEC_DISPATCH_X87_REG)) {
            if (__builtin_expect(pfx->lock, 0))
                return PNO_DEC_INVALID;
            rc = (int)(tx->cur - tx->start);
            pno_x87_commit_regs(out, start_ip, (uint8_t)rc, mode, 0,
                               form, pno_rm(modrm),
                               (row & PNO_VEC_DISPATCH_X87_EXCHANGE) != 0);
            return rc;
        }
    }
    uint16_t emit = (uint16_t)(row >> 16);
    if (opcode == 0xa5 || opcode == 0xab)
        form = pno_string_form(mode, pfx, opcode);
    uint64_t info = ((uint64_t)opcode << 32) | ((uint64_t)mode << 16);
    rc = pno_vec_emit_fn[(emit & 255u) - 1](tx, pfx, start_ip, out, modrm, info);
    if (rc <= 0)
        return rc;
    if (__builtin_expect(pfx->lock, 0))
        return PNO_DEC_INVALID;
    out->len = (uint8_t)rc;
    out->form = form;
    out->ip = start_ip;
    out->lock = 0;
    out->cc = PNO_CC_NONE;
    out->code_size = mode;
    out->mask = PNO_MASK_NONE;
    out->zero = 0;
    out->evex_b = 0;
    out->vec_width = 0;
    return rc;
}
