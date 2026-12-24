#!/usr/bin/env python3
"""Old names of the functions left in the sources (the table is tools/names.py, main/names.h). Exit code 1 if any."""
import re, subprocess, sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
from names import OLD_TO_NEW
ROOT = Path(__file__).resolve().parent.parent
old = [a for a, _ in OLD_TO_NEW if a not in ("Наклон и качка", "наклон и качка")] + ["Наклон и качка", "наклон и качка", "Наклона и качки", "Замер наклона и качки"]
skip = {"tools/names.py", "tools/check_names.py", "main/web/i18n.js"}
n = 0
for f in subprocess.check_output(["git", "ls-files", "main", "tools", "tests", "CHANGELOG.md", "KNOWN-ISSUES.md", "docs/history.md", "docs/history.ru.md"], cwd=ROOT, text=True).split():
    if f in skip or f.endswith((".png", ".bin", ".woff2", ".ttf", ".vlw")): continue
    try: t = (ROOT / f).read_text(encoding="utf-8")
    except Exception: continue
    for i, line in enumerate(t.splitlines(), 1):
        for o in old:
            if o in line and not ("раньше" in line or "прежн" in line or "formerly" in line or "was called" in line or "заменены" in line or "Renamed" in line or "Переименованы" in line):
                print(f"{f}:{i}: {o}"); n += 1; break
print(n, "old names left")
sys.exit(1 if n else 0)
