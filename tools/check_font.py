#!/usr/bin/env python3
"""Checks every non-ASCII character the UI uses against the bitmap font table.

The app has no font engine: a glyph that is not in font_cjk.c renders as "?".
This script fails (exit 1) when a string in app/source needs a glyph the table
does not carry, so a new Chinese label cannot silently turn into question marks.

    python3 tools/check_font.py
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SOURCE = ROOT / "app" / "source"
FONT = SOURCE / "font_cjk.c"

GLYPH = re.compile(r"\{\s*0x([0-9a-fA-F]{4})\s*,\s*\{")
LITERAL = re.compile(r'"(?:[^"\\\n]|\\.)*"')


def font_codepoints() -> set:
    if not FONT.exists():
        sys.exit("font table not found: %s" % FONT)
    return {int(m, 16) for m in GLYPH.findall(FONT.read_text(encoding="utf-8", errors="replace"))}


def used_codepoints() -> dict:
    used = {}
    for path in sorted(SOURCE.glob("*.c")):
        if path.name == "font_cjk.c":
            continue
        text = path.read_text(encoding="utf-8")
        for literal in LITERAL.findall(text):
            for ch in literal:
                if ord(ch) > 0x7F:
                    used.setdefault(ch, set()).add(path.name)
    return used


def main() -> int:
    available = font_codepoints()
    used = used_codepoints()
    missing = {ch: files for ch, files in used.items() if ord(ch) not in available}

    print("font glyphs : %d" % len(available))
    print("used (non-ASCII): %d characters" % len(used))
    if not missing:
        print("OK - every character the UI uses has a glyph")
        return 0

    print("\nMISSING %d character(s):" % len(missing))
    for ch, files in sorted(missing.items(), key=lambda item: ord(item[0])):
        print("  %s U+%04X used in %s" % (ch, ord(ch), ", ".join(sorted(files))))
    print("\nEither avoid these characters or add them to the font table")
    print("(see tools/make_cjk_font.py in the OunceCake/kaiHEN project).")
    return 1


if __name__ == "__main__":
    sys.exit(main())
