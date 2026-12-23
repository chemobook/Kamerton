#!/usr/bin/env python3
"""Exact text widths for the stick's fonts (main/fonts/font_*.h, VLW): the sum of the glyph advances, as M5GFX's
VLWfont does. Usage: python3 tools/measure_text.py 14 "Горизонтальный" ["another text" ...]   (size 14, 18, 26 or 44)
As a module: width(size, text), glyph(size, ch) -> (w, h, adv, dy, dx, alpha bytes)."""
import re, struct, sys
from pathlib import Path

FONTS = Path(__file__).resolve().parent.parent / "main" / "fonts"
_cache = {}


def _load(size):
    if size in _cache:
        return _cache[size]
    src = (FONTS / f"font_{size}.h").read_text()
    body = src[src.index("= {") :]
    data = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-fA-F]{2})", body))
    n, _ver, sz, _z, asc, desc = struct.unpack(">6i", data[:24])
    glyphs, off, bmp = {}, 24, 24 + 28 * n
    meta = []
    for i in range(n):
        cp, h, w, adv, dy, dx, _ = struct.unpack(">7i", data[off : off + 28])
        off += 28
        meta.append((cp, h, w, adv, dy, dx))
    for cp, h, w, adv, dy, dx in meta:
        glyphs[cp] = (w, h, adv, dy, dx, data[bmp : bmp + w * h])
        bmp += w * h
    _cache[size] = (glyphs, asc, desc)
    return _cache[size]


def glyph(size, ch):
    g = _load(size)[0]
    return g.get(ord(ch), g.get(ord("?")))


def metrics(size):
    return _load(size)[1:]


def width(size, text):
    return sum(glyph(size, c)[2] for c in text)


if __name__ == "__main__":
    size = int(sys.argv[1])
    for t in sys.argv[2:]:
        print(f"{width(size, t):4d}  {t}")
