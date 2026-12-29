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
    (((op) == PNO_OP_MOVSS || (op) == PNO_OP_VMOVSS \
      || (op) == PNO_OP_VBROADCASTSS) ? 4u : \
     ((op) == PNO_OP_MOVSD || (op) == PNO_OP_VMOVSD) ? 8u : \
     ((op) == PNO_OP_MOVD || (op) == PNO_OP_VMOVD) ? 4u : \
     ((op) == PNO_OP_MOVQ || (op) == PNO_OP_VMOVQ) ? 8u : 0u)
#define PNO_VEC_WIDTH_FIXED(op) \
    ((op) == PNO_OP_VDIVSS || \
     (op) == PNO_OP_CVTSS2SI || \
     (op) == PNO_OP_MINSS || \
     (op) == PNO_OP_CVTSD2SI || \
     (op) == PNO_OP_CVTDQ2PD || (op) == PNO_OP_CVTTPD2DQ || \
     (op) == PNO_OP_CVTPD2PS || (op) == PNO_OP_CMPSD || (op) == PNO_OP_CMPSS || (op) == PNO_OP_COMISD || \
     (op) == PNO_OP_COMISS || (op) == PNO_OP_CVTSD2SS || (op) == PNO_OP_CVTSI2SD || \
     (op) == PNO_OP_CVTSI2SS || (op) == PNO_OP_CVTSS2SD || (op) == PNO_OP_CVTTSD2SI || \
     (op) == PNO_OP_CVTTSS2SI || (op) == PNO_OP_DIVSD || (op) == PNO_OP_DIVSS || \
     (op) == PNO_OP_MOVD || (op) == PNO_OP_MOVQ || (op) == PNO_OP_MOVSD || \
     (op) == PNO_OP_MOVSS || (op) == PNO_OP_MINSD || (op) == PNO_OP_MAXSS || (op) == PNO_OP_MAXSD || (op) == PNO_OP_MULSD || (op) == PNO_OP_MULSS || \
     (op) == PNO_OP_SQRTSD || (op) == PNO_OP_SQRTSS || (op) == PNO_OP_SUBSD || \
     (op) == PNO_OP_SUBSS || (op) == PNO_OP_UCOMISD || (op) == PNO_OP_UCOMISS || \
     (op) == PNO_OP_VADDSD || (op) == PNO_OP_VADDSS || (op) == PNO_OP_VCMPSD || \
     (op) == PNO_OP_VEXTRACTPS || (op) == PNO_OP_VCOMISD || (op) == PNO_OP_VCOMISS || (op) == PNO_OP_VUCOMISS || (op) == PNO_OP_VCVTSD2SS || \
     (op) == PNO_OP_VCVTSI2SD || (op) == PNO_OP_VCVTSS2SD || (op) == PNO_OP_VCVTTSD2SI || \
     (op) == PNO_OP_VDIVSD || (op) == PNO_OP_VFMADD132SD || (op) == PNO_OP_VFMADD213SD || \
     (op) == PNO_OP_VFMADD213SS || (op) == PNO_OP_VFMADD231SD || (op) == PNO_OP_VFMADDSD || \
     (op) == PNO_OP_VFMADDSS || (op) == PNO_OP_VFMSUB132SD || (op) == PNO_OP_VFMSUB213SD || \
     (op) == PNO_OP_VFMSUB231SD || (op) == PNO_OP_VFMSUBSD || (op) == PNO_OP_VFNMADD132SD || \
     (op) == PNO_OP_VFNMADD213SD || (op) == PNO_OP_VFNMADD231SD || (op) == PNO_OP_VFNMADDSD || \
     (op) == PNO_OP_VMOVD || (op) == PNO_OP_VMOVQ || (op) == PNO_OP_VMOVSD || \
     (op) == PNO_OP_VMOVSS || (op) == PNO_OP_VMULSD || (op) == PNO_OP_VMULSS || \
     (op) == PNO_OP_VUCOMISD)
#define PNO_VEC_BROADCAST_WIDTH(op) \
    (((op) == PNO_OP_VPCMPB || (op) == PNO_OP_VPCMPUB \
      || (op) == PNO_OP_VPCMPEQB || (op) == PNO_OP_VPTESTMB \
      || (op) == PNO_OP_VPTESTNMB) ? 8u : \
     ((op) == PNO_OP_VPCMPEQD || (op) == PNO_OP_VPCMPD \
      || (op) == PNO_OP_VPTESTMD || (op) == PNO_OP_VPTESTNMD \
      || (op) == PNO_OP_VPTERNLOGD || (op) == PNO_OP_VPMINUD) ? 32u : \
     ((op) == PNO_OP_VPXORQ) ? 64u : 0u)
/*
 * Vector form rows. src/cls are fixed four-slot arrays so one macro can
 * describe every shape; unused slots are PNO_SRC_NONE/PNO_RC_NONE. The width
 * is normally 0: vector width is on the decoded instance. New mixed
 * integer/vector conversions record the GPR width here, separately from
 * vec_width, so canonical GPR slots do not erase the W-selected meaning.
 */
