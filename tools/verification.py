#!/usr/bin/env python3
"""Put the tables printed by test_reference --md into docs/verification.md (bash tests/run.sh --doc)."""
import os
import sys

doc = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "verification.md")
A, B = "<!-- tables -->\n", "<!-- /tables -->"
s = open(doc, encoding="utf-8").read()
i, j = s.index(A) + len(A), s.index(B)
tables = open(sys.argv[1], encoding="utf-8").read()
open(doc, "w", encoding="utf-8").write(s[:i] + tables + "\n" + s[j:])
