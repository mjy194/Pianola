#!/usr/bin/env python3
"""Authoritative spec for the instruction families pno must add.

Chain: corpus -> iced boundaries -> pno rejections -> iced canonical decode
       -> iced InstructionDefs.txt (authoritative encoding + ISA class)

Operand classes come from the iced probe register names (exact), and each def
operand pattern is matched against them with r/m-wildcard rules.
Output: /tmp/simd_spec.tsv
"""
import re, sys
from collections import defaultdict
sys.path.insert(0, '/home/javion/share/research/dbt/proj/research/decoder/simd')
from classes import shape_of as def_shape

BIN, DUMP = '/tmp/libc.text.bin', '/tmp/libc.text.iced'
PROBE, REJ = '/tmp/all_probe_out.txt', '/tmp/rej_offsets.txt'
DEFS = ('/home/javion/share/research/dbt/proj/research/decoder/iced/src/csharp/'
        'Intel/Generator/Tables/InstructionDefs.txt')

# ---- def index ----
defs = defaultdict(list)
for i, ln in enumerate(open(DEFS, encoding='utf-8', errors='replace')):
    if not ln.startswith('INSTRUCTION:'):
        continue
    parts = [p.strip() for p in ln[len('INSTRUCTION:'):].strip().split('|')]
    if len(parts) < 2:
        continue
    defs[(parts[1].split()[0].upper(), def_shape(parts[1]))].append(
        (i + 1, parts[0], parts[1], parts[2] if len(parts) > 2 else ''))

def family_of_enc(enc):
    t = enc.split()[0].split('.')[0] if enc.split() else ''
    return t if t in ('VEX', 'EVEX', 'MVEX', 'XOP') else 'legacy'

def family_of_code(code):
    for pre in ('VEX_', 'EVEX_', 'MVEX_', 'XOP_'):
        if code.startswith(pre):
            return pre[:-1]
    return 'legacy'

def mnem_of(code):
    f = family_of_code(code)
    return (code[len(f) + 1:] if f != 'legacy' else code).split('_')[0].upper()

def L_of(code):
    for w, b in (('xmm', 128), ('ymm', 256), ('zmm', 512)):
        if re.search(rf'(^|_){w}\d*(_|$)', code):
            return b
    return None

# ---- probe operand -> class code ----
def probe_class(v):
    """v is the text after 'opN=', e.g. 'reg;xmm3' or 'mem;base=...'."""
    kind = v.split(';')[0]
    if kind == 'mem':
        return 'MEM'
    if kind == 'reg':
        reg = v.split(';')[1]
        if re.match(r'^(xmm|ymm|zmm)', reg): return 'V'
        if re.match(r'^k\d', reg):          return 'K'
        if re.match(r'^mm\d', reg):         return 'M'
        if re.match(r'^st', reg):           return 'S'
        return 'G'
    if kind.startswith('imm'): return 'I'
    if kind.startswith('rel'): return 'R'
    return 'other'

# def class -> set of probe classes it can be instantiated as
WILD = {
    'VM': {'V', 'MEM'}, 'GM': {'G', 'MEM'}, 'MM': {'M', 'MEM'},
    'momly': {'MEM', 'other'}, 'V': {'V'}, 'G': {'G'}, 'M': {'M'}, 'K': {'K'},
    'S': {'S'}, 'I': {'I'}, 'R': {'R'}, '?': {'other'},
}

buf = open(BIN, 'rb').read()
dump = [l.split() for l in open(DUMP) if l.strip()]
probe = [l.rstrip('\n') for l in open(PROBE)]
rej = set(int(l) for l in open(REJ) if l.strip())

rows = defaultdict(lambda: {'n': 0, 'defs': set(), 'cls': None})
for idx, d in enumerate(dump):
    off, ilen = int(d[0]), int(d[1])
    if off not in rej:
        continue
    pl = probe[idx]
    if not pl.startswith('len='):
        continue
    segs = pl.split()
    code = segs[1].split('=', 1)[1]
    cls = tuple(probe_class(s.split('=', 1)[1]) for s in segs[2:] if s.startswith('op'))
    rows[code]['n'] += 1
    rows[code]['cls'] = cls
    m, want_fam, want_L = mnem_of(code), family_of_code(code), L_of(code)
    for (dm, dsh), lst in defs.items():
        if dm != m or len(dsh) != len(cls):
            continue
        if not all(c in WILD.get(x, {x}) for x, c in zip(dsh, cls)):
            continue
        for lineno, enc, ops, isa in lst:
            if family_of_enc(enc) != want_fam:
                continue
            rows[code]['defs'].add((enc, ops, isa))

with open('/tmp/simd_spec.tsv', 'w') as out:
    out.write("iced_code\tencoding\toperands\tisa\tcount\tclasses\n")
    miss = []
    for code, v in sorted(rows.items(), key=lambda kv: -kv[1]['n']):
        cs = '|'.join(v['cls'] or ())
        if not v['defs']:
            miss.append((code, v['n'], cs))
            out.write(f"{code}\t??\t??\t??\t{v['n']}\t{cs}\n")
            continue
        for enc, ops, isa in sorted(v['defs']):
            out.write(f"{code}\t{enc}\t{ops}\t{isa}\t{v['n']}\t{cs}\n")

print(f"distinct iced codes rejected : {len(rows)}")
print(f"codes without a matching def : {len(miss)} ({sum(n for _, n, _ in miss)} insns)")
print(f"total rejected instructions  : {sum(v['n'] for v in rows.values())}")
for c, n, cs in sorted(miss, key=lambda x: -x[1])[:20]:
    print(f"   {c:46s} {n:5d}  cls={cs}")
