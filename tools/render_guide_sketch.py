#!/usr/bin/env python3
"""SKETCH of the redesigned «Замер вибрации» (and the tachometer plug) - nothing of this is in the firmware yet.
One picture per language, drawn with the stick's real fonts (tools/measure_text.py), real 240x135 / 135x240 screens at scale 2.
Rules of the new design: after the choice of the machine no status bar (Wi-Fi, battery); one thought per screen; texts in 18 px
where they fit; a picture and a text never touch (rectangles are checked); the button hints stand in one place at the bottom.
    python3 tools/render_guide_sketch.py [outdir]    -> vibration-test-sketch-ru.png, vibration-test-sketch-en.png"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import render_guide_screens as rg
import measure_text as mt
from render_guide_screens import Fb, BG, SURF, TEXT, MUTED, DIM, ACCENT, WARN, BAD, PROBLEMS

GOOD = 0x2ECC40
RX, RW = 114, 122          # the text column right of a picture
M, D, B = 0x9292AA, 0x494955, 0x242455


def tr(en, ru, e): return e if en else ru


def icon(f, draw):
    f.bb = [999, 999, -1, -1]; draw(); f.pics.append(tuple(f.bb)); f.bb = None


def ic_horizontal(f, x, y):
    f.rect(x, y + 18, 28, 24, M)
    for i in range(3): f.rect(x + 3, y + 22 + i * 6, 18, 2, D)
    f.rect(x + 28, y + 26, 8, 8, TEXT)
    f.circle(x + 50, y + 30, 14, M); f.circle(x + 50, y + 30, 8, D)
    f.rect(x, y + 48, 66, 4, B)


def ic_vertical(f, x, y):
    f.rect(x + 18, y, 24, 22, M)
    for i in range(3): f.rect(x + 22, y + 4 + i * 6, 16, 2, D)
    f.rect(x + 26, y + 22, 8, 8, TEXT)
    f.circle(x + 30, y + 42, 12, M); f.circle(x + 30, y + 42, 7, D)
    f.rect(x + 40, y + 38, 22, 8, M)
    f.rect(x + 12, y + 56, 40, 4, B)


def ic_unit(f, x, y):
    f.rrect(x, y + 6, 66, 40, 6, M)
    for i in range(3): f.rect(x + 8, y + 22 + i * 6, 22, 2, D)
    f.circle(x + 50, y + 28, 10, D)
    f.rrect(x + 26, y + 10, 14, 26, 3, ACCENT)
    f.rect(x, y + 48, 66, 4, B)


def ic_stick_down(f, x, y):   # the stick standing on its USB port, the port red
    f.rrect(x, y, 40, 78, 6, ACCENT); f.rrect(x + 4, y + 4, 32, 40, 3, BG)
    f.rect(x + 12, y + 74, 16, 8, BAD)
    # arrow down
    f.rect(x + 56, y + 20, 8, 36, TEXT)
    for i in range(10): f.rect(x + 60 - i, y + 56 + i, 2 * i + 1, 1, TEXT)


def title(f, en, text, tag=None, tagc=ACCENT):
    f.text(text, 4, 2, 18, TEXT, what="title")
    if tag: f.text(tag, 236, 5, 14, tagc, "tr", what="tag")


def foot2(f, en):
    f.text(tr(en, "синяя: дальше, держать: выбор", "blue: next, hold: select"), 120, 101, 14, MUTED, "tc", what="foot1")
    f.text(tr(en, "верхняя: выход", "top: exit"), 120, 117, 14, MUTED, "tc", what="foot2")


def foot_cancel(f, en):
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 120, 117, 14, MUTED, "tc", what="foot cancel")


def foot_exit(f, en):
    f.text(tr(en, "верхняя: выход", "top: exit"), 120, 117, 14, MUTED, "tc", what="foot exit")


def big_opts(f, items, sel, x, y, w=RW, step=23):
    asc, desc = mt.metrics(18)
    for i, t in enumerate(items):
        on = i == sel
        if on: f.rrect(x, y + i * step, w, step - 1, 4, ACCENT)
        f.text(t, x + 6, y + i * step + (step - 1 - (asc + desc)) // 2, 18, BG if on else MUTED, limit=x + w, what="opt " + t)


def grade_box(f, x, y, letter, color):
    f.rrect(x, y, 52, 56, 6, color)
    f.text(letter, x + 26, y + 14, 26, BG, "tc", what="grade")


def screens(en):
    S = []
    def new(name, tall=False):
        f = Fb(135, 240) if tall else Fb(240, 135)
        S.append((name, f)); return f
    HORIZ, VERT, UNIT = tr(en, "Горизонтальный", "Horizontal pump"), tr(en, "Вертикальный", "Vertical pump"), tr(en, "Юнит", "Unit")
    EXP, FULL, BACK = tr(en, "Экспресс", "Express"), tr(en, "Полный", "Full"), tr(en, "Назад", "Back")
    HOW = tr(en, "Как меряем?", "Test mode?")

    # ---- 1. what is measured -------------------------------------------------------------------------------
    for sel, ic in ((0, ic_horizontal), (1, ic_vertical), (2, ic_unit)):
        f = new(["1a Что меряем? (горизонтальный)", "1b Что меряем? (вертикальный)", "1c Что меряем? (юнит)"][sel])
        title(f, en, tr(en, "Что меряем?", "What to test?"))
        big_opts(f, [HORIZ, VERT, UNIT], sel, 4, 28, 158, 23)
        icon(f, lambda: ic(f, 170, 32))
        foot2(f, en)

    # ---- 2. how ----------------------------------------------------------------------------------------------
    for sel, kind, name in ((0, "pump", "2a Как меряем? (экспресс)"), (1, "pump", "2b Как меряем? (полный)"), (0, "vpump", "2c Как меряем? (вертикальный)"), (0, "unit", "2d Как меряем? (юнит)")):
        f = new(name)
        tag = (tr(en, "1 точка, 10 с", "1 point, 10 s") if sel == 0 else tr(en, "4 точки, отчёт", "4 points, report"))
        if kind == "unit": tag = tr(en, "2 замера", "2 readings") if sel == 1 else tr(en, "1 замер, 10 с", "1 reading, 10 s")
        title(f, en, HOW, tag)
        rg.machine(f, kind, 0, 17, 0)
        big_opts(f, [EXP, FULL, BACK], sel, RX, 28)
        foot2(f, en)

    # ---- 3. the point (pump) --------------------------------------------------------------------------------
    NEXT = tr(en, "Другая точка", "Other point")
    MEAS = tr(en, "Мерить", "Measure")
    for kind, pt, ttl, tag, name in (("pump", 0, tr(en, "Мотор A", "Motor A"), tr(en, "у муфты", "at coupling"), "3a Точка: мотор A (горизонтальный)"),
                                     ("pump", 3, tr(en, "Насос B", "Pump B"), tr(en, "дальний конец", "far end"), "3b Точка: насос B (горизонтальный)"),
                                     ("vpump", 1, tr(en, "Мотор B", "Motor B"), tr(en, "дальний конец", "far end"), "3c Точка: мотор B (вертикальный)"),
                                     ("vpump", 2, tr(en, "Насос A", "Pump A"), tr(en, "у муфты", "at coupling"), "3d Точка: насос A (вертикальный)")):
        f = new(name)
        title(f, en, ttl, tag, WARN if "B" in ttl[-1:] else ACCENT)
        rg.machine(f, kind, 0, 17, pt)
        big_opts(f, [MEAS, NEXT, BACK], 0, RX, 28)
        foot2(f, en)

    # ---- 4. the count and the measurement ---------------------------------------------------------------
    for kind, pt, ttl, name in (("pump", 2, tr(en, "Насос A", "Pump A"), "4a Отсчёт (горизонтальный)"), ("vpump", 2, tr(en, "Насос A", "Pump A"), "4b Отсчёт (вертикальный)")):
        f = new(name)
        title(f, en, ttl)
        rg.machine(f, kind, 0, 17, pt)
        f.text("7", 176, 28, 44, ACCENT, "tc", what="count")
        f.text(tr(en, "Уберите руку", "Hands off"), 176, 80, 18, TEXT, "tc", limit=240, what="hands off")
        foot_cancel(f, en)
    f = new("4c Отсчёт: стик сдвинут")
    title(f, en, tr(en, "Насос A", "Pump A"))
    rg.machine(f, "pump", 0, 17, 2)
    f.text("7", 176, 28, 44, ACCENT, "tc", what="count"); f.text(tr(en, "Уберите руку", "Hands off"), 176, 80, 18, TEXT, "tc", what="hands off")
    f.rect(0, 117, 240, 18, BAD); f.text(tr(en, "Стик вдоль вала, как на рисунке", "Stick along the shaft, as shown"), 120, 118, 14, TEXT, "tc", what="hint along")
    f = new("4d Идёт замер")
    f.rect(0, 0, 240, 135, ACCENT)
    f.text(tr(en, "ИДЁТ ЗАМЕР", "MEASURING"), 120, 22, 26, BG, "tc", what="measuring")
    f.text(tr(en, "не трогайте стик", "do not touch the stick"), 120, 58, 18, BG, "tc", what="do not touch")
    f.rect(36, 90, 168, 12, BG); f.rect(38, 92, 94, 8, ACCENT)
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 120, 114, 14, BG, "tc", what="cancel")

    # ---- 5. the result ------------------------------------------------------------------------------------
    f = new("5a Результат (экспресс)")
    title(f, en, tr(en, "Мотор A", "Motor A"), tr(en, "экспресс", "express"))
    grade_box(f, 4, 28, "B", GOOD)
    f.text("3,4", 64, 26, 26, TEXT, what="value"); f.text(tr(en, "мм/с", "mm/s"), 64, 56, 18, MUTED, what="unit")
    f.text(tr(en, "Можно работать", "Fit to run"), 4, 92, 18, GOOD, what="verdict")
    f.text(tr(en, "синяя: дальше", "blue: next"), 120, 117, 14, MUTED, "tc", what="foot")
    f = new("5b Результат: оси")
    title(f, en, tr(en, "Мотор A", "Motor A"), "3,4 " + tr(en, "мм/с", "mm/s"))
    for k, (nm, v) in enumerate(((tr(en, "Вертикально", "Vertical"), "2,1"), (tr(en, "Поперёк вала", "Across shaft"), "3,4"), (tr(en, "Вдоль вала", "Along shaft"), "1,2"))):
        f.text(nm, 4, 28 + k * 22, 18, TEXT, what="axis " + nm)
        f.text(v, 236, 28 + k * 22, 18, ACCENT if v == "3,4" else MUTED, "tr", what="axis v " + v)
    f.text(tr(en, "самая большая: поперёк вала", "the largest: across the shaft"), 4, 98, 14, MUTED, what="axis note")
    f.text(tr(en, "синяя: дальше", "blue: next"), 120, 117, 14, MUTED, "tc", what="foot")
    f = new("5c Что дальше?")
    title(f, en, tr(en, "Что дальше?", "What next?"))
    big_opts(f, [tr(en, "Ещё раз", "Again"), tr(en, "Другая точка", "Other point"), tr(en, "Заново", "Start over")], 0, 4, 28, 232, 23)
    foot2(f, en)

    # ---- 6. the full test, from the phone ------------------------------------------------------------------
    f = new("6a Полный замер: подключитесь")
    title(f, en, tr(en, "Работайте с телефона", "Work from the phone"))
    f.rect(4, 26, 70, 70, TEXT)
    for yy in range(7):
        for xx in range(7):
            if (xx * 3 + yy * 5) % 4 in (0, 1): f.rect(8 + xx * 9, 30 + yy * 9, 7, 7, BG)
    f.text(tr(en, "Сеть", "Network"), 84, 26, 14, MUTED, what="net label")
    f.text("KAMERTON", 84, 42, 18, ACCENT, what="ssid")
    f.text(tr(en, "Пароль", "Password"), 84, 66, 14, MUTED, what="pw label")
    f.text("a1b2c3d4", 84, 82, 18, TEXT, what="password")
    foot_exit(f, en)
    f = new("6b Полный замер: телефон подключён")
    title(f, en, tr(en, "Работайте с телефона", "Work from the phone"))
    f.text(tr(en, "Телефон подключён", "Phone connected"), 120, 40, 18, ACCENT, "tc", what="connected")
    f.text(tr(en, "Шаги и старт замера", "Steps and start"), 120, 66, 18, TEXT, "tc", what="steps1")
    f.text(tr(en, "на телефоне", "are on the phone"), 120, 88, 18, TEXT, "tc", what="steps2")
    foot_exit(f, en)

    # ---- 7. the unit (the stick on the housing, USB port down) -------------------------------------------------
    f = new("7a Юнит: установите стик", tall=True)
    title(f, en, tr(en, "Юнит", "Unit"))
    icon(f, lambda: ic_stick_down(f, 24, 40))
    f.text(tr(en, "Стик USB-портом", "Stick with the USB"), 67, 136, 14, TEXT, "tc", what="unit hint1")
    f.text(tr(en, "вниз", "port down"), 67, 152, 14, TEXT, "tc", what="unit hint2")
    for k, t in enumerate(tr(en, "синяя: мерить|верхняя: выход", "blue: measure|top: exit").split("|")): f.text(t, 67, 200 + 16 * k, 14, MUTED, "tc", what="tall foot")
    f = new("7b Юнит: отсчёт, вертикально", tall=True)
    title(f, en, tr(en, "Юнит", "Unit"))
    f.text(tr(en, "стик стоит", "stick upright"), 67, 30, 14, ACCENT, "tc", what="orient")
    f.text("7", 67, 62, 44, ACCENT, "tc", what="count"); f.text(tr(en, "Уберите руку", "Hands off"), 67, 118, 18, TEXT, "tc", what="hands off")
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 67, 216, 14, MUTED, "tc", what="cancel")
    f = new("7c Юнит: идёт замер", tall=True)
    f.rect(0, 0, 135, 240, ACCENT)
    f.text(tr(en, "ИДЁТ", "MEASU-"), 67, 60, 26, BG, "tc", what="m1"); f.text(tr(en, "ЗАМЕР", "RING"), 67, 92, 26, BG, "tc", what="m2")
    f.text(tr(en, "не трогайте", "do not touch"), 67, 140, 18, BG, "tc", what="nt")
    f.text(tr(en, "синяя: отмена", "blue: cancel"), 67, 216, 14, BG, "tc", what="cancel")
    f = new("7d Юнит: результат", tall=True)
    title(f, en, tr(en, "Юнит", "Unit"))
    grade_box(f, 41, 30, "A", GOOD)
    f.text("2,6", 67, 94, 26, TEXT, "tc", what="value"); f.text(tr(en, "мм/с", "mm/s"), 67, 124, 18, MUTED, "tc", what="unit")
    f.text(tr(en, "Можно", "Fit to"), 67, 150, 18, GOOD, "tc", what="v1"); f.text(tr(en, "работать", "run"), 67, 172, 18, GOOD, "tc", what="v2")
    f.text(tr(en, "синяя: дальше", "blue: next"), 67, 216, 14, MUTED, "tc", what="foot")
    f = new("7e Юнит (полный): второй замер")
    title(f, en, tr(en, "Юнит", "Unit"), tr(en, "замер 2 из 2", "reading 2 of 2"))
    f.text(tr(en, "Положите стик", "Lay the stick"), 120, 30, 18, TEXT, "tc", what="lay1")
    f.text(tr(en, "на бок: USB-порт", "on its side: USB"), 120, 52, 18, TEXT, "tc", what="lay2")
    f.text(tr(en, "к мотору", "port to the motor"), 120, 74, 18, TEXT, "tc", what="lay3")
    f.text(tr(en, "синяя: мерить", "blue: measure"), 120, 101, 14, MUTED, "tc", what="foot1"); foot_exit(f, en)

    # ---- 8. the tachometer with the magnetometer plugged in ---------------------------------------------------------
    f = new("8 Оборотомер: магнитометр подключён")
    title(f, en, tr(en, "Оборотомер", "Tachometer"))
    f.text(tr(en, "Отключите", "Unplug the"), 120, 28, 18, WARN, "tc", what="plug1")
    f.text(tr(en, "магнитометр:", "magnetometer:"), 120, 50, 18, WARN, "tc", what="plug2")
    f.text(tr(en, "он закрывает", "it blocks the"), 120, 72, 18, TEXT, "tc", what="plug3")
    f.text(tr(en, "ИК-порт", "IR port"), 120, 94, 18, TEXT, "tc", what="plug4")
    f.text(tr(en, "верхняя: другая функция", "top: another function"), 120, 117, 14, MUTED, "tc", what="foot")
    rg.check_overlaps(S)
    for name, f in S:   # text over text
        for i, a in enumerate(f.trects):
            for b in f.trects[i + 1:]:
                if a[0] <= b[2] and b[0] <= a[2] and a[1] <= b[3] and b[1] <= a[3] and not (a[4] == "title" and b[4] == "tag"):
                    PROBLEMS.append(f"{name}: text {a[4]!r} overlaps text {b[4]!r}")
    return S


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent / "docs" / "concept"
    bad = 0
    for en in (False, True):
        del PROBLEMS[:]
        S = screens(en)
        SC, cols = 2, 4
        cw, ch = 240 * SC + 12, 240 * SC + 12 + 34
        rows = (len(S) + cols - 1) // cols
        W, H = cols * cw + 12, 40 + rows * ch
        page = Fb(W, H); page.rect(0, 0, W, H, 0x20242C)
        page.text("Эскиз «Замер вибрации» (" + ("en" if en else "ru") + "): настоящие шрифты и размеры стика, без строки Wi-Fi/батареи", 12, 12, 14, TEXT, limit=W)
        for k, (name, f) in enumerate(S):
            cx, cy = 12 + (k % cols) * cw, 40 + (k // cols) * ch
            page.text(name, cx, cy, 14, MUTED, limit=cx + cw, what="label")
            for y in range(f.h):
                for x in range(f.w): page.rect(cx + x * SC, cy + 22 + y * SC, SC, SC, f.px[y * f.w + x])
            page.rect(cx - 1, cy + 21, 1, f.h * SC + 2, 0x44505E)
        p = out / f"vibration-test-sketch-{'en' if en else 'ru'}.png"
        rg.png(str(p), W, H, [page.px[y * W:(y + 1) * W] for y in range(H)])
        print("written", p, "screens:", len(S))
        for q in sorted(set(PROBLEMS)): print("DOES NOT FIT:", ("en " if en else "ru "), q); bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
