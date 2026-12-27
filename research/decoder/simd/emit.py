#!/usr/bin/env python3
"""Emit the final .def files for the SIMD/vector decode tables."""
import re
from collections import defaultdict
from pathlib import Path
from classes import shape_of as def_shape

OUT = str(Path(__file__).resolve().parents[3] / 'pno') + '/'
GEN = '/tmp/gen/'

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
