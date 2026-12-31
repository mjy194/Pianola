#!/usr/bin/env python3
"""Generate straight-line SIMD operand emitters from unified vec_forms.def.

All per-form metadata (fixed width, memory width, broadcast width, tuple type,
EVEX/VEX constraints, VSIB) is read directly from src/vec_forms.def (single
source of truth emitted by emit.py). Emitters are clustered by operand shape
while EVEX tuple scaling and validation use pno_vec_meta[form] / pno_form_descs[form],
keeping emitter count and .text size compact.
"""
import re
from collections import OrderedDict
from pathlib import Path

OUT = str(Path(__file__).resolve().parents[3] / 'pno') + '/'

FORM_RE = re.compile(
    r'PNO_VEC_FORM\((\w+),\s*PNO_OP_(\w+),\s*(\d+),\s*PNO_ISA_(\w+),'
    r'\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(\w+),\s*(0x[0-9a-fA-F]+u?|\d+),\s*(0x[0-9a-fA-F]+u?|\d+),'
    r'\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+)\)'
)

VM_VSIB            = 1 << 9
VM_GATHER_NO_ALIAS = 1 << 10
VM_VSIB_HALF       = 1 << 13

# Only legacy/x87/special register-order ops that genuinely inspect the opcode
# or ST0 register ordering need special emitter keys.
SPECIAL_OPS = {
    'PEXTRW',
    'FDIVR_REVERSE',
    'FFREEP',
    'FNSTSW_MEM',
    'CRC32_RM8',
    'F2XM1', 'FDIVR', 'UNPCKHPD',
    'MOVMSKPS', 'MOVMSKPD', 'MOVHLPS', 'MOVHPS_RV_ME', 'PMOVMSKB',
    'FXCH', 'FUCOMI', 'FUCOMIP', 'FCOMI', 'FCOMIP', 'FCMOVE',
    'FADD', 'FDIV', 'FMUL', 'FADDP', 'FMULP', 'FSUBP', 'FSUBRP', 'FDIVP',
}
ST0_FIRST = {'FDIVR', 'FXCH', 'FUCOMI', 'FUCOMIP', 'FCOMI', 'FCOMIP', 'FCMOVE',
             'FADD', 'FDIV', 'FMUL'}
ST0_SECOND = {'FDIVR_REVERSE', 'FADDP', 'FMULP', 'FSUBP', 'FSUBRP', 'FDIVP'}


def load_forms():
    forms = OrderedDict()
    for m in FORM_RE.finditer(open(OUT + 'src/vec_forms.def').read()):
        sc = tuple((m.group(12 + 2 * i).strip(), m.group(13 + 2 * i).strip())
                   for i in range(4))
        forms[m.group(1)] = {
            'name': m.group(1),
            'op': m.group(2),
            'nops': int(m.group(3)),
            'isa': m.group(4),
            'gpr_w': int(m.group(5)),
            'fixed128': int(m.group(6)),
            'mem_w': int(m.group(7)),
            'bcast_w': int(m.group(8)),
            'tt': m.group(9),
            'l_mask': int(m.group(10).rstrip('u'), 0),
            'vflags': int(m.group(11).rstrip('u'), 0),
            'sc': sc,
        }
    return forms


