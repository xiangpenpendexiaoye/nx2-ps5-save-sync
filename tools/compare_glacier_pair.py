"""Compares a HITMAN (Glacier) save folder from two platforms.

    python tools/compare_glacier_pair.py <ps5-folder> <ns2-folder>

Each folder holds `index.save` + `data.save`. The report answers the only
question that decides whether a byte copy can work: is the container layout
identical on both sides, so only the payload differs?
"""
import os
import sys
import zlib


def read(path):
    with open(path, "rb") as handle:
        return handle.read()


def names(data, minimum=4, limit=40):
    """Printable runs of the uncompressed stream: the Glacier type names."""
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
    return out[:limit]


def describe(folder, label):
    index = read(os.path.join(folder, "index.save"))
    payload = read(os.path.join(folder, "data.save"))
    print(f"  {label}: index.save {len(index)} B, data.save {len(payload)} B")
    print(f"    index prefix: {index[:8].hex(' ')}")
    try:
        raw = zlib.decompress(payload)
        print(f"    data zlib -> {len(raw)} B, head {raw[:8].hex(' ')}")
        raw_names = names(raw)
    except zlib.error as error:
        print(f"    data not zlib: {error}")
        raw = b""
        raw_names = []
    index_names = names(index)
    print(f"    index types ({len(index_names)}): {', '.join(index_names[:10])}")
    print(f"    data types  ({len(raw_names)}): {', '.join(raw_names[:10])}")
    return index, raw, index_names, raw_names


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        raise SystemExit(1)
    ps5, ns2 = sys.argv[1], sys.argv[2]
    print(f"== {os.path.basename(ps5.rstrip(os.sep))}")
    a_index, a_raw, a_index_names, a_raw_names = describe(ps5, "PS5")
    b_index, b_raw, b_index_names, b_raw_names = describe(ns2, "NS2")

    print("  -- verdict --")
    print(f"    index prefix equal      : {a_index[:8] == b_index[:8]}")
    print(f"    index type list equal   : {a_index_names == b_index_names}")
    print(f"    data type list equal    : {a_raw_names == b_raw_names}")
    if a_index_names != b_index_names:
        only_a = [n for n in a_index_names if n not in b_index_names]
        only_b = [n for n in b_index_names if n not in a_index_names]
        print(f"      only PS5: {only_a}")
        print(f"      only NS2: {only_b}")
    if a_raw_names != b_raw_names:
        only_a = [n for n in a_raw_names if n not in b_raw_names]
        only_b = [n for n in b_raw_names if n not in a_raw_names]
        print(f"      only PS5: {only_a}")
        print(f"      only NS2: {only_b}")
    print(f"    index identical bytes   : {a_index == b_index}")
    if len(a_raw) and len(b_raw):
        same = sum(1 for x, y in zip(a_raw, b_raw) if x == y)
        print(f"    payload common prefix   : {same} of {min(len(a_raw), len(b_raw))} B")


if __name__ == "__main__":
    main()
