"""Decisive check: does the NS2 PRAGMATA binary contain the Mandarin constants?"""
import os

P = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
d = open(P, "rb").read()

CONSTS = {
    "Elgamal P": "f33b6fb972a0b72515e45c391829e182ad8a9bdc0a64d3444d79c810ab863717",
    "Elgamal Q": "f99db75c39d0db920a72ae1c8c9470c156c54d6e05b269a2a63c648855c39b0b",
    "Elgamal R": "e66f544afcce68c5ef07b9a07b277585344a1db61376e831f73b9fbd5f44f715",
    "RSA n": ("4fa448364f5b3507e945075cc21994bdedef96962c74d53159d50a5c62ed50864885ddf"
              "e79705dfad0b638220ca2299fccae152164590cc89d33698452a8f6416107a6952f126"
              "bb21ee3e332d2285db728c09bfa8cbd4c3b13b358b9838dea7cf39dc12e37066a09c"
              "f7809a0d0ea06c3bbaa14776400f403f863ed83b5bdd3c2"),
    "SplitMix ADD": "9e3779b97f4a7c15",
    "SplitMix MUL1": "bf58476d1ce4e5b9",
    "SplitMix MUL2": "94d049bb133111eb",
}
for name, hx in CONSTS.items():
    b = bytes.fromhex(hx)
    for variant, blob in (("LE", b), ("BE", b[::-1])):
        idx = []
        s = 0
        while len(idx) < 5:
            i = d.find(blob, s)
            if i < 0: break
            idx.append(i); s = i + 1
        if idx:
            print(f"{name} {variant}: {[hex(x) for x in idx]}")
    # also half-word movz/movk imm16 occurrences for 64-bit constants
    if len(b) == 8:
        v = int.from_bytes(b, "little")
        print(f"  imm16 pieces: {[hex((v >> (16*i)) & 0xFFFF) for i in range(4)]}")
