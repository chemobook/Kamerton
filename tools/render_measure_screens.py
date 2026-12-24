#!/usr/bin/env python3
"""The redesigned «Замер вибрации» screens (and the tachometer plug), drawn the way main/ui.cpp draws them: the texts come from
main/guide_text.h, the grid and the pictures of the machines from main/guide_art.h, the letters are the stick's own VLW fonts
(main/fonts, through tools/measure_text.py). The drawing calls are those of page_guide_screens() in main/ui.cpp, one for one.
Checks (exit code 1 if any fails): every text inside the screen and inside its column (text column x 4..152), no text touching the
plate with the picture, no two texts touching, the caption inside the width of the plate, nothing outside 240x135.
    python3 tools/render_measure_screens.py OUTDIR            writes OUTDIR/vibration-fw-{template6,rest}-{ru,en}.png and the screens one by one
    python3 tools/render_measure_screens.py OUTDIR APPROVED   also compares with the approved sheets in APPROVED (vibration-*.png) and writes the compare PNGs
Scale 2 (480x270 a screen); the sheets have the geometry of the approved ones (two columns, gap 20, grey 40)."""
import math, re, struct, sys, zlib
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure_text as mt

MAIN = Path(__file__).resolve().parent.parent / "main"
BG, SURF, TEXT, MUTED, DIM = 0x000000, 0x242455, 0xFFFFFF, 0x9292AA, 0x494955
ACCENT, WARN, BAD = 0x00DBAA, 0xFFB600, 0xFF2400
ZONE_COL = [0x494955, 0x49DB55, 0xB6DB00, 0xFFB600, 0xFF2400]
ZONE_NAME = ["", "A", "B", "C", "D"]
PROBLEMS = []

# ---------- the headers ----------
def load_texts():
    src = (MAIN / "guide_text.h").read_text()
    rows = re.findall(r'X\((\w+),\s*(\d+),\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\)', src)
    return {i: (int(sz), ru, en) for i, sz, ru, en in rows}

TEXTS = load_texts()

def load_art():
    src = (MAIN / "guide_art.h").read_text()
    ints = {}
    for line in re.findall(r"constexpr int ([^;]+);", src):
        for part in line.split(","):
            if "=" in part:
                k, v = part.split("=")
                ints[k.strip()] = int(v)
    def prims(name):
        body = re.search(r"constexpr Prim %s\[\] = \{(.*?)\n\};" % name, src, re.S).group(1)
        return [(m[0], int(m[1]), int(m[2]), int(m[3]), int(m[4])) for m in re.findall(r"\{'(.)',\s*(-?\d+),\s*(-?\d+),\s*(-?\d+),\s*(-?\d+)\}", body)]
    def dots(name):
        body = re.search(r"constexpr int8_t %s\[4\]\[2\] = \{(.*?)\};" % name, src, re.S).group(1)
        return [(int(a), int(b)) for a, b in re.findall(r"\{(-?\d+),\s*(-?\d+)\}", body)]
    ks = re.search(r"ARTS\[3\] = \{\{H, [^,]+, ([\d.]+)f, ([\d.]+)f\},\s*\{V, [^,]+, ([\d.]+)f, ([\d.]+)f\},\s*\{U, [^,]+, ([\d.]+)f, ([\d.]+)f\}\}", src, re.S)
    k = [float(x) for x in ks.groups()]
    return dict(ints=ints, H=prims("H"), V=prims("V"), U=prims("U"), DOT_H=dots("DOT_H"), DOT_V=dots("DOT_V"), K=dict(H=(k[0], k[1]), V=(k[2], k[3]), U=(k[4], k[5])))

A = load_art()
G = A["ints"]
RX, TITLE_Y, ITEM_Y, ITEM_STEP = G["RX"], G["TITLE_Y"], G["ITEM_Y"], G["ITEM_STEP"]
PX0, PY0, PX1, PY1_CAP, PY1_TALL = G["PX0"], G["PY0"], G["PX1"], G["PY1_CAP"], G["PY1_TALL"]
CAP_Y0, CAP_Y1, FOOT_Y = G["CAP_Y0"], G["CAP_Y1"], G["FOOT_Y"]
BAR_X0, BAR_X1, BAR_H, RW = G["BAR_X0"], G["BAR_X1"], G["BAR_H"], G["RW"]
DOT_R, STICK_X, STICK_Y = G["DOT_R"], G["STICK_X"], G["STICK_Y"]
QR_PX, QR_PY, QR_PS, QR_X, QR_Y, QR_W, QR_TX = G["QR_PX"], G["QR_PY"], G["QR_PS"], G["QR_X"], G["QR_Y"], G["QR_W"], G["QR_TX"]
FAKE_PASS = "a1b2c3d4"   # an invented one: the real password of a stick is never drawn here


