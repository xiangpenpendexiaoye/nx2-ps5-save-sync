"""Maps where a save file is structured (zeros, counters) and where it is opaque.

    python tools/map_save_layout.py <file> [--window 4096]

Prints a coarse entropy/zero map plus the longest zero run, which tells where the
header ends and the payload begins.
"""
import math
import sys


def window_stats(data, start, size):
    chunk = data[start:start + size]
    if not chunk:
        return 0.0, 0.0
    counts = [0] * 256
    for byte in chunk:
        counts[byte] += 1
    total = float(len(chunk))
    entropy = 0.0
    for count in counts:
        if count:
            share = count / total
            entropy -= share * math.log(share, 2)
    return entropy, counts[0] / total


def main():
    path = sys.argv[1]
    window = int(sys.argv[sys.argv.index("--window") + 1]) if "--window" in sys.argv else 4096
    with open(path, "rb") as handle:
        data = handle.read()
    print(f"== {path}: {len(data)} bytes, window {window}")

    for start in range(0, min(len(data), window * 24), window):
        entropy, zero_share = window_stats(data, start, window)
        flag = "opaque" if entropy > 7.5 else ("zeros" if zero_share > 0.5 else "structured")
        print(f"  +0x{start:08x}  entropy {entropy:5.2f}  zeros {zero_share:5.2f}  {flag}")

    # Longest zero run near the start.
    best_start = best_length = 0
    run_start = None
    for index, byte in enumerate(data[:window * 32]):
        if byte == 0:
            if run_start is None:
                run_start = index
        else:
            if run_start is not None:
                if index - run_start > best_length:
                    best_start, best_length = run_start, index - run_start
                run_start = None
    print(f"  longest zero run: 0x{best_start:x} length {best_length}")

    # Non-zero regions in the first 8 KiB, to spot a table after the header.
    spans = []
    in_span = False
    for index in range(min(len(data), 8192)):
        if data[index]:
            if not in_span:
                spans.append([index, index])
                in_span = True
            else:
                spans[-1][1] = index
        else:
            in_span = False
    print(f"  non-zero spans in the first 8 KiB: "
          f"{[(hex(a), hex(b)) for a, b in spans[:16]]}")


if __name__ == "__main__":
    main()
