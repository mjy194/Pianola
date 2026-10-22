#!/usr/bin/env python3
"""Size the decode tables needed for the spec."""
import re, sys
from collections import defaultdict, Counter
sys.path.insert(0, '/home/javion/share/research/dbt/proj/research/decoder/simd')
from shape import shape_of

def parse_enc(enc):
    r = {'family': None, 'map': None, 'pp': None, 'W': None, 'L': None,
         'opcode': None, 'modrm': None, 'imm': None, 'plusi': False}
    toks = enc.strip().split()
    if not toks: return r
    t0 = toks[0]
    if t0.split('.')[0] in ('VEX', 'EVEX', 'MVEX', 'XOP'):
        parts = t0.split('.')
        r['family'] = parts[0]
        for p in parts[1:]:
            if p in ('128', '256', '512'): r['L'] = int(p)
            elif p in ('NP', '66', 'F2', 'F3'): r['pp'] = p
            elif p in ('0F', '0F38', '0F3A', '0F0F', 'MAP5', 'MAP6'): r['map'] = p
            elif p.startswith('W'): r['W'] = p
        rest = toks[1:]
    else:
        r['family'] = 'legacy'
        rest = toks
        r['pp'] = rest[0] if rest and rest[0] in ('NP', '66', 'F2', 'F3') else 'NP'
        if rest and rest[0] in ('NP', '66', 'F2', 'F3'): rest = rest[1:]
        if rest and rest[0] == '0F':
            rest = rest[1:]
            if rest and rest[0] in ('38', '3A'):
                r['map'] = '0F' + rest[0]; rest = rest[1:]
            else:
                r['map'] = '0F'
        else:
            r['map'] = 'one'
    if rest:
        m = re.match(r'^([0-9A-Fa-f]{2})$', rest[0])
        if m:
            r['opcode'] = int(m.group(1), 16); rest = rest[1:]
        else:
            m2 = re.match(r'^([0-9A-Fa-f]{2})\+i$', rest[0])
            if m2:
                r['opcode'] = int(m2.group(1), 16); r['plusi'] = True; rest = rest[1:]
    for p in rest:
        if p.startswith('/'): r['modrm'] = p[1:]
        elif p in ('ib', 'iw', 'id', 'iq'): r['imm'] = p
    return r

rows = [l.rstrip('\n').split('\t') for l in open('/tmp/simd_spec.tsv')][1:]
parsed = []
unparsed = []
for code, enc, ops, isa, n in rows:
    if enc == '??':
        unparsed.append((code, enc)); continue
    p = parse_enc(enc)
    if p['opcode'] is None:
        unparsed.append((code, enc)); continue
    p['code'] = code; p['ops'] = ops; p['isa'] = isa; p['n'] = int(n)
    p['shape'] = shape_of(ops)
    parsed.append(p)

print(f"parsed {len(parsed)} rows, unparsed {len(unparsed)}")
for c, e in unparsed: print("   UNPARSED:", c, "|", e)

fam = Counter(p['family'] for p in parsed)
print("\nfamily:", dict(fam))

# table density
leg = defaultdict(set); vex = defaultdict(set); evx = defaultdict(set)
for p in parsed:
    key = (p['map'], p['pp'])
    if p['family'] == 'legacy': leg[key].add(p['opcode'])
    elif p['family'] == 'VEX':   vex[key].add(p['opcode'])
    elif p['family'] == 'EVEX':  evx[(p['map'], p['pp'], p['W'])].add(p['opcode'])
print(f"\nlegacy (map,pp) combos: {len(leg)}")
for k, v in sorted(leg.items()): print(f"   {k}: {len(v)} opcodes")
print(f"VEX (map,pp) combos: {len(vex)}")
for k, v in sorted(vex.items()): print(f"   {k}: {len(v)} opcodes")
print(f"EVEX (map,pp,W) combos: {len(evx)}")
for k, v in sorted(evx.items()): print(f"   {k}: {len(v)} opcodes")

# forms and ops
forms = set(); ops = set()
for p in parsed:
    forms.add((p['code'], p['shape']))
    ops.add(p['code'].split('_')[0])
print(f"\ndistinct iced codes (=forms): {len(forms)}")
print(f"distinct mnemonics (=ops):    {len(ops)}")
