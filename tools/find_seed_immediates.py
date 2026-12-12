"""Search ARM64 text for movz/movk immediate encodings of the Mandarin seeds."""
import os
import struct

P = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
SEEDS = [0x3F90D767F13ABE2E, 0x7DA24A9E1479F3D7]

# AArch64 MOVZ (32/64): 0xD2800000 | sf<<31 | hw<<21 | imm16<<5 | Rd
# MOVK:                 0xF2800000 | ...
def encodings(value):
    out = []
    for sf in (0, 1):
        bits = 64 if sf else 32
        for hw in range(4 if sf else 2):
            imm16 = (value >> (16 * hw)) & 0xFFFF
            if imm16 == 0:
                continue
            for opc, base in (("movz", 0x52800000), ("movk", 0x72A00000)):
                word = base | (sf << 31) | (hw << 21) | (imm16 << 5)
                out.append((f"{opc}{'64' if sf else '32'} hw{hw}", struct.pack("<I", word)))
    return out

data = open(P, "rb").read()
print("file size", len(data))
for seed in SEEDS:
    print(f"seed 0x{seed:016x}")
    for name, word in encodings(seed):
        idx = []
        start = 0
        while len(idx) < 6:
            i = data.find(word, start)
            if i < 0:
                break
            idx.append(i)
            start = i + 1
        if idx:
            print(f"  {name}: {[hex(x) for x in idx]}")
