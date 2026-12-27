#!/usr/bin/env python3
"""Generate straight-line SIMD operand emitters from vec_forms.def.

The generic decoder walks vec_src[]/vec_cls[] and interprets each slot at
runtime. This generator collapses every distinct (op-special, src[4], cls[4])
combination into one dedicated emitter function; decode_vec then dispatches
through pno_vec_emit_tab[form]. Meaningful output fields and error
classifications are unchanged. Every emitter finishes all fallible parsing
before touching the caller output. Emitters commit operands and return the
length; the enclosing vector core commits the common result header.
"""
import re
from collections import OrderedDict
from pathlib import Path

OUT = str(Path(__file__).resolve().parents[3] / 'pno') + '/'

FORM_RE = re.compile(
    r'PNO_VEC_FORM\((\w+),\s*PNO_OP_(\w+),\s*(\d+),\s*PNO_ISA_(\w+),'
    r'\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+)\)')

# Ops whose emission inspects the runtime opcode (or has op-constant special
# casing that must not merge with the generic register-field path).
SPECIAL_OPS = {
    'VPERMILPD',
    'PEXTRW',
    'FDIVR_REVERSE',
    'VEXTRACTPS',
    'FFREEP',
    'FNSTSW_MEM',
    'F2XM1', 'FDIVR', 'UNPCKHPD',
    'VCVTSI2SD',
    'VCVTTSD2SI',
    'VSTMXCSR',
    'VCOMISD',
    'KMOVD', 'KMOVQ', 'KORTESTB', 'KORTESTD', 'KORTESTQ', 'KORTESTW',
    'MOVMSKPS', 'MOVMSKPD', 'MOVHLPS', 'PMOVMSKB', 'VPMOVMSKB',
    'VPBROADCASTB', 'VPBROADCASTD',
    'FXCH', 'FUCOMI', 'FUCOMIP', 'FCOMI', 'FCOMIP', 'FCMOVE',
    'FADD', 'FDIV', 'FMUL', 'FADDP', 'FMULP', 'FSUBP', 'FSUBRP', 'FDIVP',
}
ST0_FIRST = {'FDIVR', 'FXCH', 'FUCOMI', 'FUCOMIP', 'FCOMI', 'FCOMIP', 'FCMOVE',
             'FADD', 'FDIV', 'FMUL'}

# Op-constant metadata; keep in sync with the PNO_VEC_* macros in
# src/dec_tables.c (the iced differential gate catches any drift).
WIDTH_FIXED_OPS = {
    'VDIVSS',
    'CVTSS2SI',
    'MINSS',
    'CVTSD2SI',
    'CVTPD2PS',
    'CVTTPD2DQ',
    'CVTDQ2PD',
    'MAXSS',
    'MINSD',
    'VEXTRACTPS',
    'MAXSD',
    'VUCOMISS',
    'VCOMISS',
    'VMULSS',
    'CMPSS',
    'VADDSS',
    'CMPSD',
    'SQRTSS',
    'VCVTSS2SD',
    'VCVTSD2SS',
    'VCVTSI2SD',
    'CVTTSD2SI',
    'VCVTTSD2SI',
    'VCMPSD',
    'VUCOMISD',
    'VFMADDSS',
    'VFMADD213SS',
    'VFMSUB231SD',
    'VFMSUB213SD',
    'VFMSUBSD',
    'VFNMADD213SD',
    'VFNMADD231SD',
    'VFNMADDSD',
    'SQRTSD',
    'VFMADD231SD',
    'VFNMADD132SD',
    'VDIVSD',
    'VFMSUB132SD',
    'CVTSD2SS',
    'VCOMISD',
    'VFMADD132SD',
    'VFMADDSD',
    'VFMADD213SD',
    'VADDSD',
    'VMULSD',
    'COMISD', 'COMISS', 'CVTSI2SD', 'CVTSI2SS', 'CVTSS2SD', 'CVTTSS2SI',
    'DIVSD', 'DIVSS', 'MOVD', 'MOVQ', 'MOVSD', 'MOVSS',
    'MULSD', 'MULSS', 'SUBSD', 'SUBSS', 'UCOMISD', 'UCOMISS',
    'VMOVD', 'VMOVQ', 'VMOVSD', 'VMOVSS',
}
MEM_WIDTH = {'MOVSS': 4, 'VMOVSS': 4, 'MOVSD': 8, 'VMOVSD': 8,
             'MOVD': 4, 'VMOVD': 4, 'MOVQ': 8, 'VMOVQ': 8}
BROADCAST_WIDTH = {
    'VPCMPB': 8, 'VPCMPUB': 8, 'VPCMPEQB': 8, 'VPTESTMB': 8, 'VPTESTNMB': 8,
    'VPCMPEQD': 32, 'VPCMPD': 32, 'VPTESTMD': 32, 'VPTESTNMD': 32,
}


def bcast_c(op):
    return str(BROADCAST_WIDTH.get(op, 0))

ST0_SECOND = {'FDIVR_REVERSE', 'FADDP', 'FMULP', 'FSUBP', 'FSUBRP', 'FDIVP'}


def load_forms():
    forms = OrderedDict()
    for m in FORM_RE.finditer(open(OUT + 'src/vec_forms.def').read()):
        sc = tuple((m.group(5 + 2 * i).strip(), m.group(6 + 2 * i).strip())
                   for i in range(4))
        forms[m.group(1)] = (m.group(2), sc)
    return forms


