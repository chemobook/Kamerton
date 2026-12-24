#!/usr/bin/env python3
"""One picture with the screens of «Замер вибрации» in Russian and English, drawn with the stick's real fonts
(main/fonts, through tools/measure_text.py) at the positions of main/ui.cpp. A check of the layout on a computer:
text that does not fit is reported (width past the box) before it reaches the stick.
    python3 tools/render_guide_screens.py [out.png [ru|en [qN]]]   (qN: a palette PNG with N colours)        (default docs/concept/vibration-test-screens.png)
The pictures of the machines are simplified; the texts, fonts and coordinates are the firmware's."""
import struct, sys, zlib
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure_text as mt

BG, SURF, TEXT, MUTED, DIM = 0x000000, 0x242455, 0xFFFFFF, 0x9292AA, 0x494955
ACCENT, WARN, BAD = 0x00DBAA, 0xFFB600, 0xFF2400
PROBLEMS = []


class Fb:
    def __init__(self, w, h):
        self.w, self.h = w, h
        self.px = [BG] * (w * h)
        self.bb = None        # while a machine is drawn: the box of everything drawn
        self.pics = []        # boxes of the machines
        self.trects = []      # boxes of the texts: (x0, y0, x1, y1, what)

    def _track(self, x0, y0, x1, y1):
        if self.bb is not None:
            self.bb[0], self.bb[1] = min(self.bb[0], x0), min(self.bb[1], y0)
            self.bb[2], self.bb[3] = max(self.bb[2], x1), max(self.bb[3], y1)

    def rect(self, x, y, w, h, c):
        self._track(x, y, x + w - 1, y + h - 1)
        for yy in range(max(0, y), min(self.h, y + h)):
            for xx in range(max(0, x), min(self.w, x + w)):
                self.px[yy * self.w + xx] = c

    def rrect(self, x, y, w, h, r, c):
        self.rect(x + r, y, w - 2 * r, h, c)
        self.rect(x, y + r, w, h - 2 * r, c)
        self.rect(x + 1, y + 1, w - 2, h - 2, c)

    def circle(self, cx, cy, r, c):
        self._track(cx - r, cy - r, cx + r, cy + r)
        for yy in range(cy - r, cy + r + 1):
            for xx in range(cx - r, cx + r + 1):
                if (xx - cx) ** 2 + (yy - cy) ** 2 <= r * r and 0 <= xx < self.w and 0 <= yy < self.h:
                    self.px[yy * self.w + xx] = c

    def text(self, s, x, y, size, color, datum="tl", limit=None, what=""):
        wd = mt.width(size, s)
        if datum == "tc":
            x -= wd // 2
        elif datum == "tr":
            x -= wd
        elif datum == "mc":
            x -= wd // 2
            y -= (mt.metrics(size)[0] + mt.metrics(size)[1]) // 2
        right = limit if limit is not None else self.w
        if x < 0 or x + wd > right:
            PROBLEMS.append(f"{what or s!r}: F{size} width {wd} at x {x}, past {right}")
        asc, desc = mt.metrics(size)
        if y + asc > self.h:
            PROBLEMS.append(f"{what or s!r}: F{size} baseline {y + asc} is below the screen ({self.h})")
        cx = x
        bx = [999, 999, -1, -1]
        for ch in s:
            w, h, adv, dy, dx, a = mt.glyph(size, ch)
            for j in range(h):
                for i in range(w):
                    al = a[j * w + i]
                    if al:
                        px, py = cx + dx + i, y + asc - dy + j
                        bx = [min(bx[0], px), min(bx[1], py), max(bx[2], px), max(bx[3], py)]
                        if 0 <= px < self.w and 0 <= py < self.h:
                            b = self.px[py * self.w + px]
                            m = lambda sh: int(((b >> sh) & 255) * (255 - al) / 255 + ((color >> sh) & 255) * al / 255)
                            self.px[py * self.w + px] = (m(16) << 16) | (m(8) << 8) | m(0)
            cx += adv
        if bx[2] >= 0: self.trects.append((*bx, what or s))


def machine(fb, kind, ox=0, oy=17, point=0):
    fb.bb = [999, 999, -1, -1]
    _machine(fb, kind, ox, oy, point)
    fb.pics.append(tuple(fb.bb)); fb.bb = None


