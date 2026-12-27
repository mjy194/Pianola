#!/usr/bin/env python3
"""mine.py - which instruction families does the pno decoder still reject?

Scans every corpus in /tmp with the pno x86-64 decoder and reports, per
corpus, how many instructions decode and how many fail.  For libc.text.bin
the scan is boundary-aligned (iced's own instruction boundaries) and every
failure is joined against /tmp/all_probe_out.txt to recover the iced code
name, so failures can be aggregated by mnemonic and by encoding family.
The other corpora have no iced dump, so they get a linear scan that resyncs
to failure_offset + 1 (same policy as /tmp/cov.c) and report counts only.

Usage:
    mine.py [--top N] [--fresh]

Outputs:
    stdout                       the tables
    /tmp/mine_fail_<corpus>.txt  raw "<offset> <rc>" failure lines
"""

import os
import re
import subprocess
import sys
from collections import Counter, defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
PNO = os.path.abspath(os.path.join(HERE, '../../../pno'))
SCAN_SRC = os.path.join(HERE, "mine_scan.c")
SCAN_BIN = "/tmp/mine_scan"
LIB = "libc.text"
ICED = "/tmp/libc.text.iced"
PROBE = "/tmp/all_probe_out.txt"

# corpus -> iced boundary dump (None => linear scan)
CORPORA = [
    ("libc.text", ICED),
    ("short", None),
    ("nop", None),
    ("mix", None),
    ("synth", None),
    ("small", None),
    ("long", None),
    # libc scanned linearly too: shows how much of the boundary-aligned
    # failure count is an artifact of misaligned resync.
    ("libc.text", None),
]

RC_NAME = {0: "error", -1: "end", -2: "truncated", -3: "invalid",
           -4: "too_long", -5: "unsupported"}

# Legacy prefixes, then REX (64-bit only).
LEGACY_PREFIXES = {0x66, 0x67, 0xF0, 0xF2, 0xF3,
                   0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65}


def build_helper():
    """Compile mine_scan.c against the pno static library when stale."""
    lib = os.path.join(PNO, "build/src/libpianola.a")
    if not os.path.exists(lib):
        sys.exit("missing %s" % lib)
    if (os.path.exists(SCAN_BIN)
            and os.path.getmtime(SCAN_BIN) > os.path.getmtime(SCAN_SRC)
            and os.path.getmtime(SCAN_BIN) > os.path.getmtime(lib)):
        return
    cmd = ["cc", "-O2", "-Wall", "-I", "inc", SCAN_SRC,
           "build/src/libpianola.a", "-o", SCAN_BIN]
    subprocess.run(cmd, cwd=PNO, check=True)


def run_scan(corpus, iced=None, fresh=False):
    """Return (total, ok, [(offset, rc), ...]).  Cached in /tmp."""
    binpath = "/tmp/%s.bin" % corpus
    if not os.path.exists(binpath):
        return None
    cache = "/tmp/mine_scan_%s.txt" % corpus
    if not fresh and os.path.exists(cache) and \
            os.path.getmtime(cache) > os.path.getmtime(binpath) and \
            os.path.getmtime(cache) > os.path.getmtime(SCAN_BIN):
        out = open(cache).read()
    else:
        argv = [SCAN_BIN, binpath] + ([iced] if iced else [])
        out = subprocess.run(argv, check=True, capture_output=True,
                             text=True).stdout
        open(cache, "w").write(out)
    fails = []
    total = ok = 0
    for line in out.splitlines():
        if line.startswith("SUMMARY"):
            kv = dict(p.split("=") for p in line.split()[1:])
            total, ok = int(kv["total"]), int(kv["ok"])
        else:
            off, rc = line.split()
            fails.append((int(off), int(rc)))
    return total, ok, fails


def read_iced_codes():
    """[(offset, length, code_name, operand_kinds)] in boundary order."""
    offs = []
    with open(ICED) as f:
        for line in f:
            p = line.split()
            if len(p) >= 3:
                offs.append((int(p[0]), int(p[1]), p[2]))
    rows = []
    with open(PROBE, errors="replace") as f:
        for i, line in enumerate(f):
            code = None
            kinds = []
            for tok in line.split():
                if tok.startswith("code="):
                    code = tok[5:]
                elif re.match(r"^op\d+=", tok):
                    kinds.append(tok.split("=", 1)[1].split(";")[0])
            if i < len(offs):
                off, ln, _ = offs[i]
                rows.append((off, ln, code or "?", kinds))
    return rows


def mnemonic_of(code):
    """'EVEX_Vpcmpeqb_kr_k1_ymm_ymmm256' -> 'vpcmpeqb'."""
    for pre in ("EVEX_", "VEX_", "MVEX_", "XOP_"):
        if code.startswith(pre):
            code = code[len(pre):]
            break
    return code.split("_")[0].lower()


def family_of(code, buf, off):
    """Encoding family: EVEX / VEX / XOP / MVEX / legacy 0F38 / 0F3A / 0F / 1B.

    Prefers the iced code-name prefix; falls back to the raw byte pattern
    for legacy encodings (prefixes, then REX, then the escape opcode).
    """
    for pre, fam in (("EVEX_", "EVEX"), ("VEX_", "VEX"),
                     ("XOP_", "XOP"), ("MVEX_", "MVEX")):
        if code.startswith(pre):
            return fam
    i = off
    n = len(buf)
    while i < n and buf[i] in LEGACY_PREFIXES:
        i += 1
    while i < n and 0x40 <= buf[i] <= 0x4F:  # REX
        i += 1
    if i < n and buf[i] == 0x0F:
        if i + 1 < n and buf[i + 1] == 0x38:
            return "legacy-0F38"
        if i + 1 < n and buf[i + 1] == 0x3A:
            return "legacy-0F3A"
        return "legacy-0F"
    return "legacy-1B"


