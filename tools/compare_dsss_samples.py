"""Compare encrypted-region length vs Mandarin block prediction for RE9 and PRAGMATA."""
import math
import os
import struct
from collections import Counter

M = (1 << 64) - 1
ADD, M1, M2 = 0x9E3779B97F4A7C15, 0xBF58476D1CE4E5B9, 0x94D049BB133111EB
SEED = 0x7DA24A9E1479F3D7


def nxt(s):
    s = (s + ADD) & M
    z = s
    z = ((z ^ (z >> 30)) * M1) & M
    z = ((z ^ (z >> 27)) * M2) & M
    return s, z ^ (z >> 31)


def entropy(d):
    c = Counter(d); n = len(d)
    return -sum((v/n)*math.log2(v/n) for v in c.values())


def check(label, path):
    d = open(path, "rb").read()
    flags = struct.unpack_from("<I", d, 8)[0]
    dec = struct.unpack_from("<Q", d, len(d)-12)[0]
    n = ((dec & 0x3fff) != 0) + (dec >> 14)
    s = SEED; sizes = []
    for _ in range(n):
        s, z = nxt(s); sizes.append((z & 7) + 1)
    left = dec; real = 0; total = 0x80
    for b in sizes:
        real += 1; total += b*0x4000 + 0x210
        if left <= b*0x4000: break
        left -= b*0x4000
    enc = len(d) - 16 - 4
    print(f"{label:26s} flags=0x{flags:x} entropy={entropy(d[16:-4]):.3f} dec_len={dec:<9} "
          f"enc_region={enc:<9} mandarin_pred={total:<9} diff={enc-total:+}")


T = os.environ["TEMP"]
print("--- PRAGMATA (NS2) ---")
check("PRAGMATA data00-1.bin", os.path.join(T, "prag", "ext", "data00-1.bin"))
check("PRAGMATA data000.bin", os.path.join(T, "prag", "ext", "data000.bin"))
print("--- RE9 / RE Requiem (NS2) ---")
for n in ["data00-1.bin", "data000.bin", "data001Slot.bin"]:
    check("RE9 " + n, os.path.join(T, "re9", n))