def lround(v):
    return int(math.floor(v + 0.5)) if v >= 0 else -int(math.floor(-v + 0.5))


class Fb:
    def __init__(self, name="", w=240, h=135):
        self.name, self.w, self.h = name, w, h
        self.px = [BG] * (w * h)
        self.texts = []      # (x0, y0, x1, y1, what, size)
        self.plates = []     # (x0, y0, x1, y1)

    def rect(self, x, y, w, h, c):
        for yy in range(max(0, y), min(self.h, y + h)):
            for xx in range(max(0, x), min(self.w, x + w)):
                self.px[yy * self.w + xx] = c

    def rect_outline(self, x, y, w, h, c):
        self.rect(x, y, w, 1, c); self.rect(x, y + h - 1, w, 1, c); self.rect(x, y, 1, h, c); self.rect(x + w - 1, y, 1, h, c)

    def circle(self, cx, cy, r, c):
        for yy in range(cy - r, cy + r + 1):
            for xx in range(cx - r, cx + r + 1):
                if (xx - cx) ** 2 + (yy - cy) ** 2 <= r * r and 0 <= xx < self.w and 0 <= yy < self.h:
                    self.px[yy * self.w + xx] = c

    def rrect(self, x, y, w, h, r, c):
        for yy in range(y, y + h):
            for xx in range(x, x + w):
                dx = max(x + r - 1 - xx, 0, xx - (x + w - r)); dy = max(y + r - 1 - yy, 0, yy - (y + h - r))
                if dx * dx + dy * dy <= r * r and 0 <= xx < self.w and 0 <= yy < self.h:
                    self.px[yy * self.w + xx] = c

    def rrect_outline(self, x, y, w, h, r, c):
        self.rrect(x, y, w, h, r, c); self.rrect(x + 1, y + 1, w - 2, h - 2, max(r - 1, 0), BG)

    def text(self, s, x, y, size, color, datum="tl", what="", limit=None):
        """datum: tl top-left, tc top-centre, tr top-right, mc middle-centre (as lgfx's textdatum)."""
        wd = mt.width(size, s)
        asc, desc = mt.metrics(size)
        if datum == "tc": x -= wd // 2
        elif datum == "tr": x -= wd
        elif datum == "mc": x -= wd // 2; y -= (asc + desc) // 2
        right = limit if limit is not None else self.w
        if x < 0 or x + wd > right:
            PROBLEMS.append(f"{self.name}: {what or s!r}: F{size} width {wd} at x {x} runs past {right}")
        cx = x; bx = [999, 999, -1, -1]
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
        if bx[2] >= 0:
            self.texts.append((*bx, what or s, size))
            if bx[0] < 0 or bx[1] < 0 or bx[2] >= self.w or bx[3] >= self.h:
                PROBLEMS.append(f"{self.name}: {what or s!r} is outside the screen {bx}")

    def check(self):
        T = self.texts
        for i, (x0, y0, x1, y1, w, sz) in enumerate(T):
            for (p0, q0, p1, q1) in self.plates:
                if x0 <= p1 and p0 <= x1 and y0 <= q1 and q0 <= y1:
                    PROBLEMS.append(f"{self.name}: text {w!r} ({x0},{y0})-({x1},{y1}) touches the plate ({p0},{q0})-({p1},{q1})")
            for (a0, b0, a1, b1, w2, sz2) in T[i + 1:]:
                if x0 <= a1 and a0 <= x1 and y0 <= b1 and b0 <= y1:
                    PROBLEMS.append(f"{self.name}: texts {w!r} and {w2!r} touch")


# ---------- the same calls as main/ui.cpp ----------
def lang_text(lang, tid):
    sz, ru, en = TEXTS[tid]
    return en if lang == "en" else ru