def cluster(forms):
    out = OrderedDict()
    for name, fd in forms.items():
        op = fd['op']
        sc = fd['sc']
        vflags = fd['vflags']
        emission_op = {
            'MOVUPD': 'UNPCKHPD',
            'SUBPD': 'UNPCKHPD',
            'DIVPD': 'UNPCKHPD',
            'PACKUSWB': 'UNPCKHPD',
            'PINSRW': 'UNPCKHPD',
            'PSRLW': 'UNPCKHPD',
            'PSLLW': 'UNPCKHPD',
            'PSRLD': 'UNPCKHPD',
            'POPCNT': 'UNPCKHPD',
            'ADCX': 'UNPCKHPD',
            'ADOX': 'UNPCKHPD',
            'CRC32': 'UNPCKHPD',
            'XEND': 'F2XM1',
            'FCMOVB': 'FDIVR',
            'FCMOVU': 'FDIVR',
            'FCMOVNB': 'FDIVR',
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
            'MAXSD': 'UNPCKHPD',
            'FLDLN2': 'F2XM1',
            'FXTRACT': 'F2XM1',
            'FYL2X': 'F2XM1',
            'FPREM': 'F2XM1',
            'FCMOVNU': 'FDIVR',
            'FSUBR': 'FADD', 'FSUB': 'FADD', 'FDIVRP': 'FDIVP',
            'FCMOVNE': 'FCMOVE', 'FCMOVNBE': 'FCMOVE',
        }.get(op, op)
        if name in ("FADD_M32", "FADD_M64", "FSUB_M32", "FSUB_M64", "FSUBR_M32"):
            emission_op = "FMUL"
        if name == 'FDIVR_STI_ST0':
            emission_op = 'FDIVR_REVERSE'
        if name in ('FDIV_M64', 'FDIV_M32', 'FST_M64', 'FDIVR_M32', 'FDIVR_M64', 'FSUBR_M64', 'FNSTSW_M16'):
            emission_op = 'FNSTSW_MEM'
        if name in ('CRC32_RG32_MG8', 'CRC32_RG64_MG8'):
            emission_op = 'CRC32_RM8'
        if name == 'MOVHPS_RV_ME':
            emission_op = 'MOVHPS_RV_ME'

        is_vsib = bool(vflags & VM_VSIB)
        gather_no_alias = bool(vflags & VM_GATHER_NO_ALIAS)
        vsib_half = bool(vflags & VM_VSIB_HALF)
        key = (
            emission_op if emission_op in SPECIAL_OPS else '',
            sc,
            is_vsib,
            gather_no_alias,
            vsib_half,
        )
        out.setdefault(key, []).append(name)
    return out


def st0_cond(op, which):
    if which == 'first':
        if op in ('FADD', 'FDIV', 'FMUL'):
            return '(opcode == 0xd8)'
        return '1' if op in ST0_FIRST else '0'
    if op in ('FADD', 'FDIV', 'FMUL'):
        return '(opcode == 0xdc)'
    return '1' if op in ST0_SECOND else '0'


def register_slot_lines(i, op, s, c):
    k = f'out->opd_kind[{i}]'
    r = f'out->reg[{i}]'
    if s == 'PNO_SRC_NONE':
        return []
    if s == 'PNO_SRC_REG':
        L = [f'{k} = PNO_OPD_REG;']
        if c == 'PNO_RC_X87':
            take = st0_cond(op, 'first') if i == 0 else (
                st0_cond(op, 'second') if i == 1 else '0')
            L.append(f'{r} = ({take}) ? PNO_REG_ST0'
                     f' : pno_vec_reg(PNO_RC_X87, pno_rm(modrm));')
            return L
        if c == 'PNO_RC_GPR':
            L.append(f'{r} = pno_gpr(pfx->rex & PNO_REX_R, pno_reg(modrm));')
            return L
        if op in ('MOVMSKPS', 'MOVMSKPD', 'MOVHLPS', 'PMOVMSKB') and i == 1:
            ext = ' + pno_rm_ext(pfx)' if c == 'PNO_RC_VEC' else ''
            L.append(f'{r} = pno_vec_reg({c}, pno_rm(modrm){ext});')
            return L
        ext = ' + pno_reg_ext(pfx)' if c == 'PNO_RC_VEC' else ''
        L.append(f'{r} = pno_vec_reg({c}, pno_reg(modrm){ext});')
        return L
    if s == 'PNO_SRC_VVVV':
        return [f'{k} = PNO_OPD_REG;',
                f'{r} = pno_vec_reg({c}, pno_vvvv(pfx, mode));']
    if s == 'PNO_SRC_OPC':
        return [f'{k} = PNO_OPD_REG;',
                f'{r} = pno_vec_reg({c}, (unsigned)(opcode & 7));']
    raise AssertionError(f'non-register source {s}')


