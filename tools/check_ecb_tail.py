"""Checks whether the encrypted-looking padding of a save repeats.

    python tools/check_ecb_tail.py <file> [<file> ...] [--tail 2097152]

If a save ends in a long zero-padding region, ECB (or a fixed-IV stream cipher)
turns that region into one repeating 16-byte block. Finding such a repeat tells
us the mode, and whether a keystream could ever be reused.
"""
import collections
import sys


def main():
    files = []
    tail = 2 * 1024 * 1024
    arguments = sys.argv[1:]
    index = 0
    while index < len(arguments):
        if arguments[index] == "--tail":
            tail = int(arguments[index + 1])
            index += 2
            continue
        files.append(arguments[index])
        index += 1

    for path in files:
        with open(path, "rb") as handle:
            handle.seek(0, 2)
            size = handle.tell()
            handle.seek(max(0, size - tail))
            body = handle.read()
        blocks = [body[i:i + 16] for i in range(0, len(body) - 15, 16)]
        counts = collections.Counter(blocks)
        top = counts.most_common(3)
        print(f"== {path} (tail {len(body)} bytes)")
        print(f"  aligned blocks {len(blocks)}, distinct {len(counts)}")
        for block, count in top:
            print(f"    x{count:6d}  {block.hex(' ')}")


if __name__ == "__main__":
    main()
