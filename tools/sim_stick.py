#!/usr/bin/env python3
"""Имитатор стика для проверки веб-страницы без железа (только стандартная библиотека Python).

    python3 tools/sim_stick.py [--port 8080] [--dual] [--gear]
    затем открыть http://localhost:8080

Отдаёт main/web/index.html и uPlot, отвечает на /api/... и шлёт по WebSocket то же,
что стик: метрики (JSON), спектры ('S': 3 или 9 массивов), сигнал ('W').
Сигнал выдуманный: насос 1476 об/мин (24.6 Гц) с гармониками, линия 100 Гц,
главный двигатель 600 об/мин (6 цил., 4 такта), фон корпуса. --dual — режим двух
датчиков (очищенный спектр и когерентность), --gear — шестерённый насос (GMF 246 Гц).
Цифры показателей грубые: имитатор проверяет страницу, а не математику (её проверяет test_dsp).
"""
import argparse, base64, hashlib, hmac, json, math, os, random, socket, struct, threading, time
from http.server import ThreadingHTTPServer, BaseHTTPRequestHandler

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'main', 'web')
A = argparse.ArgumentParser()
A.add_argument('--port', type=int, default=8080)
A.add_argument('--dual', action='store_true')
A.add_argument('--gear', action='store_true')
A.add_argument('--cardputer', action='store_true', help='Cardputer ADV: режим «Сеть»')
A.add_argument('--password', default='', help='как через чужую сеть Wi-Fi: изменения только после входа с этим паролем')
ARGS = A.parse_args()

import re
SIM_VERSION = re.search(r'VIBRO_VERSION\s+"([0-9.]+)"', open(os.path.join(ROOT, '..', 'config.h')).read()).group(1)   # the firmware's own version
RATE, N = 1600.0, 4096
DF = RATE / N
BINS = N // 2 + 1
FR = 24.6
cfg = dict(sensor=2 if ARGS.dual else 0, range_g=4, fft_n=N, averages=4, axis=3, shaft=3, f_lo=10, f_hi=1000, hf_lo=300,
           zone_ab=1.4, zone_bc=2.8, zone_cd=4.5, pin_sck=6, pin_mosi=7, pin_miso=8, pin_cs=5, brightness=3,
           flip=False, hostname='', ap_pass='', tz='', hostname_effective='vibro')
profiles = [dict(name='P-101', active=True, auto=not ARGS.gear, type=1 if ARGS.gear else 0,
                 man=1476 if ARGS.gear else 0, z1=10, z2=12, kw=15)]
vessel = dict(mains=50, me=dict(rpm=600, cyl=6, st=4), beam=18, len=120)
bg = dict(data=None, sub=False, rec_until=0, secs=0)
seq = 0

ME_LINES = [(10.0, 'ГД 1×'), (5.0, 'ГД 0.5×'), (20.0, 'ГД 2×')] + [(30.0 * h, 'ГД всп' + ('' if h == 1 else '×%d' % h)) for h in range(1, 25)]



def ori():
    # Directions as the device gives them (main/orient.cpp): gravity on Z, the shaft from the settings.
    up, sh = 2, cfg.get('shaft', 3)
    sh = 0 if sh == 3 else sh
    r = [-1, -1, -1]
    if sh == up:
        r[up] = 2; others = [a for a in range(3) if a != up]; r[others[0]] = 1; r[others[1]] = 3
    else:
        r[up] = 0; r[sh] = 2; r[3 - up - sh] = 1
    return dict(r=r, up=up, sh=sh, vert=sh == up, tilt=4)

def line_amp(f):
    """Synthetic line spectrum (RMS g per bin)."""
    out = [0.0] * BINS
    def add(fq, a_g):
        k = fq / DF
        for j in range(int(k) - 2, int(k) + 3):
            if 0 < j < BINS:
                out[j] += a_g * max(0.0, 1 - abs(j - k) / 1.6)
    def vel(v_mms, fq):
        return v_mms * 2 * math.pi * fq / 9806.65
    add(FR, vel(2.0, FR) * f); add(2 * FR, vel(0.8, 2 * FR) * f); add(3 * FR, vel(0.4, 3 * FR) * f)
    add(100.0, 0.004 * f)
    for fq, _ in ME_LINES[:6]:
        add(fq, vel(1.5, fq))
    if ARGS.gear:
        g = 10 * FR
        for fq, a in ((g, 0.1), (g - FR, 0.02), (g + FR, 0.02), (2 * g, 0.03)):
            add(fq, a)
    return out