def slot_lines(i, op, s, c, is_vsib, gather_no_alias, vsib_half,
               memory_helper, memory_only=False, stage_mem=False, sc=None):
    k = f'out->opd_kind[{i}]'
    r = f'out->reg[{i}]'
    if s in ('PNO_SRC_NONE', 'PNO_SRC_REG', 'PNO_SRC_VVVV', 'PNO_SRC_OPC'):
        return [], register_slot_lines(i, op, s, c)
    if s == 'PNO_SRC_IS4':
        return ([f'uint8_t is4_{i};',
                 f'rc = pno_tx_read_u8(tx, &is4_{i});',
                 'if (rc) return rc;'],
                [f'{k} = PNO_OPD_REG;',
                 f'{r} = pno_vec_reg(PNO_RC_VEC, (is4_{i} >> 4) & (mode == PNO_DEC_MODE_64 ? 15 : 7));'])
    if s == 'PNO_SRC_IMM':
        return ([f'uint8_t imm_{i};',
                 f'rc = pno_tx_read_u8(tx, &imm_{i});',
                 'if (rc) return rc;'],
                [f'{k} = PNO_OPD_IMM;', f'out->imm = imm_{i};'])
    if s == 'PNO_SRC_DISCARD':
        if op == 'F2XM1':
            return [], []
        return (['if (pno_mod(modrm) != 3) {',
                 '    pno_ins_t sink;',
                 '    uint8_t addr_width = pno_address_width(mode, pfx);',
                 f'    rc = {memory_helper}(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, &sink);',
                 '    if (rc) return rc;', '}'], [])
    assert s == 'PNO_SRC_RM', f'unhandled src {s}'

    # VSIB memory operand (VGATHER*, VPGATHER*, VSCATTER*, VPSCATTER*)
    if is_vsib and c == 'PNO_RC_MEM':
        use_stage = stage_mem or gather_no_alias
        temp = f'mem_{i}'
        target = f'&{temp}' if use_stage else 'out'
        parse = [f'pno_ins_t {temp};'] if use_stage else []
        vw_expr = '(vec_width == 512u ? 256u : 128u)' if vsib_half else '(vec_width ? vec_width : 128u)'
        parse.extend([
            'uint8_t addr_width = pno_address_width(mode, pfx);',
            'uint8_t vidx_ = 0;',
            f'rc = pno_vec_modrm_vsib(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, (uint16_t){vw_expr}, &vidx_, {target});',
            'if (rc) return rc;',
        ])
        if gather_no_alias:
            # Check dest != idx; for 3-op VEX gather also check dest != mask && mask != idx.
            has_vvvv = any(ss == 'PNO_SRC_VVVV' for ss, _ in (sc or ()))
            parse.append('unsigned g_dest_ = pno_reg(modrm) + pno_reg_ext(pfx);')
            if has_vvvv:
                parse.append('unsigned g_mask_ = pno_vvvv(pfx, mode);')
                parse.append('if (g_dest_ == vidx_ || g_dest_ == g_mask_ || g_mask_ == vidx_) return PNO_DEC_INVALID;')
            else:
                parse.append('if (g_dest_ == vidx_) return PNO_DEC_INVALID;')
        parse.append(f'pno_vec_scale_disp_form(pfx, pno_mod(modrm), form_id, vec_width, {target});')
        if use_stage:
            store_mem = [
                f'{k} = PNO_OPD_MEM;',
                f'out->mem_flags = {temp}.mem_flags;',
                f'out->mem_base = {temp}.mem_base;',
                f'out->mem_index = {temp}.mem_index;',
                f'out->mem_segment = {temp}.mem_segment;',
                f'out->mem_disp = {temp}.mem_disp;',
            ]
        else:
            store_mem = [f'{k} = PNO_OPD_MEM;']
        return parse, store_mem

    if c == 'PNO_RC_X87':
        take = st0_cond(op, 'first') if i == 0 else (
            st0_cond(op, 'second') if i == 1 else '0')
        value = f'({take}) ? PNO_REG_ST0 : pno_vec_reg(PNO_RC_X87, pno_rm(modrm))'
        return (['if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;'],
                [f'{k} = PNO_OPD_REG;', f'{r} = {value};'])

    assert c in ('PNO_RC_GPR', 'PNO_RC_MEM', 'PNO_RC_VEC', 'PNO_RC_MMX', 'PNO_RC_MASK'), c
    temp = f'mem_{i}'
    target = f'&{temp}' if stage_mem else 'out'
    parse = [f'pno_ins_t {temp};'] if stage_mem else []
    if c == 'PNO_RC_MEM':
        parse.append('if (pno_mod(modrm) == 3) return PNO_DEC_INVALID;')
    elif not memory_only:
        parse.append('if (pno_mod(modrm) != 3) {')
    mem = ['uint8_t addr_width = pno_address_width(mode, pfx);',
           f'rc = {memory_helper}(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, {target});',
           'if (rc) return rc;',
           f'pno_vec_scale_disp_form(pfx, pno_mod(modrm), form_id, vec_width, {target});']
    indent = '' if c == 'PNO_RC_MEM' or memory_only else '    '
    parse.extend(indent + line for line in mem)
    if c != 'PNO_RC_MEM' and not memory_only:
        parse.append('}')
    if stage_mem:
        store_mem = [
            f'{k} = PNO_OPD_MEM;',
            f'out->mem_flags = {temp}.mem_flags;',
            f'out->mem_base = {temp}.mem_base;',
            f'out->mem_index = {temp}.mem_index;',
            f'out->mem_segment = {temp}.mem_segment;',
            f'out->mem_disp = {temp}.mem_disp;',
        ]
    else:
        store_mem = [f'{k} = PNO_OPD_MEM;']
    if c == 'PNO_RC_MEM' or memory_only:
        return parse, store_mem
    if c == 'PNO_RC_GPR':
        if op == 'CRC32_RM8':
            value = 'pno_reg8(pfx, pno_rm(modrm), pfx->rex & PNO_REX_B)'
        else:
            value = 'pno_gpr(pfx->rex & PNO_REX_B, pno_rm(modrm))'
    else:
        ext = ' + pno_rm_ext(pfx)' if c == 'PNO_RC_VEC' else ''
        value = f'pno_vec_reg({c}, pno_rm(modrm){ext})'
    store = ['if (pno_mod(modrm) == 3) {',
             f'    {k} = PNO_OPD_REG;', f'    {r} = {value};',
             '} else {']
    store.extend('    ' + line for line in store_mem)
    store.append('}')
    return parse, store


