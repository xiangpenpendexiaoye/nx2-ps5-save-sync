"""Locate SplitMix64 ADD constant (movz/movk sequence) in the ARM64 text,
then dump surrounding disassembly for seed constants."""
import os
import re
import struct
import subprocess

P = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
ADD = 0x9E3779B97F4A7C15
MUL1 = 0xBF58476D1CE4E5B9
MUL2 = 0x94D049BB133111EB

d = open(P, "rb").read()

def enc_words(value):
    out = []
    for sf in (0, 1):
        for hw in range(4 if sf else 2):
            imm16 = (value >> (16 * hw)) & 0xFFFF
            if imm16 == 0: continue
            for opc, base in (("movz", 0x52800000), ("movk", 0x72A00000)):
                w = base | (sf << 31) | (hw << 21) | (imm16 << 5)
                out.append((f"{opc}{'64' if sf else '32'} hw{hw} imm16=0x{imm16:04x}",
                            struct.pack("<I", w & 0xFFFFFFFF)))
    return out

for name, val in (("ADD", ADD), ("MUL1", MUL1), ("MUL2", MUL2)):
    print(f"=== {name} 0x{val:016x} ===")
    for label, word in enc_words(val):
        idx = []
        s = 0
        while len(idx) < 8:
            i = d.find(word, s)
            if i < 0: break
            # ignore Rd bits: find with mask
            idx.append(i); s = i + 1
        if idx:
            print(f"  {label}: {[hex(x) for x in idx]}")
