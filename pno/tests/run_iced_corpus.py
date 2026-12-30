"""Check supported instructions in an ELF64 .text against iced.

Unsupported forms are counted separately; every accepted instruction must
match. Temporary reports are private to each invocation, including parallel
CTest runs.
"""
import argparse
import pathlib
import struct
import subprocess
import sys
import tempfile


def text_section(path):
    data = pathlib.Path(path).read_bytes()
    if data[:6] != b"\x7fELF\x02\x01":
        raise ValueError("expected a little-endian ELF64 input")
    shoff = struct.unpack_from("<Q", data, 40)[0]
    entsize, count, names_index = struct.unpack_from("<HHH", data, 58)
    sections = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * entsize)
                for i in range(count)]
    names = sections[names_index]
    strings = data[names[4]:names[4] + names[5]]
    for section in sections:
        name = strings[section[0]:].split(b"\0", 1)[0]
        if name == b".text":
            return data[section[4]:section[4] + section[5]]
    raise ValueError("input has no .text section")


def check_no_legacy_unsupported(report_path):
    if not report_path.exists():
        return
    offenders = []
    for line in report_path.read_text().splitlines():
        fields = line.split("\t")
        if len(fields) >= 3 and fields[0] == "UNSUPPORTED":
            code = fields[2]
            if not code.startswith(("VEX_", "EVEX_")):
                offenders.append(line)
    if offenders:
        sample = "\n".join(offenders[:20])
        raise SystemExit(
            f"Found {len(offenders)} non-VEX/EVEX UNSUPPORTED instructions:\n{sample}"
        )


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("oracle", help="Path to iced_check executable")
    parser.add_argument("decoder", help="Path to pianola_dec_diff executable")
    parser.add_argument("source", help="Path to ELF64 binary")
    parser.add_argument(
        "--forbid-legacy-unsupported",
        action="store_true",
        help="Fail if any non-VEX/EVEX instruction is reported as UNSUPPORTED",
    )
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="pno-iced-") as directory:
        root = pathlib.Path(directory)
        raw, dump, report = root / "text.bin", root / "text.iced", root / "report"
        raw.write_bytes(text_section(args.source))
        with dump.open("w") as output:
            subprocess.run([args.oracle, "dump_full", "0", str(raw.stat().st_size),
                            str(raw)], stdout=output, check=True)
        subprocess.run([args.decoder, str(raw), str(dump), "--strict",
                        "--allow-unsupported", "--report", str(report)],
                       check=True)
        if args.forbid_legacy_unsupported:
            check_no_legacy_unsupported(report)


if __name__ == "__main__":
    main()