def spectra():
    base = [line_amp(1.0), line_amp(0.7), line_amp(0.3)]
    for a in range(3):
        for k in range(1, BINS):
            base[a][k] += 0.0004 * (0.6 + random.random())
    out = base
    if ARGS.dual:
        coh = [[0.0] * BINS for _ in range(3)]
        for a in range(3):
            for k in range(BINS):
                f = k * DF
                near_me = any(abs(f - fq) < 1.2 for fq, _ in ME_LINES)
                coh[a][k] = 0.95 if near_me else 0.6 if 150 < f < 400 else 0.05 * random.random()
        clean = [[base[a][k] * math.sqrt(1 - coh[a][k]) for k in range(BINS)] for a in range(3)]
        out = base + clean + coh
    return out


def metrics():
    global seq
    seq += 1
    auto = not ARGS.gear
    lines = [[round(FR * h, 2), 0, '%d×' % h] for h in range(1, 5)] + [[100.0, 2, '2×сети']]
    lines += [[fq, 1, lab] for fq, lab in ME_LINES if fq < 740]
    corr = [['BPFO', round(2.98 * FR, 2), round(4.1 * FR, 2), 0.0021], ['BPFI', round(4.9 * FR, 2), round(6.1 * FR, 2), 0.0018],
            ['BSF', round(1.9 * FR, 2), round(2.7 * FR, 2), 0.0012], ['FTF', round(0.37 * FR, 2), round(0.41 * FR, 2), 0.0003]]
    o = ori()   # lying screen up (Z vertical); the headline is the highest radial axis
    worst = max((i for i in range(3) if o['r'][i] != 2), key=lambda i: (2.95, 2.1, 1.2)[i])
    m = dict(t='m', seq=seq, v=round(2.9 + random.random() * 0.1, 3), zone='A', iso=dict(ab=3.2, bc=5.1, cd=8.5, n='10816-7 II'), worst=worst, rate=1597.2, df=DF, n=N, avg=4,
             f_lo=10, f_hi=740, hf_lo=300, ch='ext' if ARGS.dual else 'int', dual=ARGS.dual,
             axes=[dict(v=2.95, a=0.04, pk=0.15, cr=3.6, ku=3.1, hf=0.004, fp=24.6, fv=2.0, ve=2.3 if ARGS.dual else 2.95, vp=2.19),
                   dict(v=2.1, a=0.03, pk=0.1, cr=3.4, ku=3.0, hf=0.003, fp=24.6, fv=1.4, ve=1.8, vp=1.5),
                   dict(v=1.2, a=0.02, pk=0.07, cr=3.3, ku=2.9, hf=0.002, fp=10.0, fv=0.9, ve=0.9, vp=0.7)],
             rpm=dict(hz=FR, src='auto' if auto else 'man', conf=0.82, approx=auto), mains=dict(hz=50.0, src='set'),
             peak=dict(hz=FR, v=2.0), o1=2.0, o2=0.8, bl=0, me_scale=1.0,
             bg=dict(have=bg['data'] is not None, sub=bg['sub'] and bg['data'] is not None, match=True),
             ori=ori(), coh1x=0.62 if ARGS.dual else 0, cohN=20 if ARGS.dual else 0, corr=corr,
             note='≈ 6209 / 6309, вал ≈ 45 мм или меньше', lines=sorted(lines), frozen=False)
    vv = vib_at(time.time())
    for a in range(3): m['axes'][a]['v'] = m['axes'][a]['ve'] = round(vv[a], 3)
    m['v'] = round(max(vv), 3)
    if ARGS.gear:
        m['gear'] = dict(hz=10 * FR, a=0.1, sb=0.4, h2=0.3, above=False)
        m['lines'] += [[round(10 * FR, 2), 0, 'GMF'], [round(10 * FR - FR, 2), 0, '−1×'], [round(10 * FR + FR, 2), 0, '+1×'], [round(20 * FR, 2), 0, '2GMF']]
        m['lines'].sort()
    return m


