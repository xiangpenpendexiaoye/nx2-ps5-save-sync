"""Probe the DSSS/Mandarin layout of the real PRAGMATA saves."""
import os
import struct

T = os.path.join(os.environ["TEMP"], "prag")
FILES = [
    ("NS2 data000.bin", os.path.join(T, "ext", "data000.bin")),
    ("NS2 data00-1.bin", os.path.join(T, "ext", "data00-1.bin")),
    ("PS5 data00-1.bin", os.path.join(T, "ps5_data00-1.bin")),
    ("PS5 data000.bin", os.path.join(T, "prag_data000.bin")),
]
MASK = (1 << 64) - 1
ADD = 0x9E3779B97F4A7C15
MUL1 = 0xBF58476D1CE4E5B9
MUL2 = 0x94D049BB133111EB


def next_int(state):
    state = (state + ADD) & MASK
    z = state
    z = ((z ^ (z >> 30)) * MUL1) & MASK
    z = ((z ^ (z >> 27)) * MUL2) & MASK
    return state, z ^ (z >> 31)


def describe(label, path):
    data = open(path, "rb").read()
    print("=" * 72)
    print(f"{label}: {len(data)} bytes")
    magic, version, flags, extra = struct.unpack_from("<IIII", data, 0)
    print(f"  magic={data[:4]!r} version={version} flags=0x{flags:x} field12=0x{extra:08x}")
    print(f"  head 32: {data[:32].hex()}")
    print(f"  tail 24: {data[-24:].hex()}")
    # Mandarin tail: [0x80 RSA int][8-byte decrypted_size][4-byte murmur3]
    dec_len = struct.unpack_from("<Q", data, len(data) - 12)[0]
    file_hash = struct.unpack_from("<I", data, len(data) - 4)[0]
    print(f"  decrypted_len(-12)={dec_len}  hash32={file_hash:08x}")
    if flags & 0x10:
        state = 0x7DA24A9E1479F3D7
        blocks = []
        n_potential = ((dec_len & 0x3FFF) != 0) + (dec_len >> 14)
        for _ in range(n_potential):
            state, z = next_int(state)
            blocks.append((z & 7) + 1)
        print(f"  potential blocks={n_potential}, sizes={blocks[:40]}")
        left = dec_len
        real = 0
        total = 0x80
        for b in blocks:
            real += 1
            total += b * 0x4000 + 0x210
            if left <= b * 0x4000:
                break
            left -= b * 0x4000
        print(f"  real blocks={real}, predicted encrypted payload={total}")
        # offset = 16 aligned to 16 (MANDARIN), encrypted region = len - offset - 4 - 12?
        for off in (16, 32, 48):
            enc = len(data) - off - 4
            print(f"  off={off}: enc region={enc}, diff vs predicted={enc - total}")
        # PRNG mask check: first 8 bytes of encrypted data XOR expected x0 first 8
        P = int.from_bytes(bytes.fromhex("f33b6fb972a0b72515e45c391829e182ad8a9bdc0a64d3444d79c810ab863717"), "little")
        R = int.from_bytes(bytes.fromhex("e66f544afcce68c5ef07b9a07b277585344a1db61376e831f73b9fbd5f44f715"), "little")
        x0 = pow(R, 0x14, P)
        x0b = x0.to_bytes(64, "little")
        key = 526253637
        state, _ = next_int(0x3F90D767F13ABE2E)
        # block sizes consumed already; state after that loop
        s = 0x7DA24A9E1479F3D7
        for _ in range(n_potential):
            s, _ = next_int(s)
        s = (s + (~key & MASK)) & MASK
        for _ in range(16):
            s, _ = next_int(s)
        mask = bytearray()
        for _ in range(8):
            s, z = next_int(s)
            mask.append(z & 0xFF)
        target = bytes(a ^ b for a, b in zip(data[16:24], x0b[:8]))
        print(f"  expected_x0[0:8]={x0b[:8].hex()}")
        print(f"  target prng mask={target.hex()}  computed(key=526253637)={bytes(mask).hex()}  match={target==bytes(mask)}")
        # try brute-force small keys by matching mask (state after 16 skips)
        base_state = s
        found = None
        for k in range(0, 1 << 22):
            st = (s - 0)  # placeholder
            break
        print(f"  data[16:32]={data[16:32].hex()}")


if __name__ == "__main__":
    for label, path in FILES:
        if os.path.isfile(path):
            describe(label, path)
        else:
            print(f"missing {path}")
