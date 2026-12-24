#!/usr/bin/env python3
"""Graph pages (Magnetometer, Vibration, Sound level meter, Tachometer; ru and en) drawn with the stick's real fonts at the
positions of main/ui.cpp (page_g_*), with made-up data. Reports text that does not fit or overlaps.
    python3 tools/render_graph_screens.py [out.png]"""
import math, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure_text as mt
import render_guide_screens as rg
from render_guide_screens import Fb, TEXT, MUTED, DIM, ACCENT, WARN, BAD, SURF

import os
SND_VAR = os.environ.get("SND_VAR", "B")
GLX, GX, GW, GY, GH, GROW, GFOOT = 4, 28, 208, 22, 92, 115, 115
SHOW_BAR = False    # the first 3 s on a page: dots, Wi-Fi, battery; after that the current scale takes their place
SHOW_FOOT = False   # the foot shows only for the first 4 s on a page; the bottom line (range) otherwise
GLANE = GH // 3
AX = [0xFF4955, 0x49DB55, 0x4992FF]
AXD = [0x6D2400, 0x246D00, 0x2449AA]
BOXES = []   # (name, x0, y0, x1, y1) of text, to find overlaps


def tr(en, ru, e): return e if en else ru


def txt(f, s, x, y, size, color, datum="tl", what=""):
    if y == GROW and SHOW_FOOT and not what.startswith("foot"): return
    wd = mt.width(size, s)
    xx = x - wd // 2 if datum == "tc" else x - wd if datum == "tr" else x
    asc, desc = mt.metrics(size)
    f.text(s, x, y, size, color, datum, what=what or s)
    BOXES.append((f.name, what or s, xx, y + 4, xx + wd, y + asc))


def heat(db):
    S = [(0, (0, 0, 100)), (.25, (0, 140, 170)), (.5, (255, 219, 0)), (1, (255, 36, 0))]
    t = min(1, max(0, (db - 20) / 60))
    for i in range(1, 4):
        if t <= S[i][0]:
            u = (t - S[i - 1][0]) / (S[i][0] - S[i - 1][0])
            c = [int(a + (b - a) * u) for a, b in zip(S[i - 1][1], S[i][1])]
            return c[0] << 16 | c[1] << 8 | c[2]


