"""Brute-force the Mandarin key of the real PRAGMATA NS2 saves.

The first 8 bytes of encrypted data are XORed with a SplitMix64 mask derived from
the key (mandarin.rs brute_force). We invert that oracle over plausible key ranges
to find the key actually used by the Switch 2 build.
"""
import os
import struct
import sys

T = os.environ["TEMP"]
MASK = (1 << 64) - 1
ADD = 0x9E3779B97F4A7C15
MUL1 = 0xBF58476D1CE4E5B9
MUL2 = 0x94D049BB133111EB
SEED_ENC = 0x7DA24A9E1479F3D7
SEED_RSA = 0x3F90D767F13ABE2E
P = int.from_bytes(bytes.fromhex("f33b6fb972a0b72515e45c391829e182ad8a9bdc0a64d3444d79c810ab863717"), "little")
R = int.from_bytes(bytes.fromhex("e66f544afcce68c5ef07b9a07b277585344a1db61376e831f73b9fbd5f44f715"), "little")
X0 = pow(R, 0x14, P).to_bytes(64, "little")


def next_int(state):
    state = (state + ADD) & MASK
    z = state
    z = ((z ^ (z >> 30)) * MUL1) & MASK
    z = ((z ^ (z >> 27)) * MUL2) & MASK
    return state, z ^ (z >> 31)


def target_mask(data, decrypted_len):
    n_potential = ((decrypted_len & 0x3FFF) != 0) + (decrypted_len >> 14)
    state = SEED_ENC
    for _ in range(n_potential):
        state, _ = next_int(state)
    return bytes(a ^ b for a, b in zip(data[16:24], X0[:8])), state


def mask_for(key, state):
    # brute_force(): inv_key = !key, state = state + inv_key, 16 skips, 8 bytes
    st = (state + ((~key) & MASK)) & MASK
    for _ in range(16):
        st, _ = next_int(st)
    out = bytearray()
    for _ in range(8):
        st, z = next_int(st)
        out.append(z & 0xFF)
    return bytes(out)


def main():
    samples = [
        ("data00-1.bin", os.path.join(T, "prag", "ext", "data00-1.bin")),
        ("data000.bin", os.path.join(T, "prag", "ext", "data000.bin")),
        ("PS5 data000.bin", os.path.join(T, "prag_data000.bin")),
    ]
    for label, path in samples:
        if not os.path.isfile(path):
            continue
        data = open(path, "rb").read()
        flags = struct.unpack_from("<I", data, 8)[0]
        if not (flags & 0x10):
            print(f"{label}: flags=0x{flags:x} (plaintext, skip)")
            continue
        dec_len = struct.unpack_from("<Q", data, len(data) - 12)[0]
        target, state = target_mask(data, dec_len)
        print("=" * 70)
        print(f"{label}: flags=0x{flags:x} decrypted_len={dec_len} target={target.hex()} state={state:016x}")

        # 1) known constants from README / game.rs
        candidates = [526253637, 3357650, 3208943443, 0, 1, 0xFFFFFFFF, 0x0110000100000000]
        for key in candidates:
            if mask_for(key, state) == target:
                print(f"  ** MATCH key={key} (0x{key:x})")
                return key

        # 2) brute force over 32-bit id space in chunks, pure Python is slow:
        #    use the linear relation state = state + (~key) & MASK; try ranges
        #    around the constants first, then a broad 0..2^24 survey
        limit = int(sys.argv[1]) if len(sys.argv) > 1 else (1 << 24)
        found = []
        for key in range(limit):
            if mask_for(key, state) == target:
                found.append(key)
                print(f"  ** MATCH key={key} (0x{key:x})")
                return key
        print(f"  no match in 0..{limit}")
    return None


if __name__ == "__main__":
    main()
