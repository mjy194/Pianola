#!/usr/bin/env python3
"""Bounded scalar/FMA, packed XOR and x87 encoding matrix, using iced as the operand oracle.

Exercise W/L, all ModRM bytes, reserved/source vvvv, SIB and /is4. Valid
siblings outside the supported subset remain explicit UNSUPPORTED. Invalid
encodings are counted here; rollback/error-order assertions live in the
SIMD golden suite and its guarded-boundary runner.
"""
import json
from pathlib import Path
import subprocess
import sys

iced, decoder, directory = sys.argv[1:]
out = Path(directory)
out.mkdir(parents=True, exist_ok=True)
# map, pp, opcode, reserved-vvvv. W selects SS/SD in FMA3 and operand order
# in FMA4. Include both values to detect an incorrectly shared WIG table.
encodings = [(1, 3, op, op == 0x10) for op in (0x10, 0x58, 0x59, 0x5e)]
encodings += [(1, 0, 0xae, True), (1, 1, 0x2e, True), (1, 1, 0x2f, True), (1, 1, 0x57, False)]
encodings += [(2, 1, op, False) for op in
              (0x99, 0xa9, 0xb9, 0x9b, 0xab, 0xbb, 0x9d, 0xad, 0xbd)]
encodings += [(3, 1, op, False) for op in (0x6a, 0x6b, 0x6f, 0x7b)]
encodings += [(1, 3, 194, False)]
encodings += [(3, 1, 75, False)]
encodings += [(1, 3, 44, True)]
encodings += [(1, 3, 42, False)]
encodings += [(1, 3, 90, False)]
encodings += [(1, 2, 90, False)]
encodings += [(1, 0, 0x57, False)]
encodings += [(1, 2, 0x58, False)]
encodings += [(1, 1, 0x59, False)]
encodings += [(1, 2, 89, False)]
encodings += [(1, 0, 47, True)]
encodings += [(1, 1, 20, False)]
encodings += [(2, 1, 0x98, False)]
encodings += [(1, 0, 0x2e, True)]
encodings += [(1, 3, 0x12, True)]
encodings += [(2, 1, 0xa8, False)]
encodings += [(1, 1, 0x5a, True)]
encodings += [(3, 1, 0x17, True)]
encodings += [(3, 1, 5, True)]
encodings += [(1, 1, 21, False)]
encodings += [(1, 2, 0x5e, False)]
raws = []
for l in (0, 4):
    for imm in range(256):
        raws.extend((bytes((0xc4,0xe3,0x79|l,0x05,0xcb,imm)), bytes((0xc4,0xe3,0x79|l,0x05,0x0d,1,0,0,0,imm))))
for map_id, pp, op, reserved in encodings:
    for w in (0, 1):
        for length in (0, 1):
            for v in ((0, 1) if reserved else (0, 2, 7, 15)):
                for modrm in range(256):
                    # R/X/B extensions on half the ModRM values; SIB has
                    # index/base extensions, disp8/disp32, and no-base forms.
                    p1 = map_id | (0xe0 if modrm & 8 else 0x00)
                    p2 = (w << 7) | ((v ^ 15) << 3) | (length << 2) | pp
                    b = bytes((0xc4, p1, p2, op, modrm))
                    if modrm < 0xc0:
                        if modrm & 7 == 4:
                            b += bytes((0x85 if modrm & 16 else 0x88,))
                        if modrm >> 6 == 1:
                            b += b'\xf8'
                        elif modrm >> 6 == 2 or (modrm >> 6 == 0 and
                                ((modrm & 7 == 5) or
                                 (modrm & 7 == 4 and modrm & 16))):
                            b += bytes.fromhex('78563412')
                    if map_id == 3 or op == 0xc2:
                        b += b'\xf5'  # high nibble register, low nibble ignored
                    raws.append(b)
# Legacy scalar conversions and square-root: include both REX.W values.
# CVTTSD2SI selects integer width; the floating-only forms ignore W.
for op in (0x5a, 0x51, 0x2c):
    for rex in (0x40, 0x48):
        for modrm in range(256):
            # Extra zero bytes provide any SIB/displacement the opcode needs.
            raws.append(bytes((0xf2, rex, 0x0f, op, modrm)) + bytes(6))
# All x87 register encodings catch register order and unsupported neighbors.
for opcode in range(0xd8, 0xe0):
    for modrm in range(0xc0, 0x100):
        raws.append(bytes((opcode, modrm)))