KEYID_RE = re.compile(r'PNO_VEC_KEYID\((\d+), (\d+)\)')


def bake_keyid():
    """Bake WIG fallback into W0/W1 slots and drop unreachable W=2 tables."""
    kid = {int(m.group(1)): int(m.group(2))
           for m in KEYID_RE.finditer(open(OUT + 'src/vec_keyid.def').read())}
    if len(kid) == 3 * 4 * 4 * 2:
        # Already baked to stride-2 (W0/W1 only); keep idempotent for CI checks.
        return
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
        row = (int(m.group(1)), int(m.group(2), 16),
               int(m.group(3)), int(m.group(4)), m.group(5))
        dtab_lines.append(row)
        seen_drow.add(row[:4])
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
                        # Do not overwrite an opcode that already has exact dtab rows
                        if any(dk == ex and dopc == opc for dk, dopc, _, _, _ in dtab_lines):
                            continue
                        tab.setdefault(ex, {}).setdefault(opc, form)
                    for (dk, dopc, sel, m3, form) in list(dtab_lines):
                        if dk == wig and dopc not in tab.get(ex, {}) and (ex, dopc, sel, m3) not in seen_drow:
                            dtab_lines.append((ex, dopc, sel, m3, form))
                            seen_drow.add((ex, dopc, sel, m3))

    # Compact to only keys reachable from w in (0, 1); drop unreachable WIG tables.
    packed2 = {}
    used_old = []
    used_set = set()
    for fam in range(3):
        for mp in range(4):
            for pp in range(4):
                for w in (0, 1):
                    old_p = ((fam * 4 + mp) * 4 + pp) * 3 + w
                    new_p = ((fam * 4 + mp) * 4 + pp) * 2 + w
                    ok = kid.get(old_p, 0xff)
                    packed2[new_p] = ok
                    if ok != 0xff and ok not in used_set:
                        used_set.add(ok)
                        used_old.append(ok)
    remap = {old_k: new_k for new_k, old_k in enumerate(used_old)}
    new_kid = {p: (remap[k] if k != 0xff else 0xff) for p, k in packed2.items()}
    new_tab = {remap[k]: v for k, v in tab.items() if k in remap}
    new_dtab = [(remap[dk], dopc, sel, m3, form)
                for (dk, dopc, sel, m3, form) in dtab_lines if dk in remap]

    with open(OUT + 'src/vec_keyid.def', 'w') as f:
        f.write('/* Packed encoding key -> dispatch table index. Generated. */\n')
        for p in range(3 * 4 * 4 * 2):
            f.write(f'PNO_VEC_KEYID({p}, {new_kid.get(p, 0xff)})\n')
    with open(OUT + 'src/vec_tab.def', 'w') as f:
        f.write('/* SIMD opcode -> form dispatch. Generated; see emit.py. */\n')
        for k in sorted(new_tab):
            for opc in sorted(new_tab[k]):
                f.write(f'PNO_VEC_ROW({k}, 0x{opc:02x}, {new_tab[k][opc]})\n')
    with open(OUT + 'src/vec_dtab.def', 'w') as f:
        f.write('/* SIMD ModRM.reg/mod-selected dispatch rows. Generated. */\n')
        for (dk, dopc, sel, m3, form) in new_dtab:
            f.write(f'PNO_VEC_DROW({dk}, 0x{dopc:02x}, {sel}, {m3}, {form})\n')
    with open(OUT + 'inc/pno/vec_count.h', 'w') as f:
        f.write('/* Generated counts; see research/decoder/simd/emit.py & gen_emitters.py. */\n')
        f.write(f'#define PNO_VEC_KEY_COUNT {len(used_old)}\n')
        f.write('#define PNO_VEC_KEY_PACKED 96\n')