class Screen:
    def __init__(self, lang, name):
        self.lang = lang
        self.f = Fb(f"{lang}/{name}")

    def gt(self, tid): return lang_text(self.lang, tid)

    def batt(self, low, right=236, y=1):
        if not low: return
        f = self.f; w, h = 20, 10; x = right - 2 - w
        f.rrect_outline(x, y, w, h, 2, BAD); f.rect(x + w, y + 3, 2, h - 6, BAD); f.rect(x + 2, y + 2, 3, h - 4, BAD)

    def title(self, t): self.f.text(t, RX, TITLE_Y, 18, TEXT, what="title " + t, limit=RX + RW)
    def foot(self, tid):
        t = self.gt(tid); self.f.text(t, 120, FOOT_Y, 14, MUTED, "tc", what="foot " + t)

    def items(self, rows, sel):
        f = self.f
        for i, t in enumerate(rows):
            y = ITEM_Y + i * ITEM_STEP
            if i == sel: f.rrect(BAR_X0, y, BAR_X1 - BAR_X0, BAR_H, 4, ACCENT)
            f.text(t, RX, y, 18, BG if i == sel else MUTED, what="item " + t, limit=RX + RW)

    def plate(self, tall, col=SURF):
        y1 = PY1_TALL if tall else PY1_CAP
        self.f.rrect(PX0, PY0, PX1 - PX0, y1 - PY0, 6, col)
        self.f.plates.append((PX0, PY0, PX1, y1))

    def art(self, kind, tall, dot=-1, stick=0):
        f = self.f
        self.plate(tall)
        k = A["K"][kind][1 if tall else 0]
        cx = (PX0 + PX1) / 2.0; cy = (PY0 + (PY1_TALL if tall else PY1_CAP)) / 2.0 + (1 if tall else 0)
        X = lambda u: lround(cx + u * k); Y = lambda v: lround(cy + v * k)
        for op, a, b, c, d in A[kind]:
            if op == "C":
                r = lround(c * k); f.circle(X(a), Y(b), r, MUTED); f.circle(X(a), Y(b), r - 2, SURF)
            elif op == "R":
                x0, y0, x1, y1 = X(a), Y(b), X(c), Y(d)
                f.rect(x0, y0, x1 - x0 + 1, 2, MUTED); f.rect(x0, y1 - 1, x1 - x0 + 1, 2, MUTED)
                f.rect(x0, y0, 2, y1 - y0 + 1, MUTED); f.rect(x1 - 1, y0, 2, y1 - y0 + 1, MUTED)
            elif a == c:
                f.rect(X(a) - 1, Y(b), 2, Y(d) - Y(b) + 1, MUTED)
            else:
                f.rect(X(a), Y(b) - 1, X(c) - X(a) + 1, 2, MUTED)
        if stick:
            sw, sh = (9, 17) if stick == 1 else (17, 9)
            x0, y0 = X(STICK_X - sw / 2), Y(STICK_Y - sh / 2)
            f.rect(x0, y0, sw, sh, ACCENT); f.rect_outline(x0, y0, sw, sh, BG)
            if stick == 1: f.rect(X(STICK_X - 2.5), y0 + sh, 5, 4, MUTED)
            else: f.rect(x0 - 4, Y(STICK_Y - 2.5), 4, 5, MUTED)
        if 0 <= dot < 4:
            q = (A["DOT_V"] if kind == "V" else A["DOT_H"])[dot]
            f.circle(X(q[0]), Y(q[1]), DOT_R, BAD)

    def caption(self, l1, l2=None):
        cx = (PX0 + PX1) // 2
        # (the plate is PX0..PX1 wide: a caption wider than it would run under the text column or off the screen)
        for y, t in ((CAP_Y0, l1), (CAP_Y1, l2)):
            if t:
                w = mt.width(14, t)
                if w > PX1 - PX0 + 2: PROBLEMS.append(f"{self.f.name}: caption {t!r} is {w} px, the plate {PX1 - PX0}")
                self.f.text(t, cx, y, 14, MUTED, "tc", what="caption " + t)

    def point_caption(self, point):
        self.caption(self.gt("MOTOR" if point < 2 else "PUMP"), self.gt("FAR_END" if point & 1 else "AT_COUPL"))

    def lines(self, ls, y, step, size, color):
        for i, t in enumerate(ls):
            self.f.text(t, RX, y + i * step, size, color, what="line " + t, limit=RX + RW + 2)

    def num(self, v):
        s = ("%.1f" if v < 100 else "%.0f") % v
        return s.replace(".", ",") if self.lang == "ru" else s


def opt_name(s, o):
    return s.gt({"HORIZ": "HORIZ", "VERT": "VERT", "UNIT": "UNIT", "BACK": "BACK", "GO": "GO", "SKIP": "OTHER", "AGAIN": "AGAIN", "NEW": "RESTART", "EXPRESS": "EXPRESS", "FULL": "FULL"}[o])