for modrm in range(256):
    raws.append(bytes((0x66, 0x0f, 0x55, modrm)) + bytes(6))
# UNPCKLPD, SQRTSS, CMPSD: WIG and extended register/address fields.
for prefix, opcode in ((0x66, 0x10), (0x66, 0x11), (0x66, 0x5a), (0x66, 0xe6), (0xf3, 0xe6), (0xf3, 0x5f), (0xf2, 0x5d), (0xf2, 0x5f), (0x66, 0x15), (0x66, 0x14), (0xf3, 0x51), (0xf2, 0xc2), (0xf3, 0xc2),
                       (0x66, 0x5c), (0x66, 0x5e), (0x66, 0x67), (0x66, 0xc4), (0x66, 0x71), (0x66, 0x72)):
    for rex in (None, 0x40, 0x45, 0x48, 0x4f):
        lead = bytes((prefix,)) + (bytes((rex,)) if rex is not None else b'')
        for modrm in range(256):
            # Supply any SIB/displacement and the CMPSD/PINSRW/PSRLW/PSLLW/PSRLD immediate.
            raws.append(lead + bytes((0x0f, opcode, modrm)) + bytes(7))
# XEND, POPCNT (F3 0F B8, with/without 66 and REX), CRC32 (F2 0F 38 F0/F1), ADCX/ADOX (66/F3 0F 38 F6).
raws.append(bytes((0x0f, 0x01, 0xd5)))
for pfx_bytes in (b'\xf3', b'\x66\xf3', b'\xf3\x66'):
    for rex in (None, 0x40, 0x45, 0x48, 0x4f):
        lead = pfx_bytes + (bytes((rex,)) if rex is not None else b'')
        for modrm in range(256):
            raws.append(lead + bytes((0x0f, 0xb8, modrm)) + bytes(6))
for op38 in (0xf0, 0xf1):
    for pfx_bytes in (b'\xf2', b'\x66\xf2', b'\xf2\x66'):
        for rex in (None, 0x40, 0x41, 0x45, 0x48, 0x4f):
            lead = pfx_bytes + (bytes((rex,)) if rex is not None else b'')
            for modrm in range(256):
                raws.append(lead + bytes((0x0f, 0x38, op38, modrm)) + bytes(6))
for pfx_bytes in (b'\x66', b'\xf3', b'\x66\xf3', b'\xf3\x66'):
    for rex in (None, 0x40, 0x45, 0x48, 0x4f):
        lead = pfx_bytes + (bytes((rex,)) if rex is not None else b'')
        for modrm in range(256):
            raws.append(lead + bytes((0x0f, 0x38, 0xf6, modrm)) + bytes(6))
# F2/F3 branch-hint/BND prefixes on jumps and calls.
for pfx in (0xf2, 0xf3):
    for op in (0xeb, 0xe3, *range(0x70, 0x80)):
        raws.append(bytes((pfx, op, 0x02)))
    for op in (0xe8, 0xe9):
        raws.append(bytes((pfx, op, 0x02, 0x00, 0x00, 0x00)))
    for op in range(0x80, 0x90):
        raws.append(bytes((pfx, 0x0f, op, 0x02, 0x00, 0x00, 0x00)))
# Preserve all immediate bits, including predicates above the legacy range.
for imm in range(256):
    raws.append(bytes((0xf3, 0x0f, 0xc2, 0xcb, imm)))
    raws.append(bytes((0xf3, 0x0f, 0xc2, 0x0d, 1, 0, 0, 0, imm)))
    raws.append(bytes((0xf2, 0x0f, 0xc2, 0xcb, imm)))
    raws.append(bytes((0xf2, 0x0f, 0xc2, 0x0d, 1, 0, 0, 0, imm)))
# FSUB m32fp and unsupported adjacent x87 memory groups.
for opcode in (0xd8, 0xdc, 0xdb, 0xdd, 0xdf):
    for rex in (None, 0x43, 0x4f):
        for modrm in range(0xc0):
            raws.append((bytes((rex,)) if rex else b'') + bytes((opcode, modrm)) + bytes(6))
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append(bytes((0x66,)) + (bytes((rex,)) if rex is not None else b"")
                    + bytes((0x0f, 89, modrm)) + bytes(6))
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append(bytes((0x66,)) + (bytes((rex,)) if rex is not None else b"")
                    + bytes((0x0f, 88, modrm)) + bytes(6))
