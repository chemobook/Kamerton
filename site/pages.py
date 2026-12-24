"""Function pages of the site (one short page for each function) and the blocks of the home page made from the same list.

build.py calls home_blocks() for the placeholders {{FUNCTIONS}}, {{PRINCIPLES}} and {{MATRIX}} of index.src.html and
build_pages() for docs/<function>/index.html and docs/en/<function>/index.html. The list of functions is pages/functions.json;
the texts are pages/content.py. A new sensor is one entry in the list and one entry in the texts.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "pages"))
import content  # noqa: E402

FUNCS = json.load(open(os.path.join(HERE, "pages", "functions.json"), encoding="utf-8"))
DEVICES = [("stick", "M5StickS3"), ("cardputer", "Cardputer ADV")]
SITE = "https://chemobook.github.io/Kamerton/"
T = {
    "ru": {"home": "Главная", "func": "Функции", "install": "Установка", "avail": "Доступно на", "also": "Другие функции", "open": "Открыть",
           "brand": "Камертон", "foot": "<b>Камертон</b> · открытые инструменты для диагностики механизмов.", "src": "Исходники на", "lic": "лицензия MIT",
           "pick_en": "This page in English →", "tail": "Камертон"},
    "en": {"home": "Home", "func": "Functions", "install": "Install", "avail": "Available on", "also": "Other functions", "open": "Open",
           "brand": "Kamerton", "foot": "<b>Kamerton</b> · open tools for diagnosing machines.", "src": "Source code on", "lic": "MIT license",
           "pick_ru": "Эта страница по-русски →", "tail": "Kamerton"},
}


def icon(f):
    return f'<svg viewBox="0 0 64 64" aria-hidden="true"><path d="{f["icon"]}"/></svg>'


def chips(f, lang, light=False):
    out = []
    for did, name in DEVICES:
        out.append(f'<span class="chip on">✓ {name}</span>' if did in f["devices"] else f'<span class="chip off">{name}</span>')
    return f'<div class="chips{" light" if light else ""}">' + "".join(out) + "</div>"


def both(ru, en):
    return f'<span class="ru">{ru}</span><span class="en">{en}</span>'


# ---------------------------------------------------------------- blocks of the home page (they go through keep_lang there)
def home_blocks():
    cards = []
    for f in FUNCS:
        cards.append(f'<a class="fcard" href="{f["slug"]}/"><span class="ic">{icon(f)}</span><h3>{both(f["ru"]["name"], f["en"]["name"])}</h3>'
                     f'<p>{both(f["ru"]["line"], f["en"]["line"])}</p>' + chips(f, "ru", True)
                     + f'<span class="go">{both("Открыть", "Open")} →</span></a>')
    functions = ('<section id="functions"><div class="wrap"><h2>' + both("Что умеет Камертон", "What Kamerton does") + '</h2>'
                 '<p class="sub">' + both("Каждая функция описана на отдельной странице: как пользоваться, главные параметры, на каких приборах работает, документация и код. Новые датчики добавятся в этот же список.",
                                           "Each function has its own page: how to use it, the main parameters, which devices it works on, the documentation and the code. New sensors will be added to this same list.")
                 + '</p><div class="fgrid">' + "".join(cards) + '</div></div></section>')
    rows = []
    for f in FUNCS:
        cells = "".join('<td class="y">✓</td>' if d in f["devices"] else '<td class="n">—</td>' for d, _ in DEVICES)
        rows.append(f'<tr><th scope="row"><a href="{f["slug"]}/">{both(f["ru"]["name"], f["en"]["name"])}</a></th>{cells}</tr>')
    extra = [("Сеть: Wi-Fi вокруг, устройства, подсети", "Network: Wi-Fi around, devices, subnets", "n", "y"),
             ("Слежение за связью, журнал на microSD", "Link watch, log on microSD", "n", "y"),
             ("Wi-Fi KAMERTON и страница на телефоне", "KAMERTON Wi-Fi and the phone page", "y", "y")]
    for ru, en, a, b in extra:
        rows.append(f'<tr><th scope="row">{both(ru, en)}</th><td class="{a}">{"✓" if a == "y" else "—"}</td><td class="{b}">{"✓" if b == "y" else "—"}</td></tr>')
    rows.append(f'<tr><th scope="row">{both("Управление", "Controls")}</th><td>{both("две кнопки", "two buttons")}</td><td>{both("клавиатура", "keyboard")}</td></tr>')
    matrix = ('<div class="cmpw"><table class="cmp"><thead><tr><th scope="col">' + both("Что умеет", "What it does") + '</th><th scope="col">M5StickS3</th><th scope="col">Cardputer ADV</th></tr></thead><tbody>'
              + "".join(rows) + "</tbody></table></div>")
    pr = [("Простой и быстрый стик", "Simple, quick stick", "Два-три нажатия, и результат на экране. Подсказка внизу экрана всегда говорит, что делают кнопки.", "Two or three presses and the result is on the screen. The caption at the bottom always says what the buttons do."),
          ("Сложное в браузере телефона", "The complex part in the phone browser", "Паспорт агрегата, графики, настройки, отчёты: на большом экране телефона, а не на стике.", "The machine’s passport, graphs, settings, reports: on the big phone screen, not on the stick."),
          ("Без интернета и регистрации", "No internet, no sign-up", "Прибор сам поднимает Wi-Fi KAMERTON. Ни аккаунта, ни облака, ни чужого Wi-Fi не нужно.", "The device raises its own KAMERTON Wi-Fi. No account, no cloud, no other Wi-Fi needed."),
          ("Данные у вас", "Your data stays with you", "Замеры хранятся на телефоне и в файлах, которые вы сами сохраняете, и уходят дальше, только если вы сами их отправите. Исходный код открыт, лицензия MIT.", "Readings are kept on your phone and in files you save yourself, and go anywhere else only if you send them. The source code is open, MIT license."),
          ("Бережёт батарею и стик", "Spares the battery and the stick", "Через 5 минут без нажатий экран тускнеет и показывает часы и советы, датчики стоят, Wi-Fi работает. Через 10 минут от батареи стик выключается, а на USB гаснут экран и радио. «Инклинометр» в ожидание не уходит.", "After 5 minutes without a press the screen dims and shows the clock and tips; the sensors stop and Wi-Fi stays on. After 10 minutes on battery the stick switches off, and on USB the screen and the radio go dark. Inclinometer never goes idle."),
          ("Бесплатно", "Free", "Для всех, кто чинит механизмы, без подписок. Помочь можно сообщением об ошибке или своим замером.", "For anyone who fixes machines, no subscriptions. You can help with a bug report or your own reading.")]
    cols = "".join(f'<div><h3>{both(a, b)}</h3><p>{both(c, d)}</p></div>' for a, b, c, d in pr)
    principles = ('<section class="alt" id="how"><div class="wrap"><h2>' + both("Как устроен Камертон", "How Kamerton is built") + '</h2><div class="cols six">' + cols + '</div>'
                  '<p class="small" style="margin-top:20px">' + both("Карточка агрегата (файл у вас) и разбор своим ИИ: вкладка «Анализ данных» на странице прибора. Ручной замер: долгое нажатие синей кнопки на стике.", "A card for each machine (a file you keep) and analysis with your own AI: the “Data analysis” tab of the device page. Manual measurement: hold the blue button on the stick.") + '</p></div></section>')
    return {"FUNCTIONS": functions, "PRINCIPLES": principles, "MATRIX": matrix}


# ---------------------------------------------------------------- function pages
EXTRA_CSS = """
/* function pages */
.crumbs{font-size:13.5px;color:var(--on-navy-mut);margin:0 0 14px}.crumbs a{color:var(--on-navy-mut)}.crumbs a:hover{color:#fff}
.fhero{padding:34px 0 32px}
.fhero .wrap{display:grid;grid-template-columns:1fr auto;gap:40px;align-items:center}
.ficon{width:132px;height:132px;border-radius:50%;background:radial-gradient(circle at 50% 40%,#133A60,#0A2038);border:3px solid var(--brass);display:grid;place-items:center;box-shadow:0 0 0 8px rgba(201,162,75,.12)}
.ficon svg{width:70px;height:70px;fill:none;stroke:#fff;stroke-width:3;stroke-linecap:round;stroke-linejoin:round}
.heroshot{width:380px;max-width:100%}.heroshot img{display:block;width:100%;border-radius:10px;border:8px solid #18222E;box-shadow:0 20px 40px rgba(0,0,0,.45)}
.chips{display:flex;gap:8px;flex-wrap:wrap;margin:0 0 6px}
.chip{display:inline-flex;align-items:center;gap:6px;font-size:13.5px;font-weight:600;padding:4px 12px;border-radius:999px;border:1px solid rgba(255,255,255,.28);color:var(--on-navy)}
.chip.on{background:rgba(201,162,75,.18);border-color:var(--brass);color:#fff}.chip.off{opacity:.55;text-decoration:line-through}
.chips.light .chip{color:var(--text);border-color:var(--line)}.chips.light .chip.on{background:var(--acc-soft);border-color:var(--acc);color:var(--acc)}
.fgrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(300px,1fr));gap:20px}
.fcard{display:flex;flex-direction:column;gap:8px;border:1px solid var(--line);border-top:3px solid var(--brass);border-radius:var(--r);padding:20px 22px;background:var(--bg);color:var(--text)}
a.fcard:hover{text-decoration:none;border-color:var(--acc);border-top-color:var(--brass);box-shadow:0 6px 22px rgba(14,42,71,.12)}
.fcard .ic{width:44px;height:44px;border-radius:50%;background:var(--navy);display:grid;place-items:center}
.fcard .ic svg{width:26px;height:26px;fill:none;stroke:var(--brass);stroke-width:3;stroke-linecap:round;stroke-linejoin:round}
.fcard h3{margin:6px 0 0}.fcard p{margin:0 0 6px;color:var(--mut);font-size:15px}.fgrid .fcard p{flex:1}
.fcard .go{font-size:14px;font-weight:600;color:var(--acc)}.fcard .shot{margin:0 0 10px}
.spec{width:100%;border-collapse:collapse;font-size:15px}
.spec th,.spec td{padding:10px 14px;border-bottom:1px solid var(--line);text-align:left;vertical-align:top}
.spec th{width:34%;font-weight:600;background:var(--bg2)}.spec tr:last-child>*{border-bottom:0}
.spec td small{display:block;color:var(--mut);font-size:13px;margin-top:2px}
.specw{border:1px solid var(--line);border-radius:var(--r);overflow:hidden;margin:0 0 16px}
.specw caption{caption-side:top;text-align:left;font-weight:650;padding:12px 14px;background:var(--navy);color:var(--on-navy)}
.src{display:flex;gap:10px;flex-wrap:wrap;margin:0 0 14px}
.src a{border:1px solid var(--line);border-radius:6px;padding:4px 10px;font-size:13.5px;font-family:ui-monospace,Menlo,Consolas,monospace;background:var(--bg2)}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:28px;align-items:start}
.fnav{display:grid;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));gap:12px}
.fnav a{border:1px solid var(--line);border-radius:var(--r);padding:12px 14px;color:var(--text);font-weight:600;font-size:15px;background:var(--bg)}
.fnav a small{display:block;font-weight:400;color:var(--mut);font-size:13px}.fnav a[aria-current]{border-color:var(--brass);background:var(--bg2)}
.notice:last-child,.specw:last-child{margin-bottom:0}
section{padding:26px 0}
.cols.six{grid-template-columns:repeat(3,1fr)}
@media (max-width:900px){.cols.six{grid-template-columns:repeat(2,1fr)}}
@media (max-width:560px){.cols.six{grid-template-columns:1fr}}
@media (max-width:900px){.fhero .wrap,.grid2{grid-template-columns:1fr}.ficon{display:none}.heroshot{width:100%;max-width:380px}}
"""


def page_shell(lang, root, title, desc, slug, body, nav_cur, src, keep_lang, font_css, symbols):
    t = T[lang]
    base = SITE + ("en/" if lang == "en" else "")
    ru_url, en_url = SITE + slug, SITE + "en/" + slug
    nav = "".join(f'<a href="{root_up(lang)}{f["slug"]}/"{" aria-current=page" if f["id"] == nav_cur else ""}>{f[lang]["name"]}</a>' for f in FUNCS)
    sw_ru = ("./" if lang == "ru" else "../../" + slug)
    sw_en = ("../en/" + slug if lang == "ru" else "./")
    ogimg = SITE + "img/og-" + lang + ".png"
    hint = (f'<a class="en" href="../../{slug}" lang="ru" data-pick="ru">{T["en"]["pick_ru"]}</a>' if lang == "en"
            else f'<a class="ru" href="../en/{slug}" lang="en" data-pick="en">{T["ru"]["pick_en"]}</a>')
    head = f"""<!doctype html>
<html lang="{lang}"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>{title} — {t["tail"]}</title><meta name="description" content="{desc}">
<link rel="canonical" href="{base}{slug}"><link rel="alternate" hreflang="ru" href="{ru_url}"><link rel="alternate" hreflang="en" href="{en_url}"><link rel="alternate" hreflang="x-default" href="{en_url}">
<meta name="yandex-verification" content="9617bdfb7c3bb82a"><meta name="color-scheme" content="light dark"><meta name="theme-color" content="#0E2A47">
<link rel="icon" href="{root}img/favicon.svg" type="image/svg+xml"><link rel="icon" href="{root}img/favicon-32.png" sizes="32x32" type="image/png"><link rel="apple-touch-icon" href="{root}img/apple-touch-icon.png">
<meta property="og:type" content="website"><meta property="og:site_name" content="Kamerton"><meta property="og:url" content="{base}{slug}"><meta property="og:title" content="{title} — {t["tail"]}"><meta property="og:description" content="{desc}"><meta property="og:image" content="{ogimg}"><meta name="twitter:card" content="summary_large_image">
<link rel="preload" href="{root}fonts/golos-text.woff2" as="font" type="font/woff2" crossorigin>
<style>{font_css}</style></head><body>
{symbols}
<header class="top"><div class="wrap">
  <a class="brand" href="{root_up(lang)}"><svg class="mark" viewBox="0 0 64 64" aria-hidden="true"><use href="#logo"/></svg>{t["brand"]}</a>
  <nav class="nav">{nav}<a href="{root_up(lang)}#install">{t["install"]}</a><a href="https://github.com/chemobook/Kamerton">GitHub</a></nav>
  <div class="lang" role="group" aria-label="Language"><a href="{sw_ru if lang == 'en' else './'}" hreflang="ru" lang="ru" data-pick="ru"{' aria-current="page"' if lang == "ru" else ""}>RU</a><a href="{sw_en if lang == 'ru' else './'}" hreflang="en" lang="en" data-pick="en"{' aria-current="page"' if lang == "en" else ""}>EN</a></div>
</div></header>
<div class="hint" id="hint"><div class="wrap">{hint}</div></div>
{body}
<footer><div class="wrap"><div class="who"><svg class="mark" viewBox="0 0 64 64" aria-hidden="true"><use href="#logo"/></svg><span>{t["foot"]}</span></div>
<div>{t["src"]} <a href="https://github.com/chemobook/Kamerton">GitHub</a> · <a href="https://github.com/chemobook/Kamerton/blob/main/LICENSE">{t["lic"]}</a></div></div></footer>
<script>
(function(){{
  var here=document.documentElement.lang,KEY='vibro_site_lang';
  document.addEventListener('click',function(e){{
    var a=e.target.closest&&e.target.closest('[data-pick]');if(!a)return;
    try{{localStorage.setItem(KEY,a.dataset.pick||here)}}catch(x){{}}
  }});
  var saved=null;try{{saved=localStorage.getItem(KEY)}}catch(e){{}}
  if(saved)return;
  var ls=navigator.languages&&navigator.languages.length?navigator.languages:[navigator.language||''];
  var c=String(ls[0]).toLowerCase().split('-')[0];
  var want=(c==='ru'||c==='uk'||c==='be'||c==='kk')?'ru':'en';
  if(want!==here)document.getElementById('hint').classList.add('show');
}})();
</script>
</body></html>"""
    return head


def root_up(lang):
    return "../"   # a function page is one folder below the language home


def build_pages(src, docs, keep_lang):
    style = re.search(r"<style>(.*?)</style>", src, re.S).group(1)
    symbols = re.search(r'(<svg width="0" height="0" style="position:absolute" aria-hidden="true"><symbol id="logo".*?</svg>)', src, re.S).group(1)
    written = []
    entries = [(f["id"], f["slug"], f["ru"]["name"], f["en"]["name"], f["ru"]["line"], f["en"]["line"], f) for f in FUNCS]
    entries.append(("measurement", "measurement", *content.TITLES["measurement"]["ru"][:1], *content.TITLES["measurement"]["en"][:1],
                    content.TITLES["measurement"]["ru"][1], content.TITLES["measurement"]["en"][1], None))
    for fid, slug, name_ru, name_en, line_ru, line_en, f in entries:
        for lang in ("ru", "en"):
            root = "../" + ("../" if lang == "en" else "")
            name, line = (name_ru, line_ru) if lang == "ru" else (name_en, line_en)
            frag = content.PAGES[fid, lang]
            hs = {"vibration": "s05-vib-main-%s.png", "tachometer": None}.get(fid)
            side = (f'<div class="heroshot"><img src="{{{{ROOT}}}}img/{hs % lang}" alt=""></div>' if hs else
                    (f'<div class="ficon">{icon(f)}</div>' if f else ""))
            model = f'<p class="eyebrow" style="margin:-4px 0 6px">{f[lang]["model"]}</p>' if f and "model" in f[lang] else ""
            t = T[lang]
            crumb = f'<a href="../">{t["home"]}</a> / <a href="../#functions">{t["func"]}</a> / {name}'
            if f:
                avail = f'<p class="eyebrow" style="margin:18px 0 8px">{t["avail"]}</p>{chips(f, lang)}'
                other = ('<section class="alt"><div class="wrap"><h2 style="font-size:22px">' + t["also"] + '</h2><div class="fnav">' + "".join(
                    f'<a href="../{g["slug"]}/"{" aria-current=page" if g["id"] == fid else ""}>{g[lang]["name"]}<small>{", ".join(n for d, n in DEVICES if d in g["devices"])}</small></a>' for g in FUNCS) + "</div></div></section>")
            else:
                avail, other = "", ""
                crumb = f'<a href="../">{t["home"]}</a> / <a href="../vibration/">{FUNCS[0][lang]["name"]}</a> / {name}'
            hero = (f'<section class="hero fhero"><div class="wrap"><div><p class="crumbs">{crumb}</p><h1>{name}</h1>{model}<p class="lead">{line}</p>{avail}</div>{side}</div></section>')
            html = page_shell(lang, root, name, line, slug + "/", hero + frag + other, "vibration" if fid == "measurement" else fid, src, keep_lang,
                              re.sub(r"@font-face.*\n", "", style).replace("{{ROOT}}", root), keep_lang(symbols, lang))
            html = ('<style>@font-face{font-family:"Golos Text";src:url({{ROOT}}fonts/golos-text.woff2) format("woff2");font-weight:400 900;font-display:swap}</style>' if False else "") + html
            html = html.replace("<style>", '<style>@font-face{font-family:"Golos Text";src:url(' + root + 'fonts/golos-text.woff2) format("woff2");font-weight:400 900;font-display:swap}', 1)
            html = html.replace("{{ROOT}}", root)
            path = os.path.join(docs, "en" if lang == "en" else "", slug, "index.html")
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w", encoding="utf-8").write(re.sub(r"\n\s*\n+", "\n\n", html))
            written.append(path)
    return written