def options(st):
    step, kind, express = st["step"], st["kind"], st.get("express", True)
    if step == "CHOOSE": return ["HORIZ", "VERT", "UNIT"]
    if step == "HOW": return ["EXPRESS", "FULL", "BACK"]
    if step == "POINT": return ["GO", "BACK"] if kind == "UNIT" and express else ["GO", "SKIP", "BACK"]
    if step == "RESULT": return ["AGAIN", "NEW"] if kind == "UNIT" else ["AGAIN", "SKIP", "NEW"]
    return []


def gp_options(s, st):
    o = options(st); s.items([opt_name(s, x) for x in o], st.get("sel", 0))


def verdict(s, p):
    f = s.f
    c = ZONE_COL[1 if p["zone"] == 2 else p["zone"]] if p["zone"] else TEXT
    l2 = None
    if p.get("over") and p["zone"] != 4: l1, l2, c = "V_OVER", "V_OVER2", WARN
    elif p["zone"] in (1, 2): l1 = "V_OK"
    elif p["zone"] == 3: l1, l2 = "V_WATCH", "V_WATCH2"
    elif p["zone"] == 4: l1 = "V_BAD"
    else: l1, c = "V_NONORM", MUTED
    v = s.num(p["v"])
    if p["zone"]:
        f.rrect(RX, 34, 30, 30, 4, c)
        f.text(ZONE_NAME[p["zone"]], RX + 15, 49, 26, BG, "mc", what="badge")
        f.text(v, RX + 40, 34, 18, TEXT, what="value"); f.text(s.gt("MMS"), RX + 40, 54, 14, MUTED, what="unit")
    else:
        f.text(v, RX, 34, 18, TEXT, what="value"); f.text(s.gt("MMS"), RX + mt.width(18, v) + 6, 38, 14, MUTED, what="unit")
    f.text(s.gt(l1), RX, 80, 18, c, what="verdict", limit=RX + RW + 2)
    if l2: f.text(s.gt(l2), RX, 102, 14, MUTED, what="verdict 2", limit=RX + RW + 2)


def axes(s, st, p):
    vert = st.get("vertical")
    names = ["AX_X1" if vert else "AX_V", "AX_X2" if vert else "AX_X", "AX_A"]
    big = 1 if p["dir"][1] > p["dir"][0] else 0
    for i in range(3):
        hi = i == big
        s.f.text(s.gt(names[i]), RX, 38 + i * 26, 14, TEXT if hi else MUTED, what="axis")
        s.f.text(s.num(max(0, p["dir"][i])), 150, 34 + i * 26, 18, ACCENT if hi else MUTED, "tr", what="axis value")


def kind_art(st): return "U" if st["kind"] == "UNIT" else "V" if st.get("vertical") else "H"


def unit_place(s, st):
    second = not st.get("express", True) and st["point"] == 1
    s.art("U", True, -1, 2 if second else 1)
    s.title(s.gt("UNIT"))
    if second:
        s.f.text(s.gt("UNIT2_N"), RX, 28, 14, ACCENT, what="counter")
        s.lines([s.gt("UNIT2_1"), s.gt("UNIT2_2"), s.gt("UNIT2_3")], 48, 22, 18, TEXT)
    else:
        s.lines([s.gt("UNIT_1"), s.gt("UNIT_2")], 34, 24, 18, TEXT)
    s.foot("F_GO")


