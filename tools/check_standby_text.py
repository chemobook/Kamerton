#!/usr/bin/env python3
"""Проверка экрана ожидания (main/idle_text.h): влезает ли каждая строка в экран стика 240x135.

Меряет шрифтами экрана (main/fonts/font_*.h) на русском и английском.
    python3 tools/check_standby_text.py        # выход 1, если что-то не влезает
"""
import os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'main')
LINE_W = 236          # a tip line
ROW_W = 232           # a row with two labels (4 px margins), with at least 8 px between them


def load_font(size):
    src = open(os.path.join(ROOT, 'fonts', f'font_{size}.h'), encoding='utf-8').read()
    nums = [int(x, 16) if x.lower().startswith('0x') else int(x) for x in re.findall(r'0[xX][0-9a-fA-F]+|\b\d+\b', src.split('{', 1)[1])]
    data = bytes(n & 255 for n in nums)
    count = int.from_bytes(data[0:4], 'big')
    adv, off = {}, 24
    for i in range(count):
        g = data[off:off + 28]
        adv[int.from_bytes(g[0:4], 'big')] = int.from_bytes(g[12:16], 'big')
        off += 28
    return adv


def width(adv, s):
    return sum(adv.get(ord(c), adv.get(ord('?'), 8)) for c in s)


def main():
    txt = open(os.path.join(ROOT, 'idle_text.h'), encoding='utf-8').read()
    cfg = open(os.path.join(ROOT, 'config.h'), encoding='utf-8').read()
    ver = re.findall(r'define\s+VIBRO_VERSION\s+"([^"]+)"', cfg)[-1]   # the last is the release; the first is the test build
    q = r'"((?:[^"\\]|\\.)*)"'
    tips = re.findall(r'X\(' + q + r',\s*' + q + r',\s*' + q + r',\s*' + q + r'\)', txt)
    lab = {k: re.search(r'define\s+IDLE_' + k + r'\s+' + q + r',\s*' + q, txt).groups() for k in ('TITLE', 'SIDE', 'WAKE')}
    f14, f18, f44 = load_font(14), load_font(18), load_font(44)
    bad, widest = 0, {'ru': 0, 'en': 0}

    def check(lang, what, adv, s, lim, size):
        nonlocal bad
        miss = sorted({c for c in s if ord(c) not in adv})
        w = width(adv, s)
        widest[lang] = max(widest[lang], w)
        if w > lim or miss:
            bad += 1
            print(f'{lang} F{size} {w:4} px (max {lim}) {what}: {s}' + (f'  NO GLYPH {miss}' if miss else ''))
        return w

    for i, t in enumerate(tips):
        for lang, lines in (('ru', t[0:2]), ('en', t[2:4])):
            for l in lines: check(lang, f'tip {i + 1}', f14, l, LINE_W, 14)
    for li, lang in enumerate(('ru', 'en')):
        # header: title (F14) + battery percent (F14) share the row
        wt = check(lang, 'title', f14, lab['TITLE'][li], 200, 14)
        wp = width(f14, '100%')
        if wt + wp + 16 > 240: bad += 1; print(f'{lang} title and percent overlap: {wt}+{wp}')
        # bottom rows: version left, wake right; side hint left alone (dots at the right, 84 px)
        wv, ww = width(f14, 'v' + ver), check(lang, 'wake', f14, lab['WAKE'][li], ROW_W, 14)
        widest[lang] = max(widest[lang], wv)
        if wv + ww + 8 > ROW_W: bad += 1; print(f'{lang} version ({wv}) and wake label ({ww}) overlap')
        ws = check(lang, 'side', f14, lab['SIDE'][li], ROW_W, 14)
        if ws + 84 + 8 > ROW_W: bad += 1; print(f'{lang} side hint ({ws}) and the dots overlap')
    wc = width(f44, '88:88')
    if wc > 236: bad += 1; print(f'clock {wc} px')
    print(f'{len(tips)} tips x 2 languages checked; widest line: ru {widest["ru"]} px, en {widest["en"]} px (limit {LINE_W}); clock {wc} px; {bad} problems')
    return 1 if bad else 0

sys.exit(main())