def line(f, x0, y0, x1, y1, c):
    n = max(abs(x1 - x0), abs(y1 - y0), 1)
    for i in range(n + 1):
        f.rect(x0 + (x1 - x0) * i // n, y0 + (y1 - y0) * i // n, 1, 1, c)


def top(f, en, title, dots, cur, sc=None):
    txt(f, title, 4, 2, 14, TEXT)
    if SHOW_BAR:
        x = 4 + mt.width(14, title) + 8
        for i in range(dots):
            f.circle(x + 3, 10, 3 if i == cur else 2, ACCENT if i == cur else DIM); x += 10
        f.rrect(200, 1, 32, 17, 3, 0x9292AA); txt(f, "87", 216, 3, 14, TEXT, "tc")
    elif sc is not None:
        R = ["сейчас", "1 мин", "3 мин", "10 мин"]; E = ["now", "1 min", "3 min", "10 min"]
        txt(f, (E if en else R)[sc], 236, 2, 14, ACCENT, "tr", what="scale")


def scale_row(f, en, n, cur):
    return   # the current scale stands in the top line (top)


def foot(f, en):
    if not SHOW_FOOT: return
    txt(f, tr(en, "синяя: дальше, держать: масштаб", "blue: next, hold: scale"), 120, GFOOT, 14, MUTED, "tc", what="foot")


def axis(f, x, w):
    f.rect(x, GY + GH, w, 1, DIM)
    for i in range(3): f.rect(x + i * (w - 1) // 2, GY + GH, 1, 3, DIM)


def spanlabel(f, en, sc, now_ru="", now_en=""):
    return   # gone: the active scale says it

    t = (now_en if en else now_ru) if sc == 0 else "-" + str([0, 1, 3, 10][sc]) + tr(en, " мин", " min")
    if t: txt(f, t, GLX, GROW, 14, MUTED, what="span " + t)


def letters(f, names):
    for a in range(3): txt(f, names[a], GLX, GY + GLANE * a + 3, 14, AX[a], what="letter " + names[a])


def mag(en, sc):
    f = Fb(240, 135); f.name = f"mag {'en' if en else 'ru'} s{sc}" + (" +foot" if SHOW_FOOT else "")
    top(f, en, tr(en, "Магнитометр", "Magnetometer"), 4, 1, sc); scale_row(f, en, 4, sc); axis(f, GX, GW); letters(f, ["X", "Y", "Z"])
    span = 1.0 if sc == 0 else 2.0
    f.rect(GX, GY + GH // 2, GW, 1, SURF)
    vy = lambda v: GY + GH // 2 - int(max(-1, min(1, v / span)) * (GH // 2 - 1))
    ys = []
    for a in range(3):
        prev = None
        if sc:   # bands
            for c in range(GW):
                v = 0.5 * math.sin(c / 25 + a * 2) * (1 + .3 * math.sin(c / 7 + a)); w = 0.15 + 0.1 * abs(math.sin(c / 11 + a))
                y1, y2 = vy(v + w), vy(v - w); f.rect(GX + c, y1, 1, y2 - y1 + 1, AXD[a])
        for c in range(GW):
            v = 0.5 * math.sin(c / 25 + a * 2) * (1 + .3 * math.sin(c / 7 + a)) + (0.02 * math.sin(c * 3 + a) if sc == 0 else 0)
            y = vy(v)
            if prev: line(f, GX + c - 1, prev, GX + c, y, AX[a])
            prev = y
        ys.append(prev)
    spanlabel(f, en, sc, "-12 с", "-12 s")
    txt(f, "±" + ("1,0" if not en else "1.0") + tr(en, " Гс", " G") if sc == 0 else "±" + ("2,0" if not en else "2.0") + tr(en, " Гс", " G"), 120, GROW, 14, MUTED, "tc", what="mag span")
    foot(f, en); return f


def mag_none(en):
    f = Fb(240, 135); f.name = f"mag {'en' if en else 'ru'} no sensor"
    top(f, en, tr(en, "Магнитометр", "Magnetometer"), 0, 0)   # the plug has one page: no dots
    for t, y, sz, c in [(tr(en, "Подключите датчик", "Connect the sensor"), 22, 18, WARN),
                        (tr(en, "Проверьте провода:", "Check the wires:"), 52, 14, MUTED), ("SCL G1, SDA G2", 68, 14, MUTED),
                        (tr(en, "питание: 3V3_L2 и GND", "power: 3V3_L2 and GND"), 84, 14, MUTED),
                        (tr(en, "верхняя: другая функция", "top: other function"), 117, 14, MUTED)]:
        txt(f, t, 120, y, sz, c, "tc", what="nosensor " + t)
    return f


def vib(en, sc):
    f = Fb(240, 135); f.name = f"vib {'en' if en else 'ru'} s{sc}"
    top(f, en, tr(en, "Виброметр", "Vibration"), 3, 1, sc); scale_row(f, en, 4, sc)
    letters(f, ["V", "H", "A"])
    if sc == 0:
        lane = GH // 3
        for a in range(3):
            cy = GY + lane * a + lane // 2; f.rect(GX, cy, GW, 1, SURF); prev = None
            for i in range(GW):
                y = cy - int(math.sin(i / (3 + a)) * (lane // 2 - 1))
                if prev: line(f, GX + i - 1, prev, GX + i, y, AX[a])
                prev = y
        txt(f, "±0.012 g", 120, GROW, 14, MUTED, "tc", what="span g"); spanlabel(f, en, 0, "-0,15 с", "-0.15 s")
    else:
        topv = 8.0; vy = lambda v: GY + GH - 1 - int(min(1, v / topv) * (GH - 1))
        yb, yc = vy(2.8), vy(4.5)
        f.rect(GX, yb, GW, GY + GH - yb, 0x002400); f.rect(GX, yc, GW, yb - yc, 0x242400); f.rect(GX, GY, GW, yc - GY, 0x240000)
        axis(f, GX, GW); ys = []
        for a in range(3):
            prev = None
            for c in range(GW):
                v = 1.2 + a * .8 + 0.5 * math.sin(c / 20 + a) + (c / GW) * 2 * (a == 1)
                y = vy(v)
                if prev: line(f, GX + c - 1, prev, GX + c, y, AX[a])
                prev = y
            ys.append(prev)
        spanlabel(f, en, sc)
        txt(f, "0-" + ("8,0" if not en else "8.0") + tr(en, " мм/с", " mm/s"), 120, GROW, 14, MUTED, "tc", what="vib range")
        txt(f, tr(en, "следить", "watch"), 236, GROW, 14, WARN, "tr", what="zone")
    foot(f, en); return f


def snd(en, sc):
    GX, GW = 4, 232   # no axis letters: the plot takes the whole width
    f = Fb(240, 135); f.name = f"snd {'en' if en else 'ru'} s{sc}"
    top(f, en, tr(en, "Шумомер", "Sound level meter"), 3, 1, sc); scale_row(f, en, 4, sc)
    def pos(hz):   # same bands as soundmeter.cpp (N=1024)
        e = []
        for i in range(59):
            k = round(50 * (160 ** (i / 58)) * 1024 / 16000); e.append(max(1, k) if i == 0 else max(e[-1] + 1, k))
        e[58] = 512; k = hz * 1024 / 16000
        for b in range(58):
            if k < e[b + 1]: return b + (k - e[b]) / max(1, e[b + 1] - e[b])
        return 58
    level = lambda b, t: 25 + 35 * math.exp(-b / 30) + 12 * math.sin(b / 5 + t / 40) + (30 if abs(b - 44) < 2 and t > 100 else 0)
    if sc == 0:
        for i in range(58):
            db = level(i, 0); h = int(min(1, max(0, (db - 20) / 60)) * (GH - 1))
            x0, x1 = GX + i * GW // 58, GX + (i + 1) * GW // 58
            f.rect(x0, GY + GH - h, max(1, x1 - x0 - 1), h, heat(db))
        axis(f, GX, GW)
        for hz, r, e, d in [(100, "100 Гц", "100 Hz", 0), (1000, "1к", "1k", 1), (8000, "8 кГц", "8 kHz", 2)]:
            t = e if en else r; x = GX + int(pos(hz) * GW / 58)
            if d == 2: txt(f, t, GX + GW, GROW, 14, MUTED, "tr", what="f " + t)
            elif d == 1: txt(f, t, x, GROW, 14, MUTED, "tc", what="f " + t)
            else: txt(f, t, GLX, GROW, 14, MUTED, what="f " + t)
    else:
        # Sound map labels: A = a narrow column left of the map, plain letters; B = over the map, a thin dark outline round the letters.
        MX, MW = (GLX + 24, GW - 20 + 0) if SND_VAR == "A" else (GX, GW)
        if SND_VAR == "A": MX, MW = 28, 208
        for c in range(MW):
            for row in range(GH): f.rect(MX + c, GY + GH - 1 - row, 1, 1, heat(level(row * 58 // GH, c * [0, 60, 180, 600][sc] / MW)))
        axis(f, MX, MW)
        for hz, r, e in [(8000, "8к", "8k"), (1000, "1к", "1k"), (100, "100", "100")]:
            y = GY + GH - 1 - int(pos(hz) * GH / 58); ty = min(max(y - 9, GY), GY + GH - 14)
            lab = e if en else r
            if SND_VAR == "A": txt(f, lab, GLX + 22, ty, 14, MUTED, "tr", what="y " + r)
            else:
                for dx in (-1, 0, 1):
                    for dy in (-1, 0, 1):
                        if dx or dy: f.text(lab, MX + 2 + dx, ty + dy, 14, 0, "tl", what="outline")
                txt(f, lab, MX + 2, ty, 14, TEXT, "tl", what="y " + r)
        spanlabel(f, en, sc)
        txt(f, tr(en, "красный: громко", "red: loud"), 236, GROW, 14, MUTED, "tr", what="legend")
    foot(f, en); return f


def tacho(en, sc):
    GX, GW = 4, 232   # no axis letters: the plot takes the whole width
    f = Fb(240, 135); f.name = f"tacho {'en' if en else 'ru'} s{sc}"
    top(f, en, tr(en, "Тахометр", "Tachometer"), 3, 1, sc); scale_row(f, en, 3, sc)
    avg = 1480; span = 0.02 * avg; vy = lambda v: GY + GH // 2 - int(max(-1, min(1, (v - avg) / span)) * (GH // 2 - 1))
    f.rect(GX, vy(avg * 1.01), GW, vy(avg * .99) - vy(avg * 1.01), 0x002400)
    for x in range(GX, GX + GW, 6): f.rect(x, vy(avg), 3, 1, MUTED)
    axis(f, GX, GW); prev = None
    for c in range(GW):
        v = avg + 8 * math.sin(c / 9) + (6 * math.sin(c * 2.3) if sc else 0)
        if sc: f.rect(GX + c, vy(v + 7), 1, vy(v - 7) - vy(v + 7) + 1, 0x006D55)
        y = vy(v)
        if prev: line(f, GX + c - 1, prev, GX + c, y, ACCENT)
        prev = y
    spanlabel(f, en, sc, "-15 с", "-15 s")
    txt(f, "1480" + tr(en, " об/мин", " rpm"), 120, GROW, 14, TEXT, "tc", what="avg")
    txt(f, "±0.8 %", 236, GROW, 14, ACCENT, "tr", what="spread")
    foot(f, en); return f


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else str(Path(__file__).resolve().parent.parent / "docs" / "concept" / "graph-screens.png")
    shots = []
    for en in (False, True):
        for fn, scs in ((mag, range(4)), (vib, range(4)), (snd, range(4)), (tacho, range(3))):
            for sc in scs: shots.append(fn(en, sc))
    global SHOW_FOOT, SHOW_BAR
    SHOW_FOOT = SHOW_BAR = True
    for en in (False, True): shots.append(mag(en, 0))
    SHOW_FOOT = SHOW_BAR = False
    for en in (False, True): shots.append(mag_none(en))
    SHOW_FOOT = SHOW_BAR = False
    cols, SC = 4, 2
    cw, ch = 240 * SC + 12, 135 * SC + 36
    W, H = cols * cw + 12, 12 + ((len(shots) + cols - 1) // cols) * ch
    page = Fb(W, H); page.rect(0, 0, W, H, 0x20242C)
    for k, f in enumerate(shots):
        cx, cy = 12 + (k % cols) * cw, 12 + (k // cols) * ch
        page.text(f.name, cx, cy, 14, MUTED, what="label")
        for y in range(f.h):
            for x in range(f.w): page.rect(cx + x * SC, cy + 22 + y * SC, SC, SC, f.px[y * f.w + x])
    rg.png(out, W, H, [page.px[y * W:(y + 1) * W] for y in range(H)])
    print("written", out)
    bad = 0
    for p in sorted(set(rg.PROBLEMS)): print("DOES NOT FIT:", p); bad += 1
    for i, a in enumerate(BOXES):   # text over text on the same screen
        for b in BOXES[i + 1:]:
            if a[0] == b[0] and a[2] < b[4] and b[2] < a[4] and a[3] < b[5] and b[3] < a[5] and not (a[1].startswith("lane") or b[1].startswith("lane")):
                print("OVERLAP:", a[0], a[1], "/", b[1]); bad += 1
    for n, w, x0, y0, x1, y1 in [(b[0], b[1], b[2], b[3], b[4], b[5]) for b in BOXES]:
        if x0 < 0 or x1 > 240: print("OUT:", n, w, x0, x1); bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
