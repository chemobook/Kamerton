#!/usr/bin/env python3
"""Every tab of the page switches the stick to its own function (main/web/index.html, the click handler of #ftabs).
Fails when a tab has no entry in the table below, when the handler sends another number than the table says, or when the tab
would send a function that main/ui.cpp does not know. The table is the answer to "which tab shows what on the stick"."""
import re, sys
html = open('main/web/index.html', encoding='utf-8').read()
TABS = {   # tab (data-f) -> (name on the page, function number sent to the stick, what the stick shows)
    0: ('Виброметр', 0, 'Vibration meter'), 1: ('Тахометр', 1, 'Tachometer'), 2: ('Шумомер', 2, 'Sound level meter'),
    3: ('Инклинометр', 3, 'Inclinometer (opens from the page only)'), 4: ('Настройки', 4, 'Settings'),
    5: ('Анализ данных', None, 'unchanged: the analysis is on the page only'), 6: ('Сеть Wi-Fi', 5, 'Network (Cardputer only)'),
    7: ('Магнитометр', 6, 'Magnetometer'), 9: ('Карточка устройства', 0, 'Vibration meter (the card measures with it)'), 8: ('Пошаговый замер вибрации', 7, 'Controlled by the browser (the step-by-step test)')}
nav = re.search(r'<nav class="ftabs" id="ftabs">(.*?)</nav>', html, re.S).group(1)
found = {int(n): t for n, t in re.findall(r'<button data-f="(\d+)"[^>]*>(.*?)</button>', nav)}
bad = []
if set(found) != set(TABS): bad.append(f'tabs on the page {sorted(found)} != table {sorted(TABS)}')
for n, (name, f, what) in TABS.items():
    if found.get(n) != name: bad.append(f'tab {n}: "{found.get(n)}" != "{name}"')
h = re.search(r"\$\('ftabs'\)\.onclick=.*?action:'func'.*?\n", html, re.S).group(0)
m = re.search(r"if\(n<=4\|\|(.*?)\)api\('/api/control',\{action:'func',seconds:(.*?)\}", h)
expr = m.group(2)
def send(n):
    e = expr
    for a, b in re.findall(r'n===(\d)\?(\d+):', expr):
        if int(a) == n: return int(b)
    return n
cond = m.group(1)
sends = lambda n: n <= 4 or f'n==={n}' in cond
for n, (name, f, what) in TABS.items():
    if f is None:
        if sends(n): bad.append(f'tab {n} "{name}" must not switch the stick')
    else:
        if not sends(n): bad.append(f'tab {n} "{name}" does not switch the stick')
        elif send(n) != f: bad.append(f'tab {n} "{name}" sends {send(n)}, the table says {f}')
ui = open('main/ui.cpp', encoding='utf-8').read()
nf = int(re.search(r'NFUNCS\s*=\s*(\d+)', ui).group(1)) if re.search(r'NFUNCS\s*=\s*(\d+)', ui) else 8
for n, (name, f, what) in TABS.items():
    if f is not None and f >= nf: bad.append(f'function {f} of tab {n} is not in the stick ({nf} functions)')
print('tab -> the stick')
for n, (name, f, what) in TABS.items(): print(f'  {name:26} -> {what}')
print(f'{len(bad)} problems'); [print('  ' + b) for b in bad]; sys.exit(1 if bad else 0)