def cluster(forms):
    out = OrderedDict()
    for name, (op, sc) in forms.items():
        # FSUB has the same D8/DC register order as FADD. Keep the
        # descriptor operation distinct while sharing the emission body.
        # FDIVRP likewise shares the ST(i), ST(0) order of FDIVP.
        # VEX MXCSR and scalar compares also share encoding checks.
        # FCMOVNU shares FDIVR's ST0-first order and LOCK rejection;
        # fixed x87 operations share the checked operand-free emitter.
        emission_op = {
            'MOVUPD': 'UNPCKHPD',
            'CVTSS2SI': 'UNPCKHPD',
            'MINSS': 'UNPCKHPD',
            'ADDPS': 'UNPCKHPD',
            'CVTSD2SI': 'UNPCKHPD',
            'FCOMPP': 'F2XM1',
            'FPREM1': 'F2XM1',
            'FUCOMPP': 'F2XM1',
            'FLDL2T': 'F2XM1',
            'CVTPD2PS': 'UNPCKHPD',
            'CVTTPD2DQ': 'UNPCKHPD',
            'CVTDQ2PD': 'UNPCKHPD',
            'MAXSS': 'UNPCKHPD',
            'MINSD': 'UNPCKHPD',
            'FLDLG2': 'F2XM1',
            'FLDL2E': 'F2XM1',
            'FCMOVBE': 'FDIVR',
            'VCVTPD2PS': 'VCOMISD',
            # Same operand stores and reserved-vvvv check; the form keeps L-dependent width.
            'VMOVDDUP': 'VCOMISD',
            'MAXSD': 'UNPCKHPD',
            'FLDLN2': 'F2XM1',
            'FXTRACT': 'F2XM1',
            'VUCOMISS': 'VCOMISD',
            'FYL2X': 'F2XM1',
            'FPREM': 'F2XM1',
            'FCMOVNU': 'FDIVR',
            'FSUBR': 'FADD', 'FSUB': 'FADD', 'FDIVRP': 'FDIVP',
            'FCMOVNE': 'FCMOVE', 'FCMOVNBE': 'FCMOVE',
            'VLDMXCSR': 'VSTMXCSR',
            'VUCOMISD': 'VCOMISD', 'VCOMISS': 'VCOMISD',
        }.get(op, op)
        # The explicit-width memory arithmetic forms share FMUL's memory parser.
        if name in ("FADD_M32", "FADD_M64", "FSUB_M32", "FSUB_M64", "FSUBR_M32"):
            emission_op = "FMUL"
        if name == 'FDIVR_STI_ST0':
            emission_op = 'FDIVR_REVERSE'
        if name == 'FDIV_M64':
            emission_op = 'FNSTSW_MEM'
        if name == 'FDIVR_M32':
            emission_op = 'FNSTSW_MEM'
        if name == 'FDIVR_M64':
            emission_op = 'FNSTSW_MEM'
        if name == 'FSUBR_M64':
            emission_op = 'FNSTSW_MEM'
        if name == 'FNSTSW_M16':
            emission_op = 'FNSTSW_MEM'
        has_mem = any(s == 'PNO_SRC_RM' and c == 'PNO_RC_MEM' for s, c in sc)
        key = (emission_op if emission_op in SPECIAL_OPS else '', sc,
               MEM_WIDTH.get(op, 0) if has_mem else 0,
               BROADCAST_WIDTH.get(op, 0))
        out.setdefault(key, []).append(name)
    return out


def st0_cond(op, which):
    """C expression for the st0 rule; '1'/'0' folds at generation time."""
    if which == 'first':
        if op in ('FADD', 'FDIV', 'FMUL'):
            return '(opcode == 0xd8)'
        return '1' if op in ST0_FIRST else '0'
    if op in ('FADD', 'FDIV', 'FMUL'):
        return '(opcode == 0xdc)'
    return '1' if op in ST0_SECOND else '0'


def register_slot_lines(i, op, s, c, mem_w, bcast_w):
    """Infallible register stores, including opcode-specific register order."""
    o = f'out->opd[{i}]'
    if s == 'PNO_SRC_NONE':
        return []
    if s == 'PNO_SRC_REG':
        L = [f'{o}.kind = PNO_OPD_REG;']
        if c == 'PNO_RC_X87':
            take = st0_cond(op, 'first') if i == 0 else (
                st0_cond(op, 'second') if i == 1 else '0')
            L.append(f'{o}.value.reg = ({take}) ? PNO_REG_ST0'
                     f' : pno_vec_reg(PNO_RC_X87, pno_rm(modrm));')
            return L
        if c == 'PNO_RC_GPR':
            if op in ('VPBROADCASTB', 'VPBROADCASTD'):
                L.append(f'{o}.value.reg = pno_gpr(pfx->rex & PNO_REX_B, pno_rm(modrm));')
            elif op in ('KMOVD', 'KMOVQ'):
                L.append(f'{o}.value.reg = (opcode == 0x92)')
                L.append('    ? pno_gpr(pfx->rex & PNO_REX_B, pno_rm(modrm))')
                L.append('    : pno_gpr(pfx->rex & PNO_REX_R, pno_reg(modrm));')
            else:
                L.append(f'{o}.value.reg = pno_gpr(pfx->rex & PNO_REX_R, pno_reg(modrm));')
            return L
        if op in ('KMOVD', 'KMOVQ') and c == 'PNO_RC_MASK':
            L.append('{ unsigned k = (opcode == 0x93) ? pno_rm(modrm) : pno_reg(modrm);')
            L.append('  ' + o + '.value.reg = pno_vec_reg(PNO_RC_MASK, k); }')
            return L
        if op in ('KORTESTB', 'KORTESTD', 'KORTESTQ', 'KORTESTW') and i == 1:
            L.append(f'{o}.value.reg = pno_vec_reg({c}, pno_rm(modrm));')
            return L
        if op in ('MOVMSKPS', 'MOVMSKPD', 'MOVHLPS', 'PMOVMSKB', 'VPMOVMSKB') and i == 1:
            ext = ' + pno_rm_ext(pfx)' if c == 'PNO_RC_VEC' else ''
            L.append(f'{o}.value.reg = pno_vec_reg({c}, pno_rm(modrm){ext});')
            return L
        ext = ' + pno_reg_ext(pfx)' if c == 'PNO_RC_VEC' else ''
        L.append(f'{o}.value.reg = pno_vec_reg({c}, pno_reg(modrm){ext});')
        return L
    if s == 'PNO_SRC_VVVV':
        return [f'{o}.kind = PNO_OPD_REG;',
                f'{o}.value.reg = pno_vec_reg({c}, pno_vvvv(pfx, mode));']
    if s == 'PNO_SRC_OPC':
        return [f'{o}.kind = PNO_OPD_REG;',
                f'{o}.value.reg = pno_vec_reg({c}, (unsigned)(opcode & 7));']
    raise AssertionError(f'non-register source {s}')


