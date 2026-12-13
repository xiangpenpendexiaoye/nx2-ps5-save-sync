"""Compares a PS5 and a Switch 2 variant of the same save file.

    python tools/compare_save_pair.py <ps5-file> <ns2-file> --ps5-skip 8 --ns2-skip 200

Finds where the two files agree, how much of the payload is shared, and prints
both headers, so the question "splice or convert?" gets a number instead of a
guess.
"""
import hashlib
import sys


def read(path):
    with open(path, "rb") as handle:
        return handle.read()


def main():
    ps5_path, ns2_path = sys.argv[1], sys.argv[2]
    ps5_skip = int(sys.argv[sys.argv.index("--ps5-skip") + 1]) if "--ps5-skip" in sys.argv else 0
    ns2_skip = int(sys.argv[sys.argv.index("--ns2-skip") + 1]) if "--ns2-skip" in sys.argv else 0

    ps5 = read(ps5_path)
    ns2 = read(ns2_path)
    ps5_body = ps5[ps5_skip:]
    ns2_body = ns2[ns2_skip:]

    print(f"PS5 {ps5_path}: {len(ps5)} bytes (header {ps5_skip}, body {len(ps5_body)})")
    print(f"  header: {' '.join(f'{b:02x}' for b in ps5[:ps5_skip])}")
    print(f"NS2 {ns2_path}: {len(ns2)} bytes (header {ns2_skip}, body {len(ns2_body)})")
    print(f"  header: {' '.join(f'{b:02x}' for b in ns2[:min(ns2_skip, 64)])}")
    print(f"  body length difference: {len(ns2_body) - len(ps5_body)}")

    same_length = min(len(ps5_body), len(ns2_body))
    if same_length:
        equal = sum(1 for a, b in zip(ps5_body[:same_length], ns2_body[:same_length]) if a == b)
        print(f"  bodies: {equal}/{same_length} identical bytes ({100.0 * equal / same_length:.2f}%)")
        first_diff = next((i for i in range(same_length) if ps5_body[i] != ns2_body[i]), None)
        print(f"  first difference at body offset: {first_diff}")
        print(f"    PS5: {' '.join(f'{b:02x}' for b in ps5_body[:32])}")
        print(f"    NS2: {' '.join(f'{b:02x}' for b in ns2_body[:32])}")

    print(f"  sha256 ps5 body: {hashlib.sha256(ps5_body).hexdigest()[:32]}")
    print(f"  sha256 ns2 body: {hashlib.sha256(ns2_body).hexdigest()[:32]}")

    # Does the PS5 body appear anywhere inside the Switch 2 file?
    probe = ps5_body[:4096]
    position = ns2.find(probe)
    print(f"  ps5 body head found in ns2 file at: {position}")
    probe2 = ps5_body[-4096:]
    print(f"  ps5 body tail found in ns2 file at: {ns2.find(probe2)}")


if __name__ == "__main__":
    main()
