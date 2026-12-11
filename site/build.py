#!/usr/bin/env python3
"""Build the GitHub Pages site from one bilingual source.

    python3 site/build.py

site/index.src.html holds both languages: every element that belongs to one
language carries the class "ru" or "en". The script writes

    docs/index.html     Russian page  (https://chemobook.github.io/Kamerton/)
    docs/en/index.html  English page  (https://chemobook.github.io/Kamerton/en/)

(and accuracy.html of both, from site/accuracy.src.html, which takes its style and logo from index.src.html),
keeping only that language's elements and filling {{ROOT}} (path to docs/),
so each page is plain static HTML that search engines read without scripts.

The share pictures docs/img/og-ru.png and og-en.png come from site/og.html:
    chrome --headless --screenshot=docs/img/og-ru.png --window-size=1200,630 "file://$PWD/site/og.html?ru"
    chrome --headless --screenshot=docs/img/og-en.png --window-size=1200,630 "file://$PWD/site/og.html?en"
Devices: site/devices.json lists them; the install block, the installer manifests and ota.json are made from it.
To add a device, add an entry there (and its drawing <symbol> to index.src.html).
The version on the pages is that of docs/firmware/ota.json. For a new release, after building the firmware:

    python3 site/build.py --firmware    # copies the images to docs/firmware and writes ota.json, manifests, SHA256.txt
    python3 site/build.py --firmware --beta    # a beta (PROJECT_VER like "0.4.0-beta.1"): into docs/firmware/beta

Stable is what everybody is offered. A beta goes into docs/firmware/beta and is offered only to those who ticked
"beta versions" in the settings of the device page; on the site it sits in a closed block. On GitHub publish it with
`gh release create v0.4.0-beta.1 --prerelease`, so that "Latest" stays the stable one. The next stable release of the
same or a higher version removes docs/firmware/beta.

Only the standard library is used.
"""
import hashlib
import json
import os
import re
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.join(HERE, "..")
DOCS = os.path.join(REPO, "docs")
FW = os.path.join(DOCS, "firmware")
DEVICES = json.load(open(os.path.join(HERE, "devices.json"), encoding="utf-8"))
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


def version(fw=FW):
    return json.load(open(os.path.join(fw, "ota.json")))["version"]


def base(ver):
    return [int(x) for x in ver.split("-")[0].split(".")]


def beta_block():
    """The install buttons of the beta; nothing if there is none."""
    fw = os.path.join(FW, "beta")
    if not os.path.exists(os.path.join(fw, "ota.json")):
        return ""
    ver = version(fw)
    btn = "".join(f'<esp-web-install-button manifest="{{{{ROOT}}}}firmware/beta/{d["manifest"]}"><button slot="activate" class="btn">{d["name"]} · {ver}</button></esp-web-install-button>\n'
                  for d in DEVICES)
    return f"""  <details class="sp" id="beta"><summary><span><span class="ru">Бета-версия {ver}</span><span class="en">Beta version {ver}</span><span class="small"><span class="ru">для тех, кто помогает проверять</span><span class="en">for those who help testing</span></span></span></summary><div class="db">
  <p class="ru">Новое раньше других, но возможны ошибки. По Wi-Fi: на странице прибора «Настройки» → «Прошивка» отметьте «Предлагать бета-версии». Кабелем — кнопкой ниже.</p>
  <p class="en">New things earlier, but with possible errors. Over Wi-Fi: on the device page, Settings → Firmware, tick “Offer beta versions”. By cable, use a button below.</p>
  {btn}  </div></details>"""


def install_block():
    """The choice of the device: radio buttons and CSS only, so it works without scripts."""
    css, radio, labels, panels = [], [], [], []
    for i, d in enumerate(DEVICES):
        k = "pick-" + d["id"]
        radio.append(f'<input type="radio" name="pick" id="{k}"{" checked" if i == 0 else ""}>')
        css.append(f"#{k}:checked~.picks label[for={k}]{{border-color:var(--brass)}}"
                   f"#{k}:focus-visible~.picks label[for={k}]{{outline:2px solid var(--acc);outline-offset:2px}}"
                   f"#{k}:checked~.panel.{k}{{display:flex}}")
        labels.append(f'<label for="{k}"><svg viewBox="{d["box"]}" aria-hidden="true"><use href="#{d["icon"]}"/></svg>{d["name"]}</label>')
        panels.append(f"""  <div class="panel {k}">
    <esp-web-install-button manifest="{{{{ROOT}}}}firmware/{d["manifest"]}">
      <button slot="activate" class="btn"><span class="ru">Установить на {d["name"]} · </span><span class="en">Install on the {d["name"]} · </span><span data-ver>{{{{VERSION}}}}</span></button>
      <span slot="unsupported"><span class="ru">Этот браузер не умеет прошивать приборы. Откройте страницу в Chrome или Edge на компьютере.</span><span class="en">This browser cannot flash devices. Open this page in Chrome or Edge on a computer.</span></span>
      <span slot="not-allowed"><span class="ru">Прошивка работает только со страницы по https.</span><span class="en">Flashing works only from an https page.</span></span>
    </esp-web-install-button>
    <span class="meta"><span class="ru">{d["ru"]} {d["more_ru"]}</span><span class="en">{d["en"]} {d["more_en"]}</span></span>
  </div>""")
    return ("  <style>" + "".join(css) + '</style>\n  <div class="pick">' + "".join(radio) + '\n  <div class="picks">'
            + "".join(labels) + '</div>\n  <p class="pickh"><span class="ru">2. Подключите его кабелем и нажмите «Установить»</span>'
            + '<span class="en">2. Connect it by cable and press Install</span></p>\n' + "\n".join(panels) + "\n  </div>")


