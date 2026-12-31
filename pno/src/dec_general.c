#include <stdbool.h>
#include "dec_internal.h"
#include "dec_read.h"
#include "dec_prefix.h"
#include "dec_mem.h"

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
    out->opd_kind[0] = PNO_OPD_REL;
    out->imm = pno_wrap_ip(start_ip + out->len + (uint64_t)disp, mode);
    return (int)out->len;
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

/* Complete this small form outside the large slow-integer switch. */
static __attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_reg_imm8(
    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,
    pno_dec_mode_t mode, uint8_t opcode, pno_ins_t *out) {
    uint8_t imm;
    int rc = pno_tx_read_u8(tx, &imm);
    if (rc)
        return rc;
    if (__builtin_expect(pfx->lock, 0))
        return PNO_DEC_INVALID;
    out->form = PNO_FORM_MOV_R8_IMM8;
    out->opd_kind[0] = PNO_OPD_REG;
    out->reg[0] = pno_reg8(pfx, opcode & 7, pfx->rex & PNO_REX_B);
    out->opd_kind[1] = PNO_OPD_IMM;
    out->imm = imm;
    pno_finish_ins(tx, pfx, PNO_CC_NONE, start_ip, mode, out);
    return (int)out->len;
}

__attribute__((noinline)) int pno_decode_general(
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
        && opcode != PNO_OPCODE_RET && opcode != PNO_OPCODE_RET_IMM16
        && entry->kind != PNO_ENC_REL8 && entry->kind != PNO_ENC_REL32
        && entry->kind != PNO_ENC_JCC_REL8 && entry->kind != PNO_ENC_JCXZ)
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
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = pno_gpr(pfx.rex & PNO_REX_B, 0);
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = PNO_REG_RAX;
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
        if (pfx.lock)
            return PNO_DEC_INVALID;
        break;
    }

    case PNO_ENC_IMM16: {
        uint16_t value;

        rc = pno_tx_read_u16(tx, &value);
        if (rc)
            return rc;
        out->form = entry->form;
        out->opd_kind[0] = PNO_OPD_IMM;
        out->imm = value;
        break;
    }

    case PNO_ENC_IMM8_ACC: {
        uint8_t value;

        rc = pno_tx_read_u8(tx, &value);
        if (rc)
            return rc;
        out->form = entry->form;
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = PNO_REG_AL;
        out->opd_kind[1] = PNO_OPD_IMM;
        out->imm = value;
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
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = PNO_REG_RAX;
        out->opd_kind[1] = PNO_OPD_IMM;
        out->imm = value;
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
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(
            pfx.rex & PNO_REX_B, (uint8_t)(opcode - PNO_OPCODE_MOV_R32_IMM32_BASE));
        out->opd_kind[1] = PNO_OPD_IMM;
        out->imm = imm;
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
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(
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
        out->opd_kind[0] = PNO_OPD_IMM;
        out->imm = pno_imm_normalize((uint64_t)value, stack_width);
        break;
    }

    case PNO_ENC_XCHG_ACC: {
        uint8_t width = op_width;
        uint8_t index = (uint8_t)(opcode - PNO_OPCODE_XCHG_ACC_BASE);

        out->form = width == 16 ? PNO_FORM_XCHG_RAX_R16
                  : (width == 64 ? PNO_FORM_XCHG_RAX_R64 : PNO_FORM_XCHG_RAX_R32);
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(pfx.rex & PNO_REX_B, index);
        out->opd_kind[1] = PNO_OPD_REG;
        out->reg[1] = PNO_REG_RAX;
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
        if (pfx.lock)
            return PNO_DEC_INVALID;
        break;

    case PNO_ENC_JCXZ: {
        pno_form_t form = addr_width == 16 ? PNO_FORM_JCXZ_REL8
                         : (addr_width == 32 ? PNO_FORM_JECXZ_REL8 : PNO_FORM_JRCXZ_REL8);
        /* rel8 itself is unaffected by 66/67; the target wraps like any branch. */
        rc = pno_decode_rel(tx, start_ip, form, PNO_ENC_JCC_REL8, 8, mode, out);
        if (rc <= 0)
            return rc;
        if (pfx.lock)
            return PNO_DEC_INVALID;
        break;
    }

    case PNO_ENC_MOVBE: {
        uint8_t modrm, mod, reg, rm;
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
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width,
                             out, to_register ? 1u : 0u);
        if (rc)
            return rc;
        if (to_register)
            form = op_width == 16 ? PNO_FORM_MOVBE_R16_M16
                 : (op_width == 64 ? PNO_FORM_MOVBE_R64_M64 : PNO_FORM_MOVBE_R32_M32);
        else
            form = op_width == 16 ? PNO_FORM_MOVBE_M16_R16
                 : (op_width == 64 ? PNO_FORM_MOVBE_M64_R64 : PNO_FORM_MOVBE_M32_R32);
        out->form = form;
        out->opd_kind[to_register ? 0 : 1] = PNO_OPD_REG;
        out->reg[to_register ? 0 : 1] = pno_gpr(pfx.rex & PNO_REX_R, reg);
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
            && entry2->kind != PNO_ENC_JCC_REL32
            && entry2->kind != PNO_ENC_GRP9
            && opcode2 != PNO_OPCODE_CPUID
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
            if (pfx.lock)
                return PNO_DEC_INVALID;
            break;
        }
        case PNO_ENC_NOP_RM: {
            uint8_t modrm, mod, digit, rm;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            digit = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (digit != 0)
                return PNO_DEC_UNSUPPORTED;
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 0);
            if (rc)
                return rc;
            out->form = op_width == 16 ? PNO_FORM_NOP_RM16
                                        : (op_width == 64 ? entry2->form_w : entry2->form);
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
            pno_form_t form;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);

            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, src_width, addr_width, out, 1);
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
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_BITSCAN: {
            uint8_t modrm, mod, reg, rm;
            pno_form_t form;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 1);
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
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_IMUL_R_RM:
        case PNO_ENC_CMPXCHG:
        case PNO_ENC_CMOVCC:
        case PNO_ENC_SETCC: {
            uint8_t modrm, mod, reg, rm;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (entry2->kind == PNO_ENC_SETCC) {
                rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, 8, addr_width, out, 0);
                if (rc)
                    return rc;
                out->form = PNO_FORM_SETCC_RM8;
                cc = (pno_cc_t)(opcode2 - PNO_OPCODE_SETCC_BASE);
            } else {
                uint8_t rm_width = (entry2->kind == PNO_ENC_CMPXCHG && opcode2 == PNO_OPCODE_CMPXCHG_RM8_R8)
                    ? 8 : op_width;
                unsigned rm_idx = entry2->kind == PNO_ENC_CMPXCHG ? 0u : 1u;

                rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, rm_idx);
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
                    out->opd_kind[1] = PNO_OPD_REG;
                    out->reg[1] = rm_width == 8
                        ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                        : pno_gpr(pfx.rex & PNO_REX_R, reg);
                } else {
                    out->opd_kind[0] = PNO_OPD_REG;
                    out->reg[0] = pno_gpr(pfx.rex & PNO_REX_R, reg);
                }
            }
            break;
        }
        case PNO_ENC_BIT_R_RM: {
            uint8_t modrm, mod, reg, rm;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 0);
            if (rc)
                return rc;
            out->form = pno_bit_register_form(opcode2 == PNO_OPCODE_BT_R_RM ? 0
                        : (opcode2 == PNO_OPCODE_BTS_R_RM ? 1
                           : (opcode2 == PNO_OPCODE_BTR_R_RM ? 2 : 3)), op_width);
            if (out->form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_BIT_RM_IMM8: {
            static const uint8_t operation[8] = { 0xff, 0xff, 0xff, 0xff, 0, 1, 2, 3 };
            uint8_t modrm, digit, rm, imm;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            digit = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (operation[digit] == 0xff)
                return PNO_DEC_UNSUPPORTED;
            rc = pno_modrm_rm_to(tx, &pfx, mode, (uint8_t)(modrm >> 6), rm, op_width, addr_width, out, 0);
            if (rc)
                return rc;
            rc = pno_tx_read_u8(tx, &imm);
            if (rc)
                return rc;
            out->form = pno_bit_immediate_form(operation[digit], op_width);
            if (out->form == PNO_FORM_INVALID)
                return PNO_DEC_UNSUPPORTED;
            out->opd_kind[1] = PNO_OPD_IMM;
            out->imm = imm;
            break;
        }
        case PNO_ENC_DOUBLE_SHIFT_CL:
        case PNO_ENC_DOUBLE_SHIFT_IMM8: {
            uint8_t modrm, mod, reg, rm;
            pno_form_t form;
            uint8_t count;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 0);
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
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = pno_gpr(pfx.rex & PNO_REX_R, reg);
            if (entry2->kind == PNO_ENC_DOUBLE_SHIFT_CL) {
                out->opd_kind[2] = PNO_OPD_REG;
                out->reg[2] = PNO_REG_CL;
            } else {
                out->opd_kind[2] = PNO_OPD_IMM;
                out->imm = count;
            }
            break;
        }
        case PNO_ENC_XADD: {
            uint8_t modrm, mod, reg, rm;
            uint8_t width = opcode2 == PNO_OPCODE_XADD_RM8_R8 ? 8 : op_width;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            reg = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, width, addr_width, out, 0);
            if (rc)
                return rc;
            out->form = width == 8 ? PNO_FORM_XADD_RM8_R8
                      : (width == 16 ? PNO_FORM_XADD_RM16_R16
                         : (width == 64 ? PNO_FORM_XADD_RM64_R64 : PNO_FORM_XADD_RM32_R32));
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = width == 8 ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                                     : pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_MAP_0F38: {
            uint8_t opcode3, modrm, mod, reg, rm;
            const pno_opcode_entry_t *entry3;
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
            to_register = opcode3 == PNO_OPCODE_MOVBE_R_M;
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width,
                                 out, to_register ? 1u : 0u);
            if (rc)
                return rc;
            if (to_register)
                form = op_width == 16 ? PNO_FORM_MOVBE_R16_M16
                     : (op_width == 64 ? PNO_FORM_MOVBE_R64_M64 : PNO_FORM_MOVBE_R32_M32);
            else
                form = op_width == 16 ? PNO_FORM_MOVBE_M16_R16
                     : (op_width == 64 ? PNO_FORM_MOVBE_M64_R64 : PNO_FORM_MOVBE_M32_R32);
            out->form = form;
            out->opd_kind[to_register ? 0 : 1] = PNO_OPD_REG;
            out->reg[to_register ? 0 : 1] = pno_gpr(pfx.rex & PNO_REX_R, reg);
            break;
        }
        case PNO_ENC_SYSTEM:
            if (opcode2 == PNO_OPCODE_SYSCALL && mode != PNO_DEC_MODE_64)
                return PNO_DEC_UNSUPPORTED;
            out->form = opcode2 == PNO_OPCODE_SYSEXIT && mode == PNO_DEC_MODE_64
                && (pfx.rex & PNO_REX_W) ? PNO_FORM_SYSEXIT64 : entry2->form;
            break;
        case PNO_ENC_GRP9: {
            uint8_t modrm, mod, digit, rm;

            rc = pno_tx_read_u8(tx, &modrm);
            if (rc)
                return rc;
            mod = (uint8_t)(modrm >> 6);
            digit = (uint8_t)((modrm >> 3) & 7);
            rm = (uint8_t)(modrm & 7);
            if (mod != 3 || (digit != 6 && digit != 7))
                return PNO_DEC_UNSUPPORTED;
            if (pfx.rep == 1)
                return PNO_DEC_INVALID;
            if (pfx.rep == 2)
                return PNO_DEC_UNSUPPORTED;
            if (pfx.lock)
                return PNO_DEC_INVALID;
            if (digit == 6)
                out->form = op_width == 16 ? PNO_FORM_RDRAND_R16
                          : (op_width == 64 ? PNO_FORM_RDRAND_R64 : PNO_FORM_RDRAND_R32);
            else
                out->form = op_width == 16 ? PNO_FORM_RDSEED_R16
                          : (op_width == 64 ? PNO_FORM_RDSEED_R64 : PNO_FORM_RDSEED_R32);
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = pno_gpr(pfx.rex & PNO_REX_B, rm);
            break;
        }
        case PNO_ENC_VEX:
            return PNO_DEC_UNSUPPORTED;
        case PNO_ENC_BSWAP: {
            uint8_t reg = (uint8_t)(opcode2 - PNO_OPCODE_BSWAP_BASE);

            out->form = op_width == 16 ? PNO_FORM_BSWAP_R16
                      : (op_width == 64 ? PNO_FORM_BSWAP_R64 : PNO_FORM_BSWAP_R32);
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = pno_gpr(pfx.rex & PNO_REX_B, reg);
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
        unsigned rm_idx = (entry->kind == PNO_ENC_RM_R || entry->kind == PNO_ENC_RM8_R8) ? 0u : 1u;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        if (entry->kind == PNO_ENC_LEA && mod == 3)
            return PNO_DEC_INVALID;

        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, reg_width, addr_width, out, rm_idx);
        if (rc)
            return rc;

        switch (entry->kind) {
        case PNO_ENC_RM_R:
        case PNO_ENC_RM8_R8:
            out->form = entry->kind == PNO_ENC_RM_R
                ? pno_select_width_form(entry, form16, op_width) : entry->form;
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = entry->kind == PNO_ENC_RM_R
                ? pno_gpr(pfx.rex & PNO_REX_R, reg)
                : pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R);
            break;
        case PNO_ENC_R_RM:
        case PNO_ENC_R8_RM8:
        case PNO_ENC_LEA:
            out->form = entry->kind == PNO_ENC_R8_RM8 ? entry->form
                : pno_select_width_form(entry, form16, op_width);
            out->opd_kind[0] = PNO_OPD_REG;
            out->reg[0] = entry->kind == PNO_ENC_R8_RM8
                ? pno_reg8(&pfx, reg, pfx.rex & PNO_REX_R)
                : pno_gpr(pfx.rex & PNO_REX_R, reg);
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
        pno_form_t form;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, 0);
        if (rc)
            return rc;
        form = pno_group2_form(digit, count_kind, rm_width);
        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;

        out->form = form;
        if (count_kind == 0) {
            out->opd_kind[1] = PNO_OPD_IMM;
            out->imm = 1;
        } else if (count_kind == 1) {
            out->opd_kind[1] = PNO_OPD_REG;
            out->reg[1] = PNO_REG_CL;
        } else {
            uint8_t count;

            rc = pno_tx_read_u8(tx, &count);
            if (rc)
                return rc;
            out->opd_kind[1] = PNO_OPD_IMM;
            out->imm = count;
        }
        break;
    }

    case PNO_ENC_IMUL_R_RM_IMM32:
    case PNO_ENC_IMUL_R_RM_IMM8: {
        uint8_t modrm, mod, reg, rm;
        pno_form_t form;
        uint64_t imm;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 1);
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
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(pfx.rex & PNO_REX_R, reg);
        out->opd_kind[2] = PNO_OPD_IMM;
        out->imm = imm;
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
        uint8_t rm_width;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if ((entry->kind == PNO_ENC_MOV_RM_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM32)
            && digit != 0) {
            if (digit == 7 && mod == 3 && rm == 0 && !pfx.lock) {
                if (entry->kind == PNO_ENC_MOV_RM_IMM8) {
                    uint8_t value;

                    rc = pno_tx_read_u8(tx, &value);
                    if (rc)
                        return rc;
                    out->form = PNO_FORM_XABORT_IMM8;
                    out->opd_kind[0] = PNO_OPD_IMM;
                    out->imm = value;
                } else {
                    uint8_t rel_width = op_width == 16 ? 16 : 32;
                    pno_form_t xform = rel_width == 16
                        ? PNO_FORM_XBEGIN_REL16 : PNO_FORM_XBEGIN_REL32;

                    rc = pno_decode_rel(tx, start_ip, xform, entry->kind,
                                        rel_width, mode, out);
                    if (rc <= 0)
                        return rc;
                }
                break;
            }
            return PNO_DEC_INVALID;
        }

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
            break;
        }

        rm_width = entry->kind == PNO_ENC_GRP1_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM8
            ? 8 : op_width;
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, 0);
        if (rc)
            return rc;

        if (entry->kind == PNO_ENC_GRP1_IMM8 || entry->kind == PNO_ENC_MOV_RM_IMM8) {
            uint8_t value;

            rc = pno_tx_read_u8(tx, &value);
            if (rc)
                return rc;
            form = g ? g->form : entry->form;
            out->imm = value;
        } else if (entry->kind == PNO_ENC_GRP1_IMM8S) {
            int8_t value;

            rc = pno_tx_read_i8(tx, &value);
            if (rc)
                return rc;
            form = pno_select_width_form(g, group_form16, op_width);
            out->imm = pno_imm_normalize((uint64_t)(int64_t)value, op_width);
        } else if (op_width == 16) {
            uint16_t value;

            rc = pno_tx_read_u16(tx, &value);
            if (rc)
                return rc;
            form = entry->kind == PNO_ENC_GRP1_IMM32
                ? pno_select_width_form(g, group_form16, op_width) : form16;
            out->imm = value;
        } else {
            uint32_t value;

            rc = pno_tx_read_u32(tx, &value);
            if (rc)
                return rc;
            form = entry->kind == PNO_ENC_GRP1_IMM32 || entry->kind == PNO_ENC_MOV_RM_IMM32
                ? pno_select_width_form(g ? g : entry, PNO_FORM_INVALID, op_width)
                : pno_select_width_form(g, group_form16, op_width);
            out->imm = op_width == 64 ? (uint64_t)(int64_t)(int32_t)value : value;
        }
        out->opd_kind[1] = PNO_OPD_IMM;
        if (form == PNO_FORM_INVALID)
            return PNO_DEC_UNSUPPORTED;
        out->form = form;
        break;
    }

    case PNO_ENC_TEST_RM_IMM8: {
        uint8_t modrm, mod, digit, rm;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, 8, addr_width, out, 0);
        if (rc)
            return rc;
        if (digit <= 1) {
            uint8_t value;

            rc = pno_tx_read_u8(tx, &value);
            if (rc)
                return rc;
            out->form = entry->form;
            out->opd_kind[1] = PNO_OPD_IMM;
            out->imm = value;
        } else {
            out->form = pno_group3_form(digit, 8);
        }
        break;
    }

    case PNO_ENC_TEST_RM_IMM: {
        uint8_t modrm, mod, digit, rm;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 0);
        if (rc)
            return rc;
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
            out->opd_kind[1] = PNO_OPD_IMM;
            out->imm = imm;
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
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, 1);
        if (rc)
            return rc;

        out->form = (pfx.rex & PNO_REX_W) ? PNO_FORM_MOVSXD_R64_RM32
                   : (pfx.opsz ? PNO_FORM_MOVSXD_R16_RM16 : PNO_FORM_MOVSXD_R32_RM32);
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(pfx.rex & PNO_REX_R, reg);
        break;
    }

    case PNO_ENC_GRP4: {
        uint8_t modrm, mod, digit, rm;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if (digit > 1)
            return PNO_DEC_UNSUPPORTED;

        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, 8, addr_width, out, 0);
        if (rc)
            return rc;

        out->form = (digit == 0) ? PNO_FORM_INC_RM8 : PNO_FORM_DEC_RM8;
        break;
    }

    case PNO_ENC_GRP5: {
        uint8_t modrm, mod, digit, rm;
        uint8_t rm_width;

        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        digit = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);

        if (digit == 0 || digit == 1) {
            /* INC rm, DEC rm */
            rm_width = op_width;
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, 0);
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
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, rm_width, addr_width, out, 0);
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
            rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, stack_width, addr_width, out, 0);
            if (rc)
                return rc;
            out->form = (stack_width == 16) ? PNO_FORM_PUSH_RM16
                      : ((stack_width == 64) ? PNO_FORM_PUSH_RM64 : PNO_FORM_PUSH_RM32);
        } else {
            return (digit == 7) ? PNO_DEC_INVALID : PNO_DEC_UNSUPPORTED;
        }
        break;
    }

    case PNO_ENC_INC_DEC_REG:
        if (mode == PNO_DEC_MODE_64 || pfx.lock)
            return PNO_DEC_INVALID;
        out->form = op_width == 16 ? form16 : entry->form;
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(0, (uint8_t)(opcode & 7));
        break;

    case PNO_ENC_LOAD_FAR_PTR: {
        uint8_t modrm, mod, reg, rm;

        if (mode == PNO_DEC_MODE_64)
            return PNO_DEC_INVALID;
        rc = pno_tx_read_u8(tx, &modrm);
        if (rc)
            return rc;
        mod = (uint8_t)(modrm >> 6);
        reg = (uint8_t)((modrm >> 3) & 7);
        rm = (uint8_t)(modrm & 7);
        if (mod == 3)
            return PNO_DEC_INVALID;
        rc = pno_modrm_rm_to(tx, &pfx, mode, mod, rm, op_width, addr_width, out, 1);
        if (rc)
            return rc;
        if (pfx.lock)
            return PNO_DEC_INVALID;
        out->form = op_width == 16 ? form16 : entry->form;
        out->opd_kind[0] = PNO_OPD_REG;
        out->reg[0] = pno_gpr(0, reg);
        break;
    }

    case PNO_ENC_NONE:
    default:
        return PNO_DEC_INVALID;
    }

    if (__builtin_expect(pfx.lock, 0)) {
        if (!pno_form_lockable[out->form] || out->opd_kind[0] != PNO_OPD_MEM)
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
        pno_reg_t b = out->mem_base;
        if (b == PNO_REG_RIP || b == PNO_REG_EIP)
            out->mem_disp = pno_ip_rel_disp(start_ip, len, out->mem_disp, b);
    }
    for (unsigned i = n; i < 4; i++)
        out->opd_kind[i] = PNO_OPD_NONE;

    out->lock = pfx->lock;
    out->cc = cc;
    out->ip = start_ip;
    out->code_size = mode;
    out->len = len;
}

