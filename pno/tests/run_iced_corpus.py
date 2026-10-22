"""Check supported instructions in an ELF64 .text against iced.

Unsupported forms are counted separately; every accepted instruction must
match. Temporary reports are private to each invocation, including parallel
CTest runs.
"""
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


def main():
    oracle, decoder, source = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="pno-iced-") as directory:
        root = pathlib.Path(directory)
        raw, dump = root / "text.bin", root / "text.iced"
        raw.write_bytes(text_section(source))
        with dump.open("w") as output:
            subprocess.run([oracle, "dump_full", "0", str(raw.stat().st_size),
                            str(raw)], stdout=output, check=True)
        subprocess.run([decoder, str(raw), str(dump), "--strict",
                        "--allow-unsupported", "--report", str(root / "report")],
                       check=True)


if __name__ == "__main__":
    main()