def slot_lines(i, op, s, c, mem_w, bcast_w, memory_helper, known_vec_width=False, memory_only=False):
    """Return fallible parsing and infallible output stores separately.

    Preserve operand order in the parse phase for error classification. Only
    memory addressing needs a temporary operand; registers are emitted after
    the last successful read, and each immediate lives in its own byte local.
    memory_only is used only by the private non-IP memory entry, whose caller
    has already excluded register addressing and RIP/EIP-relative encoding.
    """
    o = f'out->opd[{i}]'
    if s in ('PNO_SRC_NONE', 'PNO_SRC_REG', 'PNO_SRC_VVVV', 'PNO_SRC_OPC'):
        return [], register_slot_lines(i, op, s, c, mem_w, bcast_w)
    if s == 'PNO_SRC_IS4':
        return ([f'uint8_t is4_{i};',
                 f'rc = pno_tx_read_u8(tx, &is4_{i});',
                 'if (rc) return rc;'],
                [f'{o}.kind = PNO_OPD_REG;',
                 f'{o}.value.reg = pno_vec_reg(PNO_RC_VEC, (is4_{i} >> 4) & (mode == PNO_DEC_MODE_64 ? 15 : 7));'])
    if s == 'PNO_SRC_IMM':
        return ([f'uint8_t imm_{i};',
                 f'rc = pno_tx_read_u8(tx, &imm_{i});',
                 'if (rc) return rc;'],
                [f'{o}.kind = PNO_OPD_IMM;', f'{o}.value.imm = imm_{i};'])
    if s == 'PNO_SRC_DISCARD':
        # F2XM1 and its fixed-selector aliases need no operand reads.
        if op == 'F2XM1':
            return [], []
        return (['if (pno_mod(modrm) != 3) {',
                 '    pno_opd_t sink;',
                 '    uint8_t addr_width = pno_address_width(mode, pfx);',
                 f'    rc = {memory_helper}(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, &sink);',
                 '    if (rc) return rc;', '}'], [])
    assert s == 'PNO_SRC_RM', f'unhandled src {s}'
    if c in ('PNO_RC_X87', 'PNO_RC_MASK'):
        if c == 'PNO_RC_X87':
            take = st0_cond(op, 'first') if i == 0 else (
                st0_cond(op, 'second') if i == 1 else '0')
            value = f'({take}) ? PNO_REG_ST0 : pno_vec_reg(PNO_RC_X87, pno_rm(modrm))'
        else:
            value = 'pno_vec_reg(PNO_RC_MASK, pno_rm(modrm))'
        return (['if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;'],
                [f'{o}.kind = PNO_OPD_REG;', f'{o}.value.reg = {value};'])
    assert c in ('PNO_RC_GPR', 'PNO_RC_MEM', 'PNO_RC_VEC', 'PNO_RC_MMX'), c
    temp = f'mem_{i}'
    parse = [f'pno_opd_t {temp};']
    if c == 'PNO_RC_MEM':
        parse.append('if (pno_mod(modrm) == 3) return PNO_DEC_INVALID;')
    elif not memory_only:
        parse.append('if (pno_mod(modrm) != 3) {')
    mem = ['uint8_t addr_width = pno_address_width(mode, pfx);',
           f'rc = {memory_helper}(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, &{temp});',
           'if (rc) return rc;']
    if c == 'PNO_RC_GPR':
        mem.append('uint8_t gpr_w = (uint8_t)((mode == PNO_DEC_MODE_64 && pfx->vex_w) ? 64 : 32);')
        scale = '(uint8_t)(gpr_w / 8)'
    elif c == 'PNO_RC_MEM' and mem_w:
        scale = str(mem_w)
    else:
        scale = '(uint8_t)(vec_width / 8)' if known_vec_width else '(uint8_t)(vec_width ? vec_width / 8 : 1)'
    mem.extend(['pno_vec_scale_disp(pfx, pno_mod(modrm),',
                f'    {scale}, {bcast_w}, &{temp});'])
    indent = '' if c == 'PNO_RC_MEM' or memory_only else '    '
    parse.extend(indent + line for line in mem)
    if c != 'PNO_RC_MEM' and not memory_only:
        parse.append('}')
    store_mem = [f'{o}.kind = PNO_OPD_MEM;', f'{o}.value.mem = {temp}.value.mem;']
    if c == 'PNO_RC_MEM' or memory_only:
        return parse, store_mem
    if c == 'PNO_RC_GPR':
        value = 'pno_gpr(pfx->rex & PNO_REX_B, pno_rm(modrm))'
    else:
        ext = ' + pno_rm_ext(pfx)' if c == 'PNO_RC_VEC' else ''
        value = f'pno_vec_reg({c}, pno_rm(modrm){ext})'
    store = ['if (pno_mod(modrm) == 3) {',
             f'    {o}.kind = PNO_OPD_REG;', f'    {o}.value.reg = {value};',
             '} else {']
    store.extend('    ' + line for line in store_mem)
    store.append('}')
    return parse, store


KEYID_RE = re.compile(r'PNO_VEC_KEYID\((\d+), (\d+)\)')

