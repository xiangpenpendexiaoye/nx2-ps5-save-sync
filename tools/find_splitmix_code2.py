"""Find ARM64 movz/movk instructions carrying SplitMix64 constants, ignoring Rd."""
import os
import struct

P = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
CONSTS = {
    "ADD": 0x9E3779B97F4A7C15,
    "MUL1": 0xBF58476D1CE4E5B9,
    "MUL2": 0x94D049BB133111EB,
}
d = open(P, "rb").read()
n = len(d) // 4
words = struct.unpack_from("<%dI" % n, d, 0)

# templates ignoring Rd (low 5 bits)
def templates(value):
    out = []
    for sf in (0, 1):
        for hw in range(4 if sf else 2):
            imm16 = (value >> (16 * hw)) & 0xFFFF
            if imm16 == 0: continue
            for opc, base in (("movz", 0x52800000), ("movk", 0x72A00000)):
                w = (base | (sf << 31) | (hw << 21) | (imm16 << 5)) & 0xFFFFFFE0
                out.append((f"{opc}{'64' if sf else '32'}_hw{hw}_0x{imm16:04x}", w))
    return out

for name, val in CONSTS.items():
    print(f"=== {name} ===")
    for label, tmpl in templates(val):
        hits = [i * 4 for i, w in enumerate(words) if (w & 0xFFFFFFE0) == tmpl]
        if hits:
            print(f"  {label}: {len(hits)} hits, first {[hex(x) for x in hits[:8]]}")

# Also find the 64-bit literal pool words (any 8-byte aligned position)
print("\n=== 64-bit literals ===")
for name, val in CONSTS.items():
    b = struct.pack("<Q", val)
    idx = []
    s = 0
    while len(idx) < 10:
        i = d.find(b, s)
        if i < 0: break
        idx.append(i); s = i + 1
    if idx:
        print(f"  {name}: {[hex(x) for x in idx]}")
