"""Test whether the NS2 PRAGMATA title id derives the DSSS encryption key/seed.

Uses the Mandarin brute_force oracle as a detector: if any candidate key/seed
derived from 0x0400C76024710000 reproduces the 8-byte PRNG mask of BOTH real NS2
saves, the NS2 build would be Mandarin with title-derived parameters.
"""
import os
import struct

T = os.environ["TEMP"]
M = (1 << 64) - 1
ADD, M1, M2 = 0x9E3779B97F4A7C15, 0xBF58476D1CE4E5B9, 0x94D049BB133111EB
SEED_ENC = 0x7DA24A9E1479F3D7
P = int.from_bytes(bytes.fromhex("f33b6fb972a0b72515e45c391829e182ad8a9bdc0a64d3444d79c810ab863717"), "little")
R = int.from_bytes(bytes.fromhex("e66f544afcce68c5ef07b9a07b277585344a1db61376e831f73b9fbd5f44f715"), "little")
X0 = pow(R, 0x14, P).to_bytes(64, "little")
TID = 0x0400C76024710000


def nxt(s):
    s = (s + ADD) & M
    z = s
    z = ((z ^ (z >> 30)) * M1) & M
    z = ((z ^ (z >> 27)) * M2) & M
    return s, (z ^ (z >> 31))


def sp_for(seed, n):
    s = seed
    for _ in range(n):
        s, _ = nxt(s)
    return s


def mask_ok(sp, key, target):
    st = (sp + ((~key) & M)) & M
    for _ in range(16):
        st, _ = nxt(st)
    out = bytearray()
    for _ in range(8):
        st, z = nxt(st)
        out.append(z & 0xFF)
    return bytes(out) == target


def samples():
    out = []
    for name in ["data00-1.bin", "data000.bin"]:
        p = os.path.join(T, "prag", "ext", name)
        d = open(p, "rb").read()
        dec = struct.unpack_from("<Q", d, len(d) - 12)[0]
        n = ((dec & 0x3FFF) != 0) + (dec >> 14)
        target = bytes(a ^ b for a, b in zip(d[16:24], X0[:8]))
        out.append((name, dec, n, target))
    return out


def main():
    s = samples()
    # candidate keys and seeds derived from the title id
    keys = {
        "tid_full": TID,
        "tid_low32": TID & 0xFFFFFFFF,
        "tid_high32": TID >> 32,
        "tid_low16": TID & 0xFFFF,
        "tid_byteswap": int.from_bytes(TID.to_bytes(8, "little"), "big"),
        "tid_xor": (TID ^ (TID >> 32)) & M,
        "tid_shr16": TID >> 16,
        "tid_shr8": TID >> 8,
        "tid_crc": 0,
        "tid_~": (~TID) & M,
        "appid": 3357650,
        "regionhash": 3208943443,
        "ps5_id": 526253637,
    }
    # murmur3-ish / simple hash of the title id string
    txt = "0400C76024710000".encode()
    h = 0xFFFFFFFF
    for b in txt:
        h = ((h * 0x1000193) ^ b) & 0xFFFFFFFF
    keys["tid_fnv_hex"] = h
    keys["tid_fnv_hex64"] = h | (TID & 0xFFFFFFFF00000000)
    seeds = {"pc_seed": SEED_ENC, "tid_full": TID, "tid_low32": TID & 0xFFFFFFFF,
             "tid_xor": (TID ^ (TID >> 32)) & M, "tid_~": (~TID) & M,
             "tid_byteswap": int.from_bytes(TID.to_bytes(8, "little"), "big")}

    print("samples:", [(n, dec, nn, t.hex()) for n, dec, nn, t in s])
    hits = 0
    for kname, key in keys.items():
        for sname, seed in seeds.items():
            ok = all(mask_ok(sp_for(seed, nn), key, t) for _, _, nn, t in s)
            if ok:
                print(f"  ** MATCH key={kname}(0x{key:x}) seed={sname}(0x{seed:x})")
                hits += 1
    print(f"tested {len(keys)*len(seeds)} (key, seed) combos, hits={hits}")

    # also: does any title-derived value appear as a 64-bit literal in main?
    exe = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
    if os.path.isfile(exe):
        d = open(exe, "rb").read()
        for kname, key in keys.items():
            b = struct.pack("<Q", key & M)
            i = d.find(b)
            if i >= 0:
                print(f"  literal {kname}(0x{key:x}) in main at 0x{i:x}")


if __name__ == "__main__":
    main()
