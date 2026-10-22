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
        .isa_ext = PNO_ISA_BASE,                                         \
    },
/* Metadata-only variant: declares the Intel CPUID feature class. */
#define PNO_FORM_ROW_ISA(name, oper, bits, nops, isa, r0, r1, r2, r3)    \
    [PNO_FORM_##name] = {                                                \
        .op = (oper),                                                    \
        .width = (bits),                                                 \
        .op_count = (nops),                                              \
        .role = { (r0), (r1), (r2), (r3) },                              \
        .isa_ext = (isa),                                                \
    },
/* Vector metadata used on the cold vector path; keep source rows declarative. */
#define PNO_VEC_SRC_HAS_MODRM(s) \
    ((s) == PNO_SRC_REG || (s) == PNO_SRC_RM || (s) == PNO_SRC_DISCARD)
#define PNO_VEC_MEM_WIDTH(op) \
    (((op) == PNO_OP_MOVSS || (op) == PNO_OP_VMOVSS) ? 4u : \
     ((op) == PNO_OP_MOVSD || (op) == PNO_OP_VMOVSD) ? 8u : \
     ((op) == PNO_OP_MOVD || (op) == PNO_OP_VMOVD) ? 4u : \
     ((op) == PNO_OP_MOVQ || (op) == PNO_OP_VMOVQ) ? 8u : 0u)
#define PNO_VEC_WIDTH_FIXED(op) \
    ((op) == PNO_OP_COMISD || (op) == PNO_OP_COMISS \
     || (op) == PNO_OP_CVTSI2SD || (op) == PNO_OP_CVTSI2SS \
     || (op) == PNO_OP_CVTSS2SD || (op) == PNO_OP_CVTTSS2SI \
     || (op) == PNO_OP_DIVSD || (op) == PNO_OP_DIVSS \
     || (op) == PNO_OP_MOVD || (op) == PNO_OP_MOVQ \
     || (op) == PNO_OP_MOVSD || (op) == PNO_OP_MOVSS \
     || (op) == PNO_OP_MULSD || (op) == PNO_OP_MULSS \
     || (op) == PNO_OP_SUBSD || (op) == PNO_OP_SUBSS \
     || (op) == PNO_OP_UCOMISD || (op) == PNO_OP_UCOMISS \
     || (op) == PNO_OP_VMOVD || (op) == PNO_OP_VMOVQ \
     || (op) == PNO_OP_VMOVSD || (op) == PNO_OP_VMOVSS)
#define PNO_VEC_BROADCAST_WIDTH(op) \
    (((op) == PNO_OP_VPCMPB || (op) == PNO_OP_VPCMPUB \
      || (op) == PNO_OP_VPCMPEQB || (op) == PNO_OP_VPTESTMB \
      || (op) == PNO_OP_VPTESTNMB) ? 8u : \
     ((op) == PNO_OP_VPCMPEQD || (op) == PNO_OP_VPCMPD \
      || (op) == PNO_OP_VPTESTMD || (op) == PNO_OP_VPTESTNMD) ? 32u : 0u)
/*
 * Vector form rows. src/cls are fixed four-slot arrays so one macro can
 * describe every shape; unused slots are PNO_SRC_NONE/PNO_RC_NONE. The width
 * is left 0: a vector form's operand width (128/256/512) comes from the
 * encoding (VEX.L / EVEX.L'L) and is visible on the decoded instance.
 */
#define PNO_VEC_FORM(name, oper, nops, isa, s0, c0, s1, c1, s2, c2, s3, c3)  \
    [PNO_FORM_VEC_##name] = {                                                \
        .op = (oper),                                                        \
        .width = 0,                                                          \
        .op_count = (nops),                                                  \
        .role = { PNO_ROLE_NONE, PNO_ROLE_NONE, PNO_ROLE_NONE, PNO_ROLE_NONE },\
        .isa_ext = (isa),                                                    \
        .vec_src = { (s0), (s1), (s2), (s3) },                               \
        .vec_cls = { (c0), (c1), (c2), (c3) },                               \
        .vec_flags = (uint8_t)(                                                \
            (PNO_VEC_SRC_HAS_MODRM(s0) || PNO_VEC_SRC_HAS_MODRM(s1) ||         \
             PNO_VEC_SRC_HAS_MODRM(s2) || PNO_VEC_SRC_HAS_MODRM(s3)             \
                ? PNO_VEC_HAS_MODRM : 0u)                                      \
            | (((c0) == PNO_RC_VEC || (c1) == PNO_RC_VEC                         \
                || (c2) == PNO_RC_VEC || (c3) == PNO_RC_VEC)                    \
                ? PNO_VEC_HAS_VEC : 0u)                                        \
            | (PNO_VEC_WIDTH_FIXED(oper) ? PNO_VEC_WIDTH_FIXED128 : 0u)),     \
        .vec_mem_width = (uint8_t)PNO_VEC_MEM_WIDTH(oper),                   \
        .vec_broadcast_width = (uint8_t)PNO_VEC_BROADCAST_WIDTH(oper),        \
    },
