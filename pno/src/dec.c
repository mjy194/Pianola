#include "dec_internal.h"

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

static int pno_tx_read_i16(pno_dec_tx_t *tx, int16_t *out) {
    uint16_t value;
    int rc = pno_tx_read_u16(tx, &value);

    if (rc)
        return rc;

    *out = (int16_t)value;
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
static int pno_collect_pfx(
    pno_dec_tx_t *tx, pno_pfx_t *pfx, uint8_t *opcode, pno_dec_mode_t mode) {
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
            if (mode == PNO_DEC_MODE_64 && b >= PNO_PFX_REX_FIRST && b <= PNO_PFX_REX_LAST) {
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

static uint8_t pno_operand_width(pno_dec_mode_t mode, const pno_pfx_t *pfx) {
    if (mode == PNO_DEC_MODE_64) {
        if (pfx->rex & PNO_REX_W)
            return 64;
        return pfx->opsz ? 16 : 32;
    }
    if (mode == PNO_DEC_MODE_32)
        return pfx->opsz ? 16 : 32;
    return pfx->opsz ? 32 : 16;
}

static uint8_t pno_address_width(pno_dec_mode_t mode, const pno_pfx_t *pfx) {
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
static uint64_t pno_imm_normalize(uint64_t value, uint8_t width) {
    if (width == 8)
        return (uint8_t)value;
    if (width == 16)
        return (uint16_t)value;
    if (width == 32)
        return (uint32_t)value;
    return value;
}

static uint64_t pno_wrap_ip(uint64_t ip, pno_dec_mode_t mode) {
    if (mode == PNO_DEC_MODE_16)
        return (uint16_t)ip;
    if (mode == PNO_DEC_MODE_32)
        return (uint32_t)ip;
    return ip;
}

static int pno_modrm_addr16(
    pno_dec_tx_t *tx, uint8_t mod, uint8_t rm, pno_mem_t *mem) {
    int rc;

    switch (rm) {
    case 0:
        mem->base = PNO_REG_RBX;
        mem->index = PNO_REG_RSI;
        break;
    case 1:
        mem->base = PNO_REG_RBX;
        mem->index = PNO_REG_RDI;
        break;
    case 2:
        mem->base = PNO_REG_RBP;
        mem->index = PNO_REG_RSI;
        break;
    case 3:
        mem->base = PNO_REG_RBP;
        mem->index = PNO_REG_RDI;
        break;
    case 4:
        mem->base = PNO_REG_RSI;
        break;
    case 5:
        mem->base = PNO_REG_RDI;
        break;
    case 6:
        if (mod == 0) {
            uint16_t disp;

            rc = pno_tx_read_u16(tx, &disp);
            if (rc)
                return rc;
            mem->disp = disp;
            return 0;
        }
        mem->base = PNO_REG_RBP;
        break;
    case 7:
        mem->base = PNO_REG_RBX;
        break;
    }

    if (mod == 1) {
        int8_t disp;

        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    } else if (mod == 2) {
        int16_t disp;

        rc = pno_tx_read_i16(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    }
    return 0;
}

static int pno_modrm_addr32_64(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t addr_width, pno_mem_t *mem) {
    int disp32 = 0;
    int rc;

    if (rm == 4) {
        uint8_t sib, idx, base;

        rc = pno_tx_read_u8(tx, &sib);
        if (rc)
            return rc;

        mem->scale = (uint8_t)(1u << (sib >> 6));
        idx = (uint8_t)((sib >> 3) & 7);
        base = (uint8_t)(sib & 7);
        if (idx != 4 || (pfx->rex & PNO_REX_X))
            mem->index = pno_gpr(pfx->rex & PNO_REX_X, idx);
        if (base == 5 && mod == 0)
            disp32 = 1;
        else
            mem->base = pno_gpr(pfx->rex & PNO_REX_B, base);
    } else if (rm == 5 && mod == 0) {
        /*
         * In 64-bit mode, mod=00 rm=101 is always IP-relative: RIP with the
         * default 64-bit address size, EIP when the 67 prefix selects 32-bit
         * addressing. In 32-bit mode it is an absolute disp32.
         */
        if (mode == PNO_DEC_MODE_64)
            mem->base = addr_width == 64 ? PNO_REG_RIP : PNO_REG_EIP;
        disp32 = 1;
    } else {
        mem->base = pno_gpr(pfx->rex & PNO_REX_B, rm);
    }

    if (mod == 1) {
        int8_t disp;

        rc = pno_tx_read_i8(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    } else if (mod == 2 || disp32) {
        int32_t disp;

        rc = pno_tx_read_i32(tx, &disp);
        if (rc)
            return rc;
        mem->disp = disp;
    }
    return 0;
}

/* Resolve the r/m operand separately from the opcode's data width. */
static int pno_modrm_rm(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, pno_dec_mode_t mode, uint8_t mod, uint8_t rm,
    uint8_t reg_width, uint8_t addr_width, pno_opd_t *opd) {
    pno_mem_t *mem;
    int rc;

    if (mod == 3) {
        opd->kind = PNO_OPD_REG;
        opd->value.reg = reg_width == 8 ? pno_reg8(pfx, rm, pfx->rex & PNO_REX_B)
                                        : pno_gpr(pfx->rex & PNO_REX_B, rm);
        return 0;
    }

    opd->kind = PNO_OPD_MEM;
    mem = &opd->value.mem;
    mem->base = PNO_REG_NONE;
    mem->index = PNO_REG_NONE;
    mem->segment = pfx->seg;
    mem->addr_width = addr_width;
    mem->scale = 1;
    mem->disp = 0;

    if (addr_width == 16)
        rc = pno_modrm_addr16(tx, mod, rm, mem);
    else
        rc = pno_modrm_addr32_64(tx, pfx, mode, mod, rm, addr_width, mem);
    return rc;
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

static int pno_decode_internal(
    pno_dec_tx_t *tx, uint64_t start_ip, pno_dec_mode_t mode, pno_ins_t *out) {
    const pno_opcode_entry_t *entry;
    pno_pfx_t pfx = { 0 };
    pno_form_t form16;
    uint8_t opcode;
    uint8_t op_width;
    uint8_t addr_width;
    unsigned i;
    int rc;

    pfx.seg = PNO_REG_NONE;
    rc = pno_collect_pfx(tx, &pfx, &opcode, mode);
    if (rc)
        return rc;

    entry = &pno_map_onebyte[opcode];
    if (entry->kind == PNO_ENC_NONE)
        return PNO_DEC_UNSUPPORTED;
    if (pfx.rep && opcode != PNO_OPCODE_ESCAPE_0F)
        return PNO_DEC_UNSUPPORTED;

    op_width = pno_operand_width(mode, &pfx);
    addr_width = pno_address_width(mode, &pfx);
    form16 = op_width == 16 ? pno_map_onebyte_16[opcode] : PNO_FORM_INVALID;
    out->lock = pfx.lock;

    switch (entry->kind) {
    case PNO_ENC_FIXED:
        if (opcode == PNO_OPCODE_NOP && (pfx.rex & PNO_REX_B)) {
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
        out->cc = (pno_cc_t)(opcode - PNO_OPCODE_JCC_REL8_BASE);
        rc = pno_decode_rel(tx, start_ip, entry->form, entry->kind, 8, mode, out);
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
        if (pfx.rep && entry2->kind != PNO_ENC_ENDBR
            && !(pfx.rep == 2 && (opcode2 == PNO_OPCODE_BSF || opcode2 == PNO_OPCODE_BSR)))
            return PNO_DEC_UNSUPPORTED;

        switch (entry2->kind) {
        case PNO_ENC_JCC_REL32: {
            uint8_t rel_width = mode == PNO_DEC_MODE_64 ? 32 : op_width;
            pno_form_t form = rel_width == 16 ? PNO_FORM_JCC_REL16 : entry2->form;
            out->cc = (pno_cc_t)(opcode2 - PNO_OPCODE_JCC_REL32_BASE);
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
                out->cc = (pno_cc_t)(opcode2 - PNO_OPCODE_SETCC_BASE);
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
                    out->cc = (pno_cc_t)(opcode2 - PNO_OPCODE_CMOVCC_BASE);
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
        case PNO_ENC_SYSTEM:
            if ((opcode2 == PNO_OPCODE_SYSCALL && mode != PNO_DEC_MODE_64)
                || ((opcode2 == PNO_OPCODE_SYSENTER || opcode2 == PNO_OPCODE_SYSEXIT) && mode == PNO_DEC_MODE_64))
                return PNO_DEC_UNSUPPORTED;
            out->form = entry2->form;
            break;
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

        out->opd[0] = rmopd;
        out->opd[1].kind = PNO_OPD_IMM;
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

    out->ip = start_ip;
    out->code_size = mode;
    out->len = (uint8_t)(tx->cur - tx->start);
    for (i = 0; i < 4; i++) {
        pno_mem_t *mem;

        if (out->opd[i].kind != PNO_OPD_MEM)
            continue;
        mem = &out->opd[i].value.mem;
        if (mem->base == PNO_REG_RIP) {
            mem->disp = (int64_t)(start_ip + out->len + (uint64_t)mem->disp);
        } else if (mem->base == PNO_REG_EIP) {
            /* 32-bit effective address: EIP + disp32, truncated to 32 bits. */
            mem->disp = (int64_t)(uint32_t)(start_ip + out->len + (uint64_t)mem->disp);
        }
    }
    return (int)out->len;
}

int pno_dec_decode(pno_dec_t *d, pno_ins_t *out) {
    pno_dec_tx_t tx;
    pno_ins_t tmp;
    int rc;
    uint64_t start_ip;

    if (!d || !out)
        return PNO_DEC_ERROR;
    if (!d->p || !d->end || d->p == d->end)
        return PNO_DEC_END;
    if (d->mode != PNO_DEC_MODE_16 && d->mode != PNO_DEC_MODE_32
        && d->mode != PNO_DEC_MODE_64)
        return PNO_DEC_UNSUPPORTED;
    start_ip = pno_wrap_ip(d->ip, d->mode);

    tx.cur = d->p;
    tx.start = d->p;
    tx.end = d->end;
    tmp = (pno_ins_t){ .cc = PNO_CC_NONE, .code_size = PNO_DEC_MODE_64 };

    rc = pno_decode_internal(&tx, start_ip, d->mode, &tmp);
    if (rc <= 0)
        return rc;

    *out = tmp;
    d->p = tx.cur;
    d->ip = pno_wrap_ip(start_ip + (uint64_t)rc, d->mode);
    return rc;
}
