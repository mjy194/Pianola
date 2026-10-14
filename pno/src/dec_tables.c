#include "dec_internal.h"

/*
 * These tables are generated from the private .def specifications below.
 * The specifications are the single source of truth for form and opcode
 * rows; neither representation is part of the public API.
 */
#define PNO_FORM_ROW(name, oper, bits, nops, role0, role1, role2, role3) \
    [PNO_FORM_##name] = {                                                \
        .op = (oper),                                                    \
        .width = (bits),                                                 \
        .op_count = (nops),                                              \
        .role = { (role0), (role1), (role2), (role3) },                  \
    },
static const pno_form_desc_t pno_forms[PNO_FORM_COUNT] = {
#include "dec_forms.def"
};
#undef PNO_FORM_ROW

const pno_form_desc_t *pno_form_info(pno_form_t form) {
    if (form >= PNO_FORM_COUNT)
        return NULL;

    return &pno_forms[form];
}

#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_GRP1_IMM8S16_ROW(digit, form)
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind) [opcode] = { (form), (form_w), (kind) },
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_opcode_entry_t pno_map_onebyte[PNO_MAP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind) [opcode] = { (form), (form_w), (kind) },
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)                                              \
    [PNO_OPCODE_JCC_REL32_BASE + (cc)] = { PNO_FORM_JCC_REL32, PNO_FORM_JCC_REL32, \
        PNO_ENC_JCC_REL32 },
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_opcode_entry_t pno_map_twobyte[PNO_MAP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind)
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form) [digit] = { (form), (form), PNO_ENC_GRP1_IMM8 },
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_opcode_entry_t pno_grp1_imm8[PNO_GRP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w) [digit] = { (form), (form_w), PNO_ENC_GRP1_IMM32 },
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_opcode_entry_t pno_grp1_imm32[PNO_GRP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w) [digit] = { (form), (form_w), PNO_ENC_GRP1_IMM8S },
const pno_opcode_entry_t pno_grp1_imm8s[PNO_GRP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#undef PNO_MAP_ONEBYTE_FORM16
#define PNO_MAP_ONEBYTE_FORM16(opcode, form) [opcode] = (form),
#undef PNO_GRP1_IMM16_ROW
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_form_t pno_map_onebyte_16[PNO_MAP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#undef PNO_MAP_ONEBYTE_FORM16
#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#undef PNO_GRP1_IMM16_ROW
#define PNO_GRP1_IMM16_ROW(digit, form) [digit] = (form),
#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_form_t pno_grp1_imm16[PNO_GRP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW
#undef PNO_MAP_ONEBYTE_FORM16
#undef PNO_GRP1_IMM16_ROW
#undef PNO_GRP1_IMM8S16_ROW
#define PNO_GRP1_IMM8S16_ROW(digit, form) [digit] = (form),
#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
const pno_form_t pno_grp1_imm8s16[PNO_GRP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW
#undef PNO_MAP_ONEBYTE_FORM16
#undef PNO_GRP1_IMM16_ROW
#undef PNO_GRP1_IMM8S16_ROW