def bake_keyid():
    """Bake the WIG fallback into the W0/W1 slots at row level.

    The old lookup probed the exact-W table first, then fell back to the WIG
    table per opcode. An exact-W slot and the WIG slot are complementary row
    sets, so baking means: an empty W0/W1 slot inherits the WIG kid, and a
    populated one additionally absorbs the WIG rows (flat and ModRM-selected)
    its own table lacks. Exact rows keep priority.
    """
    kid = {int(m.group(1)): int(m.group(2))
           for m in KEYID_RE.finditer(open(OUT + 'src/vec_keyid.def').read())}
    tab = {}
    for m in re.finditer(r'PNO_VEC_ROW\((\d+), (0x[0-9a-fA-F]+), (\w+)\)',
                         open(OUT + 'src/vec_tab.def').read()):
        tab.setdefault(int(m.group(1)), {})[int(m.group(2), 16)] = m.group(3)
    dtab_lines = []
    seen_drow = set()
    for line in open(OUT + 'src/vec_dtab.def'):
        m = re.match(r'PNO_VEC_DROW\((\d+), (0x[0-9a-fA-F]+), (\d+), (\d+), (\w+)\)', line)
        if not m:
            continue
        dtab_lines.append((int(m.group(1)), int(m.group(2), 16),
                           int(m.group(3)), int(m.group(4)), m.group(5)))
        seen_drow.add((int(m.group(1)), int(m.group(2), 16),
                       int(m.group(3)), int(m.group(4))))
    for fam in range(3):
        for mp in range(4):
            for pp in range(4):
                base = ((fam * 4 + mp) * 4 + pp) * 3
                wig = kid.get(base + 2, 0xff)
                if wig == 0xff:
                    continue
                for w in (0, 1):
                    ex = kid.get(base + w, 0xff)
                    if ex == 0xff:
                        kid[base + w] = wig
                        continue
                    if ex == wig:
                        continue
                    for opc, form in tab.get(wig, {}).items():
                        tab.setdefault(ex, {}).setdefault(opc, form)
                    for (dk, dopc, sel, m3, form) in dtab_lines:
                        if (dk == wig and (ex, dopc, sel, m3) not in seen_drow):
                            dtab_lines.append((ex, dopc, sel, m3, form))
                            seen_drow.add((ex, dopc, sel, m3))
    with open(OUT + 'src/vec_keyid.def', 'w') as f:
        f.write('/* Packed encoding key -> dispatch table index. Generated. */\n')
        for p in range(3 * 4 * 4 * 3):
            f.write(f'PNO_VEC_KEYID({p}, {kid.get(p, 0xff)})\n')
    with open(OUT + 'src/vec_tab.def', 'w') as f:
        f.write('/* SIMD opcode -> form dispatch. Generated; see emit.py. */\n')
        for k in sorted(tab):
            for opc in sorted(tab[k]):
                f.write(f'PNO_VEC_ROW({k}, 0x{opc:02x}, {tab[k][opc]})\n')


def emit_groups(form_flags):
    """Index ModRM groups by memory /digit or the full register selector.

    Memory forms have eight /digit slots; mod=3 has 64 complete selector
    slots, so fixed x87/system encodings retain priority and specificity.
    setdefault preserves the original first-matching-row rule.
    """
    groups = OrderedDict()
    flat = {(kid, opcode): form for kid, opcode, form in re.findall(
        r'PNO_VEC_ROW\((\d+), (0x[0-9a-f]+), (\w+)\)', open(OUT + 'src/vec_tab.def').read())}
    for line in open(OUT + 'src/vec_dtab.def'):
        m = re.match(r'PNO_VEC_DROW\((\d+), (0x[0-9a-f]+), (\d+), (\d+), (\w+)\)', line)
        if not m:
            continue
        kid, opcode, sel, mod3, form = m.groups()
        if (kid, opcode) in flat:
            continue
        cells = groups.setdefault((kid, opcode), {})
        sel, mod3 = int(sel), int(mod3)
        if not mod3:
            assert sel <= 7, 'memory whole-byte selectors need a larger index'
            slots = [sel]
        elif sel <= 7:
            slots = range(8 + sel * 8, 8 + sel * 8 + 8)
        else:
            assert sel >= 0xc0
            slots = [8 + (sel & 63)]
        for slot in slots:
            cells.setdefault(slot, form)
    # Exact legacy-W tables can reuse an unchanged WIG selector group.
    # Keep unrelated groups distinct so established IDs and layouts stay stable.
    keys = {int(k): int(v) for k, v in KEYID_RE.findall(
        open(OUT + 'src/vec_keyid.def').read())}
    # The specialized legacy one-byte map consumes ModRM for grouped rows
    # only. Neither the flat forms nor the grouped forms have vector width.
    onebyte_keys = {str(keys[w]) for w in (0, 1)}
    for (kid, opcode), name in flat.items():
        if kid in onebyte_keys:
            assert not (form_flags[name] & 3), f'unexpected flat one-byte shape: {name}'
    for (kid, opcode), cells in groups.items():
        if kid in onebyte_keys:
            assert all(form_flags[name] == 1 for name in cells.values()), f'unexpected group: {opcode}'

    legacy_parent = {}
    for base in range(0, 4 * 4 * 3, 3):
        wig = keys.get(base + 2, 0xff)
        for w in (0, 1):
            exact = keys.get(base + w, 0xff)
            if wig != 0xff and exact not in (0xff, wig):
                legacy_parent[exact] = wig
    indices = {}
    count = 0
    with open(OUT + 'src/vec_groups.def', 'w') as f:
        f.write('/* Direct ModRM selectors. Generated by simd/gen_emitters.py. */\n')
        for (kid, opcode), cells in groups.items():
            parent = (str(legacy_parent.get(int(kid), -1)), opcode)
            group = indices.get(parent)
            reuse = group is not None and groups[parent] == cells
            if not reuse:
                group = count
                count += 1
            indices[(kid, opcode)] = group
            f.write(f'PNO_VEC_GROUP({kid}, {opcode}, {group})\n')
            if not reuse:
                for slot, form in sorted(cells.items()):
                    f.write(f'PNO_VEC_SELECT({group}, {slot}, {form})\n')
    with open(OUT + 'inc/pno/vec_emit_count.h', 'a') as f:
        f.write(f'#define PNO_VEC_GROUP_COUNT {count}\n')