QR_PLACEHOLDER = True
def phone(s, st, clients):
    f = s.f
    if clients == 1:   # the page is open
        s.art(kind_art(st), True, -1); s.title(s.gt("CONN"))
        f.text(s.gt("CONN_0"), RX, 26, 18, TEXT, what="conn 0")
        f.text(s.gt("CONN_1"), RX, 56, 14, MUTED, what="conn 1"); f.text(s.gt("CONN_2"), RX, 72, 14, MUTED, what="conn 2")
        s.foot("F_EXIT"); return
    f.rrect(QR_PX, QR_PY, QR_PS, QR_PS, 6, TEXT)
    f.plates.append((QR_PX, QR_PY, QR_PX + QR_PS - 1, QR_PY + QR_PS - 1))
    n = 29; th = QR_W // n; off = (QR_W - n * th) // 2   # the way LovyanGFX's qrcode() lays it out (version 3, no margin)
    import random
    rnd = random.Random(5)
    def finder(i, j): return (i < 7 and j < 7) or (i > n - 8 and j < 7) or (i < 7 and j > n - 8)
    for j in range(n):
        for i in range(n):
            if finder(i, j):
                ii = i if i < 7 else i - (n - 7); jj = j if j < 7 else j - (n - 7)
                on = ii in (0, 6) or jj in (0, 6) or (2 <= ii <= 4 and 2 <= jj <= 4)
            else: on = rnd.random() < .5
            if on: f.rect(QR_X + off + i * th, QR_Y + off + j * th, th, th, BG)
    x0 = QR_TX
    if clients == 2:   # a phone is on the network, the page is not open: the address as a code
        f.text(s.gt("OPEN"), x0, TITLE_Y, 18, TEXT, what="open"); f.text(s.gt("OPEN_1"), x0, 24, 18, TEXT, what="open 1")
        f.text(s.gt("OPEN_2"), x0, 47, 14, MUTED, what="open 2"); f.text(s.gt("QR_CAM"), x0, 65, 14, MUTED, what="qr")
        f.text("192.168.4.1", x0, 83, 14, TEXT, what="addr"); f.text(s.gt("F_EXIT"), x0, FOOT_Y, 14, MUTED, what="foot exit")
        return
    f.text(s.gt("PHONE"), x0, TITLE_Y, 18, TEXT, what="phone title")
    f.text(s.gt("QR_CAM"), x0, 26, 14, MUTED, what="qr")
    f.text(s.gt("NET"), x0, 47, 14, MUTED, what="net"); f.text("KAMERTON", x0, 61, 14, TEXT, what="ssid")
    f.text(s.gt("PASS"), x0, 79, 14, MUTED, what="pass label"); f.text(FAKE_PASS, x0, 93, 14, TEXT, what="pass")
    f.text(s.gt("F_EXIT"), x0, FOOT_Y, 14, MUTED, what="foot exit")


def tacho_stub(s, low):
    s.title(s.gt("TACHO"))
    s.f.text(s.gt("TACHO_1"), RX, 40, 18, WARN, what="stub 1"); s.f.text(s.gt("TACHO_2"), RX, 64, 18, WARN, what="stub 2")
    s.foot("F_FUNC"); s.batt(low)


