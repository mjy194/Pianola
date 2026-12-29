#!/usr/bin/env python3
"""ISA encoding matrix probe comparing libpianola against iced-x86 1.21.

Sweeps 64-bit VEX, 64-bit EVEX, and 32-bit EVEX encoding spaces (150k+ probes),
measuring unique iced Code coverage and checking zero length/operand divergences
and zero false accepts on invalid encodings.
"""
import re
import subprocess
import sys
from collections import Counter, defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
ICED = ROOT / 'research/decoder/iced-check/target/release/iced_check'
PNO_PROBE = Path('/tmp/pno_probe')

GPR_SLOTS = {
    'rax': 0, 'eax': 0, 'ax': 0, 'al': 0, 'ah': 0,
    'rcx': 1, 'ecx': 1, 'cx': 1, 'cl': 1, 'ch': 1,
    'rdx': 2, 'edx': 2, 'dx': 2, 'dl': 2, 'dh': 2,
    'rbx': 3, 'ebx': 3, 'bx': 3, 'bl': 3, 'bh': 3,
    'rsp': 4, 'esp': 4, 'sp': 4, 'spl': 4,
    'rbp': 5, 'ebp': 5, 'bp': 5, 'bpl': 5,
    'rsi': 6, 'esi': 6, 'si': 6, 'sil': 6,
    'rdi': 7, 'edi': 7, 'di': 7, 'dil': 7,
    'r8': 8, 'r8d': 8, 'r8w': 8, 'r8b': 8, 'r8l': 8,
    'r9': 9, 'r9d': 9, 'r9w': 9, 'r9b': 9, 'r9l': 9,
    'r10': 10, 'r10d': 10, 'r10w': 10, 'r10b': 10, 'r10l': 10,
    'r11': 11, 'r11d': 11, 'r11w': 11, 'r11b': 11, 'r11l': 11,
    'r12': 12, 'r12d': 12, 'r12w': 12, 'r12b': 12, 'r12l': 12,
    'r13': 13, 'r13d': 13, 'r13w': 13, 'r13b': 13, 'r13l': 13,
    'r14': 14, 'r14d': 14, 'r14w': 14, 'r14b': 14, 'r14l': 14,
    'r15': 15, 'r15d': 15, 'r15w': 15, 'r15b': 15, 'r15l': 15,
}


def canon_reg(r):
    if r == 'none':
        return ('none', 0)
    if r in GPR_SLOTS:
        return ('gpr', GPR_SLOTS[r])
    if r in ('rip', 'eip'):
        return ('ip', 0)
    m = re.match(r'^(xmm|ymm|zmm)(\d+)$', r)
    if m:
        return ('vec', int(m.group(2)))
    m = re.match(r'^k(\d+)$', r)
    if m:
        return ('k', int(m.group(1)))
    m = re.match(r'^mm(\d+)$', r)
    if m:
        return ('mm', int(m.group(1)))
    m = re.match(r'^st(\d+)$', r)
    if m:
        return ('st', int(m.group(1)))
    return ('other', r)


def parse_iced_line(ln):
    if ln == 'INVALID':
        return None
    m = re.match(r'^len=(\d+)\s+code=(\S+)(.*)$', ln)
    if not m:
        return None
    ilen, code, rest = int(m.group(1)), m.group(2), m.group(3)
    ops = []
    for om in re.finditer(r'op(\d+)=([^\s]+(?:\s+(?:idx|scale|disp|sz)=[^\s]+)*)', rest):
        val = om.group(2)
        if val.startswith('reg;'):
            ops.append(('reg', canon_reg(val[4:])))
        elif val.startswith('mem;'):
            base = re.search(r'base=(\S+)', val).group(1)
            idx = re.search(r'idx=(\S+)', val).group(1)
            scale = int(re.search(r'scale=(\d+)', val).group(1))
            disp = int(re.search(r'disp=0x([0-9a-fA-F]+)', val).group(1), 16)
            ops.append(('mem', canon_reg(base), canon_reg(idx), scale, disp))
        elif val.startswith('imm'):
            imm = int(val.split(';')[1], 16)
            ops.append(('imm', imm))
        else:
            ops.append(('other', val))
    return (ilen, code, ops)