def emit_groups(form_flags):
    """Index ModRM groups into compact 16-slot (uniform-by-reg) and 72-slot tables."""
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

    keys = {int(k): int(v) for k, v in KEYID_RE.findall(
        open(OUT + 'src/vec_keyid.def').read())}
    onebyte_keys = {str(keys[w]) for w in (0, 1)}
    for (kid, opcode), name in flat.items():
        if kid in onebyte_keys:
            assert not (form_flags[name] & 3), f'unexpected flat one-byte shape: {name}'
    for (kid, opcode), cells in groups.items():
        if kid in onebyte_keys:
            assert all(form_flags[name] == 1 for name in cells.values()), f'unexpected group: {opcode}'

    def is_uniform_reg(cells):
        for r in range(8):
            vals = {cells.get(8 + r * 8 + rm) for rm in range(8)}
            if len(vals) > 1:
                return False
        return True

    # Deduplicate identical selector tables (keeping legacy DB in groups72 for m80 assert)
    db_kid = str(keys[0])
    sig16_to_group = {}
    sig72_to_group = {}
    count16 = 0
    count72 = 0
    with open(OUT + 'src/vec_groups.def', 'w') as f:
        f.write('/* Direct ModRM selectors (16-slot uniform-by-reg and 72-slot full). Generated by simd/gen_emitters.py. */\n')
        for (kid, opcode), cells in groups.items():
            is_db = (kid == db_kid and opcode == '0xdb')
            if not is_db and is_uniform_reg(cells):
                cells16 = {}
                for s in range(8):
                    if s in cells:
                        cells16[s] = cells[s]
                for r in range(8):
                    if (8 + r * 8) in cells:
                        cells16[8 + r] = cells[8 + r * 8]
                sig = tuple(sorted(cells16.items()))
                if sig in sig16_to_group:
                    group = sig16_to_group[sig]
                    reuse = True
                else:
                    group = count16
                    count16 += 1
                    sig16_to_group[sig] = group
                    reuse = False
                f.write(f'PNO_VEC_GROUP16({kid}, {opcode}, {group})\n')
                if not reuse:
                    for slot, form in sorted(cells16.items()):
                        f.write(f'PNO_VEC_SELECT16({group}, {slot}, {form})\n')
            else:
                sig = ('DB',) if is_db else tuple(sorted(cells.items()))
                if sig in sig72_to_group:
                    group = sig72_to_group[sig]
                    reuse = True
                else:
                    group = count72
                    count72 += 1
                    sig72_to_group[sig] = group
                    reuse = False
                f.write(f'PNO_VEC_GROUP72({kid}, {opcode}, {group})\n')
                if not reuse:
                    for slot, form in sorted(cells.items()):
                        f.write(f'PNO_VEC_SELECT72({group}, {slot}, {form})\n')
    with open(OUT + 'inc/pno/vec_emit_count.h', 'a') as f:
        f.write(f'#define PNO_VEC_GROUP16_COUNT {count16}\n')
        f.write(f'#define PNO_VEC_GROUP72_COUNT {count72}\n')


