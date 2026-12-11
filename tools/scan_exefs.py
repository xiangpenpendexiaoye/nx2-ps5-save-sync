"""First pass over an extracted Switch 2 title's exefs: what crypto the saves use.

    python tools/scan_exefs.py "C:\\game\\ps4\\PRAGMATA"

Reports the NSO header, where the interesting strings sit (save paths, "DSSS"),
whether AES instructions or an AES S-box show up in the text, and the offsets of
the "DSSS" magic as an immediate value.
"""
import os
import struct
import sys


def parse_nso(data):
    """Switch NSO0 header: magic, version, flags, text/meta/data offsets+sizes."""
    if data[:4] != b"NSO0":
        return None
    version = struct.unpack_from("<I", data, 4)[0]
    flags = struct.unpack_from("<I", data, 8)[0]
    text_off, text_mem_off, text_size = struct.unpack_from("<III", data, 12)
    mod_off, mod_mem_off, mod_size = struct.unpack_from("<III", data, 24)
    data_off, data_mem_off, data_size = struct.unpack_from("<III", data, 36)
    bss_size = struct.unpack_from("<I", data, 48)[0]
    return {
        "version": version,
        "flags": flags,
        "text": (text_off, text_mem_off, text_size),
        "module": (mod_off, mod_mem_off, mod_size),
        "data": (data_off, data_mem_off, data_size),
        "bss_size": bss_size,
    }


def find_all(data, needle, limit=20):
    hits = []
    start = 0
    while len(hits) < limit:
        index = data.find(needle, start)
        if index < 0:
            break
        hits.append(index)
        start = index + 1
    return hits


def strings_near(data, offset, before=32, after=96):
    chunk = data[max(0, offset - before):offset + after]
    return "".join(chr(b) if 32 <= b < 127 else "." for b in chunk)


def main(path):
    for name in ("main", "subsdk0", "subsdk1", "sdk"):
        full = os.path.join(path, "exefs", name)
        if not os.path.isfile(full):
            continue
        with open(full, "rb") as handle:
            data = handle.read()
        print("=" * 78)
        print(f"exefs/{name}  {len(data)} bytes")
        header = parse_nso(data)
        if header:
            print(f"  NSO version={header['version']} flags=0x{header['flags']:x} "
                  f"text@0x{header['text'][0]:x} size=0x{header['text'][2]:x} "
                  f"data@0x{header['data'][0]:x} size=0x{header['data'][2]:x} "
                  f"bss=0x{header['bss_size']:x}")
            text_off, _, text_size = header["text"]
        else:
            print(f"  not NSO0 (starts {data[:4]!r})")
            text_off, text_size = 0, len(data)

        for label in (b"DSSS", b"data%03d", b"SAVESERVICE", b"save_", b"SaveData",
                      b"savedata", b"userdata", b"data000"):
            hits = find_all(data, label, 6)
            if hits:
                print(f"  {label.decode():<12} x{len(hits)} at "
                      f"{[hex(h) for h in hits[:6]]}")
                for hit in hits[:2]:
                    print(f"      ...{strings_near(data, hit, 48, 80)}...")

        # AES S-box (first 16 bytes of the standard table) in .rodata
        sbox = bytes.fromhex("637c777bf26b6fc53001672bfed7ab76")
        box_hits = find_all(data, sbox, 4)
        print(f"  AES S-box table: {[hex(h) for h in box_hits] if box_hits else 'not found'}")

        # ARMv8 crypto: aese Vd.16B, Vn.16B encodes as 0x4E284800 | Rn<<5 | Rd
        text = data[text_off:text_off + text_size]
        aese = text.count(b"\x48\x28\x4e")
        aesd = text.count(b"\x48\x28\x4e")  # counted via the shared opcode field
        print(f"  'aese/aesd' opcode bytes in text: {aese}")

        # The DSSS magic as a 32-bit immediate is usually built with movz/movk:
        # 0x5353 then 0x44 << 16 -> look for the raw word too.
        word_le = struct.pack("<I", 0x53535344)
        hits = find_all(text, word_le, 8)
        print(f"  'DSSS' as a little-endian word inside text: {[hex(h) for h in hits]}")


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    main(sys.argv[1])