def _vpump(fb, ox, oy, point):
    # the standing pump, as guide_pic() in main/ui.cpp (VS 0.5, lowered by 17)
    VS = 0.5; oy += 17
    M, D, B = 0x9292AA, 0x494955, 0x242455
    r = lambda u, v, w, h, c: fb.rect(ox + 58 + int(v * .8), oy + int(u * VS), int(h * .8), int(w * VS), c)
    at = lambda u, v: (ox + 58 + int(v * .8), oy + int(u * VS))
    fb.rect(ox + 28, oy + int(118 * VS), 62, 5, B)
    r(2, -15, 8, 30, D); r(10, -19, 42, 38, M)
    for i in range(4): r(13, -14 + i * 8, 36, 2, D)
    r(10, -20, 4, 40, TEXT); r(48, -20, 4, 40, TEXT); r(52, -3, 18, 6, TEXT); r(56, -8, 8, 16, D); r(68, -11, 12, 22, M)
    x, y = at(93, 2); fb.circle(x, y, 12, M); fb.circle(x, y, 7, D)
    fb.rect(ox + 72, oy + int(85 * VS), 22, 10, M)
    r(109, -9, 9, 18, M)
    pu = 26 if point == 1 else [50, 12, 74, 113][point]; v = [-20, -20, -11, -9][point]
    x, y = at(pu, v)
    fb.rrect(x - 13, y - 12, 10, 24, 3, ACCENT); fb.circle(x - 8, y, 4, BAD)


def _machine(fb, kind, ox=0, oy=17, point=0):
    M, D, B = 0x9292AA, 0x494955, 0x242455
    if kind == "unit":
        fb.rect(ox + 6, oy + 78, 108, 6, B)
        fb.rrect(ox + 14, oy + 18, 92, 60, 6, M)
        for i in range(5): fb.rect(ox + 24, oy + 44 + i * 6, 34, 2, D)
        fb.circle(ox + 84, oy + 54, 14, D)
        fb.rrect(ox + 52, oy + 26, 22, 42, 3, ACCENT); fb.rrect(ox + 55, oy + 29, 16, 26, 2, BG); fb.rect(ox + 59, oy + 67, 8, 5, BAD)
        return
    if kind == "vpump":
        return _vpump(fb, ox, oy, point)
    K = 0.9; oy += 2
    def r(u, v, w, h, c): fb.rect(ox + int(u * K), oy + 46 + int(v), int(w * K), h, c)
    r(4, 24, 112, 7, B); r(2, -15, 8, 30, D); r(10, -19, 42, 38, M)
    for i in range(4): r(13, -14 + i * 8, 36, 2, D)
    r(10, -20, 4, 40, TEXT); r(48, -20, 4, 40, TEXT); r(52, -3, 18, 6, TEXT); r(56, -8, 8, 16, D); r(68, -11, 12, 22, M)
    fb.circle(ox + int(93 * K), oy + 48, int(19 * K), M); fb.circle(ox + int(93 * K), oy + 48, int(11 * K), D)
    r(98, -30, 12, 16, M); r(109, -9, 9, 18, M)
    u = [50, 12, 74, 113][point]; v = [-20, -20, -11, -9][point]
    x, y = ox + int(u * K), oy + 46 + v
    fb.rrect(x - 12, y - 8, 24, 10, 3, ACCENT); fb.circle(x, y - 6, 4, BAD)


