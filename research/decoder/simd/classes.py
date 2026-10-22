"""Class-aware operand classifier for iced InstructionDefs operand strings.

Returns one code per operand:
  V   vector reg  (xmm/ymm/zmm)          VM  vector r/m (reg or mem)
  M   mmx reg                            MM  mmx r/m
  G   gpr                                 GM  gpr r/m
  K   mask reg                            KM  mask r/m (kmov)
  S   x87 ST(i)
  I   immediate
  momly   memory only  (m8/m16/.../m512)
  R   ip-relative rel
"""
import re

_VEC = re.compile(r'^(xmm|ymm|zmm)\d*$')
_VECM = re.compile(r'^(xmm|ymm|zmm)\d*/m(8|16|32|64|128|256|512)(/m(16|32|64)bcst)?$')
_MMX = re.compile(r'^mm\d*$')
_MMXM = re.compile(r'^mm\d*/m(8|16|32|64)(/m(16|32|64)bcst)?$')
_GPR = re.compile(r'^(r8|r16|r32|r64|eax|rax|ax|al|cl|ecx|rcx|dx|edx|rdx|esi|edi|ebx|bl|bx)$')
_GPRM = re.compile(r'^r/m(8|16|32|64)$')
_MEM = re.compile(r'^m(8|16|32|64|80|128|256|512|16bcst|32bcst|64bcst|14byte|28byte|94byte|108byte|2byte|4byte|6byte|10byte|16byte)$')
_KREG = re.compile(r'^k\d*$')

def op_class(o):
    lo = o.lower().strip().strip('[]').strip()
    if not lo:
        return None
    if lo.startswith('imm') or re.match(r'^\d+$', lo):
        return 'I'
    if _VECM.match(lo): return 'VM'
    if _VEC.match(lo):  return 'V'
    if _MMXM.match(lo): return 'MM'
    if _MMX.match(lo):  return 'M'
    if _GPRM.match(lo): return 'GM'
    if re.match(r'^(r8|r16|r32|r64|eax|rax|ax|al|cl|ecx|rcx|dx|edx|rdx|esi|edi|ebx|bl|bx)$', lo):
        return 'G'
    if _KREG.match(lo): return 'K'
    if _MEM.match(lo) or lo.startswith('m'): return 'momly'
    if re.match(r'^st\(', lo) or re.match(r'^st\d*$', lo): return 'S'
    if lo.startswith('rel'): return 'R'
    return '?'

def shape_of(opstr):
    ops = opstr.split(None, 1)[1] if ' ' in opstr else ''
    out = []
    for o in re.split(r',\s*', ops):
        o = re.sub(r'\{[^}]*\}', '', o).strip()
        c = op_class(o)
        if c:
            out.append(c)
    return tuple(out)

if __name__ == '__main__':
    for s in ["MOVDQA xmm1, xmm2/m128", "PSRLDQ xmm1, imm8", "FLD m80fp", "FLD ST(i)",
              "STOSB [m8], [AL]", "PMOVMSKB r32, xmm", "PCMPEQB mm, mm/m64",
              "VMOVAPS ymm1 {k1}{z}, ymm2/m256", "CVTSI2SS xmm1, r/m32",
              "VPTERNLOGD ymm1 {k1}{z}, ymm2, ymm3/m256, imm8"]:
        print(f"{s:52s} -> {shape_of(s)}")
