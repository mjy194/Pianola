#include "dec_internal.h"

bool pno_dec_init(pno_dec_t *d, const void *buf, size_t sz, uint64_t ip, uint32_t mode) {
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

static int pno_tx_need(const pno_dec_tx_t *tx, size_t n) {
    size_t used = (size_t)(tx->cur - tx->start);
    size_t available;

    if (used > PNO_MAX_INSN_LEN || n > PNO_MAX_INSN_LEN - used)
        return PNO_DEC_TOO_LONG;

    available = (size_t)(tx->end - tx->cur);
    if (available < n)
        return PNO_DEC_TRUNCATED;

    return 0;
}

static int pno_tx_read_u8(pno_dec_tx_t *tx, uint8_t *out) {
    int rc = pno_tx_need(tx, 1);

    if (rc)
        return rc;

    *out = *tx->cur++;
    return 0;
}

static int pno_tx_read_u16(pno_dec_tx_t *tx, uint16_t *out) {
    const uint8_t *p;
    int rc = pno_tx_need(tx, 2);

    if (rc)
        return rc;

    p = tx->cur;
    *out = (uint16_t)p[0] | ((uint16_t)p[1] << 8);
    tx->cur += 2;
    return 0;
}

static int pno_tx_read_u32(pno_dec_tx_t *tx, uint32_t *out) {
    const uint8_t *p;
    int rc = pno_tx_need(tx, 4);

    if (rc)
        return rc;

    p = tx->cur;
    *out = ((uint32_t)p[0]) | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16)
        | ((uint32_t)p[3] << 24);
    tx->cur += 4;
    return 0;
}

static int pno_tx_read_u64(pno_dec_tx_t *tx, uint64_t *out) {
    const uint8_t *p;
    int rc = pno_tx_need(tx, 8);

    if (rc)
        return rc;

    p = tx->cur;
    *out = ((uint64_t)p[0]) | ((uint64_t)p[1] << 8) | ((uint64_t)p[2] << 16)
        | ((uint64_t)p[3] << 24) | ((uint64_t)p[4] << 32) | ((uint64_t)p[5] << 40)
        | ((uint64_t)p[6] << 48) | ((uint64_t)p[7] << 56);
    tx->cur += 8;
    return 0;
}

static int pno_tx_read_i8(pno_dec_tx_t *tx, int8_t *out) {
    uint8_t value;
    int rc = pno_tx_read_u8(tx, &value);

    if (rc)
        return rc;

    *out = (int8_t)value;
    return 0;
}

static int pno_tx_read_i32(pno_dec_tx_t *tx, int32_t *out) {
    uint32_t value;
    int rc = pno_tx_read_u32(tx, &value);

    if (rc)
        return rc;

    *out = (int32_t)value;
    return 0;
}

/* Collect legacy prefixes and the final REX; return the opcode byte. */
static int pno_collect_pfx(pno_dec_tx_t *tx, pno_pfx_t *pfx, uint8_t *opcode) {
    for (;;) {
        uint8_t b;
        int rc = pno_tx_read_u8(tx, &b);

        if (rc)
            return rc;

        /* A legacy prefix after REX invalidates it; a REX replaces REX. */
        switch (b) {
        case PNO_PFX_LOCK:
            pfx->lock = 1;
            pfx->rex = 0;
            continue;
        case PNO_PFX_REPNE:
            pfx->rep = 1;
            pfx->rex = 0;
            continue;
        case PNO_PFX_REP:
            pfx->rep = 2;
            pfx->rex = 0;
            continue;
        case PNO_PFX_ES:
            pfx->seg = PNO_REG_ES;
            pfx->rex = 0;
            continue;
        case PNO_PFX_CS:
            pfx->seg = PNO_REG_CS;
            pfx->rex = 0;
            continue;
        case PNO_PFX_SS:
            pfx->seg = PNO_REG_SS;
            pfx->rex = 0;
            continue;
        case PNO_PFX_DS:
            pfx->seg = PNO_REG_DS;
            pfx->rex = 0;
            continue;
        case PNO_PFX_FS:
            pfx->seg = PNO_REG_FS;
            pfx->rex = 0;
            continue;
        case PNO_PFX_GS:
            pfx->seg = PNO_REG_GS;
            pfx->rex = 0;
            continue;
        case PNO_PFX_OPSZ:
            pfx->opsz = 1;
            pfx->rex = 0;
            continue;
        case PNO_PFX_ADRSZ:
            pfx->adrsz = 1;
            pfx->rex = 0;
            continue;
        default:
            if (b >= PNO_PFX_REX_FIRST && b <= PNO_PFX_REX_LAST) {
                pfx->rex = b;
                continue;
            }
            *opcode = b;
            return 0;
        }
    }
}

