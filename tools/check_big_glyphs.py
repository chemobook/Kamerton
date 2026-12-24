#!/usr/bin/env python3
"""The big number font (font_44) holds only a few glyphs. A character that is not in it is drawn as an empty box ("tofu").
This keeps every figure ui.cpp draws in F44 to those glyphs: it reads the glyph list out of main/fonts/font_44.h and checks
  1. every string literal on a line that draws with &F44,
  2. the characters the number formats of the stick can produce (digits, a point or the Russian comma, a minus, "no figure").
Run by tests/run.sh."""
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def glyphs(header):
    txt = header.read_text()
    blob = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", txt))
    n = struct.unpack(">i", blob[:4])[0]
    return {struct.unpack(">i", blob[24 + 28 * i:28 + 28 * i])[0] for i in range(n)}


def main():
    have = glyphs(ROOT / "main" / "fonts" / "font_44.h")
    src = (ROOT / "main" / "ui.cpp").read_text().splitlines()
    problems = []
    # what the formats can give: %.0f %.1f %.2f numbers, std::to_string of ints, a decimal comma in Russian, "no figure", the unit follows in a small font
    for ch in "0123456789.,-\u2014":
        if ord(ch) not in have:
            problems.append(f"font_44 has no glyph for {ch!r} (U+{ord(ch):04X}): a number shown in it would show an empty box")
    for i, line in enumerate(src, 1):
        line = re.sub(r"textWidth\([^()]*(?:\([^()]*\)[^()]*)*\)", "", line)   # measuring a string is not drawing it
        if "&F44" not in line:
            continue
        for lit in re.findall(r'"((?:[^"\\]|\\.)*)"', line):
            for ch in lit.encode().decode("unicode_escape", "ignore") if "\\" in lit else lit:
                if ord(ch) not in have and ch not in "%.0123456789f":
                    problems.append(f"ui.cpp:{i}: {ch!r} (U+{ord(ch):04X}) is drawn in the big font, which has no glyph for it")
    for p in problems:
        print("BIG FONT:", p)
    print(f"big font: {len(have)} glyphs, {len(problems)} problems")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