def tall(lang, name, step, left=7, full=False, hint=None, progress=.55):
    """The unit's upright screens (135 x 240): the same calls as page_guide_tall() in main/ui.cpp."""
    s = Screen(lang, name); s.f = Fb(f"{lang}/{name}", 135, 240); f = s.f
    W = 135
    mid = lambda t, y, sz, c, what="": f.text(t, W // 2, y, sz, c, "tc", what=what or t)
    def foot():
        mid(s.gt("F_CANCEL").split(",")[0] + ",", 205, 14, MUTED); mid(s.gt("F_EXIT"), 220, 14, MUTED)
    if step == "MEASURE":
        mid(s.gt("MEASURING"), 6, 18, TEXT)
        t, rest = s.gt("STILL"), ""
        k = len(t)
        while mt.width(14, t) > W - 2 and k > 0:   # as in ui.cpp: the last space that leaves the first part inside
            if t[k - 1] == " " and mt.width(14, t[:k - 1]) <= W - 2: rest, t = t[k:], t[:k - 1]; break
            k -= 1
        mid(t, 30, 14, MUTED)
        if rest: mid(rest, 44, 14, MUTED)
        f.rect_outline(8, 110, W - 16, 9, MUTED); f.rect(8, 110, max(2, int((W - 16) * progress)), 9, ACCENT)
        foot()
    else:
        mid(s.gt("HANDS"), 6, 18, TEXT)
        if full: mid("Вертикально" if lang == "ru" else "Vertical", 30, 14, ACCENT)
        mid(str(left), 60, 44, ACCENT)
        if hint:
            l1, l2 = {"UPRIGHT": ("UNIT_1", "UNIT_2"), "MOVED": ("MOVED", "MOVED_2"), "NOSENS": ("NOSENS", "NOSENS_2")}[hint]
            t1, t2 = s.gt(l1), s.gt(l2)
            big = max(mt.width(18, t1), mt.width(18, t2)) <= W - 2
            mid(t1, 130, 18 if big else 14, WARN); mid(t2, 154 if big else 150, 18 if big else 14, WARN)
        foot()
    return s


def draw(lang, name, st, low=False, clients=0, phone_only=False):
    s = Screen(lang, name); f = s.f
    step = st["step"]
    if name == "tacho-stub":
        tacho_stub(s, low); return s
    if phone_only:
        if st["kind"] == "UNIT" and step == "POINT" and clients == 1: unit_place(s, st)
        else: phone(s, st, clients)
        s.batt(low); return s
    if st["kind"] == "UNIT" and step in ("COUNT", "MEASURE"):
        raise SystemExit("the upright unit screens are the old portrait ones")
    if step == "CHOOSE":
        s.art("U" if st["sel"] == 2 else "V" if st["sel"] == 1 else "H", True, -1)
        s.title(s.gt("CHOOSE")); gp_options(s, st); s.foot("F_SEL")
    elif step == "HOW":
        s.art(kind_art(st), False, -1)
        if st["sel"] == 0: s.caption(s.gt("CAP_1PT"), s.gt("CAP_10S"))
        elif st["sel"] == 1: s.caption(s.gt("CAP_2T" if st["kind"] == "UNIT" else "CAP_4PT"), s.gt("CAP_REPORT"))
        s.title(s.gt("HOW")); gp_options(s, st); s.foot("F_SEL")
    elif step == "POINT":
        if st["kind"] == "UNIT": unit_place(s, st)
        else:
            s.art(kind_art(st), False, st["point"]); s.point_caption(st["point"])
            s.title(s.gt("WHERE")); gp_options(s, st); s.foot("F_SEL")
    elif step in ("COUNT", "MEASURE"):
        s.art(kind_art(st), False, st["point"]); s.point_caption(st["point"])
        hint = st.get("hint")
        if step == "COUNT" and not hint:
            s.title(s.gt("HANDS")); f.text(str(st["left"]), RX + 72, 44, 44, ACCENT, "tc", what="count")
        elif step == "COUNT":
            moved, along = hint == "MOVED", hint == "ALONG"
            s.title(s.gt("MOVED" if moved else "ALONG" if along else "NOSENS"))
            ls = ["MOVED_1", "MOVED_2"] if moved else ["ALONG_1", "ALONG_2"] if along else ["NOSENS_2"]
            s.lines([s.gt(x) for x in ls], 34, 24, 18, WARN)
        else:
            s.title(s.gt("MEASURING")); f.text(s.gt("STILL"), RX, 36, 14, MUTED, what="still", limit=RX + RW + 2)
            f.rect_outline(RX, 64, 138, 9, MUTED); f.rect(RX, 64, max(2, int(138 * st["progress"])), 9, ACCENT)
        s.foot("F_CANCEL")
    elif step == "RESULT":
        p = st["p"]; v = st["rview"]; unit = st["kind"] == "UNIT"
        s.art(kind_art(st), False, -1 if unit else st["point"])
        if unit: s.caption(s.gt("CAP_UNIT"))
        else: s.point_caption(st["point"])
        if v == 2:
            s.title(s.gt("NEXT")); gp_options(s, st); s.foot("F_SEL")
        else:
            s.title(s.gt("RESULT"))
            if v == 1 and not unit and p["dir"][2] >= 0: axes(s, st, p)
            else: verdict(s, p)
            s.foot("F_NEXT")
    s.batt(low)
    return s


P_B = dict(zone=2, v=3.4, dir=[2.1, 3.4, 1.2])
P_A_UNIT = dict(zone=1, v=0.6, dir=[-1, -1, -1])
S1 = dict(kind="PUMP", express=True, vertical=False, point=0, sel=0)
LIST_T6 = [
    ("choose", dict(S1, step="CHOOSE")),
    ("point", dict(S1, step="POINT")),
    ("count", dict(S1, step="COUNT", left=7)),
    ("result", dict(S1, step="RESULT", p=P_B, rview=0)),
    ("next", dict(S1, step="RESULT", p=P_B, rview=2)),
]
LIST_REST = [
    ("choose-v", dict(S1, step="CHOOSE", sel=1)),
    ("choose-u", dict(S1, step="CHOOSE", sel=2)),
    ("how", dict(S1, step="HOW")),
    ("point-pump", dict(S1, step="POINT", point=3)),
    ("point-vertical", dict(S1, step="POINT", vertical=True)),
    ("count-vertical", dict(S1, step="COUNT", vertical=True, left=7)),
    ("moved", dict(S1, step="COUNT", hint="MOVED", left=7)),
    ("measuring", dict(S1, step="MEASURE", progress=.55)),
    ("result-axes", dict(S1, step="RESULT", p=P_B, rview=1)),
    ("phone-qr", dict(S1, step="POINT", phone=True, clients=0)),
    ("phone-on", dict(S1, step="POINT", phone=True, clients=1)),
    ("unit-set", dict(S1, kind="UNIT", step="POINT")),
    ("unit-2", dict(S1, kind="UNIT", express=False, step="POINT", point=1, phone=True, clients=1)),
    ("unit-result", dict(S1, kind="UNIT", step="RESULT", p=P_A_UNIT, rview=0)),
    ("tacho-stub", dict(S1, step="POINT")),
]
EXTRA = [   # not in the approved sheets: the other warnings, a zone C pump, no norm, overload, the low battery, a phone on the network without the page
    ("phone-open", dict(S1, step="POINT", phone=True, clients=2)),
    ("extra-along", dict(S1, step="COUNT", hint="ALONG", left=7)),
    ("extra-nosensor", dict(S1, step="COUNT", hint="NOSENS", left=7)),
    ("extra-zone-c", dict(S1, step="RESULT", p=dict(zone=3, v=5.8, dir=[5.8, 4.0, 1.0]), rview=0)),
    ("extra-zone-d", dict(S1, step="RESULT", p=dict(zone=4, v=12.4, dir=[12.4, 4.0, 1.0]), rview=0)),
    ("extra-overload", dict(S1, step="RESULT", p=dict(zone=0, over=True, v=3.5, dir=[3.5, 2.0, 1.0]), rview=0)),
    ("extra-nonorm", dict(S1, kind="UNIT", step="RESULT", p=dict(zone=0, v=3.4, dir=[-1, -1, -1]), rview=0)),
    ("extra-low-battery", dict(S1, step="POINT", point=2, low=True)),
    ("extra-vertical-b", dict(S1, step="POINT", vertical=True, point=3)),
]


LIST_TALL = [   # the unit stands upright: the countdown and the measurement are portrait
    ("tall-count", dict(step="COUNT", left=7)),
    ("tall-count-full", dict(step="COUNT", left=7, full=True)),
    ("tall-upright", dict(step="COUNT", left=7, hint="UPRIGHT")),
    ("tall-moved", dict(step="COUNT", left=7, hint="MOVED")),
    ("tall-nosensor", dict(step="COUNT", left=7, hint="NOSENS")),
    ("tall-measuring", dict(step="MEASURE", progress=.55)),
]


def build_tall(lang):
    return [tall(lang, n, **kw) for n, kw in LIST_TALL]


def sheet_tall(screens, cols=3, gap=20, bg=0x282828):
    rows_n = (len(screens) + cols - 1) // cols
    W, H = cols * 270 + (cols + 1) * gap, rows_n * 480 + (rows_n + 1) * gap
    px = [[bg] * W for _ in range(H)]
    for i, s in enumerate(screens):
        ox, oy = gap + (i % cols) * (270 + gap), gap + (i // cols) * (480 + gap)
        for y, row in enumerate(up2(s.f)): px[oy + y][ox:ox + 270] = row
    return W, H, px


def build(lang, items):
    out = []
    for name, st in items:
        out.append(draw(lang, name, st, low=st.get("low", False), clients=st.get("clients", 0), phone_only=st.get("phone", False)))
    return out


# ---------- PNG ----------
def png_write(path, w, h, rows):
    raw = b"".join(b"\x00" + bytes(c for px in row for c in ((px >> 16) & 255, (px >> 8) & 255, px & 255)) for row in rows)
    def chunk(t, d): return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    Path(path).write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def png_read(path):
    d = Path(path).read_bytes(); pos = 8; idat = b""; w = h = ct = 0
    while pos < len(d):
        ln = struct.unpack(">I", d[pos:pos + 4])[0]; t = d[pos + 4:pos + 8]; body = d[pos + 8:pos + 8 + ln]; pos += 12 + ln
        if t == b"IHDR": w, h, bd, ct = struct.unpack(">IIBB", body[:10])
        elif t == b"IDAT": idat += body
    ch = {2: 3, 6: 4, 0: 1}[ct]; raw = zlib.decompress(idat); stride = w * ch; rows = []; prev = bytearray(stride); p = 0
    for _ in range(h):
        ft = raw[p]; line = bytearray(raw[p + 1:p + 1 + stride]); p += 1 + stride
        for i in range(stride):
            a = line[i - ch] if i >= ch else 0; b = prev[i]; c = prev[i - ch] if i >= ch else 0
            if ft == 1: line[i] = (line[i] + a) & 255
            elif ft == 2: line[i] = (line[i] + b) & 255
            elif ft == 3: line[i] = (line[i] + (a + b) // 2) & 255
            elif ft == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        rows.append([(line[i * ch] << 16) | (line[i * ch + 1] << 8) | line[i * ch + 2] for i in range(w)] if ch >= 3 else [line[i] * 0x10101 for i in range(w)])
        prev = line
    return w, h, rows


def up2(fb):
    return [[fb.px[y * fb.w + x] for x in range(fb.w) for _ in (0, 1)] for y in range(fb.h) for _ in (0, 1)]


def sheet(screens, cols=2, gap=20, bg=0x282828):
    rows_n = (len(screens) + cols - 1) // cols
    W, H = cols * 480 + (cols + 1) * gap, rows_n * 270 + (rows_n + 1) * gap
    px = [[bg] * W for _ in range(H)]
    for i, s in enumerate(screens):
        ox, oy = gap + (i % cols) * (480 + gap), gap + (i // cols) * (270 + gap)
        for y, row in enumerate(up2(s.f)): px[oy + y][ox:ox + 480] = row
    return W, H, px


def diff_report(lang, shot_name, screens, approved_path, outdir):
    """Compares our screens with the approved sheet: the share of pixels that differ much, per screen; writes a side by side PNG."""
    aw, ah, arows = png_read(approved_path)
    gap = 20
    mine_w, mine_h, mine = sheet(screens, gap=gap)
    n = len(screens)
    res = []
    cmp_screens = []
    for i, s in enumerate(screens):
        ox, oy = gap + (i % 2) * (480 + gap), gap + (i // 2) * (270 + gap)
        bad = tot = 0
        up = up2(s.f)
        for y in range(270):
            for x in range(480):
                a = arows[oy + y][ox + x]; b = up[y][x]
                d = max(abs(((a >> sh) & 255) - ((b >> sh) & 255)) for sh in (0, 8, 16))
                tot += 1; bad += d > 90
        res.append((s.f.name, 100.0 * bad / tot))
    # side by side: left the approved, right ours, one screen per row (two screens per row of the sheet are too wide)
    W = 2 * 480 + 3 * gap; H = n * 270 + (n + 1) * gap
    px = [[0x282828] * W for _ in range(H)]
    for i, s in enumerate(screens):
        ox, oy = gap + (i % 2) * (480 + gap), gap + (i // 2) * (270 + gap)
        up = up2(s.f)
        for y in range(270):
            px[gap + i * (270 + gap) + y][gap:gap + 480] = arows[oy + y][ox:ox + 480]
            px[gap + i * (270 + gap) + y][2 * gap + 480:2 * gap + 960] = up[y]
    png_write(Path(outdir) / f"vibration-compare-{shot_name}-{lang}.png", W, H, px)
    return res


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else "."); out.mkdir(parents=True, exist_ok=True)
    approved = Path(sys.argv[2]) if len(sys.argv) > 2 else None
    for lang in ("ru", "en"):
        sets = (("template6", LIST_T6), ("rest", LIST_REST), ("extra", EXTRA))
        for nm, items in sets:
            scr = build(lang, items)
            for s in scr: s.f.check()
            W, H, px = sheet(scr)
            png_write(out / f"vibration-fw-{nm}-{lang}.png", W, H, px)
            (out / "screens").mkdir(exist_ok=True)
            for s in scr: png_write(out / "screens" / f"{lang}-{s.f.name.split('/')[1]}.png", 480, 270, up2(s.f))
            if approved and nm != "extra":
                for name, pct in diff_report(lang, nm, scr, approved / f"vibration-{nm}-{lang}.png", out):
                    print(f"  diff {name:20s} {pct:5.1f}% of pixels differ strongly from the approved sheet")
        scr = build_tall(lang)   # the unit's upright screens, next to the others
        for s_ in scr: s_.f.check()
        W, H, px = sheet_tall(scr)
        png_write(out / f"vibration-fw-tall-{lang}.png", W, H, px)
        for s_ in scr: png_write(out / "screens" / f"{lang}-{s_.f.name.split('/')[1]}.png", 270, 480, up2(s_.f))
        print(lang, "written")
    seen = set()
    for p in PROBLEMS:
        if p not in seen: seen.add(p); print("PROBLEM:", p)
    print(len(seen), "problems")
    return 1 if seen else 0


if __name__ == "__main__":
    sys.exit(main())
