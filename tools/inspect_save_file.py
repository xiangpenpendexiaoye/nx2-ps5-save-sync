"""Looks at one save file: head bytes, ASCII runs, and whether a known magic
("WLSYS" / "WLCHR" / "GVAS" / "DSSS") appears anywhere inside.

    python tools/inspect_save_file.py <file> [--magic WLSYS WLCHR]
"""
import math
import sys


def entropy(data):
    if not data:
        return 0.0
    counts = [0] * 256
    for byte in data:
        counts[byte] += 1
    total = float(len(data))
    value = 0.0
    for count in counts:
        if count:
            share = count / total
            value -= share * math.log(share, 2)
    return value


def hexdump(data, offset, length):
    return " ".join(f"{byte:02x}" for byte in data[offset:offset + length])


def printable_runs(data, minimum=5, limit=30):
    runs = []
    current = ""
    for byte in data:
        if 32 <= byte < 127:
            current += chr(byte)
        else:
            if len(current) >= minimum:
                runs.append(current)
            current = ""
    if len(current) >= minimum:
        runs.append(current)
    return runs[:limit]


def main():
    path = sys.argv[1]
    magics = [m.encode() for m in (sys.argv[2:] or ["WLSYS", "WLCHR", "GVAS", "DSSS"])]
    with open(path, "rb") as handle:
        data = handle.read()

    print(f"== {path}")
    print(f"  size {len(data)} bytes")
    print(f"  head 0x00: {hexdump(data, 0, 64)}")
    print(f"  head 0x40: {hexdump(data, 0x40, 32)}")
    print(f"  entropy(first 64 KiB): {entropy(data[:65536]):.3f}")
    for magic in magics:
        position = data.find(magic)
        print(f"  {magic.decode()}: {'at 0x%x' % position if position >= 0 else 'absent'}")
        if position > 0:
            print(f"    bytes before it: {hexdump(data, max(0, position - 16), 16)}")
            print(f"    after: {hexdump(data, position, 32)}")
        if position == 0:
            print(f"    after: {hexdump(data, 0, 32)}")
    runs = printable_runs(data[:65536])
    print(f"  ascii runs: {runs}")


if __name__ == "__main__":
    main()