# CVTSD2SI: all ModRM values, GPR W selection or legacy WIG, address extensions.
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((0xf2,))) + (bytes((rex,)) if rex is not None else b'') + bytes((0x0f, 45, modrm)) + bytes(7))
# ADDPS: all ModRM values, GPR W selection or legacy WIG, address extensions.
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((b'') + (bytes((rex,)) if rex is not None else b'') + bytes((0x0f, 88, modrm)) + bytes(7))
# MINSS: all ModRM values, GPR W selection or legacy WIG, address extensions.
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((0xf3,))) + (bytes((rex,)) if rex is not None else b'') + bytes((0x0f, 93, modrm)) + bytes(7))
# CVTSS2SI: all ModRM values, GPR W selection or legacy WIG, address extensions.
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((0xf3,))) + (bytes((rex,)) if rex is not None else b'') + bytes((0x0f, 45, modrm)) + bytes(7))
# Old forms outside the semantic whitelist exercise expected-side matching.
raws.extend(bytes.fromhex(h) for h in ('f20f58cb', '660f54cb', 'c5ea5ccb', 'd900', 'd918', '0f54cb', '0f1708', '0f1108', '660f1208', '0fc6cbf5'))
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((rex,)) if rex is not None else b"")
                    + bytes((0x0f, 85, modrm)) + bytes(6))
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((rex,)) if rex is not None else b"")
                    + bytes((0x0f, 20, modrm)) + bytes(6))
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((rex,)) if rex is not None else b"")
                    + bytes((0x0f, 19, modrm)) + bytes(6))
# 0F12 is MOVHLPS for registers and the still-unsupported MOVLPS load for memory.
for rex in (None, 0x40, 0x45, 0x48, 0x4f):
    for modrm in range(256):
        raws.append((bytes((rex,)) if rex is not None else b'')
                    + bytes((0x0f, 0x12, modrm)) + bytes(6))
# Byte-register immediates: high bytes, REX low bytes and extension.
for prefix in ('', '66', '40', '41', '48', '4f', '4066', '6640'):
    for op in range(0xb0, 0xb8):
        for imm in (0, 0x7f, 0x80, 0xff):
            raws.append(bytes.fromhex(prefix) + bytes((op, imm)))
# VEXTRACTPS preserves the full immediate byte, including ignored high bits.
for w in (0, 1):
    for imm in range(256):
        lead = bytes((0xc4, 0xe3, 0x79 | (w << 7), 0x17))
        raws.append(lead + bytes((0xcb, imm)))
        raws.append(lead + bytes((0x0d, 1, 0, 0, 0, imm)))
blob = bytearray()
queries = []
offsets = []
for b in raws:
    offsets.append(len(blob))
    queries.append(f'64 {b.hex()} {len(blob)}\n')
    blob.extend(b)
answers = subprocess.run([iced, 'probe'], input=''.join(queries), text=True,
                         capture_output=True, check=True).stdout.splitlines()
assert len(answers) == len(raws)
rows = []
invalid = 0
for off, answer in zip(offsets, answers):
    if answer == 'INVALID':
        invalid += 1
        continue
    assert answer.startswith('len='), answer
    length = int(answer.split()[0].split('=')[1])
    rows.append(f'{off} {length} {answer}\n')
(out / 'scalar.bin').write_bytes(blob)
(out / 'scalar.iced').write_text(''.join(rows))
result = subprocess.run([decoder, str(out / 'scalar.bin'), str(out / 'scalar.iced'),
                         '--strict', '--allow-unsupported', '--report',
                         str(out / 'scalar.diff')], text=True, capture_output=True)
print(result.stdout, end='')
print(result.stderr, end='', file=sys.stderr)
(out / 'summary.json').write_text(json.dumps({'queries': len(raws),
    'valid': len(rows), 'invalid': invalid, 'result': result.stdout}, indent=2))