def render_emitter_body(op, sc, is_vsib, gather_no_alias, vsib_half,
                        memory_helper, split_imm_shape):
    lines = [
        '    uint16_t vec_width = (uint16_t)info;\n',
        '    uint32_t tag = (uint32_t)(info >> 16);\n',
        '    pno_dec_mode_t mode = (pno_dec_mode_t)(tag & 255u);\n',
        '    unsigned fam = (tag >> 8) & 255u;\n',
        '    uint8_t opcode = (uint8_t)(tag >> 16);\n',
        '    uint16_t form_id = (uint16_t)(info >> 40);\n',
        '    int rc;\n',
        '    (void)tx; (void)mode; (void)pfx; (void)fam; (void)opcode; (void)start_ip;\n',
        '    (void)modrm; (void)vec_width; (void)form_id; (void)rc; (void)out;\n',
    ]
    if op == 'PEXTRW' and sc[0][0] == 'PNO_SRC_REG':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
    if op == 'MOVHLPS':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'MOVHPS_RV_ME':
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
        lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_UNSUPPORTED;\n')
    stores = []
    stage_mem = any(src in ('PNO_SRC_IMM', 'PNO_SRC_IS4') for src, _ in sc)
    # /is4 is physically after ModRM/SIB/displacement even for W1 forms.
    parse_order = sorted(range(4), key=lambda i: sc[i][0] == 'PNO_SRC_IS4')
    for i in parse_order:
        src, cls = sc[i]
        parse, store = slot_lines(
            i, op, src, cls, is_vsib, gather_no_alias, vsib_half,
            memory_helper, memory_only=split_imm_shape, stage_mem=stage_mem, sc=sc)
        for line in parse:
            lines.append('    ' + line + '\n')
        stores.extend(store)
    lines.append('    uint8_t len = (uint8_t)(tx->cur - tx->start);\n')
    lines.append('    /* No input reads or classified failures below this point. */\n')
    for line in stores:
        lines.append('    ' + line + '\n')
    if not split_imm_shape and not is_vsib:
        for i, (src, cls) in enumerate(sc):
            if src == 'PNO_SRC_RM' and cls in (
                    'PNO_RC_GPR', 'PNO_RC_MEM', 'PNO_RC_VEC', 'PNO_RC_MMX', 'PNO_RC_MASK'):
                lines.append('    if (pno_mod(modrm) != 3)\n'
                             '        pno_fixup_ip_rel(out, start_ip, len);\n')
    nops = sum(1 for src, _ in sc if src not in ('PNO_SRC_NONE', 'PNO_SRC_DISCARD'))
    lines.append('    {\n')
    if nops < 4:
        lines.append(f'        for (int j_ = {nops}; j_ < 4; j_++)\n'
                     f'            out->opd_kind[j_] = PNO_OPD_NONE;\n')
    lines.append('        return (int)len;\n'
                 '    }\n')
    return ''.join(lines)


def render_probe_body(op, sc, is_vsib, gather_no_alias):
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
    if op == 'PEXTRW' and sc[0][0] == 'PNO_SRC_REG':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
    if op == 'MOVHLPS':
        lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_UNSUPPORTED;\n')
    if op == 'MOVHPS_RV_ME':
        lines.append('    if (pfx->lock) return PNO_DEC_INVALID;\n')
        lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_UNSUPPORTED;\n')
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
        if is_vsib and cls == 'PNO_RC_MEM':
            lines.append('    uint8_t addr_width = pno_address_width(mode, pfx);\n')
            if gather_no_alias:
                has_vvvv = any(ss == 'PNO_SRC_VVVV' for ss, _ in sc)
                lines.append('    uint8_t vidx_ = 0;\n')
                lines.append('    rc = pno_vec_probe_skip_vsib(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, &vidx_);\n')
                lines.append('    if (rc) return rc;\n')
                lines.append('    unsigned g_dest_ = pno_reg(modrm) + pno_reg_ext(pfx);\n')
                if has_vvvv:
                    lines.append('    unsigned g_mask_ = pno_vvvv(pfx, mode);\n')
                    lines.append('    if (g_dest_ == vidx_ || g_dest_ == g_mask_ || g_mask_ == vidx_) return PNO_DEC_INVALID;\n')
                else:
                    lines.append('    if (g_dest_ == vidx_) return PNO_DEC_INVALID;\n')
            else:
                lines.append('    rc = pno_vec_probe_skip_vsib(tx, pfx, mode, pno_mod(modrm), pno_rm(modrm), addr_width, NULL);\n')
                lines.append('    if (rc) return rc;\n')
            continue
        if cls == 'PNO_RC_X87':
            lines.append('    if (pno_mod(modrm) != 3) return PNO_DEC_INVALID;\n')
        elif cls == 'PNO_RC_MEM':
            lines.append('    if (pno_mod(modrm) == 3) return PNO_DEC_INVALID;\n'
                         '    rc = pno_vec_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                         '                                pno_address_width(mode, pfx));\n'
                         '    if (rc) return rc;\n')
        else:
            assert cls in ('PNO_RC_GPR', 'PNO_RC_VEC', 'PNO_RC_MMX', 'PNO_RC_MASK'), cls
            lines.append('    if (pno_mod(modrm) != 3) {\n'
                         '        rc = pno_vec_probe_skip_mem(tx, pno_mod(modrm), pno_rm(modrm),\n'
                         '                                    pno_address_width(mode, pfx));\n'
                         '        if (rc) return rc;\n'
                         '    }\n')
    lines.append('    return (int)(tx->cur - tx->start);\n')
    return ''.join(lines)


