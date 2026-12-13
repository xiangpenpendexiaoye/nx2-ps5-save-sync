"""Inspects a HITMAN (Glacier) save pair: index.save + data.save.

    python tools/inspect_glacier_save.py <folder with index.save and data.save>

Reports the index header, the zlib stream of data.save, and any platform tags,
so it is clear whether the two consoles' files differ in a header or not at all.
"""
import os
import sys
import zlib


def hexdump(data, offset, length=64):
    chunk = data[offset:offset + length]
    return " ".join(f"{byte:02x}" for byte in chunk)


def printable(data, minimum=6):
    out = []
    current = ""
    for byte in data:
        if 32 <= byte < 127:
            current += chr(byte)
        else:
            if len(current) >= minimum:
                out.append(current)
            current = ""
    if len(current) >= minimum:
        out.append(current)
    return out


def inspect(folder):
    index_path = os.path.join(folder, "index.save")
    data_path = os.path.join(folder, "data.save")
    print(f"== {folder}")
    if not os.path.exists(index_path):
        print("  no index.save")
        return

    index = open(index_path, "rb").read()
    print(f"  index.save {len(index)} bytes")
    print(f"    head: {hexdump(index, 0, 32)}")
    print(f"    text: {printable(index[:512])[:12]}")

    if not os.path.exists(data_path):
        print("  no data.save")
        return
    payload = open(data_path, "rb").read()
    print(f"  data.save {len(payload)} bytes, head {hexdump(payload, 0, 12)}")
    try:
        raw = zlib.decompress(payload)
    except zlib.error as error:
        print(f"    not zlib ({error})")
        return
    print(f"    zlib ok: {len(raw)} bytes unpacked")
    print(f"    head: {hexdump(raw, 0, 48)}")
    print(f"    text: {printable(raw[:4096])[:16]}")
    # Bytes that look like a platform tag are what a splice would have to fix.
    for tag in (b"PS5", b"PS4", b"PC", b"NX", b"Switch", b"XBSX", b"Xbox", b"GDK", b"Orbis",
                b"Prospero", b"Glacier", b"IOI"):
        position = raw.find(tag)
        if position >= 0:
            print(f"    tag {tag.decode()} at 0x{position:x} (context "
                  f"{hexdump(raw, max(0, position - 8), 24)})")
    for tag in (b"PS5", b"PC", b"Switch"):
        position = index.find(tag)
        if position >= 0:
            print(f"    index tag {tag.decode()} at 0x{position:x}")


if __name__ == "__main__":
    targets = sys.argv[1:]
    if not targets:
        print(__doc__)
        raise SystemExit(1)
    for target in targets:
        inspect(target)