/* Full decode or lightweight probe after a leading F2. The scalar double
 * move, add and multiply emitters finish every fallible read before writing
 * their output. */
static inline __attribute__((always_inline)) int pno_f2_sd64_core(
    pno_dec_tx_t *tx, uint64_t ip, void *dst_ptr, const bool is_probe) {
    const uint8_t *p = tx->start + 1;
    pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rep = 1 };
    if (p < tx->end && *p >= PNO_PFX_REX_FIRST && *p <= PNO_PFX_REX_LAST)
        pfx.rex = *p++;
    if ((size_t)(tx->end - p) < 2 || p[0] != PNO_OPCODE_ESCAPE_0F)
        return 0;
    uint8_t opcode = p[1];
    tx->cur = p + 2;
    if ((opcode & 0xfeu) == 0x10 || opcode == 0x58 || opcode == 0x59) {
        if (is_probe)
            return pno_probe_vec(tx, PNO_DEC_MODE_64, &pfx, PNO_VEC_FAM_LEGACY,
                                 PNO_VEC_MAP_0F, 3, (pfx.rex & PNO_REX_W) != 0,
                                 opcode, ip, (pno_view_t *)dst_ptr);
        return pno_decode_vec(tx, PNO_DEC_MODE_64, &pfx, PNO_VEC_FAM_LEGACY,
                              PNO_VEC_MAP_0F, 3, (pfx.rex & PNO_REX_W) != 0,
                              opcode, ip, (pno_ins_t *)dst_ptr);
    }

    /* Other mandatory-F2 vector forms reuse the prefix, with staging.
     * A scalar sibling or unknown row still goes through general decode. */
    if (is_probe) {
        pno_view_t staged;
        int rc = pno_vec_try_legacy_0f_probe(tx, PNO_DEC_MODE_64, &pfx, opcode, ip, &staged);
        if (rc > 0)
            *(pno_view_t *)dst_ptr = staged;
        else if (rc == 0)
            tx->cur = tx->start;
        return rc;
    } else {
        pno_ins_t staged;
        int rc = pno_vec_try_legacy_0f(tx, PNO_DEC_MODE_64, &pfx, opcode, ip, &staged);
        if (rc > 0)
            *(pno_ins_t *)dst_ptr = staged;
        else if (rc == 0)
            tx->cur = tx->start;
        return rc;
    }
}

__attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_f2_sd64(
    pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out) {
    return pno_f2_sd64_core(tx, ip, out, false);
}

__attribute__((noinline, section(".pno_probe_ext"))) int pno_probe_f2_sd64(
    pno_dec_tx_t *tx, uint64_t ip, pno_view_t *out) {
    return pno_f2_sd64_core(tx, ip, out, true);
}

/* Canonical F3 [REX] 0F reuses the existing vector selector, except MOVSS:
 * its two forms need only addressing, followed by whole result block stores.
 * All forms retain the caller's transaction buffer and shared error ordering. */
static inline __attribute__((always_inline)) int pno_f3_0f64_core(
    pno_dec_tx_t *tx, uint64_t ip, void *dst_ptr, uint8_t rex, uint8_t opcode,
    const bool is_probe) {
    if ((opcode & 0xfeu) != 0x10) {
        /* Reuse the canonical prefix for other vector forms. Scalar and
         * unrecognized opcodes decline to the caller's general fallback. */
        pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rep = 2, .rex = rex };
        if (is_probe)
            return pno_vec_try_legacy_0f_probe(tx, PNO_DEC_MODE_64, &pfx, opcode,
                                               ip, (pno_view_t *)dst_ptr);
        return pno_vec_try_legacy_0f(tx, PNO_DEC_MODE_64, &pfx, opcode,
                                     ip, (pno_ins_t *)dst_ptr);
    }
    uint8_t modrm;
    int rc = pno_tx_read_u8(tx, &modrm);
    if (rc)
        return rc;
    unsigned mod = modrm >> 6;
    if (is_probe) {
        if (mod != 3) {
            rc = pno_probe_skip_mem(tx, (uint8_t)mod, (uint8_t)(modrm & 7), 64);
            if (rc)
                return rc;
        }
        /* No input reads or classified failures remain. */
        uint8_t len = (uint8_t)(tx->cur - tx->start);
        pno_form_t form = (opcode == 0x10)
            ? PNO_FORM_VEC_MOVSS_RV_MV : PNO_FORM_VEC_MOVSS_MV_RV;
        pno_view_t *view = (pno_view_t *)dst_ptr;
        uint64_t header = len | ((uint64_t)PNO_CC_NONE << 8)
            | ((uint64_t)PNO_DEC_MODE_64 << 24) | ((uint64_t)form << 32)
            | ((uint64_t)PNO_MASK_NONE << 48);
        view->ip = ip;
        memcpy((char *)view + 8, &header, sizeof(header));
        pno_set_vec_attrs(view, 128, 0);
        return len;
    }
    pno_ins_t *out = (pno_ins_t *)dst_ptr;
    pno_reg_t reg = (pno_reg_t)(PNO_REG_XMM0 + ((modrm >> 3) & 7)
        + ((rex & PNO_REX_R) ? 8 : 0));
    pno_reg_t rm = (pno_reg_t)(PNO_REG_XMM0 + (modrm & 7)
        + ((rex & PNO_REX_B) ? 8 : 0));
    if (mod != 3) {
        pno_pfx_t pfx = { .seg = PNO_REG_NONE, .rex = rex };
        rc = pno_modrm_mem(tx, &pfx, PNO_DEC_MODE_64, mod, modrm & 7, 64, out);
        if (rc)
            return rc;
        pno_fixup_ip_rel(out, ip, (uint8_t)(tx->cur - tx->start));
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
        uint64_t meta = 128ull | ((uint64_t)PNO_OPD_REG << 24)
            | ((uint64_t)PNO_OPD_REG << 32);
        uint64_t regs = (uint64_t)(load ? reg : rm)
            | ((uint64_t)(load ? rm : reg) << 16);
        pno_sse_write_block(out, 16, meta, regs);
        pno_sse_write_block(out, 32, 0, 0);
    } else {
        if (load) {
            uint64_t meta = 128ull | ((uint64_t)PNO_OPD_REG << 24)
                | ((uint64_t)PNO_OPD_MEM << 32) | ((uint64_t)out->mem_flags << 56);
            pno_sse_write_block(out, 16, meta, reg);
        } else {
            uint64_t meta = 128ull | ((uint64_t)PNO_OPD_MEM << 24)
                | ((uint64_t)PNO_OPD_REG << 32) | ((uint64_t)out->mem_flags << 56);
            pno_sse_write_block(out, 16, meta, (uint64_t)reg << 16);
        }
        out->imm2 = 0;
    }
    out->imm = 0;
    return len;
}