def opts(fb, items, sel, x, y, w, step, gap, hint, en, what):
    for i, t in enumerate(items):
        on = i == sel
        h = step - 1
        if on: fb.rrect(x, y, w, h, 4, ACCENT)
        fb.text(t, x + 6, y + (step - 1) // 2 - 7, 14, BG if on else MUTED, limit=x + w, what=what + ":" + t)
        y += h + gap


def tr(en, ru, e):
    return e if en else ru


def check_overlaps(S):
    for name, fb in S:
        for (px0, py0, px1, py1) in fb.pics:
            for (x0, y0, x1, y1, what) in fb.trects:
                if x0 <= px1 and px0 <= x1 and y0 <= py1 and py0 <= y1:
                    PROBLEMS.append(f"{name}: the picture ({px0},{py0})-({px1},{py1}) overlaps the text {what!r} ({x0},{y0})-({x1},{y1})")


def screens(en):
    S = []
    def new(name, tall=False):
        fb = Fb(135, 240) if tall else Fb(240, 135)
        S.append((name, fb)); return fb
    def title_bar(fb):
        fb.text(tr(en, "Замер вибрации", "Vibration test"), 4, 2, 14, TEXT)
    def footer(f, tall=False):
        if tall:
            for k, t in enumerate(tr(en, "синяя: дальше,|держать: выбор|верхняя: выход", "blue: next,|hold: select|top: exit").split("|")):
                f.text(t, 67, 190 + 15 * k, 14, MUTED, "tc", what="tall foot")
        else:
            f.text(tr(en, "синяя: дальше, держать: выбор", "blue: next, hold: select"), 120, 101, 14, MUTED, "tc", what="foot 1")
            f.text(tr(en, "верхняя: выход", "top: exit"), 120, 117, 14, MUTED, "tc", what="foot 2")
    f = new("Что меряем? (юнит)"); title_bar(f); machine(f, "unit"); opts(f, [tr(en, "Горизонтальный", "Horizontal pump"), tr(en, "Вертикальный", "Vertical pump"), tr(en, "Юнит", "Unit")], 2, 112, 24, 126, 20, 4, True, en, "choose")
    footer(f)
    f = new("Что меряем? (насос)"); title_bar(f); machine(f, "pump"); opts(f, [tr(en, "Горизонтальный", "Horizontal pump"), tr(en, "Вертикальный", "Vertical pump"), tr(en, "Юнит", "Unit")], 0, 112, 24, 126, 20, 4, True, en, "choose")
    footer(f)
    f = new("Что меряем? (вертикальный насос)"); title_bar(f); machine(f, "vpump"); opts(f, [tr(en, "Горизонтальный", "Horizontal pump"), tr(en, "Вертикальный", "Vertical pump"), tr(en, "Юнит", "Unit")], 1, 112, 24, 126, 20, 4, True, en, "choose")
    footer(f)
    f = new("Как меряем? (вертикальный насос)"); title_bar(f); machine(f, "vpump")
    f.text(tr(en, "Как меряем?", "Test mode?"), 236, 14, 18, TEXT, "tr", what="how title")
    opts(f, [tr(en, "Экспресс", "Express"), tr(en, "Полный", "Full"), tr(en, "Назад", "Back")], 0, 114, 54, 124, 16, 1, True, en, "how")
    f.text(tr(en, "1 точка, 10 с", "1 point, 10 s"), 236, 36, 14, ACCENT, "tr", what="how desc")
    footer(f)
    for pt in (0, 1, 2, 3):
        f = new(f"Экспресс: вертикальный насос, точка {pt + 1}"); title_bar(f); machine(f, "vpump", point=pt)
        f.text(["Мотор A", "Мотор B", "Насос A", "Насос B"][pt] if not en else ["Motor A", "Motor B", "Pump A", "Pump B"][pt], 236, 16, 18, TEXT, "tr", what="point title")
        f.text(tr(en, "B: дальний конец", "B: far end") if pt & 1 else tr(en, "A: у муфты", "A: at coupling"), 4, 18, 14, WARN if pt & 1 else ACCENT, what="A/B caption")
        f.text(tr(en, "Любая точка", "Any point"), 236, 37, 14, ACCENT, "tr", what="any point")
        opts(f, [tr(en, "Мерить", "Measure"), tr(en, "Ещё точка", "Other point"), tr(en, "Назад", "Back")], 0, 114, 54, 124, 16, 1, True, en, "point")
        footer(f)
    f = new("Отсчёт (вертикальный насос)"); title_bar(f); machine(f, "vpump", point=2)
    f.text("Насос A" if not en else "Pump A", 236, 20, 18, TEXT, "tr", what="count title"); f.text(tr(en, "A: у муфты", "A: at coupling"), 4, 18, 14, ACCENT, what="A caption")
    f.text("7", 184, 44, 44, ACCENT, "tc"); f.text(tr(en, "Уберите руку", "Hands off"), 184, 94, 14, TEXT, "tc", what="hands off")
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 120, 117, 14, MUTED, "tc", what="cancel")
    f = new("Как меряем?"); title_bar(f); machine(f, "pump")
    f.text(tr(en, "Как меряем?", "Test mode?"), 236, 14, 18, TEXT, "tr", what="how title")
    opts(f, [tr(en, "Экспресс", "Express"), tr(en, "Полный", "Full"), tr(en, "Назад", "Back")], 1, 114, 54, 124, 16, 1, True, en, "how")
    f.text(tr(en, "4 точки, отчёт", "4 points, report"), 236, 36, 14, ACCENT, "tr", what="how desc")
    footer(f)
    f = new("Как меряем? (юнит)"); title_bar(f); machine(f, "unit")
    f.text(tr(en, "Как меряем?", "Test mode?"), 236, 14, 18, TEXT, "tr", what="how title")
    opts(f, [tr(en, "Экспресс", "Express"), tr(en, "Полный", "Full"), tr(en, "Назад", "Back")], 0, 114, 54, 124, 16, 1, True, en, "how")
    f.text(tr(en, "1 точка, 10 с", "1 point, 10 s"), 236, 36, 14, ACCENT, "tr", what="how desc")
    footer(f)
    f = new("Экспресс: насос"); title_bar(f); machine(f, "pump", point=0)
    f.text("Мотор A", 236, 16, 18, TEXT, "tr", what="point title"); f.text(tr(en, "A: у муфты", "A: at coupling"), 4, 18, 14, ACCENT, limit=100, what="A caption")
    f.text(tr(en, "Любая точка", "Any point"), 236, 37, 14, ACCENT, "tr", limit=240, what="any point")
    opts(f, [tr(en, "Мерить", "Measure"), tr(en, "Ещё точка", "Other point"), tr(en, "Назад", "Back")], 0, 114, 54, 124, 16, 1, True, en, "point")
    footer(f)
    f = new("Экспресс: юнит"); title_bar(f); machine(f, "unit")
    f.text(tr(en, "Юнит", "Unit"), 236, 16, 18, TEXT, "tr", what="point title")
    f.text(tr(en, "Установите стик", "Place stick with"), 236, 37, 14, ACCENT, "tr", limit=240, what="unit hint 1")
    f.text(tr(en, "USB-портом вниз", "USB port down"), 236, 51, 14, ACCENT, "tr", limit=240, what="unit hint 2")
    f.text("", 0, 0, 14, TEXT)
    opts(f, [tr(en, "Мерить", "Measure"), tr(en, "Назад", "Back")], 0, 114, 69, 124, 16, 1, True, en, "point")
    footer(f)
    f = new("Отсчёт (насос)"); title_bar(f); machine(f, "pump", point=2)
    f.text("Насос A", 236, 20, 18, TEXT, "tr", what="count title"); f.text(tr(en, "A: у муфты", "A: at coupling"), 4, 18, 14, ACCENT, limit=100, what="A caption")
    f.text("7", 184, 44, 44, ACCENT, "tc"); f.text(tr(en, "Уберите руку", "Hands off"), 184, 94, 14, TEXT, "tc", limit=240, what="hands off")
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 120, 117, 14, MUTED, "tc", what="cancel")
    f = new("Отсчёт: стик сдвинут"); title_bar(f); machine(f, "pump", point=2)
    f.text("Насос A", 236, 20, 18, TEXT, "tr", what="count title"); f.text("7", 184, 44, 44, ACCENT, "tc"); f.text(tr(en, "Уберите руку", "Hands off"), 184, 94, 14, TEXT, "tc", limit=240)
    f.rect(0, 117, 240, 18, BAD); f.text(tr(en, "Стик вдоль вала по рисунку", "Along the shaft, as in the picture"), 120, 118, 14, TEXT, "tc", what="hint along")
    f = new("Идёт замер"); f.rect(0, 0, 240, 135, ACCENT)
    f.text(tr(en, "ИДЁТ ЗАМЕР", "MEASURING"), 120, 34, 26, BG, "tc", what="measuring"); f.text(tr(en, "не трогайте стик", "do not touch the stick"), 120, 68, 18, BG, "tc", what="do not touch")
    f.rect(40, 98, 160, 14, BG); f.rect(42, 100, 100, 10, ACCENT); f.text(tr(en, "синяя: отмена", "blue: cancel"), 120, 116, 14, BG, "tc")
    f = new("Результат (насос, экспресс)")
    f.text("Мотор A", 4, 1, 18, TEXT); f.text(tr(en, "экспресс, 1 из 4", "express, 1 of 4"), 4 + mt.width(18, "Мотор A") + 8, 6, 14, ACCENT, what="result caption")
    f.rrect(4, 24, 32, 32, 5, 0x49DB55); f.text("B", 20, 41, 26, BG, "mc"); f.text("3,4", 44, 27, 26, TEXT); f.text(tr(en, "мм/с", "mm/s"), 44 + mt.width(26, "3,4") + 6, 38, 14, MUTED)
    for i, (a, b) in enumerate([(tr(en, "Вертикально", "Vertical"), "2,1"), (tr(en, "Поперёк вала", "Across shaft"), "3,4"), (tr(en, "Вдоль вала", "Along shaft"), "1,2")]):
        f.text(a, 4, 59 + i * 14, 14, MUTED, limit=100, what="dir"); f.text(b, 136, 59 + i * 14, 14, TEXT, "tr")
    f.text(tr(en, "Можно", "Fit to"), 146, 24, 14, 0x49DB55, what="verdict"); f.text(tr(en, "работать", "run"), 146, 38, 14, 0x49DB55)
    opts(f, [tr(en, "Ещё раз", "Again"), tr(en, "Ещё точка", "Other point"), tr(en, "Заново", "Start over")], 0, 146, 54, 92, 17, 0, True, en, "result")
    footer(f)
    f = new("Работайте с телефона (QR)"); title_bar(f)
    f.rect(6, 24, 105, 105, TEXT)
    for i in range(29):
        for j in range(29):
            if (i * 7 + j * 13 + i * j) % 3 == 0 and i % 4 < 3 and j % 4 < 3: f.rect(15 + i * 3, 33 + j * 3, 3, 3, BG)
    f.text(tr(en, "Работайте", "Work from"), 122, 18, 18, ACCENT, what="phone 1"); f.text(tr(en, "с телефона", "the phone"), 122, 40, 18, ACCENT, what="phone 2")
    f.text(tr(en, "Сеть", "Network"), 122, 66, 14, MUTED); f.text("KAMERTON", 122, 80, 14, ACCENT)
    f.text(tr(en, "Пароль", "Password"), 122, 96, 14, MUTED); f.text("a1b2c3d4", 122, 110, 14, TEXT)
    f = new("Работайте с телефона (подключён)"); title_bar(f)
    f.text(tr(en, "Работайте с телефона", "Work from the phone"), 120, 36, 18, ACCENT, "tc", what="phone heading")
    f.text(tr(en, "Телефон подключён", "Phone connected"), 120, 70, 14, TEXT, "tc"); f.text(tr(en, "шаги и старт: на телефоне", "steps and start: on the phone"), 120, 88, 14, MUTED, "tc", what="steps")
    f.text(tr(en, "верхняя: выход", "top: exit"), 120, 117, 14, MUTED, "tc")
    f = new("Юнит: отсчёт (вертикальный)", True)
    mid = lambda s, y, sz, c: f.text(s, 67, y, sz, c, "tc", what="tall:" + s)
    mid(tr(en, "Юнит", "Unit"), 6, 18, TEXT); mid(tr(en, "Вертикально", "Vertical"), 30, 14, MUTED); f.text("7", 67, 70, 44, ACCENT, "tc"); mid(tr(en, "Уберите руку", "Hands off"), 130, 14, TEXT)
    f.rect(0, 166, 135, 40, BAD); mid(tr(en, "Установите стик", "Place stick with"), 170, 14, TEXT); mid(tr(en, "USB-портом вниз", "USB port down"), 186, 14, TEXT)
    f = new("Юнит: идёт замер", True); f.rect(0, 0, 135, 240, ACCENT)
    mid2 = lambda s, y, sz: f.text(s, 67, y, sz, BG, "tc", what="tall:" + s)
    mid2(tr(en, "ИДЁТ", "MEASU-"), 56, 26); mid2(tr(en, "ЗАМЕР", "RING"), 86, 26); mid2(tr(en, "не трогайте", "do not touch"), 130, 18); mid2(tr(en, "синяя: отмена", "blue: cancel"), 216, 14)
    f = new("Юнит: результат (экспресс)", True)
    mid(tr(en, "Юнит", "Unit"), 6, 18, TEXT); f.rrect(49, 34, 36, 36, 5, 0x49DB55); f.text("A", 67, 53, 26, BG, "mc"); mid("2,6 " + tr(en, "мм/с", "mm/s"), 76, 18, TEXT)
    mid(tr(en, "Можно работать", "Fit to run"), 104, 14, 0x49DB55); mid(tr(en, "ориентир", "a rough guide"), 121, 14, MUTED)
    opts(f, [tr(en, "Ещё раз", "Again"), tr(en, "Заново", "Start over")], 0, 14, 140, 107, 17, 2, True, en, "tall result")
    footer(f, True)
    check_overlaps(S)
    return S


