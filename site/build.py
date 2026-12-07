#!/usr/bin/env python3
"""Build the GitHub Pages site from one bilingual source.

    python3 site/build.py

site/index.src.html holds both languages: every element that belongs to one
language carries the class "ru" or "en". The script writes

    docs/index.html     Russian page  (https://chemobook.github.io/Vibroscope/)
    docs/en/index.html  English page  (https://chemobook.github.io/Vibroscope/en/)

keeping only that language's elements and filling {{ROOT}} (path to docs/),
so each page is plain static HTML that search engines read without scripts.

The share pictures docs/img/og-ru.png and og-en.png come from site/og.html:
    chrome --headless --screenshot=docs/img/og-ru.png --window-size=1200,630 "file://$PWD/site/og.html?ru"
    chrome --headless --screenshot=docs/img/og-en.png --window-size=1200,630 "file://$PWD/site/og.html?en"
Only the standard library is used.
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
DOCS = os.path.join(HERE, "..", "docs")
VOID = {"img", "meta", "link", "br", "hr", "input", "source"}
TAG = re.compile(r"<(/?)([a-zA-Z][a-zA-Z0-9-]*)([^>]*)>")
CLASS = re.compile(r'\sclass="([^"]*)"')


def keep_lang(html, lang):
    drop = "en" if lang == "ru" else "ru"
    out, pos, skip = [], 0, None  # skip = [tag name, depth]
    for m in TAG.finditer(html):
        closing, name, attrs = m.group(1), m.group(2).lower(), m.group(3)
        if skip:
            if name == skip[0] and name not in VOID:
                skip[1] += -1 if closing else 1
                if skip[1] == 0:
                    skip = None
                    pos = m.end()
            continue
        cm = CLASS.search(attrs) if not closing else None
        classes = cm.group(1).split() if cm else []
        if drop in classes:
            out.append(html[pos:m.start()])
            if name in VOID or attrs.rstrip().endswith("/"):
                pos = m.end()
            else:
                skip = [name, 1]
            continue
        if lang in classes:
            rest = [c for c in classes if c != lang]
            new = (' class="%s"' % " ".join(rest)) if rest else ""
            out.append(html[pos:m.start()])
            out.append("<%s%s>" % (m.group(2), attrs[:cm.start()] + new + attrs[cm.end():]))
            pos = m.end()
    out.append(html[pos:])
    text = "".join(out)
    # a span left with no attributes is only a wrapper: unwrap it
    text = re.sub(r"<span>((?:(?!<span).)*?)</span>", r"\1", text, flags=re.S)
    return text


def main():
    src = open(os.path.join(HERE, "index.src.html"), encoding="utf-8").read()
    for lang, rel, root in (("ru", "index.html", ""), ("en", "en/index.html", "../")):
        page = keep_lang(src, lang).replace("{{ROOT}}", root).replace("{{LANG}}", lang)
        page = re.sub(r"\n\s*\n+", "\n\n", page)
        path = os.path.join(DOCS, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(page)
        print("wrote", os.path.relpath(path, os.path.join(HERE, "..")), len(page), "bytes")


if __name__ == "__main__":
    main()
