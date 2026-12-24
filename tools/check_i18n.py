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
for k in missing: print("MISSING:", k[:150])
for k, lang, why in bad: print(f"BAD {lang}: {k[:60]!r}: {why}")
print(len(static), "static texts,", len(calls), "T() strings,", len(i18n_src.TR), "table entries;", len(missing), "missing,", len(bad), "bad")
sys.exit(1 if missing or bad else 0)