__attribute__((noinline, section(".pno_decode_ext"))) int pno_decode_f3_0f64(
    pno_dec_tx_t *tx, uint64_t ip, pno_ins_t *out, uint8_t rex, uint8_t opcode) {
    return pno_f3_0f64_core(tx, ip, out, rex, opcode, false);
}

__attribute__((noinline, section(".pno_probe_ext"))) int pno_probe_f3_0f64(
    pno_dec_tx_t *tx, uint64_t ip, pno_view_t *out, uint8_t rex, uint8_t opcode) {
    return pno_f3_0f64_core(tx, ip, out, rex, opcode, true);
}

/* Legacy modes have their own register/width state. The public entries route
 * here before creating a 64-bit transaction, allowing a tail call rather than
 * carrying legacy-mode state through every 64-bit encoding family. */
__attribute__((noinline)) int pno_decode_legacy(
    pno_dec_t *PNO_RESTRICT d, pno_ins_t *PNO_RESTRICT out) {
    pno_dec_mode_t mode = d->mode;
    if (__builtin_expect(mode != PNO_DEC_MODE_16 && mode != PNO_DEC_MODE_32, 0))
        return PNO_DEC_UNSUPPORTED;

    pno_dec_tx_t tx = { .cur = d->p, .start = d->p, .end = d->end, .has_mem = 0 };
    uint64_t start_ip = pno_wrap_ip(d->ip, mode);
    pno_ins_t general_ins = { .mask = PNO_MASK_NONE };
    int rc = pno_decode_general(&tx, start_ip, mode, &general_ins);
    if (rc <= 0)
        return rc;

    *out = general_ins;
    d->p = tx.cur;
    d->ip = pno_wrap_ip(start_ip + (uint64_t)rc, mode);
    return rc;
}