# ---- made-up live figures and the same figures as a one-second history (the stick keeps 10 minutes of it, main/history.cpp)
NBND = 58
FUNC = [0]
ENTER = time.time() - (0 if os.environ.get('SIM_FRESH') else 1200)      # the function was entered long ago: the whole history exists (SIM_FRESH=1: just now)
def nz(t, k):
    return (math.sin(t * 12.9898 * k + 78.233) * 43758.5453) % 1 - 0.5
def band_hz(i): return 50 * 160 ** (i / NBND)
import numpy as np
SR, SN, SH = 16000, 1024, 512
_WIN = np.hanning(SN)
_PINK = 1 / np.sqrt(np.maximum(1, np.arange(SN // 2 + 1)))
def audio(t0):
    """1024 samples of a made-up machine room starting at t0 (s): a pump with harmonics of 24.6 Hz, a bearing whine, a whistle, a hiss
    (cavitation) now and then, knocks, and pink room noise. Not a recording, but shaped like one."""
    t = t0 + np.arange(SN) / SR
    x = np.zeros(SN)
    for h in range(1, 60):       # the pump's harmonics of 49.2 Hz (2950 rpm) fade out smoothly, no sudden end
        x += HARM * LOUD / h ** 1.1 / (1 + (F0 * h / 1500) ** 2) * np.sin(2 * np.pi * F0 * h * t + h)
    x += TONE * 0.004 * np.sin(2 * np.pi * (4100 + 60 * math.sin(t0 / 9)) * t)                      # bearing whine, wanders
    x += TONE * 0.003 * np.sin(2 * np.pi * (1480 + 120 * math.sin(t0 / 4)) * t) * (0.5 + 0.5 * math.sin(t0 / 13))   # a slow chirpy tone
    rng = np.random.default_rng(int(t0 * 1000) % (2 ** 31))
    sp = (rng.standard_normal(SN // 2 + 1) + 1j * rng.standard_normal(SN // 2 + 1)) * _PINK
    x += NOISE * np.fft.irfft(sp, SN) / np.std(np.fft.irfft(sp, SN))
    if 150 < t0 % 240 < 200:                                                                   # hiss, 1..7 kHz
        sp = rng.standard_normal(SN // 2 + 1) + 1j * rng.standard_normal(SN // 2 + 1)
        f = np.arange(SN // 2 + 1) * SR / SN
        sp *= np.clip((f - 700) / 600, 0, 1) * np.clip((7600 - f) / 600, 0, 1) * (0.5 + 0.5 * math.sin(t0 / 3) ** 2)
        x += 0.03 * np.fft.irfft(sp, SN)
    if t0 % 7 < 0.07:                                                                          # a knock every 7 s
        x += 0.25 * np.exp(-np.arange(SN) / 90.0) * rng.standard_normal(SN)
    return x * GAIN
LOUD = 1.6 if os.environ.get('SIM_LOUD') else 1
NOISE = 0.04 if os.environ.get('SIM_LOUD') else 0.01
TONE = 5 if os.environ.get('SIM_LOUD') else 1
F0 = 49.2
HARM = 0.05 if os.environ.get('SIM_LOUD') else 0.03
GAIN = 0.3 if os.environ.get('SIM_LOUD') else 0.012     # loud machine room (~100 dB per line) or a quiet one (~50 dB)
_prev = [None]
def fine_at(t):
    """dB x 2 for lines 1..511 as the stick sends them (two blocks averaged), and the same as dB floats."""
    p = []
    for off in (-SN / SR, 0):
        X = np.fft.rfft(audio(t + off) * _WIN)
        p.append((X.real ** 2 + X.imag ** 2) * 2.0 / (SN * 3.0 * SN / 8.0))
    pn = 0.5 * (p[0] + p[1])
    db = 10 * np.log10(pn[1:SH] * SH + 1e-14) + 3.01 + 132
    db = np.clip(db, 0, 127)
    return db
def band_edges():
    e = []
    for i in range(NBND + 1):
        k = int(round(band_hz(i) * SN / SR)); e.append(max(1, k) if i == 0 else max(e[-1] + 1, k))
    e[-1] = SH
    return e
_E = None
def snd_at(t):
    global _E
    if _E is None: _E = band_edges()
    d = fine_at(t); pw = 10 ** (d / 10)
    b = []
    for i in range(NBND):
        k0, k1 = _E[i], max(_E[i] + 1, _E[i + 1])
        b.append(float(10 * np.log10(pw[k0 - 1:k1 - 1].mean() + 1e-14)))
    dba = 10 * math.log10(sum(10 ** (x / 10) for x in b) / NBND) - 8
    return dba, b
def mag_at(t):
    return (2.0 * math.sin(2 * math.pi * t / 7) + 0.05 * nz(t, 3), 1.5 * math.sin(2 * math.pi * t / 5 + 1) + 0.05 * nz(t, 4), 0.7 * math.sin(2 * math.pi * t / 11) + 0.04 * nz(t, 5))
def rpm_at(t):
    r = 1480 + 5 * math.sin(t / 20) + 3 * nz(t, 6)
    if 40 < t % 200 < 43: r -= 38
    return r
def vib_at(t):
    k = 1 + 0.12 * math.sin(t / 37) + 0.05 * nz(t // 1, 7) + (0.5 if 100 < t % 400 < 190 else 0)
    return [2.9 * k, 2.1 * k * (1 + .1 * math.sin(t / 23)), 1.2 * k]
def history(f, n):
    """The binary answer of /api/history (format: main/history.h). The newest record is the last full second."""
    sec0 = int(time.time()) - 1
    out = bytearray(b'H' + bytes([f]) + struct.pack('<H', n))
    rs = {0: 19, 1: 7, 2: 60, 3: 2}[f]
    out += struct.pack('<HBB', rs, 0 if os.environ.get('SIM_UNTRACKED') else 1, 0)
    for i in range(n):
        sec = sec0 - (n - 1 - i)
        have = sec >= ENTER
        ts = [sec + j / 10 for j in range(10)]
        if f == 0:
            xs = [mag_at(t) for t in ts]
            av = [sum(x[a] for x in xs) / 10 for a in range(3)]; mn = [min(x[a] for x in xs) for a in range(3)]; mx = [max(x[a] for x in xs) for a in range(3)]
            out += bytes([1 if have else 0]) + struct.pack('<9h', *[int(round(v * 1000)) if have else 0 for v in av + mn + mx])
        elif f == 1:
            v = vib_at(sec + .5)
            out += bytes([1 if have else 0]) + struct.pack('<3H', *[int(v[a] * 1000) if have else 0 for a in range(3)])
        elif f == 2:
            xs = [snd_at(t) for t in ts[::2]]
            d = sum(x[0] for x in xs) / len(xs); bs = [sum(x[1][j] for x in xs) / len(xs) for j in range(NBND)]
            out += bytes([1 if have else 0, int(d * 2) if have else 0]) + bytes([int(b * 2) if have else 0 for b in bs])
        else:
            r = sum(rpm_at(t) for t in ts) / 10 if sec >= time.time() - 190 else 0
            out += struct.pack('<H', int(r * 10))
    return bytes(out)

MAG = dict(rec=False, n=0)
def magsim():
    # A coil with 50 Hz AC about 2 G, as the magnetometer would show it (the page draws it from the state).
    t = time.time()
    return dict(found=True, chip='QMC5883P', zeroing=False, b=round(2.1 + 0.05 * math.sin(t), 3), x=0.1, y=round(2.1 * 0.99, 3), z=0.02, ac=1.9,
                hz=50.0, ac_type=True, sat=False, range=8.0, ref=0.0, rec=MAG['rec'], rec_n=MAG['n'], rec_have=MAG['n'] > 0, rec_max=100000)

def state():
    s = dict(running=True, error='', name='BMI270 (встроенный)', rate=1597.2, nominal=1600, bandwidth=740, range_g=4, lsb_mg=0.122,
             frames=123456, overflows=0)
    e = dict(s, name='LIS3DSH (внешний)', bandwidth=400) if ARGS.dual else dict(running=False, error='не выбран', name='', rate=0,
                                                                              nominal=0, bandwidth=0, range_g=0, lsb_mg=0, frames=0, overflows=0)
    rec = time.time() < bg['rec_until']
    return dict(version=SIM_VERSION, device_id='a1b2c3d4e5f6', device_key='TestKey0123456789abcde', func=FUNC[0], model='M5CardputerADV' if ARGS.cardputer else 'M5StickS3', net_hw=ARGS.cardputer, mag_hw=not ARGS.cardputer, **({} if ARGS.cardputer else dict(mag=magsim())), vibro=not ARGS.cardputer, uptime=int(time.time() - T0), heap=170000, heap_min=120000, psram=7000000, reset='имитатор',
                crash='', safe_mode=False, ip='127.0.0.1', ssid='sim', rssi=-50, ap=False, battery=87, charging=False, clients=1,
                sensor=e if ARGS.dual else s, sensors=dict(int=s, ext=e), mode=cfg['sensor'], main='ext' if ARGS.dual else 'int',
                dual=ARGS.dual, notice='', bg=dict(have=bg['data'] is not None, recording=rec,
                progress=1 - max(0, bg['rec_until'] - time.time()) / max(1, bg['secs']) if rec else 0, sub=bg['sub'],
                match=True, seconds=bg['secs'], bins=BINS if bg['data'] else 0, df=DF),
                **({} if ARGS.cardputer else dict(guide=guide())), **extra_state(), frozen=False, metrics={k: v for k, v in metrics().items() if k not in ('t', 'lines')}, stacks={})



def extra_state():
    """Tachometer, sound level meter and Bridge figures (made up), so that their pages show something."""
    if ARGS.cardputer: return {}
    return dict(tacho_hw=True, tacho=dict(rpm=1480, avg=1480, spread=6.2, echo=True, revs=4120, test=None),
                sound=dict(dba=74, cavitation=.30, bearings=.55, impacts=.20, background=False, learning=False, bg_wait=0),
                bridge=dict(mode=BRIDGE['mode'], ready=True, seconds=140, heel=1.2, trim=-.6, roll_now=2.4, pitch_now=.8, roll_t=8.4, roll_amp=5.2,
                            pitch_t=6.1, pitch_amp=1.8, heave_t=9.2, az_rms=.12, az_max=.38, slams_h=2, gm=.85, a_bow=.21, resonance=0, zeroing=0))
BRIDGE = dict(mode=False)

GD = dict(want_ex=False, express=False, units=1, step=0, kind=0, vert=False, pt=0, left=0, cnt=10, pr=0, hint=0, walk=0, pts=[{}] * 4, t=0)
def guide():
    """The step-by-step measurement of main/guide.cpp, roughly: a short countdown, made-up figures."""
    g = GD
    if g['step'] == 2:
        g['left'] = max(0, g['cnt'] - int(3 * (time.time() - g['t'])))
        if not g['left']: g.update(step=3, t=time.time())
    elif g['step'] == 3:
        g['pr'] = min(1, (time.time() - g['t']) / 3)
        if g['pr'] >= 1:
            v = [3.1, 2.4, 5.8, 2.9][g['pt']]
            g['pts'][g['pt']] = dict(v=v, **({} if g.get('mag_skip') else dict(mb=2.1 + g['pt'] * .1, mac=.4, mhz=50)), **({} if g['kind'] == 1 else dict(a=v, b=v * .7, c=v * .4)))
            g['step'] = 4
    act = next((p for p in profiles if p.get('active')), {})
    kw = act.get('kw', 0) if act.get('unit') else 0
    ab, bc, cd = (0, 0, 0) if g['kind'] and not kw else ((.71, 1.8, 4.5) if kw <= 15 else (1.12, 2.8, 7.1) if kw <= 75 else (1.8, 4.5, 11.2)) if g['kind'] else (3.2, 5.1, 8.5)
    for p in g['pts']:
        if 'v' in p: p['z'] = 0 if not ab else 1 + (p['v'] >= ab) + (p['v'] >= bc) + (p['v'] >= cd)
    return dict({k: v for k, v in g.items() if k != 't'}, ab=ab, bc=bc, cd=cd, n=npts())
def npts():
    return [4, 1 if GD['express'] else GD['units']][GD['kind']]
def guide_take(n):
    g = GD
    def nxt():
        if g['pt'] + 1 < npts(): g.update(pt=g['pt'] + 1, step=1)
        else: g.update(step=5, walk=g['walk'] + 1)
    if n < 3: g.update(kind=n // 2, pt=0, vert=n == 1, express=g['want_ex'], step=1); g['pts'] = [{} for _ in range(npts())]
    elif n in (3, 9): g.update(step=0, express=False)
    elif n in (4, 8): g.update(step=2, t=time.time(), left=g['cnt'])
    elif n in (5, 7): nxt()
    elif n == 6: g.update(step=5, walk=g['walk'] + 1)

NET = dict(wifi=False, hosts=False, subnets=False, ports=False, link=False, mon=False)
def net_state():
    # The Network mode of the Cardputer, made up.
    d = dict(busy=False, what='', progress=0, joined=True, ssid='ShipOffice', ip='192.168.1.57', gw='192.168.1.1', prefix=24,
             file='/Vibroscope/net/devices-20261210-160501.csv', wifi=None, hosts=None, subnets=None)
    if NET['wifi']:
        d['wifi'] = dict(t='2026-12-10 16:04:12', list=[dict(s='ShipOffice', b='A4:2B:B0:11:22:33', c=6, r=-48, a='WPA2', p='bgn'),
            dict(s='CREW-WIFI', b='C8:3A:35:44:55:66', c=1, r=-61, a='WPA2/WPA3', p='bgnax'), dict(s='', b='02:11:22:33:44:55', c=11, r=-77, a='WPA2', p='bgn'),
            dict(s='KAMERTON-X', b='24:0A:C4:00:00:01', c=6, r=-80, a='open', p='bgn')])
    if NET['hosts']:
        d['hosts'] = dict(t='2026-12-10 16:05:01', range='192.168.1.0/24', list=[dict(ip='192.168.1.1', mac='A4:2B:B0:11:22:33', n='router', svc='http', src=17),
            dict(ip='192.168.1.20', mac='00:11:32:AA:BB:CC', mk='Synology', n='NAS-ENGINE', svc='http,smb', src=7), dict(ip='192.168.1.57', mac='24:0A:C4:12:34:56', n='', svc='', src=32),
            dict(ip='192.168.1.88', mac='DA:A1:19:00:00:01', n='Pixel-7', svc='', src=65), dict(ip='192.168.4.2', mac='3E:22:11:00:00:09', n='', svc='', src=8), dict(ip='192.168.1.99', mac='00:90:E8:01:02:03', n='NPORT', svc='', src=128)])
    if NET['subnets']:
        d['subnets'] = dict(t='2026-12-10 16:05:20', list=[dict(gw='192.168.2.1', rtt=3), dict(gw='10.0.0.1', rtt=7)])
    d['ports'] = dict(t='2026-12-10 16:07:00', checked=5012, list=[['192.168.1.1', 80], ['192.168.1.1', 53], ['192.168.1.20', 445], ['192.168.1.20', 22]]) if NET['ports'] else None
    d.update(fresh=1, inet=1 if NET['link'] else -1, dns='192.168.1.1' if NET['link'] else '')
    d['mon'] = dict(on=NET['mon'], sent=120 if NET['mon'] else 0, lost=4 if NET['mon'] else 0, rtt=5, avg=6,
                    hist=[5, 6, 4, 7, -1, -1, -1, 9, 5] * 10 if NET['mon'] else [], sat=612, off=720, n=3, down=False, day=[[0, 40 + i % 9] if i % 60 else [240, 90] for i in range(200)], out=[dict(t='2026-12-10 16:06:30', s=7, k=1, now=False), dict(t='2026-12-10 18:06:30', s=95, k=0, now=True)] if NET['mon'] else [])
    return d

def bg_packet():
    d = bg['data']
    return b'B\x03' + struct.pack('<Hffi', BINS, DF, bg['secs'], 0) + b''.join(struct.pack('<%df' % BINS, *d[a]) for a in range(3))


def ws_frame(payload, text):
    op = 0x81 if text else 0x82
    n = len(payload)
    hdr = bytes([op, n]) if n < 126 else bytes([op, 126]) + struct.pack('>H', n) if n < 65536 else bytes([op, 127]) + struct.pack('>Q', n)
    return hdr + payload


class H(BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code, body=b'', ctype='application/json', extra=None):
        self.send_response(code)
        self.send_header('Content-Type', ctype)
        self.send_header('Content-Length', str(len(body)))
        for k, v in (extra or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(body)

    def js(self, o):
        self.send(200, json.dumps(o, ensure_ascii=False).encode())

    def body(self):
        return self.rfile.read(int(self.headers.get('Content-Length') or 0))

    def trusted(self):
        return not ARGS.password or 'kamerton=sim' in (self.headers.get('Cookie') or '')

    def refuse(self):
        self.send(401, b'password required', 'text/plain')

    def do_GET(self):
        p = self.path.split('?')[0]
        if p == '/api/auth': return self.js(dict(ok=self.trusted(), nonce='0123456789abcdef', wait=0))
        if p in ('/api/wifi', '/api/scan', '/api/log') and not self.trusted(): return self.refuse()
        if p == '/':
            return self.send(200, open(os.path.join(ROOT, 'index.html'), 'rb').read(), 'text/html; charset=utf-8')
        if p == '/i18n.js':
            return self.send(200, open(os.path.join(ROOT, 'i18n.js'), 'rb').read(), 'application/javascript; charset=utf-8')
        if p in ('/uplot.js', '/uplot.css'):
            return self.send(200, open(os.path.join(ROOT, p[1:] + '.gz'), 'rb').read(),
                             'application/javascript' if p.endswith('js') else 'text/css', {'Content-Encoding': 'gzip'})
        if p == '/ws':
            return self.websocket()
        if p == '/api/state':
            s = dict(state(), auth=self.trusted())
            if not self.trusted(): del s['device_key']
            return self.js(s)
        if p == '/api/config':
            c = dict(cfg, ap_own=bool(cfg['ap_pass']))
            if not self.trusted(): del c['ap_pass']
            return self.js(c)
        if p == '/api/history':
            q = dict(x.split('=') for x in self.path.split('?')[1].split('&')) if '?' in self.path else {}
            return self.send(200, history(int(q.get('f', 0)), min(600, int(q.get('n', 600)))), 'application/octet-stream')
        if p == '/api/profiles': return self.js(profiles)
        if p == '/api/vessel': return self.js(vessel)
        if p == '/api/wifi': return self.js([dict(ssid='sim', has_pass=True)])
        if p == '/api/scan': return self.js([dict(ssid='sim', rssi=-50, open=False)])
        if p == '/api/net': return self.js(net_state()) if ARGS.cardputer else self.send(400, b'not on this device', 'text/plain')
        if p == '/api/log': return self.send(200, b'sim log', 'text/plain')
        if p == '/api/background':
            return self.send(200, bg_packet(), 'application/octet-stream') if bg['data'] else self.send(204)
        self.send(404, b'{}')

    def do_POST(self):
        global profiles, vessel
        p, b = self.path, self.body()
        if not self.headers.get('X-Kamerton'): return self.send(403, b'X-Kamerton header missing', 'text/plain')
        if p == '/api/login':
            ok = json.loads(b).get('mac') == hmac.new(ARGS.password.encode(), b'kamerton:0123456789abcdef', 'sha256').hexdigest()
            return self.send(200, b'{"ok":true}', extra={'Set-Cookie': 'kamerton=sim; Path=/; HttpOnly; SameSite=Strict'}) if ok else self.refuse()
        if not self.trusted(): return self.refuse()
        if p == '/api/config': cfg.update(json.loads(b)); return self.js(dict(ok=True))
        if p == '/api/profiles': profiles = json.loads(b); return self.js(dict(ok=True))
        if p == '/api/vessel': vessel = json.loads(b); return self.js(dict(ok=True))
        if p == '/api/wifi': return self.js(dict(ok=True))
        if p == '/api/net' and ARGS.cardputer:
            a = json.loads(b)
            if a.get('action') == 'monitor': NET['mon'] = bool(a.get('on'))
            elif a['action'] in NET: NET[a['action']] = True
            return self.js(dict(ok=True))
        if p == '/api/background':
            bins = struct.unpack('<H', b[2:4])[0]
            bg['data'] = [list(struct.unpack('<%df' % bins, b[16 + a * bins * 4:16 + (a + 1) * bins * 4])) for a in range(3)]
            bg['secs'] = struct.unpack('<f', b[8:12])[0]
            return self.js(dict(ok=True))
        if p == '/api/control':
            o = json.loads(b)
            a = o.get('action')
            if a == 'func': FUNC[0] = int(o.get('seconds', 0))
            elif a == 'bridge_mode': BRIDGE['mode'] = bool(o.get('on', o.get('seconds', 0)))
            elif a == 'bg_record':
                bg['secs'] = o.get('seconds', 10)
                bg['rec_until'] = time.time() + min(4, bg['secs'])
                def done():
                    time.sleep(min(4, bg['secs']))
                    bg['data'] = [[x * 0.5 for x in s] for s in spectra()[:3]]
                threading.Thread(target=done, daemon=True).start()
            elif a == 'guide_take': guide_take(int(o['seconds']))
            elif a == 'pump_mag': GD['mag_skip'] = bool(int(o['seconds']))
            elif a == 'guide_mode' and GD['step'] == 0: GD['want_ex'] = bool(int(o['seconds']))
            elif a == 'guide_cancel': GD['step'] = 1
            elif a == 'guide_timer': GD['cnt'] = int(o['seconds'])
            elif a == 'guide_units' and GD['kind'] == 1 and not GD['express'] and not any('v' in p for p in GD['pts']) and 1 <= int(o['seconds']) <= 4: GD.update(units=int(o['seconds']), pts=[{} for _ in range(int(o['seconds']))])
            elif a == 'guide_point': GD.update(pt=int(o['seconds']), step=1)
            elif a == 'mag_rec': MAG['rec'] = not MAG['rec']; MAG['n'] = MAG['n'] + 1000 if not MAG['rec'] else 0
            elif a == 'bg_clear': bg['data'] = None
            elif a == 'bg_sub': bg['sub'] = bool(o.get('on'))
            return self.js(dict(ok=True))
        self.js(dict(ok=True))

    def websocket(self):
        key = self.headers['Sec-WebSocket-Key']
        acc = base64.b64encode(hashlib.sha1((key + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()).decode()
        self.send_response(101)
        self.send_header('Upgrade', 'websocket')
        self.send_header('Connection', 'Upgrade')
        self.send_header('Sec-WebSocket-Accept', acc)
        self.end_headers()
        sock = self.connection
        sock.settimeout(0.05)
        t_next, ph = 0, 0.0
        live_next, tick, w_next = 0, 0, 0
        try:
            while True:
                try:
                    if not sock.recv(4096):
                        return
                except socket.timeout:
                    pass
                now = time.time()
                w_gate = now >= w_next
                if w_gate:
                    w_next = now + 0.1
                    n = 160
                    wave = []
                    for i in range(n):
                        t = ph + i / RATE
                        wave += [0.03 * math.sin(2 * math.pi * FR * t) + 0.002 * random.gauss(0, 1),
                                 0.02 * math.sin(2 * math.pi * 10 * t), 1 + 0.002 * random.gauss(0, 1)]
                    ph += n / RATE
                    sock.sendall(ws_frame(b'W\x00' + struct.pack('<HfI', n, 1597.2, int(round((ph - n / RATE) * RATE))) + struct.pack('<%df' % len(wave), *wave), False))
                if now >= t_next:
                    t_next = now + 1.28
                    sock.sendall(ws_frame(json.dumps(metrics(), ensure_ascii=False).encode(), True))
                    arrs = spectra()
                    sock.sendall(ws_frame(b'S' + bytes([len(arrs)]) + struct.pack('<HffI', BINS, DF, 1597.2, seq) +
                                          b''.join(struct.pack('<%df' % BINS, *a) for a in arrs), False))
                if now >= live_next:
                    live_next = now + 0.1
                    fn = FUNC[0]
                    if fn == 1: m = dict(t='l', f=1, rpm=round(rpm_at(now), 1), echo=1, revs=int(now) % 9999, ok=1)
                    elif fn == 2:
                        d, b = snd_at(now); m = dict(t='l', f=2, dba=round(d, 1), cav=.3, bear=.55, imp=.2)
                        m['bd'] = [int(x * 2) for x in b]
                        fine_frame = bytes([ord('F'), 2]) + struct.pack('<HHH', 3, SH - 1, SH) + b''.join(struct.pack('<H', age) + bytes(int(round(v * 2)) for v in fine_at(now - age / 1000)) for age in (64, 32, 0))
                    elif fn == 6:
                        x, y, z = mag_at(now); m = dict(t='l', f=7, b=round(math.sqrt(x * x + y * y + z * z), 3), x=round(x, 3), y=round(y, 3), z=round(z, 3), ac=0, hz=0, ty=0, sat=0)
                    else: m = None
                    tick += 1
                    if m: sock.sendall(ws_frame(json.dumps(m).encode(), True))
                    if fn == 2 and m: sock.sendall(ws_frame(fine_frame, False))
                time.sleep(0.05)
        except (BrokenPipeError, ConnectionResetError, OSError):
            return


T0 = time.time()
print('Имитатор стика: http://localhost:%d  (Ctrl+C — стоп)' % ARGS.port)
ThreadingHTTPServer(('127.0.0.1', ARGS.port), H).serve_forever()
