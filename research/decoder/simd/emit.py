#!/usr/bin/env python3
"""Generate Pianola SIMD/vector decode tables from structured x86 metadata.

Input:
  - research/decoder/simd/iced_defs.json (exported from iced-x86 1.21 OpCodeInfo)
  - research/decoder/simd/legacy_seed.json (established legacy SSE/x87/CET/PKU/string rows)

Output (under pno/):
  - inc/pno/vec_ops.def
  - inc/pno/vec_regs.def
  - inc/pno/vec_forms.def
  - inc/pno/vec_count.h
  - inc/pno/vec_dcount.h
  - src/vec_forms.def     (single source of truth for form descriptors + pno_vec_meta)
  - src/vec_keyid.def
  - src/vec_tab.def
  - src/vec_dtab.def
"""
import argparse
import json
import re
from collections import OrderedDict, defaultdict
from pathlib import Path

HERE = Path(__file__).resolve().parent
OUT = HERE.parents[2] / 'pno'

# BMI1/BMI2 scalar VEX mnemonics stay on pno_vec_bmi_path so their scalar
# PNO_FORM_* descriptors and semantics remain untouched.
BMI_MNEMONICS = {
    'ANDN', 'BEXTR', 'BLSI', 'BLSMSK', 'BLSR', 'BZHI',
    'MULX', 'PDEP', 'PEXT', 'RORX', 'SARX', 'SHLX', 'SHRX',
}

# Operand kinds we do not emit into the vector table (AMX tile, FMA4 is5,
# VP2INTERSECT/V4FMADD multi-reg groups, rare legacy-only kinds).
UNSUPPORTED_OP_KINDS = {
    'tmm_reg', 'tmm_rm', 'tmm_vvvv', 'sibmem',
    'xmm_is5', 'ymm_is5', 'imm4_m2z',
    'kp1_reg', 'zmmp3_vvvv', 'xmmp3_vvvv',
    'seg_rDI', 'seg_rSI', 'r32_vvvv', 'r64_vvvv',
}

# Map iced CpuidFeature -> pno_isa_ext_t suffix.
ISA_MAP = {
    'AVX512_BF16': 'AVX512BF16',
    'AVX512_BITALG': 'AVX512BITALG',
    'AVX512_IFMA': 'AVX512IFMA',
    'AVX512_VBMI': 'AVX512VBMI',
    'AVX512_VBMI2': 'AVX512VBMI2',
    'AVX512_VNNI': 'AVX512VNNI',
    'AVX512_VPOPCNTDQ': 'AVX512VPOPCNTDQ',
    'AVX512BW': 'AVX512BW',
    'AVX512CD': 'AVX512CD',
    'AVX512DQ': 'AVX512DQ',
    'AVX512VL': 'AVX512VL',
    'AVX512F': 'AVX512F',
    'AVX_VNNI': 'AVX_VNNI',
    'AVX2': 'AVX2',
    'FMA': 'FMA',
    'FMA4': 'FMA4',
    'F16C': 'F16C',
    'VAES': 'AES',
    'AES': 'AES',
    'VPCLMULQDQ': 'PCLMULQDQ',
    'PCLMULQDQ': 'PCLMULQDQ',
    'GFNI': 'GFNI',
    'SHA': 'SHA',
    'AVX': 'AVX',
    'SSE4_2': 'SSE4_2',
    'SSE4_1': 'SSE4_1',
    'SSSE3': 'SSSE3',
    'SSE3': 'SSE3',
    'SSE2': 'SSE2',
    'SSE': 'SSE',
    'MMX': 'MMX',
}

# Declarative Legacy 0F/0F38/0F3A coverage rules (auto-imported from iced_defs.json
# without overwriting established legacy_seed.json or scalar two-byte rows).
LEGACY_0F_CPUID = {'SSE', 'SSE2', 'SSE3'}
LEGACY_0F_EXTRA_MNEMS = {
    'PREFETCHNTA', 'PREFETCHT2', 'PREFETCHW', 'CLFLUSH', 'CLFLUSHOPT',
}
LEGACY_0F38_CPUID = {'SSSE3', 'SSE4_1', 'SSE4_2', 'AES', 'SHA', 'PCLMULQDQ', 'GFNI'}
LEGACY_0F3A_CPUID = {'SSSE3', 'SSE4_1', 'SSE4_2', 'AES', 'SHA', 'PCLMULQDQ', 'GFNI'}
LEGACY_SKIP_MNEMS = {'CRC32', 'MOVBE'}

PROFILES = {
    'full': {'VEX', 'EVEX'},
    'vex': {'VEX'},
    'evex': {'EVEX'},
}

# Bit masks matching pno/src/dec_internal.h
VM_CAN_BCAST       = 1 << 0
VM_CAN_ER          = 1 << 1
VM_CAN_SAE         = 1 << 2
VM_CAN_MASK        = 1 << 3
VM_CAN_ZERO        = 1 << 4
VM_REQ_MASK        = 1 << 5
VM_VVVV_ZERO       = 1 << 6
VM_MODE64          = 1 << 7
VM_MOD3_ONLY       = 1 << 8
VM_VSIB            = 1 << 9
VM_GATHER_NO_ALIAS = 1 << 10
VM_NO_LOCK         = 1 << 11
VM_ER_512          = 1 << 12
VM_VSIB_HALF       = 1 << 13
VM_NO_ZERO_MEM     = 1 << 14
VM_MEM_ONLY        = 1 << 15

