"""Samples entropy across a whole file so one opaque region cannot hide.

    python tools/entropy_profile.py <file> [<file> ...] [--points 12] [--size 65536]
"""
import math
import sys


def entropy(chunk):
    if not chunk:
        return 0.0
    counts = [0] * 256
    for byte in chunk:
        counts[byte] += 1
    total = float(len(chunk))
    value = 0.0
    for count in counts:
        if count:
            share = count / total
            value -= share * math.log(share, 2)
    return value


def main():
    files = [a for a in sys.argv[1:] if not a.startswith("--")]
    points = 12
    if "--points" in sys.argv:
        points = int(sys.argv[sys.argv.index("--points") + 1])
    size = 65536
    if "--size" in sys.argv:
        size = int(sys.argv[sys.argv.index("--size") + 1])

    for path in files:
        with open(path, "rb") as handle:
            data = handle.read()
        print(f"== {path}: {len(data)} bytes")
        step = max(1, (len(data) - size) // (points - 1))
        for index in range(points):
            start = min(index * step, max(0, len(data) - size))
            print(f"  +0x{start:08x}  entropy {entropy(data[start:start + size]):5.2f}")
        print(f"  tail 64: {' '.join(f'{b:02x}' for b in data[-64:])}")


if __name__ == "__main__":
    main()