def png(path, w, h, rows):
    raw = b"".join(b"\x00" + bytes(c for px in row for c in ((px >> 16) & 255, (px >> 8) & 255, px & 255)) for row in rows)
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def png_indexed(path, w, h, px, ncolors):
    """A palette PNG with the ncolors most used colours (the text is anti-aliased: the rest go to the nearest one)."""
    from collections import Counter
    cnt = Counter(px)
    pal = [c for c, _ in cnt.most_common(ncolors)]
    near = {}
    def idx(c):
        if c not in near:
            r, g, b = (c >> 16) & 255, (c >> 8) & 255, c & 255
            near[c] = min(range(len(pal)), key=lambda i: ((pal[i] >> 16 & 255) - r) ** 2 + ((pal[i] >> 8 & 255) - g) ** 2 + ((pal[i] & 255) - b) ** 2)
        return near[c]
    bits = 4 if len(pal) <= 16 else 8
    raw = bytearray()
    for y in range(h):
        row = [idx(c) for c in px[y * w:(y + 1) * w]]
        raw.append(0)
        if bits == 8:
            raw += bytes(row)
        else:
            if len(row) % 2: row.append(0)
            raw += bytes((row[i] << 4) | row[i + 1] for i in range(0, len(row), 2))
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    plte = b"".join(bytes(((c >> 16) & 255, (c >> 8) & 255, c & 255)) for c in pal)
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, bits, 3, 0, 0, 0)) + chunk(b"PLTE", plte) + chunk(b"IDAT", zlib.compress(bytes(raw), 9)) + chunk(b"IEND", b""))


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else str(Path(__file__).resolve().parent.parent / "docs" / "concept" / "vibration-test-screens.png")
    SC = int(__import__("os").environ.get("SC", "2"))
    cols = 4
    only = sys.argv[2] if len(sys.argv) > 2 else ""   # "ru" or "en": one language only
    allsc = ([(False, n, fb) for n, fb in screens(False)] if only != "en" else []) + ([(True, n, fb) for n, fb in screens(True)] if only != "ru" else [])
    tiles = []
    for en, name, fb in allsc:
        tiles.append((("EN  " if en else "RU  ") + name, fb))
    cellw, cellh = 240 * SC + 12, 240 * SC + 12 + 34
    rows_n = (len(tiles) + cols - 1) // cols
    W, H = cols * cellw + 12, 40 + rows_n * cellh
    page = Fb(W, H)
    page.rect(0, 0, W, H, 0x20242C)
    page.text("Замер вибрации: все экраны, ru и en (шрифты стика, размеры настоящие, картинки машин упрощены)", 12, 12, 14, TEXT, limit=W)
    for k, (name, fb) in enumerate(tiles):
        cx, cy = 12 + (k % cols) * cellw, 40 + (k // cols) * cellh
        page.text(name, cx, cy, 14, MUTED, limit=cx + cellw, what="label")
        for y in range(fb.h):
            for x in range(fb.w):
                c = fb.px[y * fb.w + x]
                page.rect(cx + x * SC, cy + 22 + y * SC, SC, SC, c)
        page.rect(cx - 1, cy + 21, 1, fb.h * SC + 2, 0x44505E)
    if len(sys.argv) > 3 and sys.argv[3].startswith("q"):
        png_indexed(out, W, H, page.px, int(sys.argv[3][1:]))
    else:
        png(out, W, H, [page.px[y * W:(y + 1) * W] for y in range(H)])
    print("written", out)
    seen = set()
    for p in PROBLEMS:
        if p not in seen: seen.add(p); print("DOES NOT FIT:", p)
    return 1 if PROBLEMS else 0


if __name__ == "__main__":
    sys.exit(main())
