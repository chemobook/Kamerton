#!/usr/bin/env python3
"""More stick screens for the site, drawn the way main/ui.cpp draws them (same coordinates, texts, colours; the stick's real fonts):
splash, hint, standby, Vibration main, Tachometer main (and without a mark), Sound meter main (and the background recording),
Bridge (ship, sea state, hull vibration). Made-up data. Used by tools/render_site_screens.py; run on its own it lists the problems.
Each function returns an Fb (240x135); text that does not fit is reported in PROBLEMS."""
import math, re, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import measure_text as mt
import render_guide_screens as rg
from render_guide_screens import Fb as _Fb, BG, SURF, TEXT, MUTED, DIM, ACCENT, WARN, BAD

MAIN = Path(__file__).resolve().parent.parent / "main"
ZONE_COL = [0x494955, 0x49DB55, 0xB6DB00, 0xFFB600, 0xFF2400]
AXIS_COL = [0xFF4955, 0x49DB55, 0x4992FF]
PROBLEMS = rg.PROBLEMS


class Fb(_Fb):
    def __init__(self):
        super().__init__(240, 135)

    def put(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h: self.px[y * self.w + x] = c

    def line(self, x0, y0, x1, y1, c):
        x0, y0, x1, y1 = int(round(x0)), int(round(y0)), int(round(x1)), int(round(y1))
        dx, dy = abs(x1 - x0), -abs(y1 - y0); sx = 1 if x0 < x1 else -1; sy = 1 if y0 < y1 else -1; e = dx + dy
        while True:
            self.put(x0, y0, c)
            if x0 == x1 and y0 == y1: break
            e2 = 2 * e
            if e2 >= dy: e += dy; x0 += sx
            if e2 <= dx: e += dx; y0 += sy

    def ring(self, cx, cy, r, c):
        for yy in range(cy - r, cy + r + 1):
            for xx in range(cx - r, cx + r + 1):
                d = (xx - cx) ** 2 + (yy - cy) ** 2
                if (r - 1) ** 2 <= d <= r * r + r // 2: self.put(xx, yy, c)

    def rrect_line(self, x, y, w, h, r, c):
        self.rrect(x, y, w, h, r, c); self.rrect(x + 1, y + 1, w - 2, h - 2, max(r - 1, 0), BG)


def lt(en, ru, e): return e if en else ru
def fmt1(en, v, d=1):
    s = f"{v:.{d}f}"; return s if en else s.replace(".", ",") if False else s   # the firmware's fmt() keeps the point


def status_bar(f, en, title, dots=0, cur=0, pct=87):
    f.text(title, 4, 2, 14, TEXT, what="bar title")
    x = 4 + mt.width(14, title) + 8
    for i in range(dots):
        if i == cur: f.circle(x + 3, 10, 3, ACCENT)
        else: f.ring(x + 3, 10, 3, DIM)
        x += 10
    bw, bh, by = 32, 17, 1; bx = 236 - 3 - bw
    f.rrect_line(bx, by, bw, bh, 3, MUTED); f.rect(bx + bw, by + 4, 3, bh - 8, MUTED)
    fw = (bw - 4) * pct // 100; f.rect(bx + 2, by + 2, fw, bh - 4, 0x2A3340)
    f.text(str(pct), bx + bw // 2, by + bh // 2, 14, TEXT, "mc", what="battery")
    wx = bx - 6 - 6 - 13
    for i in range(3): f.rect(wx + i * 5, 13 - (i + 1) * 3 - 1, 3, (i + 1) * 3 + 1, ACCENT)


def wrap(f, s, x, y, w, size, color, lh, what="wrap"):
    line = ""
    for word in s.split(" "):
        t = word if not line else line + " " + word
        if line and mt.width(size, t) > w:
            f.text(line, x, y, size, color, what=what); y += lh; line = word
        else: line = t
    if line: f.text(line, x, y, size, color, what=what); y += lh
    return y


def title(en):
    f = Fb()
    f.text(lt(en, "Камертон", "Kamerton"), 120, 26, 44, TEXT, "tc", what="name")
    f.rect(60, 80, 120, 2, ACCENT)
    f.text(lt(en, "версия ", "version ") + VERSION, 120, 92, 18, MUTED, "tc", what="version")
    f.text("M5StickS3", 120, 116, 14, MUTED, "tc", what="board")
    return f


def keys(en):
    f = Fb()
    f.text(lt(en, "Как пользоваться", "How to use it"), 4, 4, 18, ACCENT, what="title")
    RU = ["Боковая — следующий режим", "Большая — следующий экран", "Большая, держать — стоп-кадр", "Боковая, держать — назад"]
    EN = ["Side button: next mode", "Big button: next screen", "Big, hold: freeze the figures", "Side, hold: previous mode"]
    for i, t in enumerate(EN if en else RU): f.text(t, 4, 30 + i * 17, 14, TEXT, what="key line")
    f.text(lt(en, "Любая кнопка — начать", "Any button to start"), 4, 118, 14, MUTED, what="foot")
    return f


def _idle():
    s = (MAIN / "idle_text.h").read_text()
    tips = re.findall(r'X\("((?:[^"\\]|\\.)*)",\s*\\?\s*"((?:[^"\\]|\\.)*)"\)', s)
    ti = re.search(r'IDLE_TITLE\s+"([^"]*)",\s*"([^"]*)"', s).groups(); wk = re.search(r'IDLE_WAKE\s+"([^"]*)",\s*"([^"]*)"', s).groups()
    return tips, ti, wk


def standby(en, n=2, clock="14:32"):
    f = Fb(); tips, ti, wk = _idle()
    f.rect(0, 0, 240, 24, 0x0E1C32)
    f.text(ti[1 if en else 0], 8, 5, 14, ACCENT, what="standby title"); f.text("87%", 232, 5, 14, MUTED, "tr", what="pct")
    src = tips[n][1 if en else 0]
    f.text(clock, 120, 26, 26, TEXT, "tc", what="clock")
    lines, cur = [], ""
    for w in src.split(" "):
        t = w if not cur else cur + " " + w
        if cur and mt.width(14, t) > 232: lines.append(cur); cur = w
        else: cur = t
    if cur: lines.append(cur)
    lines = lines[:4]; asc, desc = mt.metrics(14); pitch = asc + desc - 3
    top, bottom = 56, 118; y = (top + bottom) // 2 - len(lines) * pitch // 2 + pitch // 2
    for l in lines: f.text(l, 120, y, 14, TEXT, "mc", what="tip"); y += pitch
    f.text("v" + VERSION, 4, 120, 14, DIM, what="v"); f.text(wk[1 if en else 0], 236, 120, 14, MUTED, "tr", what="wake")
    return f


def overview(en):
    f = Fb(); status_bar(f, en, lt(en, "Виброметр", "Vibration"), 2, 0)
    f.rrect(4, 22, 44, 50, 8, ZONE_COL[1]); f.text("A", 26, 32, 26, BG, "tc", what="zone")
    f.text("2.91", 56, 20, 44, TEXT, what="velocity"); f.text(lt(en, "мм/с RMS", "mm/s RMS"), 236, 26, 14, MUTED, "tr")
    f.text(lt(en, "ось ", "axis ") + lt(en, "Г", "H"), 236, 44, 14, AXIS_COL[1], "tr")
    for a, fr in enumerate((.35, .5, .22)):
        f.rect(4 + a * 15, 75, 13, 3, DIM); f.rect(4 + a * 15, 75, max(1, int(13 * fr)), 3, AXIS_COL[a])
    f.text("1476", 4, 80, 26, TEXT, what="rpm"); x = 4 + mt.width(26, "1476") + 5
    f.text(lt(en, "об/мин", "rpm"), x, 90, 14, MUTED); x += mt.width(14, lt(en, "об/мин", "rpm")) + 6
    f.text(lt(en, "авто", "auto"), x, 90, 14, ACCENT)
    f.text(lt(en, "сеть 50", "mains 50"), 236, 90, 14, DIM, "tr")
    parts = [lt(en, "насос ", "pump ") + "1.50", lt(en, "пик ", "peak ") + (lt(en, "24.6 Гц", "24.6 Hz")), lt(en, "эксц ", "kurt ") + "3.0", lt(en, "ВЧ ", "HF ") + "0.003 g"]
    out = ""
    for p in parts:
        t = p if not out else out + "  " + p
        if mt.width(14, t) > 232: break
        out = t
    f.text(out, 4, 114, 14, MUTED, what="bottom line")
    return f


def tacho(en, mark=True):
    f = Fb(); status_bar(f, en, lt(en, "Оборотомер", "Tachometer"), 2, 0)
    if not mark:
        f.text(lt(en, "ИК", "IR"), 4, 22, 18, MUTED); f.text("—", 40, 18, 26, MUTED)
        f.text(lt(en, "по вибрации ", "from vibration ") + "1476", 236, 24, 14, MUTED, "tr")
        L = ["Наклейте белую метку", "на вал. Направьте торец", "стика на метку", "с 5–15 см."] if not en else ["Put a white mark", "on the shaft. Point the", "end of the stick at it", "from 5-15 cm."]
        for i, t in enumerate(L): f.text(t, 4, 46 + i * 16, 14, TEXT, what="tacho hint")
        f.text(lt(en, "отражений ИК: ", "IR echoes: ") + "0", 4, 116, 14, DIM)
        return f
    f.text("1480", 4, 16, 44, TEXT, what="rpm"); f.text(lt(en, "об/мин ИК", "rpm IR"), 236, 20, 14, ACCENT, "tr")
    f.text(lt(en, "вибр ", "vib ") + "1476", 236, 36, 14, MUTED, "tr"); f.text("-0.3%", 236, 50, 14, ACCENT, "tr")
    gx, gy, gw, gh = 4, 66, 232, 38; avg = 1480.0; span = max(avg * .02, 6 * .6)
    ypos = lambda v: gy + gh // 2 - int((v - avg) / span * (gh // 2))
    b1 = min(max(ypos(avg * 1.01), gy), gy + gh); b2 = min(max(ypos(avg * .99), gy), gy + gh)
    f.rect(gx, b1, gw, max(1, b2 - b1), SURF)
    for x in range(gx, gx + gw, 6): f.rect(x, ypos(avg), 3, 1, MUTED)
    px = py = None
    for i in range(120):
        v = avg + 4 * math.sin(i / 9) + 2 * math.sin(i / 3.1)
        x = gx + i * (gw - 1) // 119; y = min(max(ypos(v), gy), gy + gh)
        if px is not None: f.line(px, py, x, y, ACCENT)
        px, py = x, y
    f.text(lt(en, "скольж ", "slip ") + "1.3% · " + lt(en, "норма", "normal"), 4, 106, 14, ACCENT)
    f.text(lt(en, "ср ", "avg ") + "1480" + lt(en, "  разброс ", "  spread ") + "6", 4, 121, 14, MUTED)
    return f


def _bar(f, x, y, w, h, v):
    f.rrect(x, y, w, h, 3, SURF)
    for i in range(int(v * w)):
        t = i / (w - 1); c = 0x49DB55 if t < .45 else 0xFFB600 if t < .75 else 0xFF2400
        f.rect(x + i, y, 1, h, c)


def sound(en, state="run"):
    f = Fb(); status_bar(f, en, lt(en, "Звукометр", "Sound meter"), 2, 0)
    if state == "start":
        f.text(lt(en, "Микрофон запускается…", "Starting the microphone…"), 120, 56, 18, MUTED, "tc", what="starting"); return f
    f.text("74", 4, 16, 44, TEXT, what="dba"); f.text(lt(en, "дБ(A)", "dB(A)"), 8 + mt.width(44, "74"), 38, 18, MUTED)
    c1 = MUTED
    if state == "bg": l1, l2 = lt(en, "запись", "recording"), lt(en, "фона…", "bg…"); c1 = WARN
    else: l1, l2 = lt(en, "держать:", "hold:"), lt(en, "запись фона", "record bg")
    f.text(l1, 236, 24, 14, c1, "tr"); f.text(l2, 236, 42, 14, c1, "tr")
    for i, (n, v) in enumerate(zip(lt(en, ["Кавитация", "Подшипники", "Удары"], ["Cavitation", "Bearings", "Impacts"]), (.3, .55, .2))):
        y = 68 + i * 22; f.text(n, 4, y, 14, TEXT); _bar(f, 104, y + 3, 132, 11, v)
    if state in ("bg", "wait"):
        f.rrect(4, 64, 232, 66, 8, SURF); f.rrect_line(4, 64, 232, 66, 8, WARN)
        f.rrect(5, 65, 230, 64, 7, SURF)
        f.text(lt(en, "Не трогайте прибор", "Hands off the device"), 120, 72, 18, TEXT, "tc", what="hands off")
        f.text(lt(en, "Запись фона…", "Recording background…") if state == "bg" else lt(en, "Запись фона через ", "Background recording in ") + "3" + lt(en, " с", " s"), 120, 102, 14, WARN, "tc")
    return f


def ship_scheme(f, en, mount=0):
    d = 3 - mount; UX = [0, 1, 0, -1]; UY = [-1, 0, 1, 0]
    ux, uy = UX[d], UY[d]; vx, vy = -uy, ux; tall = d % 2 == 0
    cx, cy = 188, 76; half_len = 41 if tall else 40; hw = 22 if tall else 20
    if tall:
        f.text(lt(en, "ЛБ", "P") if vx > 0 else lt(en, "ПБ", "S"), cx - hw - 4, 67, 14, MUTED, "tr", what="side L")
        f.text(lt(en, "ПБ", "S") if vx > 0 else lt(en, "ЛБ", "P"), cx + hw + 4, 67, 14, MUTED, what="side R")
    else:
        f.text(lt(en, "ПБ", "S") if vy < 0 else lt(en, "ЛБ", "P"), cx, 37, 14, MUTED, "tc", what="side T")
        f.text(lt(en, "ЛБ", "P") if vy < 0 else lt(en, "ПБ", "S"), cx, 98, 14, MUTED, "tc", what="side B")
    X = lambda ff, s: cx + ff * ux + s * vx; Y = lambda ff, s: cy + ff * uy + s * vy
    def half(t):
        w = math.sqrt(max(0, 1 - (1 - t / .45) ** 2)) if t < .45 else 1.0
        if t > .9: w *= 1 - .22 * ((t - .9) / .1) ** 2
        return w * hw
    for ff in range(-half_len, half_len + 1):
        w = int(half((half_len - ff) / (2 * half_len)) + .5)
        if w > 0: f.line(X(ff, -w), Y(ff, -w), X(ff, w), Y(ff, w), 0x141C33)
    px, pf = 0.0, float(half_len)
    for i in range(1, 41):
        t = i / 40; x = half(t); ff = half_len - t * 2 * half_len
        f.line(X(pf, px), Y(pf, px), X(ff, x), Y(ff, x), MUTED); f.line(X(pf, -px), Y(pf, -px), X(ff, -x), Y(ff, -x), MUTED); px, pf = x, ff
    f.line(X(pf, -px), Y(pf, -px), X(pf, px), Y(pf, px), MUTED)
    DF = [1, 0, -1, 0]; DS = [0, 1, 0, -1]; df, ds = DF[mount], DS[mount]; a, w = 10, 6
    def box(near, far, c):
        f0, s0 = df * near - ds * w, ds * near - df * w; f1, s1 = df * far + ds * w, ds * far + df * w
        x0, y0 = round(min(X(f0, s0), X(f1, s1))), round(min(Y(f0, s0), Y(f1, s1)))
        x1, y1 = round(max(X(f0, s0), X(f1, s1))), round(max(Y(f0, s0), Y(f1, s1)))
        f.rect(x0, y0, x1 - x0, y1 - y0, c)
    box(-a, a, SURF); box(a - 2, a, ACCENT)
    return X, Y, hw


def bridge(en):
    f = Fb(); status_bar(f, en, lt(en, "Мостик", "Bridge"), 3, 0); X, Y, hw = ship_scheme(f, en)
    heel, roll_now, trim, pitch_now = 1.2, 2.4, -0.6, 0.8
    deg = lambda v: (f"{abs(v):.1f}" if abs(v) < 10 else f"{abs(v):.0f}") + "°"
    f.text(lt(en, "Крен", "Heel") + lt(en, ", ср. ", ", avg ") + deg(heel) + lt(en, " ПБ", " stb"), 4, 18, 14, MUTED, what="heel line")
    h = deg(roll_now); f.text(h, 4, 32, 26, TEXT); f.text(lt(en, "на ПБ", "to stbd"), 10 + mt.width(26, h), 42, 14, MUTED)
    f.text(lt(en, "Дифф.", "Trim") + lt(en, ", ср. ", ", avg ") + deg(trim) + lt(en, " Н", " bow"), 4, 62, 14, MUTED, what="trim line")
    t = deg(pitch_now); f.text(t, 4, 76, 26, TEXT); f.text(lt(en, "на корму", "by stern"), 10 + mt.width(26, t), 86, 14, MUTED)
    f.text(lt(en, "качка ", "roll ") + "8.4" + lt(en, " с ±", " s ±") + deg(5.2), 4, 116, 14, MUTED, what="roll line")
    s = min(max(roll_now * 2, -hw + 4), hw - 4); ff = -min(max(pitch_now * 2, -30), 30)
    f.ring(int(X(ff, s)), int(Y(ff, s)), 4, WARN)
    return f


def sea(en):
    f = Fb(); status_bar(f, en, lt(en, "Мостик", "Bridge"), 3, 1)
    row = lambda y, n, v, c=TEXT: (f.text(n, 4, y, 14, MUTED, what="row name"), f.text(v, 236, y, 14, c, "tr", what="row value"))
    row(20, lt(en, "Бортовая", "Roll"), "8.4" + lt(en, " с  ±", " s  ±") + "5.2°")
    row(37, lt(en, "Килевая", "Pitch"), "6.1" + lt(en, " с  ±", " s  ±") + "1.8°")
    row(54, lt(en, "Верт. ускор.", "Vert. accel."), "0.12 g" + lt(en, "  макс ", "  max ") + "0.38")
    row(71, lt(en, "Удары", "Slams"), "2" + lt(en, " за час", " per hour"), WARN)
    row(88, "GM", "~ 0.85" + lt(en, " м (грубо)", " m (rough)"))
    f.text(lt(en, "Период встречи с волной ~ ", "Wave encounter period ~ ") + "9.2" + lt(en, " с", " s"), 4, 112, 14, DIM, what="encounter")
    return f


def hull(en):
    f = Fb(); status_bar(f, en, lt(en, "Мостик", "Bridge"), 3, 2)
    f.text(lt(en, "Вибрация корпуса", "Hull vibration"), 4, 18, 18, ACCENT, what="hull title")
    y = 44
    for n, hz, v in ((lt(en, "ГД 1×", "ME 1×"), 10.0, "1.2"), (lt(en, "Зажигание ГД", "ME firing"), 30.0, "2.3"), (lt(en, "Лопастная", "Blade rate"), 40.0, "0.9")):
        f.text(n, 4, y, 14, MUTED); f.text(f"{hz:.1f}" + lt(en, " Гц", " Hz"), 130, y, 14, DIM, "tr"); f.text(v + lt(en, " мм/с", " mm/s"), 236, y, 14, TEXT, "tr"); y += 18
    f.text(lt(en, "всего ", "overall ") + "3.1" + lt(en, " мм/с RMS", " mm/s RMS"), 4, 118, 14, MUTED, what="overall")
    return f


VERSION = re.search(r'VIBRO_VERSION\s+"([0-9.]+)"', (MAIN / "config.h").read_text()).group(1)
SCREENS = {"splash": title, "hint": keys, "standby-tip": standby, "vib-main": overview, "tacho-main": tacho,
           "tacho-nomark": lambda en: tacho(en, False), "sound-main": sound, "sound-background": lambda en: sound(en, "bg"),
           "sound-starting": lambda en: sound(en, "start"), "bridge-1": bridge, "bridge-2": sea, "bridge-hull": hull}


# ---------- Magnetometer (texts from main/mag_text.h) ----------
def _mag_texts():
    src = (MAIN / "mag_text.h").read_text()
    return {i: (ru, e) for i, _, ru, e in re.findall(r'X\((\w+),\s*(\d+),\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\)', src)}
MAGT = _mag_texts()


def _mt(en, i, *a):
    t = MAGT[i][1 if en else 0]
    for v in a: t = t.replace("%s", v, 1).replace("%d", v, 1)
    return t.replace("%%", "%")


def _gs(en, v, sign=False):
    s = (f"{v:+.2f}" if sign else f"{v:.2f}") if abs(v) < 10 else (f"{v:+.1f}" if sign else f"{v:.1f}")
    return s if en else s.replace(".", ",")


def _mag_foot(f, en, i): f.text(_mt(en, i), 120, 117, 14, MUTED, "tc", what="mag foot")


def _level(g):
    return min(1, max(0, math.log10(g / .05) / math.log10(8 / .05))) if g > .05 else 0


def _mbar(f, x, y, w, h, v):
    f.rrect(x, y, w, h, 3, SURF)
    for i in range(int(v * w)):
        t = i / (w - 1); f.rect(x + i, y, 1, h, 0x49DB55 if t < .45 else 0xFFB600 if t < .75 else 0xFF2400)


def mag_view(en):
    f = Fb(); status_bar(f, en, lt(en, "Магнитометр", "Magnetometer"), 4, 0)
    f.text(_mt(en, "V_FIELD", _gs(en, 2.14)), 4, 16, 26, TEXT, what="field"); _mbar(f, 4, 48, 232, 9, _level(2.14))
    f.text(_mt(en, "V_AC"), 4, 62, 18, TEXT); f.text(_mt(en, "V_HZ", "50,0" if not en else "50.0"), 236, 62, 18, ACCENT, "tr")
    f.text(_mt(en, "V_XYZ", _gs(en, .10, True), _gs(en, 2.08, True), _gs(en, .02, True)), 4, 86, 14, MUTED, what="xyz")
    _mag_foot(f, en, "HINT_VIEW"); return f


def mag_sol(en, kind="ok"):
    f = Fb(); status_bar(f, en, lt(en, "Магнитометр", "Magnetometer"), 4, 2); ref = _gs(en, 2.10)
    if kind == "ok":
        f.text(_mt(en, "S_OK"), 4, 14, 26, 0x49DB55, what="ok"); f.text(_mt(en, "S_AC", "50"), 4, 42, 18, TEXT)
        f.text(_mt(en, "S_FIELD", _gs(en, 2.14)), 4, 60, 18, TEXT); _mbar(f, 4, 84, 232, 7, _level(2.14))
        f.text(_mt(en, "S_REF_S", ref), 4, 96, 14, MUTED)
    elif kind == "weak":
        f.text(_mt(en, "S_WEAK"), 4, 12, 26, WARN, what="weak"); f.text(_mt(en, "S_FIELD", _gs(en, 1.05)), 4, 38, 18, TEXT)
        f.text(_mt(en, "S_REF", ref), 4, 56, 18, TEXT); f.text(_mt(en, "S_WEAKER", "50"), 4, 74, 18, WARN); f.text(_mt(en, "S_CHECK"), 4, 97, 14, MUTED)
    else:
        f.text(_mt(en, "S_NONE"), 4, 16, 26, BAD, what="none"); f.text(_mt(en, "S_LESS"), 4, 44, 18, TEXT)
        f.text(_mt(en, "S_MAYBE_1"), 4, 68, 14, TEXT); f.text(_mt(en, "S_MAYBE_2"), 4, 84, 14, TEXT); f.text(_mt(en, "S_NOPROOF"), 4, 102, 14, MUTED)
    _mag_foot(f, en, "HINT_SOL"); return f


def mag_rec(en, state="idle"):
    f = Fb(); status_bar(f, en, lt(en, "Магнитометр", "Magnetometer"), 4, 3)
    f.text(_mt(en, "R_TITLE"), 4, 16, 26, BAD if state == "on" else TEXT, what="rec title")
    if state == "on": f.text(_mt(en, "R_ON", "42"), 4, 46, 18, BAD)
    elif state == "done": f.text(_mt(en, "R_DONE", "42"), 4, 46, 18, ACCENT)
    else: f.text(_mt(en, "R_NONE"), 4, 46, 18, MUTED)
    f.text(_mt(en, "R_INFO1", "260"), 4, 68, 14, MUTED); f.text(_mt(en, "R_INFO2"), 4, 83, 14, MUTED)
    if state == "done": f.text(_mt(en, "R_GET"), 4, 100, 14, TEXT)
    _mag_foot(f, en, "HINT_REC_ST" if state == "on" else "HINT_REC"); return f


SCREENS.update({"mag-view": mag_view, "mag-solenoid-yes": mag_sol, "mag-solenoid-weak": lambda en: mag_sol(en, "weak"),
                "mag-solenoid-no": lambda en: mag_sol(en, "none"), "mag-record": mag_rec, "mag-record-running": lambda en: mag_rec(en, "on"),
                "mag-record-done": lambda en: mag_rec(en, "done")})


if __name__ == "__main__":
    for en in (False, True):
        for n, fn in SCREENS.items(): fn(en)
    for p in sorted(set(PROBLEMS)): print("DOES NOT FIT:", p)
    sys.exit(1 if PROBLEMS else 0)