def main():
    top_n = 30
    fresh = "--fresh" in sys.argv
    if "--top" in sys.argv:
        top_n = int(sys.argv[sys.argv.index("--top") + 1])

    build_helper()

    results = {}
    for corpus, iced in CORPORA:
        r = run_scan(corpus, iced, fresh)
        if r is None:
            print("skip %s (no /tmp/%s.bin)" % (corpus, corpus))
            continue
        results[(corpus, iced)] = r
        total, ok, fails = r
        tag = corpus if iced else "%s.linear" % corpus
        with open("/tmp/mine_fail_%s.txt" % tag, "w") as f:
            for off, rc in fails:
                f.write("%d %d\n" % (off, rc))

    # ---- corpus table -------------------------------------------------
    print("=" * 78)
    print("pno decoder coverage by corpus  (mode=64, ip=offset)")
    print("=" * 78)
    print("%-12s %-9s %12s %10s %9s  %s" %
          ("corpus", "scan", "decoded", "failures", "coverage", "failure kinds"))
    for corpus, iced in CORPORA:
        if (corpus, iced) not in results:
            continue
        total, ok, fails = results[(corpus, iced)]
        kinds = Counter(RC_NAME.get(rc, str(rc)) for _, rc in fails)
        kd = " ".join("%s=%d" % kv for kv in sorted(kinds.items())) or "-"
        print("%-12s %-9s %12d %10d %8.2f%%  %s" %
              (corpus, "boundary" if iced else "linear",
               total, len(fails), 100.0 * ok / total if total else 0.0, kd))

    # ---- raw failure offsets for non-libc corpora ---------------------
    print()
    print("=" * 78)
    print("raw failure offsets (linear scan, resync = failure_offset + 1)")
    print("=" * 78)
    for corpus, iced in CORPORA:
        if iced or corpus not in results:
            continue
        _, _, fails = results[corpus]
        path = "/tmp/mine_fail_%s.txt" % corpus
        if not fails:
            print("%-8s none (0 failures)" % corpus)
        elif len(fails) <= 24:
            print("%-8s %s" % (corpus, " ".join(str(o) for o, _ in fails)))
        else:
            head = " ".join(str(o) for o, _ in fails[:12])
            print("%-8s %d failures -> %s (first: %s ...)" %
                  (corpus, len(fails), path, head))

    # ---- libc: join failures against iced probe ----------------------
    if LIB not in results:
        return
    total, ok, fails = results[LIB]
    buf = open("/tmp/%s.bin" % LIB, "rb").read()
    rows = read_iced_codes()
    by_off = {off: (code, kinds) for off, _, code, kinds in rows}

    by_mnem = Counter()
    by_mnem_fam = defaultdict(Counter)
    by_fam = Counter()
    by_kinds = Counter()
    unmatched = 0
    rc_by_mnem = defaultdict(Counter)
    for off, rc in fails:
        hit = by_off.get(off)
        if hit is None:
            unmatched += 1
            continue
        code, kinds = hit
        m = mnemonic_of(code)
        fam = family_of(code, buf, off)
        by_mnem[m] += 1
        by_mnem_fam[m][fam] += 1
        by_fam[fam] += 1
        by_kinds["+".join(kinds) if kinds else "none"] += 1
        rc_by_mnem[m][RC_NAME.get(rc, str(rc))] += 1

    print()
    print("=" * 78)
    print("libc.text.bin failures by encoding family  (%d failing boundaries)" %
          len(fails))
    print("=" * 78)
    print("%-14s %8s %9s" % ("family", "count", "share"))
    for fam, c in by_fam.most_common():
        print("%-14s %8d %8.1f%%" % (fam, c, 100.0 * c / len(fails)))
    if unmatched:
        print("%-14s %8d %8.1f%%" % ("<unmatched>", unmatched,
                                     100.0 * unmatched / len(fails)))

    print()
    print("=" * 78)
    print("libc.text.bin top %d failing mnemonics" % top_n)
    print("=" * 78)
    print("%4s %-14s %8s %9s  %-14s %s" %
          ("#", "mnemonic", "count", "share", "family", "families / rc"))
    for i, (m, c) in enumerate(by_mnem.most_common(top_n), 1):
        fams = by_mnem_fam[m]
        detail = " ".join("%s:%d" % kv for kv in fams.most_common())
        rcs = " ".join("%s:%d" % kv for kv in rc_by_mnem[m].most_common())
        print("%4d %-14s %8d %8.1f%%  %-14s %s | %s" %
              (i, m, c, 100.0 * c / len(fails), fams.most_common(1)[0][0],
               detail, rcs))

    print()
    print("=" * 78)
    print("libc.text.bin failing operand shapes (iced operand kinds)")
    print("=" * 78)
    for k, c in by_kinds.most_common(20):
        print("%-40s %8d %8.1f%%" % (k, c, 100.0 * c / len(fails)))
    print()
    print("raw libc failures: /tmp/mine_fail_%s.txt (%d lines)" %
          (LIB, len(fails)))


if __name__ == "__main__":
    main()