def render_emitter_body(op, sc, mem_w, bcast_w, names, memory_helper,
                        sib_shape, split_imm_shape):
    """Render the canonical C body for one emitter cluster."""
    lines = [
        '    uint16_t vec_width = (uint16_t)info;\n',
        '    uint32_t tag = (uint32_t)(info >> 16);\n',
        '    pno_dec_mode_t mode = (pno_dec_mode_t)(tag & 255u);\n',
        '    unsigned fam = (tag >> 8) & 255u;\n',
        '    uint8_t opcode = (uint8_t)(tag >> 16);\n',
        '    int rc;\n',
        '    (void)tx; (void)mode; (void)pfx; (void)fam; (void)opcode; (void)start_ip;\n',
        '    (void)modrm; (void)vec_width; (void)rc; (void)out;\n',
    ]
    # Scalar memory loads and compares reserve VEX.vvvv. Check it
    # in this shape, before addressing reads or output stores.
    # Use flat dispatch so the checked ModRM reader keeps TOO_LONG
    # before TRUNCATED at byte 15. The register sibling is valid but
    # not implemented; distinguish it from an invalid memory form.
    # MOVHLPS shares its opcode with an unimplemented memory load.
    # Reject that sibling before stores; keep the flat ModRM read.
    # Newly covered legacy forms reject LOCK before operand stores.
    if op in ('FDIVR_REVERSE', 'FFREEP', 'FNSTSW_MEM', 'F2XM1', 'FDIVR', 'UNPCKHPD'):
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
    if op == 'PEXTRW':
        # Legacy extract uses ModRM.rm plus REX.B, not opcode bits.
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
    if op == 'MOVHLPS':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_UNSUPPORTED;\n')
    if 'VMOVSD_RV_ME' in names:
        lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_UNSUPPORTED;\n')
    if op in ('VPERMILPD', 'VCOMISD') or 'VMOVSD_RV_ME' in names:
        lines.append('    if (pfx->vex_vvvv != 0) return PNO_DEC_INVALID;\n')
    if op == 'VPERMILPD':
        lines.append('    if (pfx->vex_w) return PNO_DEC_INVALID;\n')
    if op == 'VEXTRACTPS':
        lines.append('    if (pfx->vex_vvvv != 0 || pfx->vex_l != 0) return PNO_DEC_INVALID;\n')
        # Match the existing mixed GPR/vector conversion policy.
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'VSTMXCSR':
        lines.append('    if (pfx->vex_vvvv != 0 || pfx->vex_l != 0) return PNO_DEC_INVALID;\n')
    if op == 'VCVTTSD2SI':
        lines.append('    if (pfx->vex_vvvv != 0) return PNO_DEC_INVALID;\n')
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'VCVTSI2SD':
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    stores = []
    # /is4 is physically after ModRM/SIB/displacement, even for
    # W1 forms where it names operand 2 and memory is operand 3.
    parse_order = sorted(range(4), key=lambda i: sc[i][0] == 'PNO_SRC_IS4')
    for i in parse_order:
        src, cls = sc[i]
        parse, store = slot_lines(
            i, op, src, cls, mem_w, bcast_w, memory_helper,
            known_vec_width=sib_shape, memory_only=split_imm_shape)
        for line in parse:
            lines.append('    ' + line + '\n')
        stores.extend(store)
    lines.append('    uint8_t len = (uint8_t)(tx->cur - tx->start);\n')
    # All immediate reads have succeeded before committing memory.
    # Fix up the committed value using the final length. The split
    # shape handles IP-relative operands in its separate entry.
    defer_fixup = any(src == 'PNO_SRC_IMM' for src, _ in sc)
    if not defer_fixup:
        for i, (src, cls) in enumerate(sc):
            if src == 'PNO_SRC_RM' and cls in (
                    'PNO_RC_GPR', 'PNO_RC_MEM', 'PNO_RC_VEC', 'PNO_RC_MMX'):
                lines.append('    if (pno_mod(modrm) != 3) {\n'
                             f'        pno_reg_t base = mem_{i}.value.mem.base;\n'
                             '        if (base == PNO_REG_RIP || base == PNO_REG_EIP)\n'
                             f'            pno_fixup_ip_rel(&mem_{i}.value.mem, start_ip, len);\n'
                             '    }\n')
    lines.append('    /* No input reads or classified failures below this point. */\n')
    for line in stores:
        lines.append('    ' + line + '\n')
    if defer_fixup and not split_imm_shape:
        for i, (src, cls) in enumerate(sc):
            if src == 'PNO_SRC_RM' and cls in (
                    'PNO_RC_GPR', 'PNO_RC_MEM', 'PNO_RC_VEC', 'PNO_RC_MMX'):
                payload = f'out->opd[{i}].value.mem'
                if sib_shape:
                    fixup = (f'{payload}.disp = pno_ip_rel_disp('
                             f'start_ip, len, {payload}.disp, base)')
                else:
                    fixup = f'pno_fixup_ip_rel(&{payload}, start_ip, len)'
                lines.append('    if (pno_mod(modrm) != 3) {\n'
                             f'        pno_reg_t base = mem_{i}.value.mem.base;\n'
                             '        if (base == PNO_REG_RIP || base == PNO_REG_EIP)\n'
                             f'            {fixup};\n'
                             '    }\n')
    nops = sum(1 for src, _ in sc if src not in ('PNO_SRC_NONE', 'PNO_SRC_DISCARD'))
    lines.append('    {\n')
    if nops < 4:
        lines.append(f'        for (int j_ = {nops}; j_ < 4; j_++)\n'
                     f'            out->opd[j_].kind = PNO_OPD_NONE;\n')
    lines.append('        return (int)len;\n'
                 '    }\n')
    return ''.join(lines)


