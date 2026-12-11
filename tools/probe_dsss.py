"""Structural probe for Capcom DSSS save containers.

    python tools/probe_dsss.py <file> [<file2> ...]

Splits a DSSS file into header / body / trailer, reports whether the body length
lines up with Blowfish's 8-byte block size, and (given two files) how much of the
ciphertext prefix is identical - a shared prefix means the IV is fixed, a fully
different body means a random IV or a stream nonce.
"""
import struct
import sys


def load(path):
    with open(path, "rb") as handle:
        return handle.read()


def show(path):
    data = load(path)
    if data[:4] != b"DSSS":
        print(f"{path}: not a DSSS container ({data[:4]!r})")
        return None
    version, flags, field12 = struct.unpack_from("<III", data, 4)
    body = data[16:-4]
    tail = struct.unpack("<I", data[-4:])[0]
    print(f"{path}  ({len(data)} bytes)")
    print(f"  version={version} flags=0x{flags:x} field12=0x{field12:08x}")
    print(f"  body={len(body)} bytes  body%8={len(body) % 8}  body%16={len(body) % 16}")
    print(f"  trailer=0x{tail:08x}")
    return data


def compare(one, two):
    prefix = 0
    for a, b in zip(one, two):
        if a != b:
            break
        prefix += 1
    limit = min(len(one), len(two))
    diff = sum(1 for i in range(16, limit) if one[i] != two[i])
    print(f"  identical prefix: {prefix} bytes")
    print(f"  differing payload bytes: {diff} of {limit - 16} ({diff / max(1, limit - 16):.2%})")


if __name__ == "__main__":
    paths = sys.argv[1:]
    if len(paths) < 1:
        print(__doc__)
        sys.exit(2)
    blobs = [show(path) for path in paths]
    if len(blobs) >= 2 and all(blobs[:2]):
        print("comparing first two:")
        compare(blobs[0], blobs[1])
