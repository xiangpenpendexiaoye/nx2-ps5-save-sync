"""Stream-scan large game archives for the strings a save system names.

    python tools/scan_pak.py <pak file> [needle ...]

Reads in chunks with an overlap so a match spanning two chunks is not missed, and
prints the offset plus an ASCII window around every hit. RE Engine paks are
usually plain concatenations, so config text shows up verbatim.
"""
import sys

DEFAULT = [b"DSSS", b"SaveEncryptionKey", b"BlowFish", b"blowfish"]
CHUNK = 64 << 20
OVERLAP = 512


def main():
    path = sys.argv[1]
    needles = [n.encode() if isinstance(n, str) else n for n in sys.argv[2:]] or DEFAULT
    print(f"scanning {path} for {[n.decode() for n in needles]}")

    hits = 0
    base = 0
    tail = b""
    with open(path, "rb") as handle:
        while True:
            chunk = handle.read(CHUNK)
            if not chunk:
                break
            data = tail + chunk
            for needle in needles:
                start = 0
                while True:
                    index = data.find(needle, start)
                    if index < 0:
                        break
                    absolute = base - len(tail) + index
                    window = data[max(0, index - 120):index + 200]
                    text = "".join(chr(b) if 32 <= b < 127 else "." for b in window)
                    print(f"  {needle.decode()} @0x{absolute:x}: ...{text}...")
                    hits += 1
                    start = index + 1
                    if hits > 60:
                        print("  (stopping after 60 hits)")
                        return
            base += len(chunk)
            tail = data[-OVERLAP:]
    print(f"done, {hits} hit(s)")


if __name__ == "__main__":
    main()
