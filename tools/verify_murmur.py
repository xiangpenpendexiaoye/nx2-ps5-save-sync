"""Final structural verification of the NS2 PRAGMATA saves vs the Mandarin spec."""
import os
import struct

T = os.environ["TEMP"]
M = (1 << 64) - 1
ADD, M1, M2 = 0x9E3779B97F4A7C15, 0xBF58476D1CE4E5B9, 0x94D049BB133111EB


def nxt(s):
    s = (s + ADD) & M
    z = s
    z = ((z ^ (z >> 30)) * M1) & M
    z = ((z ^ (z >> 27)) * M2) & M
    return s, z ^ (z >> 31)


def murmur3(data, seed=0xFFFFFFFF):
    c1, c2 = 0xCC9E2D51, 0x1B873593
    h1 = seed & 0xFFFFFFFF
    length = len(data)
    rounded = length & 0xFFFFFFFC
    for i in range(0, rounded, 4):
        k1 = struct.unpack_from("<I", data, i)[0]
        k1 = (k1 * c1) & 0xFFFFFFFF
        k1 = ((k1 << 15) | (k1 >> 17)) & 0xFFFFFFFF
        k1 = (k1 * c2) & 0xFFFFFFFF
        h1 ^= k1
        h1 = ((h1 << 13) | (h1 >> 19)) & 0xFFFFFFFF
        h1 = (h1 * 5 + 0xE6546B64) & 0xFFFFFFFF
    k1 = 0
    tail = data[rounded:]
    if len(tail) >= 3: k1 ^= tail[2] << 16
    if len(tail) >= 2: k1 ^= tail[1] << 8
    if len(tail) >= 1:
        k1 ^= tail[0]
        k1 = (k1 * c1) & 0xFFFFFFFF
        k1 = ((k1 << 15) | (k1 >> 17)) & 0xFFFFFFFF
        k1 = (k1 * c2) & 0xFFFFFFFF
        h1 ^= k1
    h1 ^= length
    h1 ^= h1 >> 16
    h1 = (h1 * 0x85EBCA6B) & 0xFFFFFFFF
    h1 ^= h1 >> 13
    h1 = (h1 * 0xC2B2AE35) & 0xFFFFFFFF
    h1 ^= h1 >> 16
    return h1


for name in ["data00-1.bin", "data000.bin"]:
    p = os.path.join(T, "prag", "ext", name)
    d = open(p, "rb").read()
    magic, ver, flags, f12 = struct.unpack_from("<IIII", d, 0)
    dec_len = struct.unpack_from("<Q", d, len(d) - 12)[0]
    stored = struct.unpack_from("<I", d, len(d) - 4)[0]
    calc = murmur3(d[:-4], 0xFFFFFFFF)
    n = ((dec_len & 0x3FFF) != 0) + (dec_len >> 14)
    s = 0x7DA24A9E1479F3D7
    sizes = []
    for _ in range(n):
        s, z = nxt(s)
        sizes.append((z & 7) + 1)
    print(f"{name}: flags=0x{flags:x} version={ver} decrypted_len={dec_len}")
    print(f"  murmur3: stored=0x{stored:08x} calculated=0x{calc:08x}  match={stored == calc}")
    print(f"  potential blocks={n}, first sizes={sizes[:8]}")
    print(f"  encrypted region starts at 16, length={len(d) - 16 - 4}")
    print(f"  file tail 12: {d[-12:].hex()}")
