"""Inspect Capcom RE Engine "DSSS" save containers.

    python tools/analyze_dsss.py <file> [...]

Prints the container header, the entropy of the payload (encrypted data sits near
8.0 bits/byte, plain structured data far below), how much of it is printable
ASCII, and whether any known compression stream hides at a small offset.
"""
import math
import sys
import zlib
from collections import Counter

MAGICS = {
    b"\x78\x01": "zlib (fast)",
    b"\x78\x5e": "zlib",
    b"\x78\x9c": "zlib (default)",
    b"\x78\xda": "zlib (best)",
    b"\x1f\x8b": "gzip",
    b"\x04\x22\x4d\x18": "lz4 frame",
    b"\x28\xb5\x2f\xfd": "zstd",
    b"BZh": "bzip2",
    b"\x5d\x00\x00": "lzma",
}


def entropy(data):
    if not data:
        return 0.0
    counts = Counter(data)
    total = len(data)
    acc = 0.0
    for n in counts.values():
        p = n / total
        acc -= p * math.log2(p)
    return acc


def printable_ratio(data):
    if not data:
        return 0.0
    return sum(1 for b in data if 32 <= b < 127 or b in (9, 10, 13)) / len(data)


def find_magics(data, limit=0x400):
    hits = []
    head = data[:limit]
    for magic, name in MAGICS.items():
        index = head.find(magic)
        if index >= 0:
            hits.append((index, name))
    return sorted(hits)


def ascii_strings(data, minimum=6, limit=12):
    out = []
    run = bytearray()
    for byte in data:
        if 32 <= byte < 127:
            run.append(byte)
        else:
            if len(run) >= minimum:
                out.append(run.decode("ascii", "replace"))
                if len(out) >= limit:
                    return out
            run = bytearray()
    if len(run) >= minimum:
        out.append(run.decode("ascii", "replace"))
    return out


def describe(path):
    with open(path, "rb") as handle:
        data = handle.read()

    print("=" * 74)
    print(f"{path}  ({len(data)} bytes)")
    head = data[:16]
    if head[:4] == b"DSSS":
        version = int.from_bytes(head[4:8], "little")
        flags = int.from_bytes(head[8:12], "little")
        extra = int.from_bytes(head[12:16], "little")
        print(f"  header: DSSS version={version} flags=0x{flags:x} field12=0x{extra:x}")
    else:
        print(f"  header: {head!r}")

    payload = data[16:]
    print(f"  entropy  : whole={entropy(data):.3f}  payload={entropy(payload):.3f} bits/byte")
    print(f"  printable: whole={printable_ratio(data):.1%}  payload={printable_ratio(payload):.1%}")

    hits = find_magics(data)
    print(f"  compression streams in first 1 KB: {hits if hits else 'none'}")

    top = Counter(payload[:65536]).most_common(6)
    print(f"  most common payload bytes: {[(hex(b), c) for b, c in top]}")

    strings = ascii_strings(payload)
    print(f"  sample strings: {strings if strings else 'none'}")

    # Try to inflate from every offset near the start: a hidden zlib stream would
    # mean the payload is compressed, not encrypted.
    for offset in range(0, min(256, len(data))):
        for wbits in (15, -15):
            try:
                chunk = zlib.decompressobj(wbits)
                out = chunk.decompress(data[offset:offset + 1 << 20], 4096)
                if len(out) > 64:
                    print(f"  !! inflatable at offset {offset} (wbits={wbits}): {out[:48]!r}")
            except zlib.error:
                pass


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    for path in sys.argv[1:]:
        describe(path)