def parse_pno_line(ln):
    if ln.startswith('ERR '):
        return ('ERR', int(ln.split()[1]))
    m = re.match(r'^len=(\d+)\s+vw=(\d+)\s+mask=(\d+)\s+z=(\d+)\s+b=(\d+)\s+nops=(\d+)(.*)$', ln)
    if not m:
        return ('ERR', 0)
    ilen = int(m.group(1))
    rest = m.group(7)
    ops = []
    for tok in rest.split():
        if not tok.startswith('op'):
            continue
        val = tok.split('=', 1)[1]
        if val.startswith('reg;'):
            ops.append(('reg', canon_reg(val[4:])))
        elif val.startswith('mem;'):
            kv = dict(p.split('=', 1) for p in val[4:].split(';'))
            ops.append(('mem', canon_reg(kv['base']), canon_reg(kv['idx']),
                        int(kv['scale']), int(kv['disp'], 16)))
        elif val.startswith('imm;'):
            ops.append(('imm', int(val[4:], 16)))
        else:
            ops.append(('other', val))
    return ('OK', ilen, ops)


def build_probes():
    probes = []  # (bucket, bitness, hexbytes)

    # Tail templates: (modrm, tail_bytes) covering reg, mem, disp8, SIB/VSIB, and /0../7
    vex_tails = [
        bytes([0xc3, 0x05]),                    # mod=3, reg=0, rm=3, imm/is4=0x05
        bytes([0xca, 0x05]),                    # mod=3, reg=1, rm=2
        bytes([0xd3, 0x05]),                    # mod=3, reg=2, rm=3
        bytes([0xdb, 0x05]),                    # mod=3, reg=3, rm=3
        bytes([0xe3, 0x05]),                    # mod=3, reg=4, rm=3
        bytes([0xeb, 0x05]),                    # mod=3, reg=5, rm=3
        bytes([0xf3, 0x05]),                    # mod=3, reg=6, rm=3
        bytes([0xfb, 0x05]),                    # mod=3, reg=7, rm=3
        bytes([0x00, 0x05]),                    # mod=0, reg=0, rm=0 [rax]
        bytes([0x40, 0x02, 0x05]),              # mod=1, reg=0, rm=0 [rax+disp8]
        bytes([0x10, 0x05]),                    # mod=0, reg=2, rm=0
        bytes([0x18, 0x05]),                    # mod=0, reg=3, rm=0
        bytes([0x04, 0x88, 0x05]),              # mod=0, reg=0, SIB(scale=4, idx=1, base=rax) (VSIB!)
        bytes([0x44, 0xa0, 0x02, 0x05]),        # mod=1, reg=0, SIB(scale=4, idx=4, base=rax), disp8=2
    ]

    # 1. 64-bit VEX: 3 maps * 4 pp * 2 W * 2 L * 256 opcodes * ~4-6 tails
    for mp in (1, 2, 3):
        for pp in (0, 1, 2, 3):
            for w in (0, 1):
                for l in (0, 1):
                    # Use vvvv=0 (1111b -> 0x78) and vvvv=2 (1101b -> 0x68)
                    b1 = 0xe0 | mp  # R=1, X=1, B=1
                    b2_v0 = (w << 7) | (0xf << 3) | (l << 2) | pp
                    b2_v2 = (w << 7) | (0xd << 3) | (l << 2) | pp
                    for opc in range(256):
                        # Core probes for every opcode
                        for b2 in (b2_v0, b2_v2):
                            for tail in (vex_tails[0], vex_tails[8], vex_tails[12]):
                                probes.append(('vex64', 64, bytes([0xc4, b1, b2, opc]) + tail))
                        # /digit group probes on common group opcodes (71,72,73,ae,etc.)
                        if opc in (0x71, 0x72, 0x73, 0xae, 0xf3):
                            for tail in vex_tails[1:8] + [vex_tails[10], vex_tails[11]]:
                                probes.append(('vex64', 64, bytes([0xc4, b1, b2_v0, opc]) + tail))

    # 2. 64-bit EVEX & 32-bit EVEX
    evex_tails = [
        bytes([0xc3, 0x05]),                    # mod=3, reg=0, rm=3, imm=5
        bytes([0x40, 0x02, 0x05]),              # mod=1, reg=0, rm=0, disp8=2 (tests compressed disp8!)
        bytes([0x44, 0xa0, 0x02, 0x05]),        # mod=1, SIB/VSIB idx=4, disp8=2
    ]
    for mode_name, bits in (('evex64', 64), ('evex32', 32)):
        for mp in (1, 2, 3):
            for pp in (0, 1, 2, 3):
                for w in (0, 1):
                    for ll in (0, 1, 2):
                        p0 = 0xf0 | mp  # R=1, X=1, B=1, R'=1, 00, mm
                        p1_v0 = (w << 7) | (0xf << 3) | 0x04 | pp
                        p1_v2 = (w << 7) | (0xd << 3) | 0x04 | pp
                        p2_k1 = (ll << 5) | 0x08 | 1  # z=0, LL, b=0, V'=1, aaa=1
                        p2_k0 = (ll << 5) | 0x08 | 0  # aaa=0
                        for opc in range(256):
                            for p1, p2 in ((p1_v0, p2_k1), (p1_v2, p2_k1), (p1_v0, p2_k0)):
                                for tail in evex_tails:
                                    probes.append((mode_name, bits, bytes([0x62, p0, p1, p2, opc]) + tail))
                            if opc in (0x71, 0x72, 0x73, 0xae):
                                for tail in vex_tails[1:8]:
                                    probes.append((mode_name, bits, bytes([0x62, p0, p1_v0, p2_k1, opc]) + tail))

    return probes


