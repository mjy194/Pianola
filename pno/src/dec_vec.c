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

static inline uint32_t pno_vec_group_row(uint32_t group, unsigned modrm) {
    unsigned slot = modrm >= 0xc0 ? 8 + (modrm & 63) : ((modrm >> 3) & 7);
    return pno_vec_groups[(group >> 16) - 1][slot];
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
    dispatch = pno_vec_group_row(dispatch, modrm);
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

static __attribute__((noinline)) int pno_vec_modrm_mem_sib(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode,
    uint8_t mod, uint8_t rm, uint8_t addr_width, pno_opd_t *opd) {
    if (__builtin_expect(addr_width == 16, 0))
        return pno_aux_modrm_mem(tx, pfx, mode, mod, rm, addr_width, opd);
    pno_mem_t *mem = pno_modrm_mem_init(tx, pfx, addr_width, opd);
    return pno_vec_addr32_sib(tx, pfx, mode, mod, rm, addr_width, mem);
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
    /* Scalar conversions ignore 66 when F2/F3 selects 0F 2D. */
    if (opcode2 == 0x2d && pfx->rep)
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
    _Static_assert(sizeof(pno_ins_t) == 152 && offsetof(pno_ins_t, opd) == 24,
                   "x87 block stores require the instruction layout");
    _Static_assert(sizeof(pno_opd_t) == 32 && offsetof(pno_opd_t, value) == 8,
                   "x87 block stores require the operand layout");
    _Static_assert(offsetof(pno_ins_t, len) == 8 && offsetof(pno_ins_t, cc) == 9
                   && offsetof(pno_ins_t, lock) == 10 && offsetof(pno_ins_t, code_size) == 11
                   && offsetof(pno_ins_t, form) == 12 && offsetof(pno_ins_t, mask) == 14
                   && offsetof(pno_ins_t, zero) == 15 && offsetof(pno_ins_t, vec_width) == 16
                   && offsetof(pno_ins_t, evex_b) == 18 && PNO_OPD_NONE == 0,
                   "x87 block stores require the header layout and zero NONE tag");
    uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
        | ((uint64_t)lock << 16) | ((uint64_t)mode << 24)
        | ((uint64_t)form << 32) | ((uint64_t)PNO_MASK_NONE << 48);
    pno_x87_store_block(out, 0, ip, header);
    pno_x87_store_block(out, 16, 0, PNO_OPD_REG);
    uint64_t reg = PNO_REG_ST0 + rm;
    pno_x87_store_block(out, 32, exchange ? PNO_REG_ST0 : reg, 0);
    pno_x87_store_block(out, 48, 0, exchange ? PNO_OPD_REG : PNO_OPD_NONE);
    /* FSTP's second value is inactive; writing the same block avoids a
     * shape-dependent vector merge and its stack spill. */
    pno_x87_store_block(out, 64, reg, 0);
    pno_x87_store_block(out, 80, 0, 0);
    pno_x87_store_block(out, 112, 0, 0);
}

/* The legacy one-byte map contains x87 selector groups and flat non-vector
 * rows. Share its selector cells, emitter validation and string width rules.
 * Keeping the vector ABI isolates the large scalar caller from this code.
 * Suppress branch alignment padding here so the additional block stores do
 * not push the shared lookup tables across the following page boundary. */
__attribute__((noinline, section(".pno_decode_x87"),
               optimize("align-jumps=1", "align-labels=1")))
int pno_decode_vec_onebyte(pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
                   unsigned fam, unsigned map, unsigned pp, unsigned w,
                   uint8_t opcode, uint64_t start_ip, pno_ins_t *out) {
    uint8_t kid = pno_vec_keyid[pno_vec_key(fam, map, pp, w)];
    if (kid == 0xff)
        return PNO_DEC_UNSUPPORTED;
    uint32_t row = pno_vec_tab[kid][opcode];
    uint8_t modrm = 0;
    int rc;
    pno_form_t form = (pno_form_t)row;
    if (!form) {
        if (tx->cur >= tx->end)
            return PNO_DEC_TRUNCATED;
        if (!row)
            return PNO_DEC_UNSUPPORTED;
        modrm = *tx->cur;
        row = pno_vec_group_row(row, modrm);
        if (!row)
            return PNO_DEC_UNSUPPORTED;
        /* An unknown selector precedes the limit check on a present byte. */
        if ((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN)
            return PNO_DEC_TOO_LONG;
        ++tx->cur;
        form = (pno_form_t)row;
        /* Only register selector cells carry the packed-commit hint. */
        if (pno_mod(modrm) == 3 && (row & PNO_VEC_DISPATCH_X87_REG)) {
            rc = (int)(tx->cur - tx->start);
            pno_x87_commit_regs(out, start_ip, (uint8_t)rc, mode, pfx->lock,
                               form, pno_rm(modrm),
                               (row & PNO_VEC_DISPATCH_X87_EXCHANGE) != 0);
            return rc;
        }
    }
    uint16_t emit = (uint16_t)(row >> 16);
    if (opcode == 0xa5 || opcode == 0xab) {
        form = pno_string_form(mode, pfx, opcode);
        emit = pno_vec_emit_tab[form];
    }
    uint64_t info = ((uint64_t)opcode << 32) | ((uint64_t)mode << 16);
    rc = pno_vec_emit_fn[(emit & 255u) - 1](tx, pfx, start_ip, out, modrm, info);
    if (rc <= 0)
        return rc;
    out->len = (uint8_t)rc;
    out->form = form;
    out->ip = start_ip;
    out->lock = pfx->lock;
    out->cc = PNO_CC_NONE;
    out->code_size = mode;
    out->mask = PNO_MASK_NONE;
    out->zero = 0;
    out->evex_b = 0;
    out->vec_width = 0;
    return rc;
}

/*
 * Dedicated length-and-metadata probe paths for bare 64-bit VEX/EVEX and
 * legacy F2/F3 0F vector instructions. Placed in .pno_decode_ext so the
 * full-decode vector layout stays untouched.
 */
enum {
    PNO_VPM_NO_MEM    = 0u,
    PNO_VPM_RM        = 1u,
    PNO_VPM_MEM_ONLY  = 2u,
    PNO_VPM_REG_ONLY  = 3u,
    PNO_VPM_RM_MASK   = 3u,
    PNO_VPM_IMM8      = 1u << 2,
    PNO_VPM_VVVV0     = 1u << 3,
    PNO_VPM_L0        = 1u << 4,
    PNO_VPM_W0        = 1u << 5,
    PNO_VPM_MOD_UNSUP = 1u << 6,
    PNO_VPM_LOCK_INV  = 1u << 7,
    PNO_VPM_SPECIAL_MASK = PNO_VPM_VVVV0 | PNO_VPM_L0 | PNO_VPM_W0
                         | PNO_VPM_MOD_UNSUP | PNO_VPM_LOCK_INV,
};

_Static_assert(PNO_VEC_EMIT_COUNT == 53, "pno_vec_probe_meta must match PNO_VEC_EMIT_COUNT");

/* Compact 1-byte-per-emitter length & validation table matching vec_emitters.def. */
static const uint8_t pno_vec_probe_meta[PNO_VEC_EMIT_X87_M80 + 1] = {
    [0]  = PNO_VPM_NO_MEM,
    [1]  = PNO_VPM_RM,
    [2]  = PNO_VPM_RM,
    [3]  = PNO_VPM_NO_MEM,
    [4]  = PNO_VPM_RM,
    [5]  = PNO_VPM_NO_MEM,
    [6]  = PNO_VPM_NO_MEM,
    [7]  = PNO_VPM_RM,
    [8]  = PNO_VPM_RM | PNO_VPM_IMM8,
    [9]  = PNO_VPM_RM | PNO_VPM_IMM8,
    [10] = PNO_VPM_RM,
    [11] = PNO_VPM_RM,
    [12] = PNO_VPM_MEM_ONLY,
    [13] = PNO_VPM_RM,
    [14] = PNO_VPM_RM,
    [15] = PNO_VPM_REG_ONLY,
    [16] = PNO_VPM_MEM_ONLY,
    [17] = PNO_VPM_RM | PNO_VPM_IMM8,
    [18] = PNO_VPM_RM,
    [19] = PNO_VPM_RM,
    [20] = PNO_VPM_NO_MEM,
    [21] = PNO_VPM_RM | PNO_VPM_IMM8,
    [22] = PNO_VPM_MEM_ONLY,
    [23] = PNO_VPM_REG_ONLY,
    [24] = PNO_VPM_RM | PNO_VPM_IMM8,
    [25] = PNO_VPM_RM,
    [26] = PNO_VPM_REG_ONLY,
    [27] = PNO_VPM_REG_ONLY | PNO_VPM_MOD_UNSUP,
    [28] = PNO_VPM_REG_ONLY,
    [29] = PNO_VPM_NO_MEM,
    [30] = PNO_VPM_RM,
    [31] = PNO_VPM_NO_MEM,
    [32] = PNO_VPM_MEM_ONLY,
    [33] = PNO_VPM_MEM_ONLY,
    [34] = PNO_VPM_MEM_ONLY,
    [35] = PNO_VPM_NO_MEM,
    [36] = PNO_VPM_MEM_ONLY | PNO_VPM_MOD_UNSUP | PNO_VPM_VVVV0,
    [37] = PNO_VPM_RM | PNO_VPM_IMM8,
    [38] = PNO_VPM_RM | PNO_VPM_IMM8,
    [39] = PNO_VPM_RM | PNO_VPM_VVVV0,
    [40] = PNO_VPM_MEM_ONLY | PNO_VPM_VVVV0 | PNO_VPM_L0,
    [41] = PNO_VPM_RM | PNO_VPM_VVVV0,
    [42] = PNO_VPM_RM,
    [43] = PNO_VPM_NO_MEM | PNO_VPM_LOCK_INV,
    [44] = PNO_VPM_RM | PNO_VPM_LOCK_INV,
    [45] = PNO_VPM_REG_ONLY | PNO_VPM_LOCK_INV,
    [46] = PNO_VPM_MEM_ONLY | PNO_VPM_LOCK_INV,
    [47] = PNO_VPM_REG_ONLY | PNO_VPM_LOCK_INV,
    [48] = PNO_VPM_RM | PNO_VPM_IMM8 | PNO_VPM_VVVV0 | PNO_VPM_L0,
    [49] = PNO_VPM_REG_ONLY | PNO_VPM_IMM8 | PNO_VPM_LOCK_INV,
    [50] = PNO_VPM_REG_ONLY | PNO_VPM_LOCK_INV,
    [51] = PNO_VPM_RM | PNO_VPM_IMM8 | PNO_VPM_VVVV0 | PNO_VPM_W0,
    [52] = PNO_VPM_RM | PNO_VPM_LOCK_INV,
    [53] = PNO_VPM_RM | PNO_VPM_LOCK_INV,
    [PNO_VEC_EMIT_X87_M80] = PNO_VPM_MEM_ONLY,
};

static inline int pno_vec_probe_skip_mem64(pno_dec_tx_t *tx, uint8_t mod, uint8_t rm) {
    const uint8_t *cur = tx->cur;
    const uint8_t *start = tx->start;
    const uint8_t *end = tx->end;
    int disp32 = 0;

    if (rm == 4) {
        if (__builtin_expect((size_t)(cur - start) >= PNO_MAX_INSN_LEN, 0))
            return PNO_DEC_TOO_LONG;
        if (cur >= end)
            return PNO_DEC_TRUNCATED;
        uint8_t sib = *cur++;
        if ((sib & 7u) == 5u && mod == 0)
            disp32 = 1;
    } else if (rm == 5 && mod == 0) {
        disp32 = 1;
    }

    if (mod == 1) {
        if (__builtin_expect((size_t)(cur - start) >= PNO_MAX_INSN_LEN, 0))
            return PNO_DEC_TOO_LONG;
        if (cur >= end)
            return PNO_DEC_TRUNCATED;
        cur++;
    } else if (mod == 2 || disp32) {
        if (__builtin_expect((size_t)(cur - start) + 4 > PNO_MAX_INSN_LEN, 0))
            return PNO_DEC_TOO_LONG;
        if ((size_t)(end - cur) < 4)
            return PNO_DEC_TRUNCATED;
        cur += 4;
    }

    tx->cur = cur;
    return 0;
}

static inline __attribute__((always_inline)) int pno_vec_probe_core(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx,
    unsigned fam, unsigned map, unsigned pp, unsigned w,
    uint8_t opcode, uint64_t start_ip, pno_view_t *out) {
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
    }

    uint8_t emit_id = (uint8_t)(emit & 0xffu);
    if (!emit_id)
        return PNO_DEC_UNSUPPORTED;

    uint8_t vflags = (uint8_t)(emit >> 8);
    if (vflags & PNO_VEC_HAS_MODRM) {
        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
    }

    uint8_t meta = pno_vec_probe_meta[emit_id];
    uint8_t rm_mode = (uint8_t)(meta & PNO_VPM_RM_MASK);
    uint8_t mod = pno_mod(modrm);

    if (__builtin_expect(meta & PNO_VPM_SPECIAL_MASK, 0)) {
        if ((meta & PNO_VPM_LOCK_INV) && pfx->lock)
            return PNO_DEC_INVALID;
        if (meta & PNO_VPM_MOD_UNSUP) {
            if (rm_mode == PNO_VPM_REG_ONLY && mod != 3)
                return PNO_DEC_UNSUPPORTED;
            if (rm_mode == PNO_VPM_MEM_ONLY && mod == 3)
                return PNO_DEC_UNSUPPORTED;
        }
        if ((meta & PNO_VPM_VVVV0) && pfx->vex_vvvv != 0)
            return PNO_DEC_INVALID;
        if ((meta & PNO_VPM_L0) && pfx->vex_l != 0)
            return PNO_DEC_INVALID;
        if ((meta & PNO_VPM_W0) && pfx->vex_w)
            return PNO_DEC_INVALID;
    }

    if (rm_mode == PNO_VPM_RM) {
        if (mod != 3) {
            rc = pno_vec_probe_skip_mem64(tx, mod, pno_rm(modrm));
            if (rc)
                return rc;
        }
    } else if (rm_mode == PNO_VPM_MEM_ONLY) {
        if (mod == 3)
            return PNO_DEC_INVALID;
        rc = pno_vec_probe_skip_mem64(tx, mod, pno_rm(modrm));
        if (rc)
            return rc;
    } else if (rm_mode == PNO_VPM_REG_ONLY) {
        if (mod != 3)
            return PNO_DEC_INVALID;
    }

    if (meta & PNO_VPM_IMM8) {
        if (__builtin_expect((size_t)(tx->cur - tx->start) >= PNO_MAX_INSN_LEN, 0))
            return PNO_DEC_TOO_LONG;
        if (tx->cur >= tx->end)
            return PNO_DEC_TRUNCATED;
        tx->cur++;
    }

    /* All fallible reads and validation checks have succeeded. */
    vec_width = (vflags & PNO_VEC_HAS_VEC)
        ? pno_vec_width(pfx, fam, vflags) : 0;
    if (form == PNO_FORM_VEC_VZEROUPPER || form == PNO_FORM_VEC_VZEROALL)
        vec_width = pno_vec_width(pfx, fam, vflags);

    uint8_t len = (uint8_t)(tx->cur - tx->start);
    const int known_evex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_EVEX;
    const int known_vex = __builtin_constant_p(fam) && fam == PNO_VEC_FAM_VEX;
    out->ip = start_ip;
    out->len = len;
    out->cc = PNO_CC_NONE;
    out->lock = (known_vex || known_evex) ? 0 : pfx->lock;
    out->code_size = mode;
    out->form = form;
    if (known_evex) {
        out->mask = pfx->evex_aaa ? pfx->evex_aaa : PNO_MASK_NONE;
        out->zero = pfx->evex_z;
        out->vec_width = vec_width;
        out->evex_b = pfx->evex_b;
    } else {
        out->mask = PNO_MASK_NONE;
        out->zero = 0;
        out->vec_width = vec_width;
        out->evex_b = 0;
    }
    return (int)len;
}

static __attribute__((noinline, cold, section(".pno_decode_ext"))) int pno_vec_probe_bmi_path(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode,
    uint64_t start_ip, pno_view_t *out) {
    pno_ins_t ins;
    int rc = pno_vec_bmi_path(tx, mode, pfx, opcode, start_ip, &ins);
    if (rc > 0)
        memcpy(out, &ins, sizeof(pno_view_t));
    return rc;
}

__attribute__((noinline, section(".pno_decode_ext"))) int pno_vec_probe_bare64(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_dec_mode_t mode, pno_view_t *out) {
    pno_pfx_t pfx = { .seg = PNO_REG_NONE };
    uint8_t opcode;
    int rc;
    (void)mode;

    rc = pno_collect_bare64_pfx(tx, &pfx, &opcode, PNO_DEC_MODE_64);
    if (rc)
        return rc;

    if (pfx.evex) {
        return pno_vec_probe_core(tx, PNO_DEC_MODE_64, &pfx, PNO_VEC_FAM_EVEX,
                                  pfx.vex_map, pfx.vex_pp, pfx.vex_w ? 1u : 0u,
                                  opcode, start_ip, out);
    }

    rc = pno_vec_probe_core(tx, PNO_DEC_MODE_64, &pfx, PNO_VEC_FAM_VEX,
                            pfx.vex_map, pfx.vex_pp, pfx.vex_w ? 1u : 0u,
                            opcode, start_ip, out);
    if (rc > 0)
        return rc;
    if (rc != PNO_DEC_UNSUPPORTED)
        return rc;
    return pno_vec_probe_bmi_path(tx, PNO_DEC_MODE_64, &pfx, opcode, start_ip, out);
}

__attribute__((noinline, section(".pno_decode_ext"))) int pno_vec_probe_legacy_0f(
    pno_dec_tx_t *tx, pno_dec_mode_t mode, const pno_pfx_t *pfx, uint8_t opcode2,
    uint64_t start_ip, pno_view_t *out) {
    unsigned vpp = pno_vec_pp(pfx);
    if (opcode2 == 0x2d && pfx->rep)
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
        vmap = PNO_VEC_MAP_0F;
    } else if (pno_map_twobyte[opcode2].kind != PNO_ENC_NONE) {
        return 0;
    }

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

    rc = pno_vec_probe_core(tx, mode, pfx, PNO_VEC_FAM_LEGACY, vmap, vpp, vw,
                            op3, start_ip, out);
    if (rc > 0)
        return rc;
    tx->cur = save;
    return rc == PNO_DEC_UNSUPPORTED ? 0 : rc;
}