def main():
    bake_keyid()
    forms = load_forms()
    clusters = cluster(forms)

    emitters = OrderedDict()
    for key, names in clusters.items():
        op, sc, is_vsib, gather_no_alias, vsib_half = key
        active = [(s, c) for s, c in sc if s != 'PNO_SRC_NONE']
        short_vec_rm = (not is_vsib and len(active) == 2 and set(active) == {
            ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_VEC')})
        memory_helper = 'pno_modrm_mem' if short_vec_rm else 'pno_vec_modrm_mem'
        sib_shape = (not is_vsib and sc == (
            ('PNO_SRC_REG', 'PNO_RC_VEC'),
            ('PNO_SRC_VVVV', 'PNO_RC_VEC'),
            ('PNO_SRC_RM', 'PNO_RC_VEC'),
            ('PNO_SRC_IMM', 'PNO_RC_IMM')))
        if sib_shape:
            memory_helper = 'pno_vec_modrm_mem_sib'
        short64 = short_vec_rm and op not in ('UNPCKHPD',)
        if op == 'UNPCKHPD':
            memory_helper = 'pno_vec_modrm_mem'
        split_imm_shape = sib_shape and not op
        extension = (is_vsib
                     or op in ('PEXTRW', 'FDIVR_REVERSE', 'FFREEP', 'FNSTSW_MEM',
                               'CRC32_RM8', 'F2XM1', 'FDIVR', 'UNPCKHPD')
                     or any(src == 'PNO_SRC_IS4' for src, _ in sc))
        body = render_emitter_body(
            op, sc, is_vsib, gather_no_alias, vsib_half,
            memory_helper, split_imm_shape)
        probe_body = render_probe_body(op, sc, is_vsib, gather_no_alias)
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

    assert len(emitters) <= 254, f'too many emitters: {len(emitters)}'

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
            attr = 'inline __attribute__((always_inline)) ' if short64 else ''
            name = f'pno_vec_emit_body_h{hid}' if short64 else f'pno_vec_emit_h{hid}'
            if split_imm_shape:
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
                f.write(f'static __attribute__((noinline)) int pno_vec_emit_h{hid}_sib(\n'
                        '    pno_dec_tx_t *tx, const pno_pfx_t *pfx, uint64_t start_ip,\n'
                        '    pno_ins_t *out, uint8_t modrm, uint64_t info) {\n'
                        '    if ((modrm & 7u) != 4 || (unsigned)(pno_mod(modrm) - 1u) >= 2u)\n'
                        f'        return pno_vec_emit_h{hid}_memory(tx, pfx, start_ip, out, modrm, info);\n'
                        '    pno_dec_mode_t mode = (pno_dec_mode_t)((info >> 16) & 255u);\n'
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
                for suffix, attr2, which in [
                        ('_other_mode', '__attribute__((noinline)) ', 'other'),
                        ('', '__attribute__((flatten)) ', 'entry')]:
                    f.write(f'static {attr2}int pno_vec_emit_h{hid}{suffix}(\n'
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
        f.write('/* info: width[15:0], mode[23:16], family[31:24], opcode[39:32], form[55:40]. */\n')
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
                fd = forms[name]
                sc = fd['sc']
                fl = 0
                if any(s in ('PNO_SRC_REG', 'PNO_SRC_RM', 'PNO_SRC_DISCARD')
                       for s, _ in sc):
                    fl |= 1
                if any(c == 'PNO_RC_VEC' for _, c in sc):
                    fl |= 2
                if fd['fixed128']:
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
