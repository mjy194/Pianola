#!/usr/bin/env python3
"""Emit the final .def files for the SIMD/vector decode tables.

Usage:
  emit.py                Run full generation from /tmp/simd_spec.tsv + constraints
  emit.py --constraints  Regenerate pno/src/vec_constraints.def from checked-in
                         vec_{forms,tab,groups,keyid}.def via iced_check
"""
import argparse
import re
import subprocess
from collections import defaultdict
from pathlib import Path
from classes import shape_of as def_shape

REPO = Path(__file__).resolve().parents[3]
OUT = str(REPO / 'pno') + '/'
ICED_CHECK = REPO / 'research/decoder/iced-check/target/release/iced_check'
GEN = '/tmp/gen/'

# Constraint bitmask flags; must stay in sync with pno/src/dec_internal.h.
VC_MOD_REG       = 1 << 0
VC_MOD_MEM       = 1 << 1
VC_VEX_L0        = 1 << 2
VC_VEX_L1        = 1 << 3
VC_EVEX_L128     = 1 << 4
VC_EVEX_L256     = 1 << 5
VC_EVEX_L512     = 1 << 6
VC_EVEX_MASK     = 1 << 7
VC_EVEX_ZERO_REG = 1 << 8
VC_EVEX_ZERO_MEM = 1 << 9
VC_EVEX_B_MEM    = 1 << 10
VC_EVEX_B_REG    = 1 << 11
VC_VVVV_ZERO     = 1 << 12
VC_VVVV_MASK     = 1 << 13
VC_VVVV_ZERO_MEM = 1 << 14

VC_FLAG_NAMES = [
    (VC_MOD_REG,       'PNO_VC_MOD_REG'),
    (VC_MOD_MEM,       'PNO_VC_MOD_MEM'),
    (VC_VEX_L0,        'PNO_VC_VEX_L0'),
    (VC_VEX_L1,        'PNO_VC_VEX_L1'),
    (VC_EVEX_L128,     'PNO_VC_EVEX_L128'),
    (VC_EVEX_L256,     'PNO_VC_EVEX_L256'),
    (VC_EVEX_L512,     'PNO_VC_EVEX_L512'),
    (VC_EVEX_MASK,     'PNO_VC_EVEX_MASK'),
    (VC_EVEX_ZERO_REG, 'PNO_VC_EVEX_ZERO_REG'),
    (VC_EVEX_ZERO_MEM, 'PNO_VC_EVEX_ZERO_MEM'),
    (VC_EVEX_B_MEM,    'PNO_VC_EVEX_B_MEM'),
    (VC_EVEX_B_REG,    'PNO_VC_EVEX_B_REG'),
    (VC_VVVV_ZERO,     'PNO_VC_VVVV_ZERO'),
    (VC_VVVV_MASK,     'PNO_VC_VVVV_MASK'),
    (VC_VVVV_ZERO_MEM, 'PNO_VC_VVVV_ZERO_MEM'),
]


def format_vc_mask(mask):
    names = [name for bit, name in VC_FLAG_NAMES if mask & bit]
    return ' | '.join(names) if names else '0u'


def _encode_probe(fam, mp, pp, w, opc, modrm, L=0, vvvv=0, aaa=0, z=0, b=0,
                  trailing=b'\x00\x00\x00\x00'):
    out = bytearray()
    if fam == 0:
        if pp == 1: out.append(0x66)
        elif pp == 2: out.append(0xF3)
        elif pp == 3: out.append(0xF2)
        if w == 1: out.append(0x48)
        if mp == 1: out.append(0x0F)
        elif mp == 2: out.extend([0x0F, 0x38])
        elif mp == 3: out.extend([0x0F, 0x3A])
        out.append(opc)
    elif fam == 1:
        b1 = 0xE0 | mp
        b2 = (w << 7) | (((~vvvv) & 0xF) << 3) | (L << 2) | pp
        out.extend([0xC4, b1, b2, opc])
    elif fam == 2:
        p0 = 0xF0 | mp
        p1 = (w << 7) | (((~vvvv) & 0xF) << 3) | 0x04 | pp
        vprime = 0 if (vvvv & 16) else 1
        p2 = (z << 7) | (L << 5) | (b << 4) | (vprime << 3) | aaa
        out.extend([0x62, p0, p1, p2, opc])
    if modrm is not None:
        out.append(modrm)
    out.extend(trailing)
    return out.hex()