def firmware(beta):
    ver = re.search(r'define\s+VIBRO_VERSION\s+"([^"]+)"', open(os.path.join(REPO, "main", "config.h")).read()).group(1)
    assert beta == ("-beta." in ver), f"version {ver}: a beta is called x.y.z-beta.n, a stable one x.y.z"
    out = os.path.join(FW, "beta") if beta else FW
    os.makedirs(out, exist_ok=True)
    ota = {"version": ver, "files": {}}
    for d in DEVICES:
        b = os.path.join(REPO, d["build"])
        for src, dst in (("kamerton.bin", d["app"]), ("bootloader/bootloader.bin", d["bootloader"]),
                         ("partition_table/partition-table.bin", "partition-table.bin"),
                         ("ota_data_initial.bin", "ota_data_initial.bin")):   # the last two are the same for all
            shutil.copyfile(os.path.join(b, src), os.path.join(out, dst))
        app = os.path.join(out, d["app"])
        data = open(app, "rb").read()
        assert ver.encode() in data, f"{d['app']} is not version {ver}: build it first"
        assert f"KMTN-BOARD={d['model']};".encode() in data, f"{d['app']} is not for {d['model']}"
        ota["files"][d["model"]] = {"file": d["app"], "size": len(data)}
        man = {"name": "Kamerton " + d["name"], "version": ver, "new_install_prompt_erase": True, "builds": [
            {"chipFamily": "ESP32-S3", "parts": [
                {"path": d["bootloader"], "offset": 0}, {"path": "partition-table.bin", "offset": 0x8000},
                {"path": "ota_data_initial.bin", "offset": 0xd000}, {"path": d["app"], "offset": 0x20000}]}]}
        json.dump(man, open(os.path.join(out, d["manifest"]), "w"), indent=2)
    json.dump(ota, open(os.path.join(out, "ota.json"), "w"), indent=1)
    with open(os.path.join(out, "SHA256.txt"), "w") as f:
        for n in sorted(x for x in os.listdir(out) if x.endswith(".bin")):
            f.write(hashlib.sha256(open(os.path.join(out, n), "rb").read()).hexdigest() + "  " + n + "\n")
    print("firmware", ver)
    old = os.path.join(FW, "beta")
    if not beta and os.path.exists(os.path.join(old, "ota.json")) and base(version(old)) <= base(ver):
        shutil.rmtree(old)
        print("the beta is older than this: docs/firmware/beta removed")


def main():
    if "--firmware" in sys.argv:
        firmware("--beta" in sys.argv)
    src = open(os.path.join(HERE, "index.src.html"), encoding="utf-8").read()
    src = src.replace("{{BETA}}", beta_block()).replace("{{DEVICES}}", install_block()).replace("{{VERSION}}", version())
    acc = open(os.path.join(HERE, "accuracy.src.html"), encoding="utf-8").read()
    acc = acc.replace("{{STYLE}}", re.search(r"<style>.*?</style>", src, re.S).group(0))
    acc = acc.replace("{{LOGO}}", '<svg width="0" height="0" style="position:absolute" aria-hidden="true">'
                      + re.search(r'<symbol id="logo".*?</symbol>', src, re.S).group(0) + "</svg>")
    for text, lang, rel, root in ((src, "ru", "index.html", ""), (src, "en", "en/index.html", "../"),
                                  (acc, "ru", "accuracy.html", ""), (acc, "en", "en/accuracy.html", "../")):
        page = keep_lang(text, lang).replace("{{ROOT}}", root).replace("{{LANG}}", lang)
        page = re.sub(r"\n\s*\n+", "\n\n", page)
        path = os.path.join(DOCS, rel)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w", encoding="utf-8") as f:
            f.write(page)
        print("wrote", os.path.relpath(path, os.path.join(HERE, "..")), len(page), "bytes")


if __name__ == "__main__":
    main()
