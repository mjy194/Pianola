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

/* WIG fallback is baked into vec_keyid at generation time: one load. */
static int pno_vec_lookup(
    const pno_dec_tx_t *tx, unsigned fam, unsigned map, unsigned pp,
    unsigned w, uint8_t opcode, uint32_t *out_dispatch) {
    uint8_t kid = pno_vec_keyid[pno_vec_key(fam, map, pp, w)];
    uint32_t dispatch;

    if (kid == 0xff)
        return PNO_DEC_UNSUPPORTED;
    dispatch = pno_vec_tab[kid][opcode];
    if ((pno_form_t)dispatch != PNO_FORM_INVALID) {
        *out_dispatch = dispatch;
        return 0;
    }
    if (tx->cur >= tx->end)
        return PNO_DEC_TRUNCATED;
    if (!dispatch)
        return PNO_DEC_UNSUPPORTED;
    unsigned modrm = *tx->cur;
    unsigned slot = modrm >= 0xc0 ? 8 + (modrm & 63) : ((modrm >> 3) & 7);
    dispatch = pno_vec_groups[(dispatch >> 16) - 1][slot];
    if (!dispatch)
        return PNO_DEC_UNSUPPORTED;
    *out_dispatch = dispatch;
    return 0;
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

static void pno_vec_scale_disp(
    const pno_pfx_t *pfx, uint8_t mod, uint8_t scale, uint8_t broadcast_width,
    pno_opd_t *opd) {
    if (opd->kind != PNO_OPD_MEM)
        return;
    if (pfx->evex && mod == 1 && scale > 1)
        opd->value.mem.disp *= scale;
    if (pfx->evex && pfx->evex_b) {
        opd->value.mem.broadcast = 1;
        opd->value.mem.element_width = broadcast_width
            ? broadcast_width : (uint16_t)(scale * 8u);
    }
}
/* Larger emitters share the legacy 16-bit address switch while keeping the
 * common 32/64-bit parser visible for inlining. Short two-operand vector
 * shapes use the full parser directly to avoid extra spills. Both paths use
 * the shared parser, including its original read/error ordering. */
static inline int pno_vec_modrm_mem(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, pno_opd_t *opd) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_aux_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
    return pno_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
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
                         && (size_t)(tx->end - tx->cur) >= 2, 1)) {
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
                         && (size_t)(tx->end - tx->cur) >= 5, 1)) {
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

static inline int pno_vec_modrm_mem_sib(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, pno_opd_t *opd) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_aux_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
    pno_mem_t *mem = pno_modrm_mem_init(tx, pfx, addr_width, opd);
    return pno_vec_addr32_sib(tx, pfx, mode, mod, rm, addr_width, mem);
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
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd[1].kind = PNO_OPD_REG;
    out->opd[1].value.reg = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, mode));
    out->opd[2].kind = PNO_OPD_REG;
    out->opd[2].value.reg = pno_vec_reg(PNO_RC_VEC, pno_rm(modrm) + pno_rm_ext(pfx));
    out->opd[3].kind = PNO_OPD_IMM;
    out->opd[3].value.imm = imm;
    return (int)(tx->cur - tx->start);
}

/* Called only after rejecting a complete five-byte tail. Preserve the
 * disp32-before-imm8 checks and private cursor advance; no success exit. */
static __attribute__((noinline)) int pno_vec_disp_imm_error(pno_dec_tx_t *tx) {
    if ((size_t)(tx->cur - tx->start) + 4 > PNO_MAX_INSN_LEN)
        return PNO_DEC_TOO_LONG;
    if ((size_t)(tx->end - tx->cur) < 4)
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
                         && (size_t)(tx->end - tx->cur) >= 5, 1)) {
        memcpy(&disp, tx->cur, 4);
        imm = tx->cur[4];
        tx->cur += 5;
    } else {
        return pno_vec_disp_imm_error(tx);
    }
    uint8_t len = (uint8_t)(tx->cur - tx->start);
    uint8_t addr_width = pno_address_width(PNO_DEC_MODE_64, pfx);
    pno_reg_t base = addr_width == 64 ? PNO_REG_RIP : PNO_REG_EIP;
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd[1].kind = PNO_OPD_REG;
    out->opd[1].value.reg = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, PNO_DEC_MODE_64));
    pno_mem_t *mem = pno_modrm_mem_init(tx, pfx, addr_width, &out->opd[2]);
    mem->base = base;
    mem->disp = pno_ip_rel_disp(start_ip, len, disp, base);
    pno_vec_scale_disp(pfx, 0, (uint8_t)((uint16_t)info / 8), 0, &out->opd[2]);
    out->opd[3].kind = PNO_OPD_IMM;
    out->opd[3].value.imm = imm;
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
    out->opd[3].kind = PNO_OPD_IMM;
    out->opd[3].value.imm = imm;
    out->opd[0].kind = PNO_OPD_REG;
    out->opd[0].value.reg = pno_vec_reg(PNO_RC_VEC, pno_reg(modrm) + pno_reg_ext(pfx));
    out->opd[1].kind = PNO_OPD_REG;
    out->opd[1].value.reg = pno_vec_reg(PNO_RC_VEC, pno_vvvv(pfx, mode));
    pno_mem_t *mem = pno_modrm_mem_init(tx, pfx, addr_width, &out->opd[2]);
