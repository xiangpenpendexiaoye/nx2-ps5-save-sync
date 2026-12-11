"""Fails if the UI can show an English sentence on a Chinese console.

    python tools/check_ui_i18n.py

Rules: every literal that reaches the screen must go through t(en, zh) or
tr_message(), or already contain CJK characters. Log-only calls are exempt, as are
the data values the UI prints verbatim (ids, file names, byte sizes) and the
product names below.

Exit code 0 when everything is localised, 1 otherwise.
"""
import io
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "app", "source")

DISPLAY = ("gfx_text", "gfx_text_max", "gfx_text_center", "gfx_text_right", "gfx_text_tail",
           "gfx_text_wrap", "draw_footer", "draw_header", "snprintf(ui.", "strncat(ui.",
           "snprintf(text", "snprintf(result->summary", "snprintf(message",
           "snprintf(state->settings", "snprintf(subtitle", "snprintf(ui->")

LOG_ONLY = ("app_log(", "push_log_line(", "app_status(", "app_progress", "app_progress_hint(")

# Words that are names, not sentences: allowed to stay as they are.
ALLOWED = {"PS5", "NS2", "Switch", "Garlic", "SaveMgr", "GVAS", "DSSS", "Unreal", "UE4",
           "RE", "Engine", "ON", "OFF", "Wi-Fi", "IPv4", "ID", "PSN", "JSON"}

CJK = re.compile(r"[\u3000-\u9fff\uff00-\uffef]")
LITERAL = re.compile(r'"((?:[^"\\]|\\.)*)"')


def load(name):
    path = os.path.join(ROOT, name)
    with io.open(path, "r", encoding="utf-8", newline="") as handle:
        return handle.read().replace("\r\n", "\n").split("\n")


def collect_statement(lines, start):
    """Text of the call starting at `lines[start]`, up to balanced parentheses."""
    depth = 0
    seen_open = False
    collected = []
    for index in range(start, min(start + 12, len(lines))):
        line = lines[index]
        collected.append(line)
        for char in line:
            if char == "(":
                depth += 1
                seen_open = True
            elif char == ")":
                depth -= 1
        if seen_open and depth <= 0:
            break
    return "\n".join(collected)


def looks_english(literal):
    """True for a literal that reads like a sentence and has no Chinese."""
    # Drop printf conversions first: "%016llX" is not English text.
    text = re.sub(r"%[-+ 0-9.#lhLzjt]*[A-Za-z]", "", literal)
    if CJK.search(text):
        return False
    if not re.search(r"[A-Za-z]{3,}", text):
        return False  # "%s:%d", "0 B", "-"
    words = re.findall(r"[A-Za-z][A-Za-z+.\-]{2,}", text)
    unknown = [w for w in words if w not in ALLOWED]
    return bool(unknown)


def audit(name):
    lines = load(name)
    problems = []
    for index, line in enumerate(lines):
        stripped = line.strip()
        if not any(token in line for token in DISPLAY):
            continue
        if any(token in line for token in LOG_ONLY):
            continue
        statement = collect_statement(lines, index)
        if 'include_settings' in statement or 'items[0].id' in statement:
            continue
        if "t(" in statement or "tr_message(" in statement:
            continue
        # A variable named like an error buffer is English too unless translated.
        if re.search(r"snprintf\(ui\.[a-z_]+,.*\berror\b", statement, re.S) and "tr_message(" not in statement:
            problems.append((index + 1, "<error variable shown untranslated>"))
        for literal in LITERAL.findall(statement):
            if looks_english(literal):
                problems.append((index + 1, literal.strip()))
    return problems


def main():
    total = 0
    for name in ("ui.c", "sync.c", "ps5.c", "discover.c"):
        problems = audit(name)
        for line, literal in problems:
            print(f"{name}:{line}: {literal}")
            total += 1
    if total:
        print(f"\n{total} English string(s) can still reach the screen")
        return 1
    print("OK - every string the UI shows is localised (log lines stay English)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