#define PNO_VEC_GPR_WIDTH(name) \
    ((name) == PNO_FORM_VEC_CVTSS2SI_RG64_MV ? 64u : \
     (name) == PNO_FORM_VEC_CVTSS2SI_RG32_MV ? 32u : \
     (name) == PNO_FORM_VEC_CVTSD2SI_RG64_MV ? 64u : \
     (name) == PNO_FORM_VEC_CVTSD2SI_RG32_MV ? 32u : \
     (name) == PNO_FORM_VEC_VEXTRACTPS_MG32_RV_II ? 32u : \
     (name) == PNO_FORM_VEC_VEXTRACTPS_MG64_RV_II ? 64u : \
     (name) == PNO_FORM_VEC_VCVTTSD2SI_RG32_MV ? 32u : \
     (name) == PNO_FORM_VEC_VCVTTSD2SI_RG64_MV ? 64u : \
     (name) == PNO_FORM_VEC_CVTTSD2SI_RG32_MV ? 32u : \
     (name) == PNO_FORM_VEC_CVTTSD2SI_RG64_MV ? 64u : \
     (name) == PNO_FORM_VEC_VCVTSI2SD_RV_VV_MG32 ? 32u : \
     (name) == PNO_FORM_VEC_VCVTSI2SD_RV_VV_MG64 ? 64u : \
     (name) == PNO_FORM_VEC_PEXTRW_RG_O_NONE_II ? 32u : \
     0u)