def run_tool(cmd, lines):
    inp = '\n'.join(lines) + '\n'
    res = subprocess.run(cmd, input=inp, text=True, capture_output=True, check=True)
    return res.stdout.splitlines()


def main():
    # Compile pno_probe
    subprocess.run([
        'gcc', '-O3', '-I', str(ROOT / 'pno/inc'),
        str(ROOT / 'research/decoder/simd/pno_probe.c'),
        str(ROOT / 'pno/build/src/libpianola.a'),
        '-o', str(PNO_PROBE),
    ], check=True)

    probes = build_probes()
    print(f'Total probes: {len(probes)}')
    query_lines = [f'{bits} {b.hex()}' for _, bits, b in probes]

    iced_out = run_tool([str(ICED), 'probe'], query_lines)
    pno_out = run_tool([str(PNO_PROBE)], query_lines)
    assert len(iced_out) == len(probes) and len(pno_out) == len(probes)

    stats = defaultdict(lambda: {
        'probes': 0, 'iced_valid': 0, 'pno_ok': 0,
        'iced_codes': set(), 'pno_codes': set(), 'missed_codes': Counter(),
        'len_bad': 0, 'op_bad': 0, 'false_accept': 0,
        'examples_bad': [], 'examples_fa': [],
    })

    for (bucket, bits, raw), iln, pln in zip(probes, iced_out, pno_out):
        st = stats[bucket]
        st['probes'] += 1
        ic = parse_iced_line(iln)
        pn = parse_pno_line(pln)
        if ic is None:
            if pn[0] == 'OK':
                st['false_accept'] += 1
                if len(st['examples_fa']) < 10:
                    st['examples_fa'].append((bits, raw.hex(), pln))
            continue
        ilen, code, iops = ic
        st['iced_valid'] += 1
        st['iced_codes'].add(code)
        if pn[0] != 'OK':
            st['missed_codes'][code] += 1
            continue
        _, plen, pops = pn
        st['pno_ok'] += 1
        st['pno_codes'].add(code)
        if plen != ilen:
            st['len_bad'] += 1
            if len(st['examples_bad']) < 15:
                st['examples_bad'].append(('LEN', bits, raw.hex(), iln, pln))
            continue
        # Compare operands
        ok = len(iops) == len(pops)
        if ok:
            for io, po in zip(iops, pops):
                if io[0] != po[0]:
                    ok = False; break
                if io[0] == 'reg':
                    if io[1] != po[1]:
                        ok = False; break
                elif io[0] == 'mem':
                    # (kind, base, idx, scale, disp)
                    if io[1] != po[1] or io[2] != po[2] or io[3] != po[3] or (io[4] & 0xffffffffffffffff) != (po[4] & 0xffffffffffffffff):
                        ok = False; break
                elif io[0] == 'imm':
                    if io[1] != po[1]:
                        ok = False; break
        if not ok:
            st['op_bad'] += 1
            if len(st['examples_bad']) < 15:
                st['examples_bad'].append(('OP', bits, raw.hex(), iln, pln))

    all_ok = True
    for bucket in ('vex64', 'evex64', 'evex32'):
        st = stats[bucket]
        tot = len(st['iced_codes'])
        cov = len(st['pno_codes'])
        pct = 100.0 * cov / tot if tot else 0.0
        print(f"\n[{bucket}] probes={st['probes']} iced_valid={st['iced_valid']} "
              f"unique_codes={cov}/{tot} ({pct:.2f}%) "
              f"len_bad={st['len_bad']} op_bad={st['op_bad']} false_accept={st['false_accept']}")
        if st['examples_bad']:
            all_ok = False
            print("  Mismatches:")
            for ex in st['examples_bad']:
                print("   ", ex)
        if st['examples_fa']:
            all_ok = False
            print("  False accepts:")
            for ex in st['examples_fa']:
                print("   ", ex)
        if st['missed_codes']:
            print("  Top missed codes:", st['missed_codes'].most_common(12))

    sys.exit(0 if all_ok else 1)


if __name__ == '__main__':
    main()
