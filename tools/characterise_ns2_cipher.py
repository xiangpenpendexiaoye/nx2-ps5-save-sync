"""Characterise the NS2 PRAGMATA save cipher: what crypto is actually present."""
import os
import struct

P = r"C:\game\ps4\PRAGMATA\updates\196608\exefs\main"
d = open(P, "rb").read()
n = len(d) // 4
words = struct.unpack_from("<%dI" % n, d, 0)

# ARM64 AES instructions: AESE 0x4E284800 | Rn<<5 | Rd ; AESD 0x4E285800
def count_opcode(base):
    mask = 0xFFFFFC00  # ignore Rn(5) and Rd(5)
    return sum(1 for w in words if (w & mask) == base)
print("aese opcode count:", count_opcode(0x4E284800))
print("aesd opcode count:", count_opcode(0x4E285800))
print("aesmc opcode count:", count_opcode(0x4E286800))

# Blowfish P-array first 4 words (little endian)
P_ARR = bytes.fromhex("243f6a8885a308d313198a2e03707344")
for name, blob in (("Blowfish P-array LE", P_ARR), ("Blowfish P-array BE", P_ARR[::-1])):
    i = d.find(blob)
    print(f"{name}: {hex(i) if i >= 0 else 'not found'}")

# AES S-box
SBOX = bytes.fromhex("637c777bf26b6fc53001672bfed7ab76")
print("AES S-box:", [hex(i) for i in [d.find(SBOX)]])

# crypto-ish strings
import re
keys = [b"DSSS", b"pfsSKKey", b"SaveEncryptionKey", b"bfEncrypt", b"Mandarin",
        b"SplitMix", b"AES", b"aes", b"Blowfish", b"blowfish", b"cityhash", b"murmur"]
for k in keys:
    c = d.count(k)
    if c:
        print(f"string {k.decode(errors='replace')}: {c} occurrences")
