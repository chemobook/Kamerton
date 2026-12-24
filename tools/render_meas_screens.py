#!/usr/bin/env python3
"""The screens of the browser's measurement (page_meas() in main/ui.cpp), drawn the way ui.cpp draws them: the texts from
main/guide_text.h, the letters are the stick's own VLW fonts (tools/measure_text.py). The coordinates here are those of page_meas().
Checks (exit code 1): nothing outside the 240x135 screen, no two texts touching, every character of a figure in the big font has a glyph.
    python3 tools/render_meas_screens.py OUTDIR      writes OUTDIR/meas-{ru,en}.png (all screens on one sheet, scale 2)"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import render_measure_screens as R
import measure_text as mt

FOOT_Y = R.FOOT_Y


def gt(lang, tid):
    return R.lang_text(lang, tid)


def vel(x):
    return f"{x:.2f}" if x < 10 else f"{x:.1f}" if x < 100 else f"{x:.0f}"


def comma(lang, s):
    return s.replace(".", ",") if lang == "ru" else s


def screen(lang, sensor, step, left=4, pr=.5, value=0.0, sd=0.0, hint=None, axes=(0, 0, 0), unsteady=False):
    f = R.Fb(f"meas/{lang}-{sensor}-{step}")
    name = {"vib": "M_VIB", "snd": "M_SND", "rpm": "M_RPM", "mag": "M_MAG"}[sensor]
    f.text(gt(lang, name), R.RX, R.TITLE_Y, 18, R.MUTED, what="title")
    if step == "count":
        if hint is None:
            f.text(gt(lang, "M_MIC" if sensor == "snd" else "HANDS"), 120, 28, 18, R.TEXT, "tc")
            f.text(str(left), 120, 52, 44, R.ACCENT, "tc")
            if sensor == "snd": f.text(gt(lang, "M_QUIET"), 120, 100, 14, R.MUTED, "tc")
        else:
            moved = hint == "moved"
            f.text(gt(lang, "MOVED" if moved else "NOSENS"), 120, 34, 18, R.WARN, "tc")
            f.text(gt(lang, "MOVED_1" if moved else "NOSENS_2"), 120, 62, 18, R.WARN, "tc")
            if moved: f.text(gt(lang, "MOVED_2"), 120, 86, 18, R.WARN, "tc")
        f.text(gt(lang, "F_CANCEL"), 120, FOOT_Y, 14, R.MUTED, "tc")
    elif step == "run":
        f.text(gt(lang, "MEASURING"), 120, 30, 26, R.ACCENT, "tc")
        f.text(gt(lang, "STILL"), 120, 66, 14, R.MUTED, "tc")
        f.rect_outline(40, 90, 160, 12, R.MUTED)
        f.rect(40, 90, max(2, int(160 * pr)), 12, R.ACCENT)
        f.text(gt(lang, "F_CANCEL"), 120, FOOT_Y, 14, R.MUTED, "tc")
    elif step == "failed":
        f.text(gt(lang, "M_UNST" if unsteady else "M_NODATA"), 120, 36, 26, R.WARN, "tc")
        f.text(gt(lang, "M_UNST2" if unsteady else "M_NODATA2"), 120, 76, 14, R.MUTED, "tc")
        f.text(gt(lang, "F_EXIT"), 120, FOOT_Y, 14, R.MUTED, "tc")
    else:
        if sensor == "snd": v, u = f"{value:.1f}", gt(lang, "M_DB")
        elif sensor == "rpm": v, u = f"{value:.0f}", gt(lang, "M_RPMU")
        elif sensor == "mag": v, u = f"{value:.2f}", gt(lang, "M_GAUSS")
        else: v, u = vel(value), gt(lang, "MMS")
        v = comma(lang, v)
        for ch in v:
            if ord(ch) not in R_BIG: R.PROBLEMS.append(f"{f.name}: {ch!r} has no glyph in the big font")
        w = mt.width(44, v)
        x = max(4, (240 - w - 56) // 2)
        f.text(v, x, VAL_Y, 44, R.TEXT, what="value")
        f.text(u, x + w + 6, VAL_Y + 22, 14, R.MUTED, what="unit")
        if sensor == "vib":
            a = "X " + comma(lang, vel(axes[0])) + "   Y " + comma(lang, vel(axes[1])) + "   Z " + comma(lang, vel(axes[2]))
        else:
            a = gt(lang, "M_SD") + " ±" + comma(lang, f"{sd:.3f}" if sensor == "mag" else f"{sd:.0f}" if sensor == "rpm" else f"{sd:.1f}")
        f.text(a, 120, SD_Y, 14, R.MUTED, "tc")
        f.text(gt(lang, "F_EXIT"), 120, FOOT_Y, 14, R.MUTED, "tc")
    f.check()
    return f


VAL_Y, SD_Y = 30, 92
R_BIG = set()


def big_glyphs():
    import re, struct
    txt = (R.MAIN / "fonts" / "font_44.h").read_text()
    blob = bytes(int(x, 16) for x in re.findall(r"0x([0-9a-f]{2})", txt))
    n = struct.unpack(">i", blob[:4])[0]
    return {struct.unpack(">i", blob[24 + 28 * i:28 + 28 * i])[0] for i in range(n)}


class S:  # for R.sheet()
    def __init__(self, f): self.f = f


def main():
    out = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    out.mkdir(parents=True, exist_ok=True)
    R_BIG.update(big_glyphs())
    for lang in ("ru", "en"):
        fs = [screen(lang, "snd", "count", left=4), screen(lang, "vib", "count", left=9), screen(lang, "rpm", "count", hint="moved"),
              screen(lang, "snd", "run", pr=.6), screen(lang, "vib", "done", value=0.13, axes=(0.07, 0.06, 0.13)),
              screen(lang, "vib", "done", value=12.3, axes=(4.1, 12.3, 5.6)), screen(lang, "snd", "done", value=41.5, sd=1.5),
              screen(lang, "rpm", "done", value=1480, sd=4), screen(lang, "mag", "done", value=0.31, sd=0.01),
              screen(lang, "mag", "failed", unsteady=True), screen(lang, "rpm", "failed"), screen(lang, "vib", "count", hint="nosens")]
        W, H, px = R.sheet([S(f) for f in fs], cols=3)
        R.png_write(out / f"meas-{lang}.png", W, H, px)
        print(lang, "written")
    seen = set()
    for p in R.PROBLEMS:
        if p not in seen:
            seen.add(p); print("PROBLEM:", p)
    print(len(seen), "problems")
    return 1 if seen else 0


if __name__ == "__main__":
    sys.exit(main())