def render_probe_body(op, sc, names):
    """Render the canonical probe-only C body for one emitter cluster.

    Preserves every validation check and fallible input byte read in exact
    parse_order while skipping operand writes, register decoding, IP-relative
    fixups, and EVEX displacement scaling.
    """
    lines = [
        '    uint32_t tag = (uint32_t)(info >> 16);\n',
        '    pno_dec_mode_t mode = (pno_dec_mode_t)(tag & 255u);\n',
        '    int rc;\n',
        '    (void)tx; (void)mode; (void)pfx; (void)modrm; (void)rc;\n',
    ]
    if op in ('FDIVR_REVERSE', 'FFREEP', 'FNSTSW_MEM', 'F2XM1', 'FDIVR', 'UNPCKHPD'):
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
    if op == 'PEXTRW':
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
    if op == 'MOVHLPS':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_UNSUPPORTED;\n')
    if 'VMOVSD_RV_ME' in names:
        lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_UNSUPPORTED;\n')
    if op in ('VPERMILPD', 'VCOMISD') or 'VMOVSD_RV_ME' in names:
        lines.append('    if (pfx->vex_vvvv != 0) return PNO_DEC_INVALID;\n')
    if op == 'VPERMILPD':
        lines.append('    if (pfx->vex_w) return PNO_DEC_INVALID;\n')
    if op == 'VEXTRACTPS':
        lines.append('    if (pfx->vex_vvvv != 0 || pfx->vex_l != 0) return PNO_DEC_INVALID;\n')
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'VSTMXCSR':
        lines.append('    if (pfx->vex_vvvv != 0 || pfx->vex_l != 0) return PNO_DEC_INVALID;\n')
    if op == 'VCVTTSD2SI':
        lines.append('    if (pfx->vex_vvvv != 0) return PNO_DEC_INVALID;\n')
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'VCVTSI2SD':
        lines.append('    if (pfx->vex_w && mode != PNO_DEC_MODE_64) return PNO_DEC_UNSUPPORTED;\n')
    parse_order = sorted(range(4), key=lambda i: sc[i][0] == 'PNO_SRC_IS4')
    for i in parse_order:
        src, cls = sc[i]
        if src in ('PNO_SRC_NONE', 'PNO_SRC_REG', 'PNO_SRC_VVVV', 'PNO_SRC_OPC'):
            continue
        if src in ('PNO_SRC_IS4', 'PNO_SRC_IMM'):
            lines.append(f'    uint8_t imm_{i};\n')
            lines.append(f'    rc = pno_tx_read_u8(tx, &imm_{i});\n')
            lines.append('    if (rc) return rc;\n')
            continue
        if src == 'PNO_SRC_DISCARD':
            if op == 'F2XM1':
                continue
            lines.append('    if (pno_mod(modrm) != 3) {\n'
                         '        rc = pno_vec_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                         '                                    pno_address_width(mode, pfx));\n'
                         '        if (rc) return rc;\n'
                         '    }\n')
            continue
        assert src == 'PNO_SRC_RM', f'unhandled src {src}'
        if cls in ('PNO_RC_X87', 'PNO_RC_MASK'):
            lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
        elif cls == 'PNO_RC_MEM':
            lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_INVALID;\n'
                         '    rc = pno_vec_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                         '                                pno_address_width(mode, pfx));\n'
                         '    if (rc) return rc;\n')
        else:
            assert cls in ('PNO_RC_GPR', 'PNO_RC_VEC', 'PNO_RC_MMX'), cls
            lines.append('    if (pno_mod(modrm) != 3) {\n'
                         '        rc = pno_vec_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                         '                                    pno_address_width(mode, pfx));\n'
                         '        if (rc) return rc;\n'
                         '    }\n')
    lines.append('    return (int)(tx->cur - tx->start);\n')
    return ''.join(lines)


