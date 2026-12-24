#!/usr/bin/env python3
"""Проверка надписей экранов «Магнитометр» (main/mag_text.h): помещается ли каждая строка в экран стика.

Меряет шрифтами экрана (main/fonts/font_14/18/26.h) на русском и английском, подставляя самые широкие
числа вместо %s и %d. Экран 240 px, поля по 4 px, всплывающая подсказка — 200 px минус поля.
    python3 tools/check_mag_text.py        # выход 1, если что-то не влезает
"""
import os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'main')
MAXW = {14: 232, 18: 232, 26: 232}
TOAST_W = 188


def load_font(size):
    src = open(os.path.join(ROOT, 'fonts', f'font_{size}.h'), encoding='utf-8').read()
    nums = [int(x, 16) if x.lower().startswith('0x') else int(x) for x in re.findall(r'0[xX][0-9a-fA-F]+|\b\d+\b', src.split('{', 1)[1])]
    data = bytes(n & 255 for n in nums)
    count = int.from_bytes(data[0:4], 'big')
    # VLW: header 24 bytes (6 x int32 big endian), then count x 28 bytes of glyph info, then bitmaps
    adv = {}
    off = 24
    for i in range(count):
        g = data[off:off + 28]
        code = int.from_bytes(g[0:4], 'big')
        adv[code] = int.from_bytes(g[12:16], 'big')
        off += 28
    return adv


def width(adv, s):
    return sum(adv.get(ord(c), adv.get(ord('?'), 8)) for c in s)


def main():
    txt = open(os.path.join(ROOT, 'mag_text.h'), encoding='utf-8').read()
    rows = re.findall(r'X\((\w+),\s*(\d+),\s*"((?:[^"\\]|\\.)*)",\s*"((?:[^"\\]|\\.)*)"\)', txt)
    fonts = {s: load_font(s) for s in (14, 18, 26)}
    bad = 0
    for ident, size, ru, en in rows:
        size = int(size)
        for lang, s, num in (('ru', ru, '-88,88'), ('en', en, '-88.88')):
            t = s.replace('%%', '%').replace('%s', num).replace('%d', '100')
            missing = sorted({c for c in t if ord(c) not in fonts[size]})
            w = width(fonts[size], t)
            lim = TOAST_W if ident.startswith('TOAST') else MAXW[size]
            flag = ''
            if w > lim: flag = f'  TOO WIDE (> {lim})'
            if missing: flag += f'  NO GLYPH {missing}'
            if flag:
                bad += 1
                print(f'{ident:12} {lang} F{size} {w:4} px  {t}{flag}')
    print(f'{len(rows)} strings x 2 languages checked, {bad} problems')
    return 1 if bad else 0

sys.exit(main())
