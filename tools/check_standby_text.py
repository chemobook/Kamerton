#!/usr/bin/env python3
"""Проверка экрана ожидания (main/idle_text.h): влезают ли советы и подписи в экран стика 240x135.

Меряет шрифтами экрана (main/fonts/font_*.h, VLW) на русском и английском. Совет разбивается на строки
по словам так же, как в main/ui.cpp (page_standby): строка не шире 232 px, строк не больше 4.
    python3 tools/check_standby_text.py        # выход 1, если что-то не влезает
"""
import os, re, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'main')
LINE_W = 232          # a tip line
MAX_LINES = 4
SCREEN_W = 240


def load_font(size):
    src = open(os.path.join(ROOT, 'fonts', f'font_{size}.h'), encoding='utf-8').read()
    nums = [int(x, 16) if x.lower().startswith('0x') else int(x) for x in re.findall(r'0[xX][0-9a-fA-F]+|\b\d+\b', src.split('{', 1)[1])]
    data = bytes(n & 255 for n in nums)
    count = int.from_bytes(data[0:4], 'big')
    asc, desc = int.from_bytes(data[16:20], 'big'), int.from_bytes(data[20:24], 'big')
    adv, off = {}, 24
    for i in range(count):
        g = data[off:off + 28]
        adv[int.from_bytes(g[0:4], 'big')] = int.from_bytes(g[12:16], 'big')
        off += 28
    adv['h'] = asc + desc   # line box height (the screen uses height - 3 as the line step)
    return adv


def width(adv, s):
    return sum(adv.get(ord(c), adv.get(ord('?'), 8)) for c in s)


def pitch(adv):
    return adv['h'] - 3


def wrap(adv, text, lim):
    """Greedy, word by word (the same as page_standby). A word wider than the line stays alone on it."""
    lines, cur = [], ''
    for w in text.split(' '):
        t = w if not cur else cur + ' ' + w
        if cur and width(adv, t) > lim:
            lines.append(cur)
            cur = w
        else:
            cur = t
    if cur: lines.append(cur)
    return lines


def main():
    txt = open(os.path.join(ROOT, 'idle_text.h'), encoding='utf-8').read().replace('\\\n', ' ')
    cfg = open(os.path.join(ROOT, 'config.h'), encoding='utf-8').read()
    ver = re.findall(r'define\s+VIBRO_VERSION\s+"([^"]+)"', cfg)[0]   # the first is the release; the others are the test and the candidate builds
    q = r'"((?:[^"\\]|\\.)*)"'
    tips = re.findall(r'X\(\s*' + q + r'\s*,\s*' + q + r'\s*\)', txt)
    lab = {k: re.search(r'define\s+IDLE_' + k + r'\s+' + q + r',\s*' + q, txt).groups() for k in ('TITLE', 'WAKE')}
    f14, f18, f26, f44 = load_font(14), load_font(18), load_font(26), load_font(44)
    AREA_H = 118 - 24     # the tip without the time: between the header and the bottom row
    used = {'ru': {}, 'en': {}}
    tightest = 999
    bad, widest = 0, {'ru': 0, 'en': 0}
    most = {'ru': 0, 'en': 0}

    def fail(msg):
        nonlocal bad
        bad += 1
        print(msg)

    if len(tips) != 30: fail(f'{len(tips)} tips, 30 expected (30 x 20 s = 10 minutes)')
    for i, t in enumerate(tips):
        for li, lang in enumerate(('ru', 'en')):
            miss = sorted({c for c in t[li] if ord(c) not in f14})
            if miss: fail(f'tip {i + 1} {lang}: NO GLYPH {miss}')
            lines = wrap(f14, t[li], LINE_W)
            most[lang] = max(most[lang], len(lines))
            for l in lines:
                w = width(f14, l)
                widest[lang] = max(widest[lang], w)
                if w > LINE_W: fail(f'tip {i + 1} {lang}: word too wide ({w} px): {l}')
            if len(lines) > MAX_LINES: fail(f'tip {i + 1} {lang}: {len(lines)} lines (max {MAX_LINES}): {t[li]}')
            if len(lines) * pitch(f14) > 118 - 56: fail(f'tip {i + 1} {lang}: {len(lines)} lines of F14 do not fit under the time')
            # without the time: the biggest font that fits (the same choice as page_standby)
            chosen, cl = 14, lines
            for size, f in ((26, f26), (18, f18)):
                ls = wrap(f, t[li], LINE_W)
                if all(width(f, l) <= LINE_W for l in ls) and len(ls) * pitch(f) <= AREA_H:
                    chosen, cl = size, ls
                    break
            fo = {14: f14, 18: f18, 26: f26}[chosen]
            miss2 = sorted({c for c in t[li] if ord(c) not in fo})
            if miss2: fail(f'tip {i + 1} {lang}: F{chosen} has no glyph {miss2}')
            used[lang][chosen] = used[lang].get(chosen, 0) + 1
            for l in cl: tightest = min(tightest, LINE_W - width(fo, l))
    for li, lang in enumerate(('ru', 'en')):
        title, wake = lab['TITLE'][li], lab['WAKE'][li]
        miss = sorted({c for c in title + wake if ord(c) not in f14})
        if miss: fail(f'{lang} labels: NO GLYPH {miss}')
        wt, wp, wv, ww = width(f14, title), width(f14, '100%'), width(f14, 'v' + ver), width(f14, wake)
        if 8 + wt + 8 + wp + 8 > SCREEN_W: fail(f'{lang}: title ({wt}) and percent ({wp}) overlap')
        if 4 + wv + 8 + ww + 4 > SCREEN_W: fail(f'{lang}: version ({wv}) and the wake label ({ww}) overlap or leave the screen')
    wc26, wc44 = width(f26, '88:88'), width(f44, '88:88')
    if pitch(f44) and f44['h'] > 118 - 24: fail(f'clock F44 height {f44["h"]} px does not fit between the header and the bottom row')
    if wc44 > 232: fail(f'clock F44 {wc44} px')
    print(f'{len(tips)} tips x 2 languages checked; widest line: ru {widest["ru"]} px, en {widest["en"]} px (limit {LINE_W}); '
          f'most lines: ru {most["ru"]}, en {most["en"]} (limit {MAX_LINES}); clock F26 {wc26} px, F44 {wc44} px')
    print(f'without the time, tips by font: ru {dict(sorted(used["ru"].items()))}, en {dict(sorted(used["en"].items()))}; smallest spare width {tightest} px; {bad} problems')
    return 1 if bad else 0

sys.exit(main())
