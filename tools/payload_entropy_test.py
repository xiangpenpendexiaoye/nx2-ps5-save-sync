"""Decides whether a payload is ciphertext or just dense structure.

    python tools/payload_entropy_test.py <file> --skip 8

A real ciphertext does not compress (ratio ~1.00) and repeats no aligned
16-byte blocks; structured save data usually compresses somewhat and repeats
the padding blocks.
"""
import collections
import sys
import zlib


def main():
    path = sys.argv[1]
    skip = int(sys.argv[sys.argv.index("--skip") + 1]) if "--skip" in sys.argv else 0
    with open(path, "rb") as handle:
        data = handle.read()
    body = data[skip:]

    sample = body[:2 * 1024 * 1024]
    packed = zlib.compress(sample, 6)
    print(f"  {len(sample)} bytes -> zlib {len(packed)} bytes, ratio {len(packed) / len(sample):.3f}")

    blocks = [body[i:i + 16] for i in range(0, min(len(body), 1024 * 1024) - 15, 16)]
    counts = collections.Counter(blocks)
    top = counts.most_common(3)
    print(f"  aligned 16-byte blocks: {len(blocks)}, distinct {len(counts)}, "
          f"top repeat {top[0][1] if top else 0}")
    zero_block = b"\x00" * 16
    print(f"  all-zero blocks: {counts.get(zero_block, 0)}")
    print(f"  stamp/header: {data[:skip].hex(' ')}")


if __name__ == "__main__":
    main()