const pno_form_desc_t pno_form_descs[PNO_FORM_COUNT] = {
#include "dec_forms.def"
#include "vec_forms.def"
};
#undef PNO_VEC_FORM
#undef PNO_FORM_ROW
#undef PNO_VEC_WIDTH_FIXED
#undef PNO_VEC_BROADCAST_WIDTH
#undef PNO_VEC_MEM_WIDTH
#undef PNO_VEC_SRC_HAS_MODRM

/* SIMD dispatch tables, generated from vec_keyid.def / vec_tab.def. */
/*
 * Operand count per form, in one flat byte array. The commit path runs once
 * per instruction and only needs the count, so a direct load beats chasing
 * pno_form_info() (bounds check + 24-byte descriptor stride).
 */
const uint8_t pno_form_nops[PNO_FORM_COUNT] = {
#undef PNO_FORM_ROW_ISA
#define PNO_FORM_ROW(name, oper, bits, nops, r0, r1, r2, r3) [PNO_FORM_##name] = (uint8_t)(nops),
#define PNO_FORM_ROW_ISA(name, oper, bits, nops, isa, r0, r1, r2, r3) [PNO_FORM_##name] = (uint8_t)(nops),
#include "dec_forms.def"
#undef PNO_FORM_ROW
#undef PNO_FORM_ROW_ISA
#define PNO_VEC_FORM(name, oper, nops, isa, s0, c0, s1, c1, s2, c2, s3, c3) \
    [PNO_FORM_VEC_##name] = (uint8_t)(nops),
#include "vec_forms.def"
#undef PNO_VEC_FORM
};

/* Vector form -> emitter id | flags<<8 (0 = scalar form / none). */
#include <pno/vec_emit_count.h>
enum {
#define PNO_VEC_EMIT_ROW(name, hid, flags) PNO_VEC_EMIT_##name = (hid) | ((flags) << 8),
#include "vec_emit_tab.def"
#undef PNO_VEC_EMIT_ROW
};
const uint16_t pno_vec_emit_tab[PNO_FORM_COUNT] = {
#define PNO_VEC_EMIT_ROW(name, hid, flags) \
    [PNO_FORM_VEC_##name] = (uint16_t)((hid) | ((flags) << 8)),
#include "vec_emit_tab.def"
#undef PNO_VEC_EMIT_ROW
};

const uint8_t pno_vec_keyid[PNO_VEC_KEY_PACKED] = {
#define PNO_VEC_KEYID(packed, kid) [packed] = (uint8_t)(kid),
#include "vec_keyid.def"
#undef PNO_VEC_KEYID
};
#define PNO_VEC_DISPATCH(form) \
    ((uint32_t)PNO_FORM_VEC_##form | ((uint32_t)PNO_VEC_EMIT_##form << 16))
const uint32_t pno_vec_tab[PNO_VEC_KEY_COUNT][PNO_MAP_SIZE] = {
#define PNO_VEC_ROW(kid, opcode, form) [kid][opcode] = PNO_VEC_DISPATCH(form),
#include "vec_tab.def"
#undef PNO_VEC_ROW
#define PNO_VEC_GROUP(kid, opcode, group) [kid][opcode] = ((uint32_t)((group) + 1) << 16),
#define PNO_VEC_SELECT(group, slot, form)
#include "vec_groups.def"
#undef PNO_VEC_GROUP
#undef PNO_VEC_SELECT
};
const uint32_t pno_vec_groups[PNO_VEC_GROUP_COUNT][72] = {
#define PNO_VEC_GROUP(kid, opcode, group)
#define PNO_VEC_SELECT(group, slot, form) [group][slot] = PNO_VEC_DISPATCH(form),
#include "vec_groups.def"
#undef PNO_VEC_GROUP
#undef PNO_VEC_SELECT
};
#undef PNO_VEC_DISPATCH

const pno_form_desc_t *pno_form_info(pno_form_t form) {
    if (form >= PNO_FORM_COUNT)
        return NULL;

    return &pno_form_descs[form];
}

#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_GRP1_IMM8S16_ROW(digit, form)
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_0F38_ROW(opcode, form, form_w, kind)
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
#define PNO_MAP_0F38_ROW(opcode, form, form_w, kind)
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
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_GRP1_IMM8S16_ROW(digit, form)
#undef PNO_MAP_0F38_ROW
#define PNO_MAP_0F38_ROW(opcode, form, form_w, kind) [opcode] = { (form), (form_w), (kind) },
const pno_opcode_entry_t pno_map_0f38[PNO_MAP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_0F38_ROW
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW

#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_MAP_0F38_ROW(opcode, form, form_w, kind)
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

/*
 * Fused-path dispatch, generated from the same row macros as the opcode
 * tables. The value encodes both eligibility and operand order, so the fused
 * decoder needs no second kind switch:
 *   0  not eligible (the general path handles it)
 *   1  rm{32,64,8}, r        (rm is opd[0])
 *   2  r, rm{32,64,8}        (register is opd[0])
 *   3  fixed, no operand bytes (NOP / INT3 / RET)
 *   4  lea r, m              (like 2 but mod=11 is invalid and no lock)
 */
#define PNO_MAP_ONEBYTE_FORM16(opcode, form)
#define PNO_GRP1_IMM16_ROW(digit, form)
#define PNO_GRP1_IMM8S16_ROW(digit, form)
#define PNO_MAP_TWOBYTE_ROW(opcode, form, form_w, kind)
#define PNO_MAP_0F38_ROW(opcode, form, form_w, kind)
#define PNO_MAP_TWOBYTE_JCC32_ROW(cc)
#define PNO_GRP1_IMM8_ROW(digit, form)
#define PNO_GRP1_IMM32_ROW(digit, form, form_w)
#define PNO_GRP1_IMM8S_ROW(digit, form, form_w)
#define PNO_MAP_ONEBYTE_ROW(opcode, form, form_w, kind) \
    [opcode] = ((kind) == PNO_ENC_RM_R || (kind) == PNO_ENC_RM8_R8) ? 1 \
             : ((kind) == PNO_ENC_R_RM || (kind) == PNO_ENC_R8_RM8) ? 2 \
             : ((kind) == PNO_ENC_FIXED) ? 3 \
             : ((kind) == PNO_ENC_LEA) ? 4 \
             : ((kind) == PNO_ENC_JCC_REL8) ? 5 \
             : ((kind) == PNO_ENC_REL8) ? 6 \
             : ((kind) == PNO_ENC_REL32) ? 7 \
             : ((kind) == PNO_ENC_REG_ONLY) ? 8 \
             : ((kind) == PNO_ENC_REG_IMM32) ? 9 \
             : ((kind) == PNO_ENC_GRP1_IMM8S) ? 10 \
             : ((kind) == PNO_ENC_LEAVE) ? 11 \
             : ((kind) == PNO_ENC_MOV_RM_IMM32) ? 12 \
             : ((kind) == PNO_ENC_GRP1_IMM32) ? 13 \
             : ((kind) == PNO_ENC_GRP1_IMM8) ? 14 \
             : ((kind) == PNO_ENC_MOV_RM_IMM8) ? 15 \
             : ((kind) == PNO_ENC_MOVSXD) ? 16 \
             : ((kind) == PNO_ENC_GRP5) ? 17 \
             : ((kind) == PNO_ENC_TEST_RM_IMM) ? 18 \
             : ((kind) == PNO_ENC_TEST_RM_IMM8) ? 19 \
             : ((opcode) == 0xC1) ? 20 \
             : ((kind) == PNO_ENC_IMM8_ACC) ? 21 \
             : ((kind) == PNO_ENC_IMM32_ACC) ? 22 : 0,
const uint8_t pno_simple_tab[PNO_MAP_SIZE] = {
#include "dec_opcodes.def"
};
#undef PNO_MAP_ONEBYTE_FORM16
#undef PNO_MAP_ONEBYTE_ROW
#undef PNO_MAP_TWOBYTE_ROW
#undef PNO_MAP_TWOBYTE_JCC32_ROW
#undef PNO_MAP_0F38_ROW
#undef PNO_GRP1_IMM8_ROW
#undef PNO_GRP1_IMM32_ROW
#undef PNO_GRP1_IMM8S_ROW
#undef PNO_GRP1_IMM16_ROW
#undef PNO_GRP1_IMM8S16_ROW

/* Fast lookup table for 66 0F SSE2 instructions: bit 15 is reg_first, bits 0-14 are form */
const uint16_t pno_fast_sse2_tab[256] = {
    [0x28] = (1 << 15) | PNO_FORM_VEC_MOVAPD_RV_MV,
    [0x29] = (0 << 15) | PNO_FORM_VEC_MOVAPD_MV_RV,
    [0x2E] = (1 << 15) | PNO_FORM_VEC_UCOMISD_RV_MV,
    [0x2F] = (1 << 15) | PNO_FORM_VEC_COMISD_RV_MV,
    [0x54] = (1 << 15) | PNO_FORM_VEC_ANDPD_RV_MV,
    [0x56] = (1 << 15) | PNO_FORM_VEC_ORPD_RV_MV,
    [0x57] = (1 << 15) | PNO_FORM_VEC_XORPD_RV_MV,
    [0x60] = (1 << 15) | PNO_FORM_VEC_PUNPCKLBW_RV_MV,
    [0x61] = (1 << 15) | PNO_FORM_VEC_PUNPCKLWD_RV_MV,
    [0x62] = (1 << 15) | PNO_FORM_VEC_PUNPCKLDQ_RV_MV,
    [0x64] = (1 << 15) | PNO_FORM_VEC_PCMPGTB_RV_MV,
    [0x68] = (1 << 15) | PNO_FORM_VEC_PUNPCKHBW_RV_MV,
    [0x69] = (1 << 15) | PNO_FORM_VEC_PUNPCKHWD_RV_MV,
    [0x6A] = (1 << 15) | PNO_FORM_VEC_PUNPCKHDQ_RV_MV,
    [0x6C] = (1 << 15) | PNO_FORM_VEC_PUNPCKLQDQ_RV_MV,
    [0x6D] = (1 << 15) | PNO_FORM_VEC_PUNPCKHQDQ_RV_MV,
    [0x74] = (1 << 15) | PNO_FORM_VEC_PCMPEQB_RV_MV,
    [0x76] = (1 << 15) | PNO_FORM_VEC_PCMPEQD_RV_MV,
    [0x7F] = (0 << 15) | PNO_FORM_VEC_MOVDQA_MV_RV,
    [0xD4] = (1 << 15) | PNO_FORM_VEC_PADDQ_RV_MV,
    [0xD6] = (0 << 15) | PNO_FORM_VEC_MOVQ_MV_RV,
    [0xD8] = (1 << 15) | PNO_FORM_VEC_PSUBUSB_RV_MV,
    [0xDA] = (1 << 15) | PNO_FORM_VEC_PMINUB_RV_MV,
    [0xDB] = (1 << 15) | PNO_FORM_VEC_PAND_RV_MV,
    [0xDE] = (1 << 15) | PNO_FORM_VEC_PMAXUB_RV_MV,
    [0xDF] = (1 << 15) | PNO_FORM_VEC_PANDN_RV_MV,
    [0xEB] = (1 << 15) | PNO_FORM_VEC_POR_RV_MV,
    [0xEF] = (1 << 15) | PNO_FORM_VEC_PXOR_RV_MV,
    [0xF8] = (1 << 15) | PNO_FORM_VEC_PSUBB_RV_MV,
    [0xFA] = (1 << 15) | PNO_FORM_VEC_PSUBD_RV_MV,
    [0xFB] = (1 << 15) | PNO_FORM_VEC_PSUBQ_RV_MV,
    [0xFC] = (1 << 15) | PNO_FORM_VEC_PADDB_RV_MV,
    [0xFE] = (1 << 15) | PNO_FORM_VEC_PADDD_RV_MV,
};
