#!/usr/bin/env python3
"""Which Russian texts of the web page have no translation in tools/i18n_src.py (en, de, fil)?
Looks at: the static text of main/web/index.html (text nodes and placeholder/title attributes), the strings in T('...') calls,
and the entries of the table that are empty or equal to the Russian key in some language. Exit code 1 if anything is missing.
    python3 tools/check_i18n.py"""
import re, sys
from html.parser import HTMLParser
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import i18n_src
ROOT = Path(__file__).resolve().parent.parent
CYR = re.compile("[А-Яа-яЁё]")
norm = lambda s: re.sub(r"\s+", " ", s).strip()
src = (ROOT / "main/web/index.html").read_text(encoding="utf-8")

class P(HTMLParser):
    def __init__(self):
        super().__init__(convert_charrefs=True); self.keys = set(); self.skip = 0
    def handle_starttag(self, tag, attrs):
        if tag in ("script", "style"): self.skip += 1
        for k, v in attrs:
            if k in ("placeholder", "title") and v and CYR.search(v): self.keys.add(norm(v))
    def handle_endtag(self, tag):
        if tag in ("script", "style"): self.skip -= 1
    def handle_data(self, d):
        if not self.skip and CYR.search(d): self.keys.add(norm(d))
p = P(); p.feed(src)
static = p.keys
calls = set()
for m in re.finditer(r"\bT\(\s*(?:'((?:[^'\\]|\\.)*)'|\"((?:[^\"\\]|\\.)*)\")", src):
    s = m.group(1) or m.group(2)
    if CYR.search(s): calls.add(s.replace("\\'", "'").replace('\\"', '"'))
missing = {}
INTENDED = {"Русский", "Язык / Language"}   # the language picker names itself
for k in sorted(static | calls):
    if k not in i18n_src.TR and k not in INTENDED: missing[k] = "no entry"
# entries mixing inline tags with the text of the page are matched as HTML; those are not reported as missing when the HTML key exists
html_keys = {k for k in i18n_src.TR if "<" in k}
def covered(k):
    return any(norm(re.sub(r"<[^>]+>", "", h)) in k or k in norm(re.sub(r"<[^>]+>", "", h)) for h in html_keys)
missing = {k: v for k, v in missing.items() if not covered(k)}
bad = []
for k, v in i18n_src.TR.items():
    for lang, t in zip(("en", "de", "fil"), v):
        if not t.strip(): bad.append((k, lang, "empty"))
        elif CYR.search(t): bad.append((k, lang, "Cyrillic left: " + t[:60]))
# One Russian word must not stand for two different things: "Сеть" alone was "Mains" in the Wi-Fi settings. Say which network.
AMBIGUOUS = {"Сеть"}
for k in sorted((static | calls | set(i18n_src.TR)) & AMBIGUOUS): bad.append((k, "all", "ambiguous word, say which: «Сеть питания» or «Имя сети»"))
for k in missing: print("MISSING:", k[:150])
for k, lang, why in bad: print(f"BAD {lang}: {k[:60]!r}: {why}")
print(len(static), "static texts,", len(calls), "T() strings,", len(i18n_src.TR), "table entries;", len(missing), "missing,", len(bad), "bad")

# ---- strings the DEVICE sends to the page: error answers (DEVERR) and Russian texts in the state (FW()/trLabel()) ----
dev = []
web = (ROOT / "main/web.cpp").read_text(encoding="utf-8")
sd = (ROOT / "main/sdcard.cpp").read_text(encoding="utf-8")
m = re.search(r"const DEVERR=\{(.*?)\};", src, re.S)
deverr = dict(re.findall(r"'((?:[^'\\]|\\.)*)':'((?:[^'\\]|\\.)*)'", m.group(1))) if m else {}
sent = set(re.findall(r'\bbad\(r, "([^"]+)"\)', web)) | {"busy: another CSV is being sent"}
sent |= set(re.findall(r'err = (?:en \? )?"([a-zA-Z][^"]+)"', sd))                       # SD recording errors, English side
sent |= {"SD: not FAT32 or damaged", "no SD: long recordings off"}                          # sdcard::status_text(true)
sent -= {"bad json or too big"} if "bad json or too big" in deverr else set()
for e in sorted(sent):
    if e not in deverr: dev.append("device error not in DEVERR (page shows it in English): " + e)
for e, ru in deverr.items():
    if ru not in i18n_src.TR: dev.append("DEVERR text has no translation: " + ru)
labels = {k[4:] for k in i18n_src.TR if k.startswith("lbl:")}
lit = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
FWRE = [r"^(.*): работаю на встроенном$", r"^≈ (.+), вал ≈ (\d+) мм или меньше$"]
for f in ("acq.cpp", "acq.h", "safe_boot.cpp", "sensor_bmi270.cpp", "sensor_lis3dsh.cpp", "machine.cpp", "analysis.h"):
    for mm in lit.finditer((ROOT / "main" / f).read_text(encoding="utf-8")):
        t = mm.group(1)
        if not CYR.search(t) or t in i18n_src.TR: continue
        words = re.findall(r"[А-Яа-яЁё]+", t)
        if words and all(w in labels for w in words): continue                              # chart label: every word is lbl:
        if t in (", вал ≈ ", "%.0f мм", " или меньше", ": работаю на встроенном", "LIS3DSH не найден: работаю на встроенном"): continue   # pieces of FW() patterns
        dev.append(f"main/{f}: Russian text sent to the page without translation: {t[:70]}")
for d in dev: print("DEVICE:", d)
print(len(deverr), "device error texts,", len(sent), "checked")
if dev: missing = missing or {"device": 1}
sys.exit(1 if missing or bad else 0)