#include "dec_sib.def"
    (void)disp32;
    mem->disp = disp;
    pno_vec_scale_disp(pfx, mod, (uint8_t)((uint16_t)info / 8), 0, &out->opd[2]);
    return len;
}

static inline __attribute__((always_inline)) int pno_vec_emit_sib_imm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_ins_t *out,
    uint8_t modrm, uint64_t info, uint8_t addr_width) {
    uint8_t mod = pno_mod(modrm), sib, imm;
    int32_t disp;
    int rc;
    tx->has_mem = 1;
    if (mod == 1) {
        uint16_t pair;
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
static inline __attribute__((always_inline)) int pno_decode_vec_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, pno_ins_t *out) {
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
    if (fam == PNO_VEC_FAM_VEX && map == PNO_VEC_MAP_0F && opcode == 0x77) {
        if (pfx->vex_pp != 0 || pfx->vex_w || pfx->vex_vvvv != 0)
            return PNO_DEC_INVALID;
        form = pfx->vex_l ? PNO_FORM_VEC_VZEROALL : PNO_FORM_VEC_VZEROUPPER;
        emit = pno_vec_emit_tab[form];
    } else if (fam == PNO_VEC_FAM_LEGACY && map == PNO_VEC_MAP_ONE
               && (opcode == 0xa5 || opcode == 0xab)) {
        form = pno_string_form(mode, pfx, opcode);
        emit = pno_vec_emit_tab[form];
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
        rc = PNO_VEC_IMM_EMITTER(tx, pfx, start_ip, out, modrm,
                                ((uint64_t)mode << 16) | vec_width);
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

        /* info[15:0] is width, followed by mode, family and opcode bytes. */
        uint32_t tag = (uint32_t)mode | (fam << 8) | ((uint32_t)opcode << 16);
        rc = pno_vec_emit_fn[(emit & 0xffu) - 1](tx, pfx, start_ip, out, modrm,
                                               ((uint64_t)tag << 16) | vec_width);
    }
    if (rc <= 0)
        return rc;
    /* Prefix-core callers select this family from pfx->evex. Generic callers
     * keep the original guarded footer. No classified failure remains. */
    const int known_evex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_EVEX;
    const int known_vex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_VEX;
    uint8_t mask = PNO_MASK_NONE, zero = 0, evex_b = 0;
    if (known_evex) {
        if (pfx->evex_aaa)
            mask = pfx->evex_aaa;
        zero = pfx->evex_z;
        evex_b = pfx->evex_b;
    }
    /* A validated VEX/EVEX prefix rejects LOCK before entering this core. */
    out->lock = known_vex || known_evex ? 0 : pfx->lock;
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
    return rc;
}

int pno_decode_vec(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, pno_ins_t *out) {
    return pno_decode_vec_core(tx, mode, pfx, fam, map, pp, w, opcode,
                               start_ip, out);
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
PNO_NOINLINE int pno_vec_try_legacy_0f(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode2,
    uint64_t start_ip, pno_ins_t *out) {
    unsigned vpp = pno_vec_pp(pfx);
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

    rc = pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_LEGACY, vmap, vpp, vw, op3,
                        start_ip, out);
    if (rc > 0)
        return rc;
    tx->cur = save;
    return rc == PNO_DEC_UNSUPPORTED ? 0 : rc;
}

static PNO_NOINLINE int pno_vec_bmi_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_ins_t *out) {
    pno_ins_t ins = { .mask = PNO_MASK_NONE };
    int rc = pno_aux_decode_vex(tx, mode, pfx, pno_address_width(mode, pfx), opcode, &ins);
    if (rc > 0) {
        pno_finish_ins(tx, pfx, PNO_CC_NONE, start_ip, mode, &ins);
        *out = ins;
    }
    return rc;
}

/* VEX/EVEX instruction, including the BMI scalars that share the prefix. */
static inline __attribute__((always_inline)) int pno_vec_prefix_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_ins_t *out) {
    int rc;

    if (pfx->evex) {
        return pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_EVEX, pfx->vex_map,
                              pfx->vex_pp, pfx->vex_w ? 1u : 0u, opcode,
                              start_ip, out);
    }

    rc = pno_decode_vec_core(tx, mode, pfx, PNO_VEC_FAM_VEX, pfx->vex_map,
                        pfx->vex_pp, pfx->vex_w ? 1u : 0u, opcode,
                        start_ip, out);
    if (rc > 0)
        return rc;
    if (rc != PNO_DEC_UNSUPPORTED)
        return rc;
    return pno_vec_bmi_path(tx, mode, pfx, opcode, start_ip, out);
}


/* Legacy-prefix and non-64-bit callers keep the generic entry. */
PNO_NOINLINE int pno_vec_prefix_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_ins_t *out) {
    return pno_vec_prefix_core(tx, mode, pfx, opcode, start_ip, out);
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
    return pno_vec_prefix_core(tx, PNO_DEC_MODE_64, &pfx, opcode, start_ip, out);
}