LM_128       = 1 << 0
LM_256       = 1 << 1
LM_512       = 1 << 2
LM_LIG       = 1 << 3
LM_ALL       = 0x0f
LM_VVVV_MASK = 1 << 4

# Tuple type parsing from iced TupleType string -> (N, bcast_N or None)
TT_RE = re.compile(r'^N(\d+)(?:b(\d+))?$')


def parse_iced_tt(tt_str):
    m = TT_RE.match(tt_str)
    if not m:
        return None
    n = int(m.group(1))
    b = int(m.group(2)) if m.group(2) else None
    return (n, b)


def eval_pno_tt(tt_name, vec_w, evex_b):
    vw = vec_w // 8
    table = {
        'PNO_TT_NONE': vw if vw else 1,
        'PNO_TT_N1': 1, 'PNO_TT_N2': 2, 'PNO_TT_N4': 4, 'PNO_TT_N8': 8,
        'PNO_TT_N16': 16, 'PNO_TT_N32': 32, 'PNO_TT_N64': 64,
        'PNO_TT_FV': vw if vw else 1,
        'PNO_TT_HV': max(1, vw // 2),
        'PNO_TT_QV': max(1, vw // 4),
        'PNO_TT_OV': max(1, vw // 8),
        'PNO_TT_FV_B2': 2 if evex_b else (vw if vw else 1),
        'PNO_TT_FV_B4': 4 if evex_b else (vw if vw else 1),
        'PNO_TT_FV_B8': 8 if evex_b else (vw if vw else 1),
        'PNO_TT_HV_B2': 2 if evex_b else max(1, vw // 2),
        'PNO_TT_HV_B4': 4 if evex_b else max(1, vw // 2),
        'PNO_TT_HV_B8': 8 if evex_b else max(1, vw // 2),
        'PNO_TT_MOVDDUP': 8 if vec_w == 128 else (vw if vw else 1),
    }
    return table[tt_name]


def infer_pno_tt(entries, fixed128):
    """Infer exact pno_tuple_type_t from a merged set of EVEX entries."""
    pairs = []
    for e in entries:
        parsed = parse_iced_tt(e['tuple_type'])
        if parsed is None:
            continue
        vw = 128 if fixed128 else (128 << e['l'])
        pairs.append((vw, parsed[0], parsed[1]))
    if not pairs:
        return 'PNO_TT_NONE', 0

    bcast_vals = {b for _, _, b in pairs if b is not None}
    bcast_bits = (next(iter(bcast_vals)) * 8) if len(bcast_vals) == 1 else 0

    candidates = [
        'PNO_TT_FV_B4', 'PNO_TT_FV_B8', 'PNO_TT_FV_B2',
        'PNO_TT_HV_B4', 'PNO_TT_HV_B8', 'PNO_TT_HV_B2',
        'PNO_TT_FV', 'PNO_TT_HV', 'PNO_TT_QV', 'PNO_TT_OV', 'PNO_TT_MOVDDUP',
        'PNO_TT_N1', 'PNO_TT_N2', 'PNO_TT_N4', 'PNO_TT_N8',
        'PNO_TT_N16', 'PNO_TT_N32', 'PNO_TT_N64',
    ]
    for cand in candidates:
        ok = True
        for vw, n, b in pairs:
            if eval_pno_tt(cand, vw, 0) != n:
                ok = False
                break
            if b is not None and eval_pno_tt(cand, vw, 1) != b:
                ok = False
                break
        if ok:
            return cand, bcast_bits
    # Fallback: use the first entry's N
    n0, b0 = pairs[0][1], pairs[0][2]
    return f'PNO_TT_N{n0}', (b0 * 8 if b0 else 0)


def pick_isa(cpuid_list):
    for f in cpuid_list:
        if f in ISA_MAP:
            return 'PNO_ISA_' + ISA_MAP[f]
    return 'PNO_ISA_BASE'


def map_op_kind(k):
    """Map iced OpCodeOperandKind -> (pno_src, pno_cls, name_tag, meta)."""
    if k in ('xmm_reg', 'ymm_reg', 'zmm_reg'):
        return ('PNO_SRC_REG', 'PNO_RC_VEC', 'RV', {'vec_w': {'x': 128, 'y': 256, 'z': 512}[k[0]]})
    if k in ('xmm_vvvv', 'ymm_vvvv', 'zmm_vvvv'):
        return ('PNO_SRC_VVVV', 'PNO_RC_VEC', 'VV', {'vec_w': {'x': 128, 'y': 256, 'z': 512}[k[0]]})
    if k in ('xmm_or_mem', 'ymm_or_mem', 'zmm_or_mem'):
        return ('PNO_SRC_RM', 'PNO_RC_VEC', 'MV', {'vec_w': {'x': 128, 'y': 256, 'z': 512}[k[0]], 'rm_kind': 'both'})
    if k in ('xmm_rm', 'ymm_rm', 'zmm_rm'):
        return ('PNO_SRC_RM', 'PNO_RC_VEC', 'RV', {'vec_w': {'x': 128, 'y': 256, 'z': 512}[k[0]], 'rm_kind': 'reg'})
    if k in ('xmm_is4', 'ymm_is4'):
        return ('PNO_SRC_IS4', 'PNO_RC_VEC', 'IV', {'vec_w': {'x': 128, 'y': 256}[k[0]]})
    if k == 'k_reg':
        return ('PNO_SRC_REG', 'PNO_RC_MASK', 'RK', {})
    if k == 'k_vvvv':
        return ('PNO_SRC_VVVV', 'PNO_RC_MASK', 'VK', {})
    if k == 'k_rm':
        return ('PNO_SRC_RM', 'PNO_RC_MASK', 'RK', {'rm_kind': 'reg'})
    if k == 'k_or_mem':
        return ('PNO_SRC_RM', 'PNO_RC_MASK', 'MK', {'rm_kind': 'both'})
    if k in ('r32_reg', 'r64_reg'):
        w = 64 if k.startswith('r64') else 32
        return ('PNO_SRC_REG', 'PNO_RC_GPR', f'RG{w}', {'gpr_w': w})
    if k in ('r32_rm', 'r64_rm'):
        w = 64 if k.startswith('r64') else 32
        return ('PNO_SRC_RM', 'PNO_RC_GPR', f'RG{w}', {'gpr_w': w, 'rm_kind': 'reg'})
    if k in ('r32_or_mem', 'r64_or_mem'):
        w = 64 if k.startswith('r64') else 32
        return ('PNO_SRC_RM', 'PNO_RC_GPR', f'MG{w}', {'gpr_w': w, 'rm_kind': 'both'})
    if k == 'mem':
        return ('PNO_SRC_RM', 'PNO_RC_MEM', 'ME', {'rm_kind': 'mem'})
    if k.startswith('mem_vsib'):
        idx_w = {'x': 128, 'y': 256, 'z': 512}[k[-1]]
        return ('PNO_SRC_RM', 'PNO_RC_MEM', 'ME', {'rm_kind': 'mem', 'vsib': True, 'vsib_w': idx_w})
    if k == 'imm8':
        return ('PNO_SRC_IMM', 'PNO_RC_IMM', 'II', {})
    return None


def mem_size_bytes(ms):
    return {
        'UInt8': 1, 'Int8': 1, 'UInt16': 2, 'Int16': 2, 'Float16': 2,
        'UInt32': 4, 'Int32': 4, 'Float32': 4,
        'UInt64': 8, 'Int64': 8, 'Float64': 8,
    }.get(ms, 0)


# Canonical name overrides to preserve 100% of existing referenced PNO_FORM_VEC_* names
LEGACY_VEX_NAME_MAP = {
    ('KMOVD', ('PNO_SRC_REG', 'PNO_RC_GPR'), ('PNO_SRC_RM', 'PNO_RC_MASK')): 'KMOVD_RG_RK',
    ('KMOVD', ('PNO_SRC_REG', 'PNO_RC_MASK'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'KMOVD_RK_RG',
    ('KMOVQ', ('PNO_SRC_REG', 'PNO_RC_GPR'), ('PNO_SRC_RM', 'PNO_RC_MASK')): 'KMOVQ_RG_RK',
    ('KMOVQ', ('PNO_SRC_REG', 'PNO_RC_MASK'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'KMOVQ_RK_RG',
    ('VPMOVMSKB', ('PNO_SRC_REG', 'PNO_RC_GPR'), ('PNO_SRC_RM', 'PNO_RC_VEC')): 'VPMOVMSKB_RG_RV',
    ('VPBROADCASTB', ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'VPBROADCASTB_RV_RG',
    ('VPBROADCASTD', ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'VPBROADCASTD_RV_RG',
    ('VMOVD', ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'VMOVD_RV_MG',
    ('VMOVD', ('PNO_SRC_RM', 'PNO_RC_GPR'), ('PNO_SRC_REG', 'PNO_RC_VEC')): 'VMOVD_MG_RV',
    ('VMOVQ', ('PNO_SRC_REG', 'PNO_RC_VEC'), ('PNO_SRC_RM', 'PNO_RC_GPR')): 'VMOVQ_RV_MG',
    ('VMOVQ', ('PNO_SRC_RM', 'PNO_RC_GPR'), ('PNO_SRC_REG', 'PNO_RC_VEC')): 'VMOVQ_MG_RV',
}


def build_base_name(opname, sc_list, tag_list):
    active_sc = tuple((s, c) for s, c in sc_list if s != 'PNO_SRC_NONE')
    ov = LEGACY_VEX_NAME_MAP.get((opname,) + active_sc)
    if ov:
        return ov
    return opname + ''.join(f'_{t}' for t in tag_list)


def main():
    ap = argparse.ArgumentParser(description='Generate Pianola SIMD/vector .def tables')
    ap.add_argument('--profile', choices=sorted(PROFILES.keys()), default='full')
    ap.add_argument('--defs', type=Path, default=HERE / 'iced_defs.json')
    ap.add_argument('--legacy-seed', type=Path, default=HERE / 'legacy_seed.json')
    args = ap.parse_args()

    allowed_fams = PROFILES[args.profile]
    iced_defs = json.loads(args.defs.read_text())
    legacy_seed = json.loads(args.legacy_seed.read_text())

    # Form registry:
    #   forms_by_name[name] = dict(name, op, nops, isa, gpr_w, fixed128, mem_w, bcast_w, tt, l_mask, vflags, sc)
    #   form_dedup[meta_key] = name
    forms_by_name = OrderedDict()
    form_dedup = {}
    vex_share_index = {}
    ops = set()

    EVEX_ONLY_VFLAGS = (VM_CAN_BCAST | VM_CAN_ER | VM_CAN_SAE | VM_CAN_MASK
                        | VM_CAN_ZERO | VM_REQ_MASK | VM_ER_512 | VM_NO_ZERO_MEM)

    def register_form(base_name, op, nops, isa, gpr_w, fixed128, mem_w, bcast_w,
                      tt, l_mask, vflags, sc, force_name=None, fam='legacy'):
        sc_t = tuple(tuple(x) for x in sc)
        meta_key = (op, nops, gpr_w, fixed128, mem_w, bcast_w, tt, l_mask, vflags, sc_t)
        if force_name is None and meta_key in form_dedup:
            return form_dedup[meta_key]
        # Allow EVEX to share an already-registered VEX form when all VEX-relevant
        # attributes match and VEX l_mask is a subset of EVEX l_mask.
        if force_name is None and fam == 'EVEX':
            core_key = (op, nops, gpr_w, fixed128, vflags & ~EVEX_ONLY_VFLAGS, sc_t)
            cand_name = vex_share_index.get(core_key)
            if cand_name is not None:
                cand = forms_by_name[cand_name]
                if not (cand['vflags'] & EVEX_ONLY_VFLAGS) and (cand['l_mask'] & ~l_mask) == 0:
                    # Compatible: upgrade the shared form with EVEX metadata (ignored by VEX)
                    cand['l_mask'] = l_mask
                    cand['tt'] = tt
                    cand['bcast_w'] = bcast_w
                    cand['vflags'] |= (vflags & EVEX_ONLY_VFLAGS)
                    if mem_w and not cand['mem_w']:
                        cand['mem_w'] = mem_w
                    return cand_name
        name = force_name or base_name
        if name in forms_by_name:
            if force_name is None:
                suffix = 'E' if fam == 'EVEX' else 'V'
                idx = 2
                cand = f'{base_name}_{suffix}'
                while cand in forms_by_name:
                    cand = f'{base_name}_{suffix}{idx}'
                    idx += 1
                name = cand
        forms_by_name[name] = {
            'name': name, 'op': op, 'nops': nops, 'isa': isa,
            'gpr_w': gpr_w, 'fixed128': fixed128, 'mem_w': mem_w,
            'bcast_w': bcast_w, 'tt': tt, 'l_mask': l_mask,
            'vflags': vflags, 'sc': sc_t,
        }
        if meta_key not in form_dedup:
            form_dedup[meta_key] = name
        if fam == 'VEX':
            core_key = (op, nops, gpr_w, fixed128, vflags & ~EVEX_ONLY_VFLAGS, sc_t)
            vex_share_index.setdefault(core_key, name)
        ops.add(op)
        return name

    # Dispatch tables:
    #   tab[(fam, map, pp, W)][opcode] = form_name
    #   dtab[(fam, map, pp, W, opcode, sel, mod3)] = form_name
    tab = defaultdict(dict)
    dtab = OrderedDict()

    # ---- 1. Seed established legacy SSE/x87/CET/PKU/string forms ----
    for fd in legacy_seed['forms']:
        vf = VM_NO_LOCK if fd.get('no_lock') else 0
        if fd['op'] in ('MOVMSKPS', 'MOVMSKPD', 'PMOVMSKB'):
            vf |= VM_MOD3_ONLY
        register_form(
            fd['name'], fd['op'], fd['nops'], 'PNO_ISA_' + fd['isa'],
            fd.get('gpr_w', 0), fd.get('fixed128', 0), fd.get('mem_w', 0), 0,
            'PNO_TT_NONE', LM_ALL, vf, fd['sc'], force_name=fd['name'])
    for row in legacy_seed['tab']:
        k = tuple(row['key'])
        tab[k][row['opcode']] = row['form']
    for row in legacy_seed['dtab']:
        k = tuple(row['key'])
        dtab[(k, row['opcode'], row['sel'], row['mod3'])] = row['form']

    # ---- 1b. Declarative Legacy 0F / 0F38 / 0F3A import from iced_defs.json ----
    seed_tab_slots = {(k, opc) for k, d in tab.items() for opc in d}
    seed_dtab_slots = {(k, opc, sel) for (k, opc, sel, _) in dtab}
    seed_dtab_opcs = {(k, opc) for (k, opc, _, _) in dtab}

    legacy_candidates = defaultdict(list)
    for e in iced_defs:
        if e['encoding'] != 'legacy' or e['op_code_len'] != 1:
            continue
        tbl = e['table']
        if tbl not in ('0F', '0F38', '0F3A'):
            continue
        mnem = e['mnemonic'].upper()
        if mnem in LEGACY_SKIP_MNEMS:
            continue
        if any(k.startswith('mm_') for k in e['op_kinds']):
            continue
        if any(k in UNSUPPORTED_OP_KINDS for k in e['op_kinds']):
            continue
        if len(e['op_kinds']) > 4:
            continue
        cpuid = set(e['cpuid'])
        if tbl == '0F':
            if not (cpuid & LEGACY_0F_CPUID) and mnem not in LEGACY_0F_EXTRA_MNEMS:
                continue
        elif tbl == '0F38':
            if not (cpuid & LEGACY_0F38_CPUID):
                continue
        elif tbl == '0F3A':
            if not (cpuid & LEGACY_0F3A_CPUID):
                continue
        mapped = [map_op_kind(k) for k in e['op_kinds']]
        if any(m is None for m in mapped):
            continue
        pp = e['pp'] if e['pp'] != 'NONE' else 'NP'
        # Skip slots already seeded in legacy_seed.json
        opc = e['op_code']
        base_keys = [('legacy', tbl, pp, w) for w in ('WIG', 'W0', 'W1')]
        if e['is_group']:
            if any((bk, opc, e['group_index']) in seed_dtab_slots for bk in base_keys):
                continue
            if any((bk, opc) in seed_tab_slots for bk in base_keys):
                continue
        else:
            if any((bk, opc) in seed_tab_slots for bk in base_keys):
                continue
            if any((bk, opc) in seed_dtab_opcs for bk in base_keys):
                continue
        legacy_candidates[(tbl, pp, opc)].append((e, mapped))

    for (tbl, pp, opc), cand_list in sorted(legacy_candidates.items()):
        # Detect REX.W split: two entries at the same (tbl, pp, opc, is_group, group_index, rm_kind)
        # where one has mode32=True (W0) and the other has mode32=False, mode64=True (W1).
        by_grp = defaultdict(list)
        for e, mapped in cand_list:
            rm_kinds = [m[3]['rm_kind'] for m in mapped if 'rm_kind' in m[3]]
            rm_kind = rm_kinds[0] if rm_kinds else 'none'
            by_grp[(e['is_group'], e['group_index'], rm_kind)].append((e, mapped))

        w_buckets = defaultdict(list)
        for gk, gitems in by_grp.items():
            has_m32 = any(e['mode32'] for e, _ in gitems)
            has_m64_only = any(e['mode64'] and not e['mode32'] for e, _ in gitems)
            for e, mapped in gitems:
                if has_m32 and has_m64_only:
                    wk = 'W1' if (e['mode64'] and not e['mode32']) else 'W0'
                else:
                    wk = 'WIG'
                rm_kinds = [m[3]['rm_kind'] for m in mapped if 'rm_kind' in m[3]]
                rm_kind = rm_kinds[0] if rm_kinds else 'none'
                w_buckets[wk].append((e, mapped, rm_kind))

        for wk, items in sorted(w_buckets.items()):
            any_group = any(e['is_group'] for e, _, _ in items)
            k = ('legacy', tbl, pp, wk)
            use_dtab = any_group or len(items) > 1 or any(
                (bk, opc) in seed_dtab_opcs for bk in (('legacy', tbl, pp, 'WIG'), ('legacy', tbl, pp, 'W0'), ('legacy', tbl, pp, 'W1'))
            )
            for e, mapped, rm_kind in items:
                op = e['mnemonic'].upper()
                sc = [(m[0], m[1]) for m in mapped] + [('PNO_SRC_NONE', 'PNO_RC_NONE')] * (4 - len(mapped))
                tags = [m[2] for m in mapped]
                gpr_widths = {m[3]['gpr_w'] for m in mapped if 'gpr_w' in m[3]}
                gpr_w = max(gpr_widths) if gpr_widths else 0
                mem_w = mem_size_bytes(e['mem_size'])
                vf = VM_NO_LOCK
                if e['mode64'] and not e['mode32']:
                    vf |= VM_MODE64
                if rm_kind == 'reg':
                    vf |= VM_MOD3_ONLY
                elif rm_kind == 'mem':
                    vf |= VM_MEM_ONLY
                fname = register_form(
                    op + ''.join(f'_{t}' for t in tags), op, len(mapped), pick_isa(e['cpuid']),
                    gpr_w, 0, mem_w, 0, 'PNO_TT_NONE', LM_ALL, vf, sc, fam='legacy')
                if not use_dtab:
                    tab[k][opc] = fname
                elif e['is_group']:
                    if rm_kind in ('mem', 'both'):
                        dtab[(k, opc, e['group_index'], 0)] = fname
                    if rm_kind in ('reg', 'both'):
                        dtab[(k, opc, e['group_index'], 1)] = fname
                else:
                    for d in range(8):
                        if rm_kind in ('mem', 'both'):
                            dtab[(k, opc, d, 0)] = fname
                        if rm_kind in ('reg', 'both'):
                            dtab[(k, opc, d, 1)] = fname

    # Ensure VZEROUPPER and VZEROALL forms exist with exact legacy names
    register_form('VZEROUPPER', 'VZEROUPPER', 0, 'PNO_ISA_AVX',
                  0, 0, 0, 0, 'PNO_TT_NONE', LM_128, VM_VVVV_ZERO,
                  [('PNO_SRC_NONE', 'PNO_RC_NONE')] * 4, force_name='VZEROUPPER')
    register_form('VZEROALL', 'VZEROALL', 0, 'PNO_ISA_AVX',
                  0, 0, 0, 0, 'PNO_TT_NONE', LM_256, VM_VVVV_ZERO,
                  [('PNO_SRC_NONE', 'PNO_RC_NONE')] * 4, force_name='VZEROALL')
    tab[('VEX', '0F', 'NP', 'WIG')][0x77] = 'VZEROUPPER'

    # ---- 2. Group and emit VEX / EVEX entries from iced_defs.json ----
    # Group key: (fam, table, pp, w_key, opcode) -> list of parsed entries
    slot_groups = defaultdict(list)
    skipped = 0
    for e in iced_defs:
        fam = e['encoding']
        if fam not in allowed_fams:
            continue
        if e['table'] not in ('0F', '0F38', '0F3A'):
            continue
        if e['op_code_len'] != 1:
            continue
        if 'KNC' in e['cpuid']:
            continue
        mnem = e['mnemonic'].upper()
        if fam == 'VEX' and mnem in BMI_MNEMONICS:
            continue
        if mnem in ('VZEROUPPER', 'VZEROALL'):
            continue
        if any(k in UNSUPPORTED_OP_KINDS for k in e['op_kinds']):
            skipped += 1
            continue
        if len(e['op_kinds']) > 4:
            skipped += 1
            continue
        mapped = [map_op_kind(k) for k in e['op_kinds']]
        if any(m is None for m in mapped):
            skipped += 1
            continue

        pp = e['pp'] if e['pp'] != 'NONE' else 'NP'
        if e['is_wig']:
            w_keys = ['WIG']
        elif e['is_wig32']:
            # W0/W1 distinct in 64-bit; W1 is mode64-only
            w_keys = ['W0' if e['w'] == 0 else 'W1']
        else:
            w_keys = ['W0' if e['w'] == 0 else 'W1']

        # Determine rm_kind: 'reg', 'mem', 'both', or 'none'
        rm_kinds = [m[3]['rm_kind'] for m in mapped if 'rm_kind' in m[3]]
        rm_kind = rm_kinds[0] if rm_kinds else 'none'

        for wk in w_keys:
            slot_groups[(fam, e['table'], pp, wk, e['op_code'])].append((e, mapped, rm_kind))

    # Process each (fam, table, pp, wk, opcode) with VEX before EVEX so VEX keeps canonical names
    FAM_ORD = {'legacy': 0, 'VEX': 1, 'EVEX': 2}
    for (fam, tbl, pp, wk, opc), items in sorted(
            slot_groups.items(), key=lambda kv: (FAM_ORD[kv[0][0]], kv[0][1], kv[0][2], kv[0][3], kv[0][4])):
        # Sub-group by (is_group, group_index, is_rm_group, rm_group_index, rm_kind_bucket)
        # First check if all items have the same (is_group, group_index, is_rm_group, rm_group_index)
        # and compatible (mnem, sc_pattern) so they can use flat vec_tab!
        by_sub = defaultdict(list)
        for e, mapped, rm_kind in items:
            sc_pat = tuple((m[0], m[1]) for m in mapped)
            tags = tuple(m[2] for m in mapped)
            mnem = e['mnemonic'].upper()
            sub_k = (e['is_group'], e['group_index'], e['is_rm_group'], e['rm_group_index'],
                     rm_kind, mnem, sc_pat, tags)
            by_sub[sub_k].append((e, mapped, rm_kind))

        def make_form_for_cluster(sub_k, cluster_items):
            is_grp, grp_idx, is_rm_grp, rm_grp_idx, rm_kind, mnem, sc_pat, tags = sub_k
            entries = [x[0] for x in cluster_items]
            mapped0 = cluster_items[0][1]
            sc = list(sc_pat) + [('PNO_SRC_NONE', 'PNO_RC_NONE')] * (4 - len(sc_pat))
            nops = len(sc_pat)
            isa = pick_isa(entries[0]['cpuid'])

            # GPR width (from any r32/r64 operand)
            gpr_widths = {m[3]['gpr_w'] for _, mp, _ in cluster_items for m in mp if 'gpr_w' in m[3]}
            gpr_w = max(gpr_widths) if gpr_widths else 0

            # L mask and fixed128
            has_lig = any(e['is_lig'] for e in entries)
            ls = {e['l'] for e in entries}
            vec_ws = {m[3]['vec_w'] for _, mp, _ in cluster_items for m in mp if 'vec_w' in m[3]}
            has_vec = any(c == 'PNO_RC_VEC' for _, c in sc_pat)
            fixed128 = 1 if (has_vec and (has_lig or vec_ws == {128})) else 0

            l_mask = 0
            if has_lig:
                l_mask = LM_LIG
            else:
                if 0 in ls: l_mask |= LM_128
                if 1 in ls: l_mask |= LM_256
                if 2 in ls: l_mask |= LM_512
            if any(s == 'PNO_SRC_VVVV' and c == 'PNO_RC_MASK' for s, c in sc_pat):
                l_mask |= LM_VVVV_MASK

            # Memory width (for fixed scalar mem ops)
            mem_sizes = {mem_size_bytes(e['mem_size']) for e in entries}
            mem_w = next(iter(mem_sizes)) if len(mem_sizes) == 1 else 0

            # Tuple type & broadcast width
            if fam == 'EVEX':
                tt, bcast_w = infer_pno_tt(entries, fixed128)
            else:
                tt, bcast_w = 'PNO_TT_NONE', 0

            # Validation flags
            vflags = 0
            if fam == 'EVEX':
                if any(e['can_broadcast'] for e in entries): vflags |= VM_CAN_BCAST
                if any(e['can_er'] for e in entries):        vflags |= VM_CAN_ER
                if any(e['can_sae'] for e in entries):       vflags |= VM_CAN_SAE
                if any(e['can_mask'] for e in entries):      vflags |= VM_CAN_MASK
                if any(e['can_zero'] for e in entries):
                    vflags |= VM_CAN_ZERO
                    if sc_pat and sc_pat[0][0] == 'PNO_SRC_RM':
                        vflags |= VM_NO_ZERO_MEM
                if all(e['req_mask'] for e in entries) and entries[0]['req_mask']:
                    vflags |= VM_REQ_MASK
                if (vflags & (VM_CAN_ER | VM_CAN_SAE)) and not fixed128:
                    vflags |= VM_ER_512

            # vvvv must be 0 when no operand uses PNO_SRC_VVVV
            uses_vvvv = any(s == 'PNO_SRC_VVVV' for s, _ in sc_pat)
            if not uses_vvvv:
                vflags |= VM_VVVV_ZERO

            # Mode64 only
            if all(e['mode64'] and not e['mode32'] for e in entries):
                vflags |= VM_MODE64

            # ModRM mod constraints
            if rm_kind == 'reg':
                vflags |= VM_MOD3_ONLY
            elif rm_kind == 'mem':
                vflags |= VM_MEM_ONLY

            # VSIB
            is_vsib = any(m[3].get('vsib') for m in mapped0)
            if is_vsib:
                vflags |= VM_VSIB
                # Check if index vector width is half of dest vector width (e.g. VGATHERDPD/VPGATHERDQ/VSCATTERDPD/VPSCATTERDQ)
                vsib_pairs = []
                for e, mp, _ in cluster_items:
                    vw = 128 << e['l']
                    iw = next(m[3]['vsib_w'] for m in mp if m[3].get('vsib'))
                    vsib_pairs.append((vw, iw))
                if any(iw < vw for vw, iw in vsib_pairs):
                    vflags |= VM_VSIB_HALF
                if mnem.startswith(('VGATHER', 'VPGATHER')):
                    vflags |= VM_GATHER_NO_ALIAS

            base = build_base_name(mnem, sc, tags)
            return register_form(
                base, mnem, nops, isa, gpr_w, fixed128, mem_w, bcast_w,
                tt, l_mask, vflags, sc, fam=fam)

        # Decide flat vec_tab vs ModRM-grouped vec_dtab
        any_group = any(sk[0] or sk[2] for sk in by_sub)
        if not any_group and len(by_sub) == 1:
            sub_k, cluster_items = next(iter(by_sub.items()))
            fname = make_form_for_cluster(sub_k, cluster_items)
            tab[(fam, tbl, pp, wk)][opc] = fname
        else:
            # Emit into vec_dtab!
            # Order: specific rm_group first, then group/mod3 splits
            for sub_k, cluster_items in sorted(by_sub.items()):
                is_grp, grp_idx, is_rm_grp, rm_grp_idx, rm_kind, mnem, sc_pat, tags = sub_k
                fname = make_form_for_cluster(sub_k, cluster_items)
                k = (fam, tbl, pp, wk)
                if is_grp and is_rm_grp:
                    sel = 0xc0 | (grp_idx << 3) | rm_grp_idx
                    dtab[(k, opc, sel, 1)] = fname
                elif is_grp:
                    if rm_kind in ('mem', 'both'):
                        dtab[(k, opc, grp_idx, 0)] = fname
                    if rm_kind in ('reg', 'both'):
                        dtab[(k, opc, grp_idx, 1)] = fname
                else:
                    # Non-group mod=3 vs mod!=3 split (e.g., VMOVSD, VMOVLPS/VMOVHLPS, KMOV*)
                    for d in range(8):
                        if rm_kind in ('mem', 'both'):
                            dtab[(k, opc, d, 0)] = fname
                        if rm_kind in ('reg', 'both'):
                            dtab[(k, opc, d, 1)] = fname

    # ---- 3. Write generated .def and .h files ----
    # inc/pno/vec_ops.def (exclude scalar ops already declared in dec.h)
    dec_h_txt = (OUT / 'inc/pno/dec.h').read_text().split('#include "pno/vec_ops.def"', 1)[0]
    scalar_ops = set(re.findall(r'\bPNO_OP_(\w+)\b', dec_h_txt))
    with open(OUT / 'inc/pno/vec_ops.def', 'w') as f:
        f.write("/* Vector/SIMD semantic families. Generated by research/decoder/simd/emit.py;\n"
                " * derived from iced-x86 1.21 structured metadata. Do not hand-edit. */\n")
        for o in sorted(ops - scalar_ops):
            f.write(f"PNO_OP({o})\n")

    # inc/pno/vec_regs.def
    with open(OUT / 'inc/pno/vec_regs.def', 'w') as f:
        f.write("/* Vector, mask, MMX and x87 register names. Generated; see emit.py. */\n")
        for i in range(32): f.write(f"PNO_VREG({i}, XMM{i})\n")
        for i in range(8):  f.write(f"PNO_KREG({i}, K{i})\n")
        for i in range(8):  f.write(f"PNO_MMREG({i}, MM{i})\n")
        for i in range(8):  f.write(f"PNO_STREG({i}, ST{i})\n")

    # inc/pno/vec_forms.def
    with open(OUT / 'inc/pno/vec_forms.def', 'w') as f:
        f.write("/* Vector/SIMD static form enum names. Generated by research/decoder/simd/emit.py. */\n")
        for name in forms_by_name:
            f.write(f"PNO_VFORM({name})\n")

    # src/vec_forms.def (single source of truth!)
    with open(OUT / 'src/vec_forms.def', 'w') as f:
        f.write("/* Static SIMD form rows & unified metadata. Generated by research/decoder/simd/emit.py;\n"
                " * derived from iced-x86 1.21 structured metadata. Included by dec_tables.c. */\n")
        for fd in forms_by_name.values():
            sc_args = ', '.join(f"{s}, {c}" for s, c in fd['sc'])
            f.write(
                f"PNO_VEC_FORM({fd['name']}, PNO_OP_{fd['op']}, {fd['nops']}, {fd['isa']}, "
                f"{fd['gpr_w']}, {fd['fixed128']}, {fd['mem_w']}, {fd['bcast_w']}, "
                f"{fd['tt']}, 0x{fd['l_mask']:02x}u, 0x{fd['vflags']:04x}u, {sc_args})\n"
            )

    # src/vec_keyid.def, src/vec_tab.def, src/vec_dtab.def
    MAPIDX = {'one': 0, '0F': 1, '0F38': 2, '0F3A': 3}
    FAMIDX = {'legacy': 0, 'VEX': 1, 'EVEX': 2}
    PPIDX = {'NP': 0, '66': 1, 'F3': 2, 'F2': 3}
    WIDX = {'W0': 0, 'W1': 1, 'WIG': 2}

    def packed(fam, mp, pp, w):
        return ((FAMIDX[fam] * 4 + MAPIDX[mp]) * 4 + PPIDX[pp or 'NP']) * 3 + WIDX[w]

    all_keys = set(tab.keys()) | {k for (k, _, _, _) in dtab.keys()}
    keylist = sorted(all_keys, key=lambda k: packed(*k))
    keyid = {k: i for i, k in enumerate(keylist)}

    with open(OUT / 'src/vec_keyid.def', 'w') as f:
        f.write("/* Packed encoding key -> dispatch table index. Generated. */\n")
        kid_of = {packed(*k): i for k, i in keyid.items()}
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

    with open(OUT / 'src/vec_tab.def', 'w') as f:
        f.write("/* SIMD opcode -> form dispatch. Generated; see emit.py. */\n")
        for k in keylist:
            kid = keyid[k]
            for opc, fname in sorted(tab.get(k, {}).items()):
                f.write(f"PNO_VEC_ROW({kid}, 0x{opc:02x}, {fname})\n")

    with open(OUT / 'src/vec_dtab.def', 'w') as f:
        f.write("/* SIMD ModRM.reg/mod-selected dispatch rows. Generated. */\n")
        for (k, opc, sel, m3), fname in sorted(dtab.items(), key=lambda kv: (keyid[kv[0][0]], kv[0][1], kv[0][3], kv[0][2])):
            f.write(f"PNO_VEC_DROW({keyid[k]}, 0x{opc:02x}, {sel}, {m3}, {fname})\n")

    with open(OUT / 'inc/pno/vec_dcount.h', 'w') as f:
        f.write("/* Generated count; see research/decoder/simd/emit.py. */\n")
        f.write(f"#define PNO_VEC_DROW_COUNT {len(dtab)}\n")

    with open(OUT / 'inc/pno/vec_count.h', 'w') as f:
        f.write("/* Generated counts; see research/decoder/simd/emit.py. */\n")
        f.write(f"#define PNO_VEC_KEY_COUNT {len(keylist)}\n")
        f.write(f"#define PNO_VEC_KEY_PACKED {3 * 4 * 4 * 3}\n")

    print(f"profile={args.profile} ops={len(ops)} forms={len(forms_by_name)} "
          f"tabkeys={len(keylist)} flat={sum(len(v) for v in tab.values())} "
          f"drows={len(dtab)} skipped={skipped}")


if __name__ == '__main__':
    main()