/* GPR number with one REX extension bit (B, X or R). */
static pno_reg_t pno_gpr(uint8_t rex_bit, uint8_t n) {
    return (pno_reg_t)(PNO_REG_RAX + n + (rex_bit ? 8 : 0));
}

static pno_reg_t pno_reg8(const pno_pfx_t *pfx, uint8_t n, uint8_t rex_bit) {
    if (pfx->rex)
        return (pno_reg_t)(PNO_REG_AL + n + (rex_bit ? 8 : 0));
    if (n < 4)
        return (pno_reg_t)(PNO_REG_AL + n);
    return (pno_reg_t)(PNO_REG_AH + (n - 4));
}

/*
 * Build the RM operand of a ModRM byte (consumes SIB and displacement).
 * mod=11 -> register; mod=00 rm=101 -> RIP-relative (disp fixed up later);
 * rm=100 -> SIB with the no-index / no-base special cases.
 */
static int pno_modrm_rm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t mod, uint8_t rm, int wide, pno_opd_t *opd) {
    pno_mem_t *mem;
    int disp32 = 0;
    int rc;

    if (mod == 3) {
        opd->kind = PNO_OPD_REG;
        opd->value.reg = wide ? pno_gpr(pfx->rex & PNO_REX_B, rm)
                              : pno_reg8(pfx, rm, pfx->rex & PNO_REX_B);
        return 0;
    }

    opd->kind = PNO_OPD_MEM;
    mem = &opd->value.mem;
    mem->base = PNO_REG_NONE;
    mem->index = PNO_REG_NONE;
    mem->segment = pfx->seg;
    mem->scale = 1;
    mem->disp = 0;

    if (rm == 4) {
        uint8_t sib, idx, base;

        rc = pno_tx_read_u8(tx, &sib);
        if (rc)
            return rc;

        mem->scale = (uint8_t)(1u << (sib >> 6));
        idx = (uint8_t)((sib >> 3) & 7);
        base = (uint8_t)(sib & 7);

        /* index=100 means "no index" unless REX.X promotes it to R12. */
        if (idx != 4 || (pfx->rex & PNO_REX_X))
            mem->index = pno_gpr(pfx->rex & PNO_REX_X, idx);
        /* base=101 with mod=00 is no-base regardless of REX.B. */
        if (base == 5 && mod == 0)
            disp32 = 1;
        else
            mem->base = pno_gpr(pfx->rex & PNO_REX_B, base);
    } else if (rm == 5 && mod == 0) {
        /* rm=101 with mod=00 is RIP-relative regardless of REX.B. */
        mem->base = PNO_REG_RIP;
        disp32 = 1;
    } else {
        mem->base = pno_gpr(pfx->rex & PNO_REX_B, rm);
    }

    if (mod == 1) {
        int8_t d;

        rc = pno_tx_read_i8(tx, &d);
        if (rc)
            return rc;
        mem->disp = d;
    } else if (mod == 2 || disp32) {
        int32_t d;

        rc = pno_tx_read_i32(tx, &d);
        if (rc)
            return rc;
        mem->disp = d;
    }

    return 0;
}

