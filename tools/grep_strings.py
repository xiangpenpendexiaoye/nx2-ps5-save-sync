"""Extract save/crypto-related strings from a Switch 2 exefs into a text file.

    python tools/grep_strings.py <exefs file> <out.txt> [pattern ...]

Useful for finding what a title's save system is built from: which cipher it
names, which paths it uses, and where its key material is kept.
"""
import re
import sys

DEFAULT = ["save", "key", "blow", "crypt", "cipher", "dsss", "data0", "slot", "container"]


def main():
    path = sys.argv[1]
    out_path = sys.argv[2]
    needles = [p.lower() for p in sys.argv[3:]] or DEFAULT

    with open(path, "rb") as handle:
        data = handle.read()

    lines = []
    for match in re.finditer(rb"[\x20-\x7e]{4,120}", data):
        text = match.group().decode("ascii", "replace")
        low = text.lower()
        if any(needle in low for needle in needles):
            lines.append(f"0x{match.start():08x}  {text}")

    with open(out_path, "w", encoding="utf-8") as handle:
        handle.write("\n".join(lines))
    print(f"{len(lines)} strings -> {out_path}")


if __name__ == "__main__":
    main()
