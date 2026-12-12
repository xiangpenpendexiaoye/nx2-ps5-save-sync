"""Analyse the RE9 (RE Requiem) NS2 save export against the DSSS/Mandarin probe."""
import os
import struct
import sys
import math
from collections import Counter

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from verify_murmur import murmur3

T = os.path.join(os.environ["TEMP"], "re9")


def entropy(data):
    if not data: return 0.0
    c = Counter(data); n = len(data)
    return -sum((v/n) * math.log2(v/n) for v in c.values())


def desc(name):
    p = os.path.join(T, name)
    d = open(p, "rb").read()
    magic, ver, flags, f12 = struct.unpack_from("<IIII", d, 0)
    dec = struct.unpack_from("<Q", d, len(d) - 12)[0]
    stored = struct.unpack_from("<I", d, len(d) - 4)[0]
    calc = murmur3(d[:-4], 0xFFFFFFFF)
    payload = d[16:-4]
    print(f"{name}: {len(d)} bytes")
    print(f"  magic={d[:4]!r} version={ver} flags=0x{flags:x} field12=0x{f12:08x}")
    print(f"  payload entropy={entropy(payload):.3f}  murmur3 stored=0x{stored:08x} calc=0x{calc:08x} match={stored==calc}")
    print(f"  decrypted_len(-12)={dec} (0x{dec:x})  payload={len(payload)}  payload%8={len(payload)%8}")
    print(f"  head[16:24]={d[16:24].hex()}")
    return d


if __name__ == "__main__":
    for n in ["data00-1.bin", "data000.bin", "data001Slot.bin"]:
        desc(n)