static int pno_decode_rel(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_form_t form, pno_enc_kind_t kind, pno_ins_t *out) {
    int64_t disp;
    int rc;

    if (kind == PNO_ENC_REL8 || kind == PNO_ENC_JCC_REL8) {
        int8_t value;

        rc = pno_tx_read_i8(tx, &value);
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
    out->opd[0].value.rel = start_ip + (uint64_t)out->len + (uint64_t)disp;
    return (int)out->len;
}

static int pno_decode_internal(pno_dec_tx_t *tx, uint64_t start_ip, pno_ins_t *out) {
    const pno_opcode_entry_t *entry;
    pno_pfx_t pfx = { 0 };
    uint8_t opcode;
    unsigned i;
    int rc;

    pfx.seg = PNO_REG_NONE;

    rc = pno_collect_pfx(tx, &pfx, &opcode);
    if (rc)
        return rc;

    entry = &pno_map_onebyte[opcode];
    if (entry->kind == PNO_ENC_NONE)
        return PNO_DEC_UNSUPPORTED;

    /* Width- or semantics-changing prefixes are rejected, never guessed. */
    if (pfx.opsz || pfx.adrsz || pfx.rep)
        return PNO_DEC_UNSUPPORTED;

    out->lock = pfx.lock;

    switch (entry->kind) {
    case PNO_ENC_FIXED:
        out->form = entry->form;
        break;

    case PNO_ENC_REL8:
    case PNO_ENC_REL32:
        rc = pno_decode_rel(tx, start_ip, entry->form, entry->kind, out);
        if (rc <= 0)
            return rc;
        break;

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

    case PNO_ENC_IMM32_ACC: {
        uint32_t value;

        rc = pno_tx_read_u32(tx, &value);
        if (rc)
            return rc;
        out->form = (pfx.rex & PNO_REX_W) ? entry->form_w : entry->form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = PNO_REG_RAX;
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = (pfx.rex & PNO_REX_W) ? (uint64_t)(int64_t)(int32_t)value : value;
        break;
    }

    case PNO_ENC_REG_IMM32: {
        uint64_t imm;

        /* REX.W B8+r reads a full imm64 (10-byte instruction). */
        if (pfx.rex & PNO_REX_W) {
            rc = pno_tx_read_u64(tx, &imm);
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            imm = value;
        }
        if (rc)
            return rc;
        out->form = (pfx.rex & PNO_REX_W) ? entry->form_w : entry->form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(
            pfx.rex & PNO_REX_B, (uint8_t)(opcode - PNO_OPCODE_MOV_R32_IMM32_BASE));
        out->opd[1].kind = PNO_OPD_IMM;
        out->opd[1].value.imm = imm;
        break;
    }

    case PNO_ENC_REG_ONLY:
        out->form = entry->form;
        out->opd[0].kind = PNO_OPD_REG;
        out->opd[0].value.reg = pno_gpr(pfx.rex & PNO_REX_B,
            (uint8_t)(opcode
                - (entry->form == PNO_FORM_PUSH_R64 ? PNO_OPCODE_PUSH_R64_BASE
                                                    : PNO_OPCODE_POP_R64_BASE)));
        break;

    case PNO_ENC_JCC_REL8:
        out->cc = (pno_cc_t)(opcode - PNO_OPCODE_JCC_REL8_BASE);
        rc = pno_decode_rel(tx, start_ip, entry->form, entry->kind, out);
        if (rc <= 0)
            return rc;
        break;

    case PNO_ENC_MAP_TWOBYTE: {
        uint8_t opcode2;
        const pno_opcode_entry_t *entry2;

        rc = pno_tx_read_u8(tx, &opcode2);
        if (rc)
            return rc;
        entry2 = &pno_map_twobyte[opcode2];
        if (entry2->kind == PNO_ENC_NONE)
            return PNO_DEC_UNSUPPORTED;
        if (entry2->kind != PNO_ENC_JCC_REL32)
            return PNO_DEC_INVALID;
        out->cc = (pno_cc_t)(opcode2 - PNO_OPCODE_JCC_REL32_BASE);
        rc = pno_decode_rel(tx, start_ip, entry2->form, entry2->kind, out);
        if (rc <= 0)
            return rc;
        break;
    }

    case PNO_ENC_RM_R:
    case PNO_ENC_R_RM:
    case PNO_ENC_LEA:
    case PNO_ENC_RM8_R8:
    case PNO_ENC_R8_RM8: {
        uint8_t modrm, mod, reg, rm;
        pno_opd_t rmopd;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if (entry->kind == PNO_ENC_LEA && mod == 3)
            return PNO_DEC_INVALID;

        rc = pno_modrm_rm(tx, &pfx, mod, rm,
            entry->kind == PNO_ENC_RM8_R8 || entry->kind == PNO_ENC_R8_RM8 ? 0 : 1, &rmopd);
        if (rc)
            return rc;

        switch (entry->kind) {
        case PNO_ENC_RM_R:
        case PNO_ENC_RM8_R8:
            out->form = entry->kind == PNO_ENC_RM_R && (pfx.rex & PNO_REX_W) ? entry->form_w
                                                                             : entry->form;
            out->opd[0] = rmopd;
            out->opd[1].kind = PNO_OPD_REG;
            if (entry->kind == PNO_ENC_RM_R) {
                out->opd[1].value.reg = pno_gpr(pfx.rex & PNO_REX_R, reg);
            } else {
                out->opd[1].value.reg = pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R);
            }
            break;
        case PNO_ENC_R_RM:
        case PNO_ENC_R8_RM8:
        case PNO_ENC_LEA:
            out->form = (pfx.rex & PNO_REX_W) ? entry->form_w : entry->form;
            out->opd[0].kind = PNO_OPD_REG;
            out->opd[0].value.reg = entry->kind == PNO_ENC_LEA || entry->kind == PNO_ENC_R_RM
                ? pno_gpr(pfx.rex & PNO_REX_R, reg)
                : pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R);
            out->opd[1] = rmopd;
            break;
        default:
            return PNO_DEC_INVALID;
        }
        break;
    }

    case PNO_ENC_GRP1_IMM8:
    case PNO_ENC_GRP1_IMM32:
    case PNO_ENC_GRP1_IMM8S:
    case PNO_ENC_MOV_RM_IMM8:
    case PNO_ENC_MOV_RM_IMM32: {
        uint8_t modrm, mod, digit, rm;
        const pno_opcode_entry_t *g = NULL;
        pno_opd_t rmopd;
        int wide;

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
            break;
        case PNO_ENC_GRP1_IMM8S:
            g = &pno_grp1_imm8s[digit];
            break;
        default:
            /* C6/C7 only define /0; anything else is invalid. */
            if (digit != 0)
                return PNO_DEC_INVALID;
            break;
        }

        wide = entry->kind == PNO_ENC_GRP1_IMM32 || entry->kind == PNO_ENC_GRP1_IMM8S
            || entry->kind == PNO_ENC_MOV_RM_IMM32;

        rc = pno_modrm_rm(tx, &pfx, mod, rm, wide, &rmopd);
        if (rc)
            return rc;

        out->opd[0] = rmopd;
        out->opd[1].kind = PNO_OPD_IMM;

        if (entry->kind == PNO_ENC_GRP1_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM8) {
            uint8_t value;

            rc = pno_tx_read_u8(tx, &value);
            if (rc)
                return rc;
            out->form = g ? g->form : entry->form;
            out->opd[1].value.imm = value;
        } else if (entry->kind == PNO_ENC_GRP1_IMM8S) {
            int8_t value;

            rc = pno_tx_read_i8(tx, &value);
            if (rc)
                return rc;
            out->form = (pfx.rex & PNO_REX_W) ? g->form_w : g->form;
            out->opd[1].value.imm = (uint64_t)(int64_t)value;
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            out->form = (pfx.rex & PNO_REX_W) ? (g ? g->form_w : entry->form_w)
                                              : (g ? g->form : entry->form);
            out->opd[1].value.imm = (pfx.rex & PNO_REX_W) ? (uint64_t)(int64_t)(int32_t)value
                                                          : value;
        }
        break;
    }

    case PNO_ENC_NONE:
    default:
        return PNO_DEC_INVALID;
    }

    out->ip = start_ip;
    out->len = (uint8_t)(tx->cur - tx->start);

    /* RIP-relative fixup: disp becomes the absolute target. */
    for (i = 0; i < 4; i++) {
        pno_mem_t *m;

        if (out->opd[i].kind != PNO_OPD_MEM)
            continue;
        m = &out->opd[i].value.mem;
        if (m->base == PNO_REG_RIP)
            m->disp = (int64_t)(start_ip + (uint64_t)out->len + (uint64_t)m->disp);
    }

    return (int)out->len;
}

int pno_dec_decode(pno_dec_t *d, pno_ins_t *out) {
    pno_dec_tx_t tx;
    pno_ins_t tmp;
    int rc;

    if (!d || !out)
        return PNO_DEC_ERROR;
    if (!d->p || !d->end || d->p == d->end)
        return PNO_DEC_END;
    if (d->mode != PNO_DEC_MODE_64)
        return PNO_DEC_UNSUPPORTED;

    tx.cur = d->p;
    tx.start = d->p;
    tx.end = d->end;
    tmp = (pno_ins_t){ .cc = PNO_CC_NONE };

    rc = pno_decode_internal(&tx, d->ip, &tmp);
    if (rc <= 0)
        return rc;

    *out = tmp;
    d->p = tx.cur;
    d->ip += (uint64_t)rc;
    return rc;
}
