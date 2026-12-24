#!/usr/bin/env python3
"""The stick's screens for the site and the manual, one PNG each (480x270, a 2x drawing with the real fonts), ru and en, from
the code's own renderers (render_measure_screens.py: Vibration test, render_graph_screens.py: the graphs). Made-up data and the
made-up password a1b2c3d4; no real password, network name or address is ever drawn here.
    python3 tools/render_site_screens.py OUTDIR      ->  OUTDIR/ru/<function>-<screen>.png, OUTDIR/en/...   (same names in both)"""
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parent))
import render_measure_screens as rm
import render_graph_screens as rg
import render_stick_pages as sp

def up2(px, w, h):
    return [[px[y * w + x] for x in range(w) for _ in (0, 1)] for y in range(h) for _ in (0, 1)]

def save(path, fb, w=None, h=None):
    w, h = fb.w, fb.h
    rm.png_write(path, w * 2, h * 2, up2(fb.px, w, h))

def main():
    out = Path(sys.argv[1]); n = 0
    meas = {"choose": "meas-choose", "how": "meas-how", "point-pump": "meas-point-pump", "unit-set": "meas-point-unit", "count": "meas-countdown",
            "measuring": "meas-running", "result": "meas-result-express", "phone-qr": "meas-full-qr", "moved": "meas-moved",
            "result-axes": "meas-result-axes", "next": "meas-next", "choose-v": "meas-choose-vertical", "choose-u": "meas-choose-unit",
            "unit-result": "meas-result-unit", "phone-on": "meas-full-connected", "phone-open": "meas-full-open", "tacho-stub": "tacho-magplug"}
    for lang in ("ru", "en"):
        d = out / lang; d.mkdir(parents=True, exist_ok=True)
        for scr in rm.build(lang, rm.LIST_T6 + rm.LIST_REST + [x for x in rm.EXTRA if x[0] == 'phone-open']):
            name = scr.f.name.split("/")[1]
            if name in meas: save(d / (meas[name] + ".png"), scr.f); n += 1
        for scr in rm.build_tall(lang):   # the unit's upright screens
            save(d / ("meas-" + scr.f.name.split("/")[1] + ".png"), scr.f); n += 1
        en = lang == "en"
        for fn, sc, name in ((rg.mag, 0, "mag-graph-now"), (rg.mag, 3, "mag-graph-10min"), (rg.vib, 0, "vib-wave-now"), (rg.vib, 2, "vib-trend-3min"),
                             (rg.vib, 3, "vib-trend-10min"), (rg.snd, 0, "sound-graph-now"), (rg.snd, 3, "sound-map-10min"),
                             (rg.tacho, 0, "tacho-graph-15s"), (rg.tacho, 2, "tacho-graph-3min")):
            save(d / (name + ".png"), fn(en, sc)); n += 1
        save(d / "mag-nosensor.png", rg.mag_none(en)); n += 1
        for name, fn in sp.SCREENS.items():
            save(d / (name + ".png"), fn(en)); n += 1
    print(n, "pictures in", out)
    probs = sorted(set(rm.PROBLEMS) | set(rg.rg.PROBLEMS) | set(sp.PROBLEMS))
    for p in probs: print("PROBLEM:", p)
    return 1 if probs else 0

if __name__ == "__main__":
    sys.exit(main())