result.check_returncode()
# Allowing unsupported sibling encodings must not hide a missing new row.
required = {"VDIVSS", "MOVUPD", "CVTSS2SI", "MINSS", "ADDPS", "CVTSD2SI", "VUNPCKHPD", "VPERMILPD", "CVTPD2PS", "CVTTPD2DQ", "CVTDQ2PD", "MAXSS", "MINSD", "VEXTRACTPS", "VCVTPD2PS", "VFMADD213PD", "VMOVDDUP", "MAXSD", "VUCOMISS", "UNPCKHPD", "VFMADD132PD", 'VUNPCKLPD', 'VCOMISS', 'VMULSS', 'VMULPD', 'CMPSS', 'MOVLPS', 'UNPCKLPS', 'ANDNPS', 'VADDSS', 'ADDPD', 'MULPD', 'VXORPS', 'CMPSD', 'SQRTSS', 'UNPCKLPD', 'VCVTSS2SD', 'VCVTSD2SS', 'VCVTSI2SD', 'CVTTSD2SI', 'VCVTTSD2SI', 'ANDNPD', 'VBLENDVPD', 'VCMPSD', 'VUCOMISD', 'VSTMXCSR', 'VLDMXCSR', 'VXORPD', 'VMULSD', 'VADDSD', 'VDIVSD', 'VCOMISD', 'CVTSD2SS', 'SQRTSD',
            'VFMADD213SS', 'VFMADDSS', 'VFMADDSD', 'VFMSUBSD', 'VFNMADDSD',
            'SUBPD', 'DIVPD', 'PACKUSWB', 'PINSRW', 'PSRLW', 'PSLLW', 'PSRLD',
            'XEND', 'POPCNT', 'CRC32', 'ADCX', 'ADOX'}
required.update('V' + operation + order + 'SD'
                for operation in ('FMADD', 'FMSUB', 'FNMADD')
                for order in ('132', '213', '231'))
for line in (out / 'scalar.diff').read_text().splitlines():
    fields = line.replace(chr(92) + 't', chr(9)).split()
    if fields[0] != 'UNSUPPORTED':
        continue
    code = fields[2]
    mnemonic = code.removeprefix('VEX_').split('_')[0].upper()
    assert (mnemonic not in required or code == 'Movlps_xmm_m64') and code != 'VEX_Vmovsd_xmm_m64', code


required_x87 = {"Fsubr_m64fp", "Fcompp", "Fprem1", "Fucompp", "Fdivr_m64fp", "Fldl2t", "Fdivr_m32fp", "Fdiv_m64fp", "Fldlg2", "Fdivr_sti_st0", "Fldl2e", "Fcmovbe_st0_sti", "Ffreep_sti", "Fldln2", "Fxtract", "Fnstsw_m2byte", "Fnstsw_AX", "Fyl2x", "Fprem", "Fcmovnu_st0_sti", "Fdivr_st0_sti", "Mov_r8_imm8", "F2xm1", "Fadd_m64fp", "Fsub_m64fp", "Fcomp_m64fp", "Fsubr_m32fp", "Fcmovnbe_st0_sti", "Fyl2xp1", "Fistp_m64int", "Fistp_m32int", "Fadd_m32fp", "Fnclex", "Fsub_m32fp", "Fcmovne_st0_sti", "Fsubr_sti_st0", "Fsubr_st0_sti", "Fpatan", "Frndint", "Fsub_st0_sti", "Fsub_sti_st0", "Fdivrp_sti_st0", "Fsqrt",
                "Fcmovb_st0_sti", "Fcmovu_st0_sti", "Fcmovnb_st0_sti", "Fdiv_m32fp", "Fst_m64fp"}
for line in (out / "scalar.diff").read_text().splitlines():
    fields = line.replace(chr(92) + "t", chr(9)).split()
    assert fields[0] != "UNSUPPORTED" or fields[2] not in required_x87, line

# Verify diff.c agreed-INVALID handling: both sides INVALID passes --strict,
# while a false INVALID (iced valid, pno INVALID) fails --strict.
inv_bin = out / 'invalid_check.bin'
inv_bin.write_bytes(b'\xf0\x90')  # LOCK NOP: INVALID in both iced and pno
(out / 'invalid_agreed.iced').write_text('0 2 INVALID\n')
agreed = subprocess.run([decoder, str(inv_bin), str(out / 'invalid_agreed.iced'),
                         '--strict', '--report', str(out / 'invalid_agreed.diff')],
                        text=True, capture_output=True)
assert agreed.returncode == 0, (agreed.returncode, agreed.stdout, agreed.stderr)
assert 'invalid=0' in agreed.stdout and 'invalid_agreed=1' in agreed.stdout, agreed.stdout

(out / 'invalid_false.iced').write_text('0 2 len=2 code=Nopd\n')
false_inv = subprocess.run([decoder, str(inv_bin), str(out / 'invalid_false.iced'),
                            '--strict', '--report', str(out / 'invalid_false.diff')],
                           text=True, capture_output=True)
assert false_inv.returncode == 1, (false_inv.returncode, false_inv.stdout, false_inv.stderr)
assert 'invalid=1' in false_inv.stdout, false_inv.stdout
