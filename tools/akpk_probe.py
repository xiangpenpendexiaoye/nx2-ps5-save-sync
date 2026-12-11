"""Probe a RE Engine AKPK pak without extracting it.

    python tools/akpk_probe.py <pak file> [<pak file> ...]

Reads the header, then the tail, and prints whatever readable path names it finds
so we know whether the file table is plaintext (extractable) or scrambled.
"""
import os
import re
import struct
import sys


def readable(data, minimum=6, limit=40):
    out = []
    for match in re.finditer(rb"[\x20-\x7e]{%d,120}" % minimum, data):
        out.append((match.start(), match.group().decode("ascii", "replace")))
        if len(out) >= limit:
            break
    return out


def probe(path):
    size = os.path.getsize(path)
    print("=" * 76)
    print(f"{path}  ({size} bytes)")
    with open(path, "rb") as handle:
        head = handle.read(0x100)
        print(f"  magic={head[:4]!r} version={struct.unpack_from('<HH', head, 4)}")
        fields = struct.unpack_from("<" + "I" * 12, head, 8)
        print(f"  u32 x12: {[hex(v) for v in fields]}")

        handle.seek(max(0, size - (1 << 16)))
        tail = handle.read(1 << 16)
        names = readable(tail, 8, 25)
        print(f"  readable names in the last 64 KB: {len(names)}")
        for offset, text in names:
            print(f"    -0x{size - (1 << 16) + offset:x}  {text}")

        # A plaintext file table usually sits at the end; show the last 48 bytes.
        print(f"  last 48 bytes: {tail[-48:].hex()}")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    for argument in sys.argv[1:]:
        probe(argument)