def emit_constraints(iced_check=ICED_CHECK):
    """Derive per-form encoding constraint masks from iced-x86 and emit vec_constraints.def."""
    iced_check = Path(iced_check)
    if not iced_check.exists():
        raise FileNotFoundError(
            f"iced_check oracle not found at {iced_check}; "
            "build it with `cargo build --release` in research/decoder/iced-check")

    form_order = []
    form_has_modrm = {}
    with open(OUT + 'src/vec_forms.def') as f:
        for m in re.finditer(
            r'PNO_VEC_FORM\((\w+),\s*PNO_OP_(\w+),\s*(\d+),\s*PNO_ISA_(\w+),'
            r'\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+),\s*([^,]+),([^,]+)\)',
            f.read()):
            name = m.group(1)
            srcs = [m.group(5 + 2 * i).strip() for i in range(4)]
            form_order.append(name)
            form_has_modrm[name] = any(
                s in ('PNO_SRC_REG', 'PNO_SRC_RM', 'PNO_SRC_DISCARD') for s in srcs)

    with open(OUT + 'src/vec_keyid.def') as f:
        keyid = {int(m.group(1)): int(m.group(2))
                 for m in re.finditer(r'PNO_VEC_KEYID\((\d+), (\d+)\)', f.read())}

    kid_to_keys = defaultdict(list)
    for p, kid in keyid.items():
        if kid == 0xff:
            continue
        w = p % 3
        if w == 2:
            continue  # W0 and W1 cover all runtime W values
        pp = (p // 3) % 4
        mp = (p // 12) % 4
        fam = p // 48
        kid_to_keys[kid].append((fam, mp, pp, w))

    rows = []
    with open(OUT + 'src/vec_tab.def') as f:
        for m in re.finditer(r'PNO_VEC_ROW\((\d+), (0x[0-9a-fA-F]+), (\w+)\)', f.read()):
            kid, opc, form = int(m.group(1)), int(m.group(2), 16), m.group(3)
            for fam, mp, pp, w in kid_to_keys[kid]:
                rows.append((fam, mp, pp, w, opc, 'flat', None, form))

    groups = defaultdict(list)
    with open(OUT + 'src/vec_groups.def') as f:
        txt = f.read()
        for m in re.finditer(r'PNO_VEC_GROUP\((\d+), (0x[0-9a-fA-F]+), (\d+)\)', txt):
            groups[int(m.group(3))].append((int(m.group(1)), int(m.group(2), 16)))
        for m in re.finditer(r'PNO_VEC_SELECT\((\d+), (\d+), (\w+)\)', txt):
            grp, slot, form = int(m.group(1)), int(m.group(2)), m.group(3)
            for kid, opc in groups[grp]:
                for fam, mp, pp, w in kid_to_keys[kid]:
                    rows.append((fam, mp, pp, w, opc, 'grp', slot, form))

    probes = []
    meta = []
    for fam, mp, pp, w, opc, kind, slot, form in rows:
        if fam == 0 and mp == 0:
            continue  # one-byte legacy (x87/string) handled by pno_decode_vec_onebyte
        has_modrm = form_has_modrm.get(form, False)
        if kind == 'grp':
            if slot < 8:
                modrm_list = [('mem', (slot << 3) | 1)]
            else:
                modrm_list = [('reg', 0xC0 | (slot - 8))]
        elif has_modrm:
            modrm_list = [('reg', 0xC1), ('mem', 0x01)]
        else:
            modrm_list = [('none', None)]

        if fam == 0:
            for mkind, modrm in modrm_list:
                probes.append(f"64 {_encode_probe(fam, mp, pp, w, opc, modrm)}")
                meta.append((form, fam, mkind, 0, 0, 0, 0, 0))
        elif fam == 1:
            for mkind, modrm in modrm_list:
                for L in (0, 1):
                    for vvvv in (0, 1, 8):
                        probes.append(f"64 {_encode_probe(fam, mp, pp, w, opc, modrm, L=L, vvvv=vvvv)}")
                        meta.append((form, fam, mkind, L, vvvv, 0, 0, 0))
        elif fam == 2:
            for mkind, modrm in modrm_list:
                for L in (0, 1, 2):
                    for vvvv in (0, 1, 8, 16):
                        combos = [(0, 0, 0)] if vvvv != 0 else [
                            (0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 0, 1)
                        ]
                        for aaa, z, b in combos:
                            probes.append(
                                f"64 {_encode_probe(fam, mp, pp, w, opc, modrm, L=L, vvvv=vvvv, aaa=aaa, z=z, b=b)}")
                            meta.append((form, fam, mkind, L, vvvv, aaa, z, b))

    proc = subprocess.run(
        [str(iced_check), 'probe'],
        input='\n'.join(probes) + '\n',
        text=True, capture_output=True, check=True)
    results = proc.stdout.splitlines()
    assert len(results) == len(meta), (len(results), len(meta))

    caps = defaultdict(lambda: {
        'seen_fams': set(),
        'mod_reg': False, 'mod_mem': False,
        'vex_l': set(), 'evex_l': set(),
        'evex_mask': False, 'evex_zero_reg': False, 'evex_zero_mem': False,
        'evex_b_mem': False, 'evex_b_reg': False,
        'vvvv_nz_reg': False, 'vvvv_nz_mem': False, 'vvvv_ge8': False,
    })

    for res, (form, fam, mkind, L, vvvv, aaa, z, b) in zip(results, meta):
        c = caps[form]
        c['seen_fams'].add(fam)
        if res.startswith('INVALID'):
            continue
        if mkind == 'reg':
            c['mod_reg'] = True
        elif mkind == 'mem':
            c['mod_mem'] = True
        else:
            c['mod_reg'] = True
            c['mod_mem'] = True
        if fam in (1, 2):
            if vvvv != 0:
                if mkind == 'mem':
                    c['vvvv_nz_mem'] = True
                else:
                    c['vvvv_nz_reg'] = True
            if vvvv >= 8:
                c['vvvv_ge8'] = True
        if fam == 1 and vvvv == 0:
            c['vex_l'].add(L)
        elif fam == 2 and vvvv == 0:
            if b == 0:
                c['evex_l'].add(L)
            if aaa == 1 and z == 0 and b == 0:
                c['evex_mask'] = True
            if aaa == 1 and z == 1 and b == 0:
                if mkind == 'reg':
                    c['evex_zero_reg'] = True
                elif mkind == 'mem':
                    c['evex_zero_mem'] = True
            if b == 1 and aaa == 0 and z == 0:
                if mkind == 'mem':
                    c['evex_b_mem'] = True
                elif mkind == 'reg':
                    c['evex_b_reg'] = True

    constraints = {}
    for form in form_order:
        if form == 'VZEROUPPER':
            constraints[form] = VC_MOD_REG | VC_MOD_MEM | VC_VEX_L0 | VC_VVVV_ZERO
            continue
        if form == 'VZEROALL':
            constraints[form] = VC_MOD_REG | VC_MOD_MEM | VC_VEX_L1 | VC_VVVV_ZERO
            continue
        c = caps.get(form)
        if c is None or not c['seen_fams']:
            # One-byte legacy / string / scalar-fast-path-only forms.
            constraints[form] = VC_MOD_REG | VC_MOD_MEM
            continue
        mask = 0
        if c['mod_reg']:
            mask |= VC_MOD_REG
        if c['mod_mem']:
            mask |= VC_MOD_MEM
        if 1 in c['seen_fams']:
            if 0 in c['vex_l']:
                mask |= VC_VEX_L0
            if 1 in c['vex_l']:
                mask |= VC_VEX_L1
        if 2 in c['seen_fams']:
            if 0 in c['evex_l']:
                mask |= VC_EVEX_L128
            if 1 in c['evex_l']:
                mask |= VC_EVEX_L256
            if 2 in c['evex_l']:
                mask |= VC_EVEX_L512
            if c['evex_mask']:
                mask |= VC_EVEX_MASK
            if c['evex_zero_reg']:
                mask |= VC_EVEX_ZERO_REG
            if c['evex_zero_mem']:
                mask |= VC_EVEX_ZERO_MEM
            if c['evex_b_mem']:
                mask |= VC_EVEX_B_MEM
            if c['evex_b_reg']:
                mask |= VC_EVEX_B_REG
        if (1 in c['seen_fams'] or 2 in c['seen_fams']):
            if not c['vvvv_nz_reg'] and not c['vvvv_nz_mem']:
                mask |= VC_VVVV_ZERO
            elif c['mod_mem'] and not c['vvvv_nz_mem']:
                mask |= VC_VVVV_ZERO_MEM
            elif not c['vvvv_ge8']:
                mask |= VC_VVVV_MASK
        constraints[form] = mask

    with open(OUT + 'src/vec_constraints.def', 'w') as f:
        f.write("/* Per-form SIMD/VEX/EVEX encoding constraints. Generated by\n"
                " * research/decoder/simd/emit.py from iced-x86. Included by dec_tables.c. */\n")
        for form in form_order:
            f.write(f"PNO_VEC_CONSTRAINT({form}, {format_vc_mask(constraints[form])})\n")
    print(f"vec_constraints.def: forms={len(form_order)}")

def parse_enc(enc):
    r = {'family': None, 'map': None, 'pp': None, 'W': None, 'digit': None, 'opcode': None}
    t = enc.split()
    if not t: return r
    head = t[0]
    if head.split('.')[0] in ('VEX', 'EVEX'):
        p = head.split('.'); r['family'] = p[0]
        for x in p[1:]:
            if x in ('NP', '66', 'F2', 'F3'): r['pp'] = x
            elif x in ('0F', '0F38', '0F3A'): r['map'] = x
            elif x.startswith('W'): r['W'] = x
        rest = t[1:]
    else:
        r['family'] = 'legacy'; rest = t
        r['pp'] = rest[0] if rest and rest[0] in ('NP', '66', 'F2', 'F3') else 'NP'
        if rest and rest[0] in ('NP', '66', 'F2', 'F3'): rest = rest[1:]
        while rest and re.match(r'^o(16|32|64)$', rest[0]): rest = rest[1:]
        if rest and rest[0] == '0F':
            rest = rest[1:]
            if rest and rest[0] in ('38', '3A'): r['map'] = '0F' + rest[0]; rest = rest[1:]
            else: r['map'] = '0F'
        else: r['map'] = 'one'
    while rest and re.match(r'^o(16|32|64)$', rest[0]): rest = rest[1:]
    if rest:
        m = re.match(r'^([0-9A-Fa-f]{2})', rest[0])
        if m: r['opcode'] = int(m.group(1), 16)
    for tok in rest:
        if re.match(r'^/[0-7]$', tok):
            r['digit'] = int(tok[1])
    if r['digit'] is None and len(rest) > 1:
        m2 = re.match(r'^([0-9A-Fa-f]{2})(\+i)?$', rest[1])
        if m2:
            sel = int(m2.group(1), 16)
            r['digit'] = (sel >> 3) & 7
            r['selbyte'] = sel
            r['mod3'] = (sel >> 6) == 3
    return r

CLASS = {'V': 'V', 'G': 'G', 'K': 'K', 'M': 'M', 'S': 'S',
         'I': 'I', 'R': 'R', 'other': 'X', 'momly': 'E',
         'VM': 'V', 'GM': 'G', 'MM': 'M'}

def src_cls(family, digit, dsh, ops_text):
    out = []
    n = len(dsh)
    parts = re.split(r',\s*', ops_text.split(None, 1)[1]) if ' ' in ops_text else []
    for i, c in enumerate(dsh):
        o = parts[i].lower() if i < len(parts) else ''
        if c == 'I': s = 'I'
        elif c == 'R': s = 'L'
        elif c == 'momly' or '/m' in o: s = 'M'
        elif family in ('VEX', 'EVEX') and n >= 3 and i == 1 and c in ('V', 'G', 'K'): s = 'V'
        elif digit is not None: s = 'M'
        else: s = 'R'
        out.append((s, CLASS.get(c, 'X')))
    return tuple(out)

if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--constraints', action='store_true',
                    help='Only regenerate pno/src/vec_constraints.def via iced_check')
    ap.add_argument('--iced-check', default=str(ICED_CHECK),
                    help='Path to iced_check oracle binary')
    args = ap.parse_args()
    if args.constraints:
        emit_constraints(args.iced_check)
        raise SystemExit(0)

rows = [l.rstrip('\n').split('\t') for l in open('/tmp/simd_spec.tsv')][1:]
ISA_MAP = {
    'SSE': 'SSE', 'SSE2': 'SSE2', 'SSE3': 'SSE3', 'SSSE3': 'SSSE3',
    'SSE4_1': 'SSE4_1', 'SSE4_2': 'SSE4_2', 'MMX': 'MMX',
    'AVX': 'AVX', 'AVX2': 'AVX2',
    'AVX512F': 'AVX512F', 'AVX512VL': 'AVX512VL', 'AVX512BW': 'AVX512BW',
    'AVX512DQ': 'AVX512DQ', 'AVX512CD': 'AVX512F', 'AVX512VBMI': 'AVX512BW',
    'FPU': 'FPU', 'FPU387': 'FPU', 'FPU287': 'FPU', 'FPU CMOV': 'FPU',
    'PKU': 'PKU', 'CET_SS': 'CET', 'TSC': 'BASE', 'INTEL8086': 'BASE',
    'INTEL386': 'BASE', 'HLE_or_RTM': 'BASE',
}
def pick_isa(s):
    for tok in s.replace('|', ' ').split():
        if tok in ISA_MAP:
            return 'PNO_ISA_' + ISA_MAP[tok]
    return 'PNO_ISA_BASE'

forms = {}
order = []
form_isa = {}
tab = defaultdict(dict)
dtab = {}
ops = set()
for code, enc, ops_text, isa, n, cls in rows:
    if enc == '??': continue
    p = parse_enc(enc)
    if p['opcode'] is None: continue
    mnem = code.split('_')[0]
    if mnem in ('VEX', 'EVEX'): mnem = code.split('_')[1]
    opname = mnem.upper()
    pat = src_cls(p['family'], p['digit'], def_shape(ops_text), ops_text)
    # F3 0F 7E reads XMM/m64; 66 REX.W 0F 6E reads GPR/m64.
    if (opname == 'MOVQ' and p['family'] == 'legacy' and p['map'] == '0F'
            and p['pp'] == 'F3' and p['opcode'] == 0x7e):
        pat = (('R', 'V'), ('M', 'V'))
    # An encoding with no ModRM consumes no operand bytes: any r/m operand is
    # implicit (string ops) rather than addressed.
    if p['digit'] is None and '/r' not in enc and '/m' not in ops_text:
        pat = tuple(('NONE', c) for _, c in pat)
    if p['digit'] is not None and len(pat) == 0:
        pat = (('D', 'NONE'),)
    key = (opname, pat)
    if key not in forms:
        forms[key] = len(order); order.append(key)
        form_isa[key] = pick_isa(isa)
    ops.add(opname)
    key2 = (p['family'], p['map'], p['pp'] or 'NP', p['W'] or 'WIG')
    if p['digit'] is not None:
        # A ModRM-selector encoding: the form is chosen by ModRM.reg and mod.
        # When the op has no operand of its own, the whole selector byte is the
        # identity (x87 D9 E0 FCHS vs D9 E1 FABS); sel > 7 marks that case.
        dsh = def_shape(ops_text)
        no_ops = len(dsh) == 0
        # A fixed x87 register encoding is a whole ModRM selector, even
        # though the decoded form has an explicit ST(i) operand.
        if opname == 'FNSTSW' and p['opcode'] == 0xdf and p['digit'] == 4:
            m3 = 1
            sel = p['selbyte']
        else:
            # A /digit group with no memory operand is register-only: ModRM.mod
            # is always 11 (the SSE group shifts, CET RDSSP/INCSPP). x87 and
            # the FXSAVE-style groups address memory, so they stay mod != 11.
            mem_op = any(c in ('momly', 'VM', 'GM', 'MM') for c in dsh)
            m3 = 1 if (p.get('mod3') or (not mem_op and p['digit'] is not None)) else 0
            sel = p['selbyte'] if (m3 and no_ops) else p['digit']
    else:
        tab[key2][p['opcode']] = forms[key]

# The GPR load form can be reached by the scalar fast path even when it is
# absent from the mined corpus. Keep it distinct from F3 0F 7E's XMM source.
gpr_movq = ('MOVQ', (('R', 'V'), ('M', 'G')))
if gpr_movq not in forms:
    forms[gpr_movq] = len(order)
    order.append(gpr_movq)
    form_isa[gpr_movq] = 'PNO_ISA_SSE2'

def form_name(opname, pat):
    return opname + ''.join(f"_{s}{c}" for s, c in pat)
EXTRA_STRING_FORMS = (
    ('MOVSW_NONEE_NONEE', 'MOVSW'),
    ('MOVSQ_NONEE_NONEE', 'MOVSQ'),
    ('STOSW_NONEE_NONEG', 'STOSW'),
    ('STOSQ_NONEE_NONEG', 'STOSQ'),
)
for _, opname in EXTRA_STRING_FORMS:
    ops.add(opname)


# --- inc/pno/vec_ops.def ---
with open(OUT + 'inc/pno/vec_ops.def', 'w') as f:
    f.write("/* Vector/SIMD semantic families. Generated by research/decoder/simd/emit.py;\n"
            " * derived from iced InstructionDefs.txt. Not a public name list to hand-edit. */\n")
    for o in sorted(ops):
        f.write(f"PNO_OP({o})\n")

# --- inc/pno/vec_regs.def ---
with open(OUT + 'inc/pno/vec_regs.def', 'w') as f:
    f.write("/* Vector, mask, MMX and x87 register names. Generated; see emit.py. */\n")
    for i in range(32): f.write(f"PNO_VREG({i}, XMM{i})\n")
    for i in range(8):  f.write(f"PNO_KREG({i}, K{i})\n")
    for i in range(8):  f.write(f"PNO_MMREG({i}, MM{i})\n")
    for i in range(8):  f.write(f"PNO_STREG({i}, ST{i})\n")

# --- src/vec_forms.def ---
with open(OUT + 'src/vec_forms.def', 'w') as f:
    f.write("/* Static SIMD form rows. Generated by research/decoder/simd/emit.py;\n"
            " * derived from iced InstructionDefs.txt. Included by dec_tables.c. */\n")
    for key in order:
        opname, pat = key
        isa = form_isa[key]
        SRCNAME = {'R': 'REG', 'M': 'RM', 'V': 'VVVV', 'I': 'IMM', 'L': 'REL',
                   'O': 'OPC', 'D': 'DISCARD', 'NONE': 'NONE'}
        CLSNAME = {'V': 'VEC', 'G': 'GPR', 'K': 'MASK', 'M': 'MMX', 'S': 'X87',
                   'E': 'MEM', 'X': 'IMPL', 'I': 'IMM', 'NONE': 'NONE'}
        padded = [(SRCNAME[s_], CLSNAME[c_]) for s_, c_ in pat]
        padded += [('NONE', 'NONE')] * (4 - len(pat))
        args = ', '.join(f"PNO_SRC_{s}, PNO_RC_{c}" for s, c in padded)
        # op_count is authoritative: the number of slots the decoder actually
        # produces. Implicit operands (string ops) and DISCARD selectors consume
        # encoding bytes but yield no operand, so they must not be counted or a
        # consumer would read an unwritten slot.
        nops = sum(1 for s_, _ in pat if s_ not in ('NONE', 'D'))
        f.write(f"PNO_VEC_FORM({form_name(opname, pat)}, PNO_OP_{opname}, "
                f"{nops}, {isa}, {args})\n")
    for form, opname in EXTRA_STRING_FORMS:
        f.write(f"PNO_VEC_FORM({form}, PNO_OP_{opname}, 0, PNO_ISA_BASE, "
                "PNO_SRC_NONE, PNO_RC_NONE, PNO_SRC_NONE, PNO_RC_NONE, "
                "PNO_SRC_NONE, PNO_RC_NONE, PNO_SRC_NONE, PNO_RC_NONE)\n")

# --- src/vec_keyid.def + src/vec_tab.def ---
MAPIDX = {'one': 0, '0F': 1, '0F38': 2, '0F3A': 3}
FAMIDX = {'legacy': 0, 'VEX': 1, 'EVEX': 2}
PPIDX = {'NP': 0, '66': 1, 'F3': 2, 'F2': 3}
WIDX = {'W0': 0, 'W1': 1, 'WIG': 2}

def packed(fam, mp, pp, w):
    return ((FAMIDX[fam] * 4 + MAPIDX[mp]) * 4 + PPIDX[pp or 'NP']) * 3 + WIDX[w]

keylist = sorted(tab, key=lambda k: packed(*k))
keyid = {k: i for i, k in enumerate(keylist)}

with open(OUT + 'src/vec_keyid.def', 'w') as f:
    f.write("/* Packed encoding key -> dispatch table index. Generated. */\n")
    kid_of = {packed(*k): i for k, i in keyid.items()}
    # Bake the WIG fallback into the empty W0/W1 slots so the runtime lookup
    # is a single load: an exact-W row keeps priority, an absent row inherits
    # the WIG row (both for the flat table and the ModRM-selected rows).
    for _fam in range(3):
        for _mp in range(4):
            for _pp in range(4):
                _base = ((_fam * 4 + _mp) * 4 + _pp) * 3
                _wig = kid_of.get(_base + 2)
                if _wig is not None:
                    for _w in (0, 1):
                        if kid_of.get(_base + _w) is None:
                            kid_of[_base + _w] = _wig
    for p_ in range(3 * 4 * 4 * 3):
        f.write(f"PNO_VEC_KEYID({p_}, {kid_of.get(p_, 0xff)})\n")

with open(OUT + 'src/vec_tab.def', 'w') as f:
    f.write("/* SIMD opcode -> form dispatch. Generated; see emit.py. */\n")
    for k in keylist:
        fam, mp, pp, w = k
        kid = keyid[k]
        for opc, fidx in sorted(tab[k].items()):
            f.write(f"PNO_VEC_ROW({kid}, 0x{opc:02x}, {form_name(*order[fidx])})\n")

with open(OUT + 'src/vec_dtab.def', 'w') as f:
    f.write("/* SIMD ModRM.reg/mod-selected dispatch rows. Generated. */\n")
    for (k, opc, sel, m3), fidx in sorted(dtab.items(), key=lambda kv: str(kv[0])):
        f.write(f"PNO_VEC_DROW({keyid[k]}, 0x{opc:02x}, {sel}, {m3}, "
                f"{form_name(*order[fidx])})\n")
with open(OUT + 'inc/pno/vec_dcount.h', 'w') as f:
    f.write("/* Generated count; see research/decoder/simd/emit.py. */\n")
    f.write(f"#define PNO_VEC_DROW_COUNT {len(dtab)}\n")

with open(OUT + 'inc/pno/vec_count.h', 'w') as f:
    f.write("/* Generated counts; see research/decoder/simd/emit.py. */\n")
    f.write(f"#define PNO_VEC_KEY_COUNT {len(keylist)}\n")
    f.write(f"#define PNO_VEC_KEY_PACKED {3 * 4 * 4 * 3}\n")

print(f"ops={len(ops)} forms={len(order)} tabkeys={len(tab)} "
      f"entries={sum(len(v) for v in tab.values())}")
if ICED_CHECK.exists():
    emit_constraints(ICED_CHECK)
