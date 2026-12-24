#!/usr/bin/env python3
"""The stick's screens at 4x for the site: the same drawing code as render_site_screens.py (same texts, coordinates and colours),
but every shape and every letter is drawn again in a large size, with Golos Text itself (the font the stick's bitmaps were cut from),
so the edges are smooth on a phone with a dense screen. Used by render_site_screens.py --hires. The 240x135 picture is only a layout:
nothing here changes what the stick draws."""
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure_text as mt
import render_measure_screens as rm
import render_graph_screens as rgs
import render_guide_screens as rg
import render_stick_pages as sp

K = 8                  # drawing scale; the result is cut down to OUT x
OUT = 4
TTF = Path(__file__).resolve().parent / "GolosText.ttf"
WEIGHT = {14: 500, 18: 500, 26: 600, 44: 600}
_fonts = {}


def _font(size):
    if size not in _fonts:
        f = ImageFont.truetype(str(TTF), size * K)
        try: f.set_variation_by_axes([WEIGHT[size]])
        except Exception: pass
        _fonts[size] = f
    return _fonts[size]


def _rgb(c): return ((c >> 16) & 255, (c >> 8) & 255, c & 255)


def _cv(self):
    if not hasattr(self, "cv"):
        self.cv = Image.new("RGB", (self.w * K, self.h * K), _rgb(rg.BG)); self.dr = ImageDraw.Draw(self.cv)
    return self.dr


def _wrap(cls, name, fn):
    old = getattr(cls, name)
    def w(self, *a, **k):
        d = getattr(self, "_depth", 0); self._depth = d + 1     # rrect() calls rect() inside: only the outer call is drawn
        try: r = old(self, *a, **k)
        finally: self._depth = d
        if d == 0: fn(self, *a, **k)
        return r
    setattr(cls, name, w)


def h_rect(self, x, y, w, h, c):
    if w <= 0 or h <= 0 or c is None: return
    _cv(self).rectangle([x * K, y * K, (x + w) * K - 1, (y + h) * K - 1], fill=_rgb(c))


def h_circle(self, cx, cy, r, c):
    _cv(self).ellipse([(cx - r) * K, (cy - r) * K, (cx + r + 1) * K - 1, (cy + r + 1) * K - 1], fill=_rgb(c))


def h_rrect(self, x, y, w, h, r, c):
    if w <= 0 or h <= 0 or c is None: return
    _cv(self).rounded_rectangle([x * K, y * K, (x + w) * K - 1, (y + h) * K - 1], radius=r * K, fill=_rgb(c))


def h_ring(self, cx, cy, r, c):
    _cv(self).ellipse([(cx - r) * K, (cy - r) * K, (cx + r + 1) * K - 1, (cy + r + 1) * K - 1], outline=_rgb(c), width=K)


def h_put(self, x, y, c):
    if 0 <= x < self.w and 0 <= y < self.h: h_rect(self, x, y, 1, 1, c)


def h_line(self, x0, y0, x1, y1, c):
    _cv(self).line([(x0 + .5) * K, (y0 + .5) * K, (x1 + .5) * K, (y1 + .5) * K], fill=_rgb(c), width=K)


def h_text(self, s, x, y, size, color, datum="tl", *a, **k):
    wd = mt.width(size, s)
    asc, desc = mt.metrics(size)
    if datum == "tc": x -= wd // 2
    elif datum == "tr": x -= wd
    elif datum == "mc": x -= wd // 2; y -= (asc + desc) // 2
    d = _cv(self); cx = x
    for ch in s:
        d.text((cx * K, (y + asc) * K), ch, font=_font(size), fill=_rgb(color), anchor="ls")
        cx += mt.glyph(size, ch)[2]


def install():
    for cls in (rm.Fb, rg.Fb):
        _wrap(cls, "rect", h_rect); _wrap(cls, "circle", h_circle); _wrap(cls, "rrect", h_rrect); _wrap(cls, "text", h_text)
    _wrap(sp.Fb, "put", h_put)
    sp.Fb.ring = (lambda old: lambda self, *a: (old(self, *a), h_ring(self, *a)))(sp.Fb.ring)
    old_line = sp.Fb.line
    sp.Fb.line = lambda self, *a: (old_line(self, *a), h_line(self, *a))[0]
    # the graphs draw lines as rows of 1-pixel squares: draw a real line instead
    oldg = rgs.line
    def gline(f, x0, y0, x1, y1, c):
        oldg(f, x0, y0, x1, y1, c)
        h_line(f, x0, y0, x1, y1, c)
    rgs.line = gline


def save(fb, path):
    im = _cv(fb) and fb.cv
    im.resize((fb.w * OUT, fb.h * OUT), Image.LANCZOS).save(path)