def main():
    # Public descriptor flags and the packed emitter flags must agree.
    metadata = open(OUT + 'src/dec_tables.c').read().split(
        '#define PNO_VEC_WIDTH_FIXED(op)', 1)[1].split(
        '#define PNO_VEC_BROADCAST_WIDTH', 1)[0]
    assert set(re.findall(r'PNO_OP_(\w+)', metadata)) == WIDTH_FIXED_OPS
    bake_keyid()
    forms = load_forms()
    clusters = cluster(forms)

    # Deduplicate clusters that render to identical canonical C emitter bodies.
    emitters = OrderedDict()
    for key, names in clusters.items():
        op, sc, mem_w, bcast_w = key
        # A cold call adds spills to the small two-operand vector shapes.
        # Keep their parser visible; share the 16-bit branch in larger
        # layouts to control code size without taxing common moves.
        active = [(s, c) for s, c in sc if s != 'PNO_SRC_NONE']
        short_vec_rm = len(active) == 2 and set(active) == {
            ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_VEC')}
        memory_helper = 'pno_modrm_mem' if short_vec_rm else 'pno_vec_modrm_mem'
        sib_shape = sc == (
            ('PNO_SRC_REG', 'PNO_RC_VEC'),
            ('PNO_SRC_VVVV', 'PNO_RC_VEC'),
            ('PNO_SRC_RM', 'PNO_RC_VEC'),
            ('PNO_SRC_IMM', 'PNO_RC_IMM'))
        if sib_shape:
            memory_helper = 'pno_vec_modrm_mem_sib'
        short64 = (short_vec_rm and not mem_w and not bcast_w
                   and op not in ('VCOMISD', 'UNPCKHPD'))
        if op in ('VCOMISD', 'UNPCKHPD'):
            memory_helper = 'pno_vec_modrm_mem'
        split_imm_shape = sib_shape and not op and not mem_w and not bcast_w
        extension = (op in ('VPERMILPD', 'PEXTRW', 'FDIVR_REVERSE', 'VEXTRACTPS', 'FFREEP', 'FNSTSW_MEM', 'F2XM1', 'FDIVR', 'UNPCKHPD', 'VCOMISD',
                            'VSTMXCSR', 'VCVTTSD2SI', 'VCVTSI2SD')
                     or 'VMOVSD_RV_ME' in names
                     or any(src == 'PNO_SRC_IS4' for src, _ in sc))
        body = render_emitter_body(
            op, sc, mem_w, bcast_w, names, memory_helper,
            sib_shape, split_imm_shape)
        probe_body = render_probe_body(op, sc, names)
        dedup_key = (body, short64, split_imm_shape)
        if dedup_key in emitters:
            entry = emitters[dedup_key]
            assert entry['probe_body'] == probe_body
            entry['names'].extend(names)
            entry['extension'] = entry['extension'] and extension
        else:
            emitters[dedup_key] = {
                'body': body,
                'probe_body': probe_body,
                'names': list(names),
                'short64': short64,
                'split_imm_shape': split_imm_shape,
                'extension': extension,
            }

    probe_emitters = OrderedDict()
    for entry in emitters.values():
        pbody = entry['probe_body']
        if pbody not in probe_emitters:
            probe_emitters[pbody] = len(probe_emitters) + 1
        entry['probe_id'] = probe_emitters[pbody]

    with open(OUT + 'src/vec_emitters.def', 'w') as f:
        f.write('/* Straight-line SIMD operand emitters. Generated by\n'
                ' * research/decoder/simd/gen_emitters.py from vec_forms.def;\n'
                ' * included by dec_vec.c after its static helpers. Do not edit. */\n')
        for hid, entry in enumerate(emitters.values(), start=1):
            body = entry['body']
            names = entry['names']
            short64 = entry['short64']
            split_imm_shape = entry['split_imm_shape']
            extension = entry['extension']
            # Keep targeted inlining only on the verified hot fast paths
            # (short64 64-bit entry and split_imm_shape direct dispatch).
            attr = 'inline __attribute__((always_inline)) ' if short64 else ''
            name = f'pno_vec_emit_body_h{hid}' if short64 else f'pno_vec_emit_h{hid}'
            if split_imm_shape:
                # Bound terminal expansion: keep general memory parsing
                # out of the caller while exposing the small IP/reg exits.
                attr = '__attribute__((noinline)) '
                name = f'pno_vec_emit_h{hid}_memory'
            storage = 'static '
            if extension:
                attr = '__attribute__((noinline, section(".pno_decode_ext"))) '
                storage = ''
                f.write('#ifndef PNO_VEC_EXT_IMPL\n'
                        f'int {name}(pno_dec_tx_t *, const pno_pfx_t *, uint64_t,\n'
                        '    pno_ins_t *, uint8_t, uint64_t);\n'
                        '#else\n')
            else:
                f.write('#ifndef PNO_VEC_EXT_IMPL\n')
            f.write(f'{storage}{attr}int {name}(\n'
                    '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,\n'
                    '    pno_ins_t *out, uint8_t modrm, uint64_t info) {\n')
            f.write(body)
            f.write('}\n\n')
            if split_imm_shape:
                # Export the clustered identity for the bounded direct caller.
                # Keep the generic 16-bit/non-SIB frame off the common SIB
                # path. The direct entry retains raw bytes until imm succeeds.
                f.write(f'static __attribute__((noinline)) int pno_vec_emit_h{hid}_sib(\n'
                        '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,\n'
                        '    pno_ins_t *out, uint8_t modrm, uint64_t info) {\n'
                        '    /* Classify ModRM before repeating mode work in fallback. */\n'
                        '    if ((modrm & 7u) != 4 || (unsigned)(pno_mod(modrm) - 1u) >= 2u)\n'
                        f'        return pno_vec_emit_h{hid}_memory(tx, pfx, start_ip, out, modrm, info);\n'
                        '    pno_dec_mode_t mode = (pno_dec_mode_t)((info >> 16) & 255u);\n'
                        '    /* Other modes retain the shared memory parser. */\n'
                        '    if (__builtin_expect(mode != PNO_DEC_MODE_64, 0))\n'
                        f'        return pno_vec_emit_h{hid}_memory(tx, pfx, start_ip, out, modrm, info);\n'
                        '    return pno_vec_emit_sib_imm(tx, pfx, out, modrm, info, pno_address_width(mode, pfx));\n'
                        '}\n\n')
                f.write(f'#define PNO_VEC_IMM_EMIT_ID {hid}u\n'
                        f'#define PNO_VEC_IMM_EMITTER pno_vec_emit_h{hid}\n')
                f.write(f'static inline __attribute__((always_inline)) int pno_vec_emit_h{hid}(\n'
                        '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,\n'
                        '    pno_ins_t *out, uint8_t modrm, uint64_t info) {\n'
                        '    if (modrm >= 0xc0)\n'
                        '        return pno_vec_emit_reg_imm(tx, pfx, start_ip, out, modrm, info);\n'
                        '    if ((modrm & 0xc7) == 5 && ((info >> 16) & 255u) == PNO_DEC_MODE_64)\n'
                        '        return pno_vec_emit_ip_imm(tx, pfx, start_ip, out, modrm, info);\n'
                        f'    return pno_vec_emit_h{hid}_sib(tx, pfx, start_ip, out, modrm, info);\n'
                        '}\n\n')
            if short64:
                # Keep bitness selection local to these two shapes. No branch
                # or second function table is added to other vector paths.
                for suffix, attr, which in [
                        ('_other_mode', '__attribute__((noinline)) ', 'other'),
                        ('', '__attribute__((flatten)) ', 'entry')]:
                    f.write(f'static {attr}int pno_vec_emit_h{hid}{suffix}(\n'
                            '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,\n'
                            '    pno_ins_t *out, uint8_t modrm, uint64_t info) {\n'
                            '    pno_dec_mode_t mode = (pno_dec_mode_t)((info >> 16) & 255u);\n')
                    if which == 'entry':
                        f.write('    if (__builtin_expect(mode != PNO_DEC_MODE_64, 0))\n'
                                f'        return pno_vec_emit_h{hid}_other_mode(tx, pfx, start_ip, out,\n'
                                '                                         modrm, info);\n')
                    selected = 'mode' if which == 'other' else 'PNO_DEC_MODE_64'
                    f.write(f'    return pno_vec_emit_body_h{hid}(tx, pfx, start_ip, out, modrm,\n'
                            f'                                 (info & ~(255ull << 16)) | ((uint64_t){selected} << 16));\n'
                            '}\n\n')
            if 'FSTP_MS' in names:
                f.write(f'#define PNO_X87_FSTP_EMITTER pno_vec_emit_h{hid}\n')
            if 'FXCH_MS_MS' in names:
                f.write(f'#define PNO_X87_FXCH_EMITTER pno_vec_emit_h{hid}\n')
            f.write('#endif /* PNO_VEC_EXT_IMPL */\n\n')
        f.write('#ifndef PNO_VEC_EXT_IMPL\n')
        f.write('/* info: width[15:0], mode[23:16], family[31:24], opcode[39:32]. */\n')
        f.write('typedef int (*pno_vec_emit_fn_t)(\n'
                '    pno_dec_tx_t *, const pno_pfx_t *, uint64_t, pno_ins_t *,\n'
                '    uint8_t, uint64_t);\n')
        f.write('static const pno_vec_emit_fn_t pno_vec_emit_fn[] = {\n')
        for hid in range(1, len(emitters) + 1):
            f.write(f'    pno_vec_emit_h{hid},\n')
        f.write('    /* Selector-specific m80 memory constructor; see dec_tables.c. */\n')
        f.write('    pno_x87_m80,\n')
        f.write('};\n')
        f.write('_Static_assert(sizeof(pno_vec_emit_fn) / sizeof(pno_vec_emit_fn[0])\n'
                '               == PNO_VEC_EMIT_X87_M80, "m80 emitter index must be last");\n\n')
        f.write('/* Deduplicated probe-only SIMD emitters: skip operand writes,\n'
                ' * register decoding, IP fixups, and EVEX displacement scaling. */\n')
        for pbody, pid in probe_emitters.items():
            f.write(f'static __attribute__((section(".pno_probe_vec"))) int pno_vec_probe_p{pid}(\n'
                    '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t modrm, uint64_t info) {\n')
            f.write(pbody)
            f.write('}\n\n')
        f.write('static __attribute__((section(".pno_probe_vec"))) int pno_x87_m80_probe(\n'
                '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint8_t modrm, uint64_t info) {\n'
                '    pno_dec_mode_t mode = (pno_dec_mode_t)((info >> 16) & 255u);\n'
                '    int rc = pno_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                '                                pno_address_width(mode, pfx));\n'
                '    if (rc) return rc;\n'
                '    return (int)(tx->cur - tx->start);\n'
                '}\n\n')
        f.write('typedef int (*pno_vec_probe_fn_t)(\n'
                '    pno_dec_tx_t *, const pno_pfx_t *, uint8_t, uint64_t);\n')
        f.write('static const pno_vec_probe_fn_t pno_vec_probe_fn[] = {\n')
        for entry in emitters.values():
            f.write(f'    pno_vec_probe_p{entry["probe_id"]},\n')
        f.write('    pno_x87_m80_probe,\n')
        f.write('};\n')
        f.write('_Static_assert(sizeof(pno_vec_probe_fn) / sizeof(pno_vec_probe_fn[0])\n'
                '               == PNO_VEC_EMIT_X87_M80, "m80 probe emitter index must be last");\n')
        f.write('#endif /* PNO_VEC_EXT_IMPL */\n')

    form_flags = {}
    with open(OUT + 'src/vec_emit_tab.def', 'w') as f:
        f.write('/* Vector form -> (emitter id | flags << 8). Generated; 0 = none.\n'
                ' * Flags: 1 ModRM, 2 vector operand, 4 fixed 128-bit width. */\n')
        for hid, entry in enumerate(emitters.values(), start=1):
            for name in entry['names']:
                op, sc = forms[name]
                fl = 0
                if any(s in ('PNO_SRC_REG', 'PNO_SRC_RM', 'PNO_SRC_DISCARD')
                       for s, _ in sc):
                    fl |= 1
                if any(c == 'PNO_RC_VEC' for _, c in sc):
                    fl |= 2
                if op in WIDTH_FIXED_OPS:
                    fl |= 4
                form_flags[name] = fl
                f.write(f'PNO_VEC_EMIT_ROW({name}, {hid}, {fl})\n')

    with open(OUT + 'inc/pno/vec_emit_count.h', 'w') as f:
        f.write('/* Generated count; see research/decoder/simd/gen_emitters.py. */\n')
        f.write(f'#define PNO_VEC_EMIT_COUNT {len(emitters)}\n')
    emit_groups(form_flags)

    print(f'forms={len(forms)} clusters={len(clusters)} emitters={len(emitters)}')


if __name__ == '__main__':
    main()