#define PNO_VEC_FORM(name, oper, nops, isa, s0, c0, s1, c1, s2, c2, s3, c3)  \
    [PNO_FORM_VEC_##name] = {                                                \
        .op = (oper),                                                        \
        .width = PNO_VEC_GPR_WIDTH(PNO_FORM_VEC_##name),              \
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
#undef PNO_VEC_GPR_WIDTH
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

/*
 * Static LOCK-prefix eligibility per form (Intel SDM Vol. 2A): only scalar
 * RMW instructions with a memory-capable destination operand (PNO_ROLE_RM or
 * PNO_ROLE_MEM at operand 0) may legally carry 0xF0. Vector forms stay 0.
 */
#define PNO_OP_IS_LOCKABLE(oper)                                              \
    ((oper) == PNO_OP_ADD || (oper) == PNO_OP_ADC || (oper) == PNO_OP_AND     \
     || (oper) == PNO_OP_BTC || (oper) == PNO_OP_BTR || (oper) == PNO_OP_BTS  \
     || (oper) == PNO_OP_CMPXCHG || (oper) == PNO_OP_DEC                      \
     || (oper) == PNO_OP_INC || (oper) == PNO_OP_NEG || (oper) == PNO_OP_NOT  \
     || (oper) == PNO_OP_OR || (oper) == PNO_OP_SBB || (oper) == PNO_OP_SUB   \
     || (oper) == PNO_OP_XOR || (oper) == PNO_OP_XADD || (oper) == PNO_OP_XCHG)
#define PNO_ROLE_IS_LOCK_DST(role)                                            \
    ((role) == PNO_ROLE_RM || (role) == PNO_ROLE_MEM)
const uint8_t pno_form_lockable[PNO_FORM_COUNT] = {
#define PNO_FORM_ROW(name, oper, bits, nops, r0, r1, r2, r3)                  \
    [PNO_FORM_##name] = (uint8_t)(PNO_OP_IS_LOCKABLE(oper)                    \
                                  && PNO_ROLE_IS_LOCK_DST(r0)),
#define PNO_FORM_ROW_ISA(name, oper, bits, nops, isa, r0, r1, r2, r3)         \
    [PNO_FORM_##name] = (uint8_t)(PNO_OP_IS_LOCKABLE(oper)                    \
                                  && PNO_ROLE_IS_LOCK_DST(r0)),
#include "dec_forms.def"
#undef PNO_FORM_ROW
#undef PNO_FORM_ROW_ISA
};
#undef PNO_OP_IS_LOCKABLE
#undef PNO_ROLE_IS_LOCK_DST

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

#define PNO_VEC_CONSTRAINT(name, mask) \
    _Static_assert((unsigned)PNO_FORM_VEC_##name < (unsigned)PNO_FORM_COUNT, \
                   "constraint form index out of bounds"); \
    _Static_assert(((uint32_t)(mask) & ~(uint32_t)PNO_VC_ALL_MASK) == 0u, \
                   "constraint mask exceeds defined uint16_t bitfield");
#include "vec_constraints.def"
#undef PNO_VEC_CONSTRAINT

enum {
    PNO_VEC_FORM_ROW_COUNT = 0
#define PNO_VEC_FORM(name, oper, nops, isa, s0, c0, s1, c1, s2, c2, s3, c3) + 1
#include "vec_forms.def"
#undef PNO_VEC_FORM
    ,
    PNO_VEC_CONSTRAINT_ROW_COUNT = 0
#define PNO_VEC_CONSTRAINT(name, mask) + 1
#include "vec_constraints.def"
#undef PNO_VEC_CONSTRAINT
};
_Static_assert(PNO_VEC_CONSTRAINT_ROW_COUNT == PNO_VEC_FORM_ROW_COUNT,
               "vec_constraints.def must cover every form in vec_forms.def");

const uint16_t pno_vec_constraints[PNO_FORM_COUNT] = {
#define PNO_VEC_CONSTRAINT(name, mask) \
    [PNO_FORM_VEC_##name] = (uint16_t)(mask),
#include "vec_constraints.def"
#undef PNO_VEC_CONSTRAINT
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
/* Cache register commit shapes; override the emitter only for m80 cells.
 * Keep the existing table cells and alignment. */
#define PNO_VEC_X87_HINT(form) \
    (PNO_FORM_VEC_##form == PNO_FORM_VEC_FSTP_MS ? PNO_VEC_DISPATCH_X87_REG \
     : PNO_FORM_VEC_##form == PNO_FORM_VEC_FXCH_MS_MS \
        ? PNO_VEC_DISPATCH_X87_REG | PNO_VEC_DISPATCH_X87_EXCHANGE : 0u)
/* FLD/FSTP memory selectors /5 and /7 are their 80-bit forms; the
 * 32/64-bit forms occupy /0 and /3. Register cells keep their emitters. */
#define PNO_VEC_X87_M80(form, slot) \
    (((slot) == 5 || (slot) == 7) \
     && (PNO_FORM_VEC_##form == PNO_FORM_VEC_FLD_ME \
         || PNO_FORM_VEC_##form == PNO_FORM_VEC_FSTP_ME))
#define PNO_VEC_EMIT_ROW(name, hid, flags) \
    _Static_assert((((uint32_t)(flags) << 24) \
                    & (PNO_VEC_DISPATCH_X87_REG | PNO_VEC_DISPATCH_X87_EXCHANGE)) == 0, \
                   "x87 dispatch hints overlap emitter flags");
#include "vec_emit_tab.def"
#undef PNO_VEC_EMIT_ROW
enum { PNO_VEC_X87_M80_GROUP = 0
#define PNO_VEC_GROUP(kid, opcode, group) + (((kid) == 0 && (opcode) == 0xdb) ? (group) : 0)
#define PNO_VEC_SELECT(group, slot, form)
#include "vec_groups.def"
#undef PNO_VEC_GROUP
#undef PNO_VEC_SELECT
};
#define PNO_VEC_GROUP(kid, opcode, group) \
    _Static_assert((group) != PNO_VEC_X87_M80_GROUP \
                   || ((kid) == 0 && (opcode) == 0xdb), \
                   "m80 group must belong only to legacy DB");
#define PNO_VEC_SELECT(group, slot, form) \
    _Static_assert(!PNO_VEC_X87_HINT(form) || (slot) >= 8, \
                   "packed x87 commits require a register selector"); \
    _Static_assert(!PNO_VEC_X87_M80(form, slot) \
                   || ((group) == PNO_VEC_X87_M80_GROUP && (slot) < 8), \
                   "packed m80 commits require DB /5 or DB /7 memory selectors");
#include "vec_groups.def"
#undef PNO_VEC_GROUP
#undef PNO_VEC_SELECT

const uint32_t pno_vec_groups[PNO_VEC_GROUP_COUNT][72] = {
#define PNO_VEC_GROUP(kid, opcode, group)
#define PNO_VEC_SELECT(group, slot, form) \
    [group][slot] = PNO_VEC_X87_M80(form, slot) \
        ? ((PNO_VEC_DISPATCH(form) & ~0x00ff0000u) | (PNO_VEC_EMIT_X87_M80 << 16)) \
        : PNO_VEC_DISPATCH(form) | PNO_VEC_X87_HINT(form),
#include "vec_groups.def"
#undef PNO_VEC_GROUP
#undef PNO_VEC_SELECT
};
#undef PNO_VEC_DISPATCH
#undef PNO_VEC_X87_HINT
#undef PNO_VEC_X87_M80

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
    [0x65] = (1 << 15) | PNO_FORM_VEC_PCMPGTW_RV_MV,
    [0x66] = (1 << 15) | PNO_FORM_VEC_PCMPGTD_RV_MV,
    [0x68] = (1 << 15) | PNO_FORM_VEC_PUNPCKHBW_RV_MV,
    [0x69] = (1 << 15) | PNO_FORM_VEC_PUNPCKHWD_RV_MV,
    [0x6A] = (1 << 15) | PNO_FORM_VEC_PUNPCKHDQ_RV_MV,
    [0x6C] = (1 << 15) | PNO_FORM_VEC_PUNPCKLQDQ_RV_MV,
    [0x6D] = (1 << 15) | PNO_FORM_VEC_PUNPCKHQDQ_RV_MV,
    [0x6F] = (1 << 15) | PNO_FORM_VEC_MOVDQA_RV_MV,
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
