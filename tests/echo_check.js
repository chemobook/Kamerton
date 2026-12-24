// Tests of tools/echo/echo.js on simulated recordings. Run by tests/run.sh, or: node tests/echo_check.js
// The simulation is a model, not a measurement: what a real pipe does is for the trial on hardware.
const E = require('../tools/echo/echo.js');
const FS = E.FS;

let seed = 12345;
function rnd() { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; }
function gauss() { return Math.sqrt(-2 * Math.log(rnd() + 1e-12)) * Math.cos(2 * Math.PI * rnd()); }

// A recording of one playback. p: dist (m), tempC, echoAmp (of the direct), noise (rms, of full scale),
// pump (amplitude of a 100-400 Hz machinery hum), holes [{dist, amp}], ppm (phone clock), jitter (s, surface motion),
// dirAmp (direct peak, of full scale), noEcho, mouth (re-reflection from the tube mouth, of the echo).
function simulate(p) {
  p = Object.assign({ tempC: 20, echoAmp: 0.03, noise: 0.01, pump: 0, holes: [], ppm: 0, jitter: 0,
                      dirAmp: 0.4, mouth: -0.4, dur: 3.0, spk: true }, p);
  const c = E.soundSpeed(p.tempC), N = E.nextPow2(Math.round(p.dur * FS));
  const ch = E.chirp(FS);
  const sr = new Float64Array(N), si = new Float64Array(N);
  sr.set(ch); E.fft(sr, si, false);
  const re = new Float64Array(N), im = new Float64Array(N);
  const add = (t, a) => {                 // a copy of the sweep delayed by t seconds (fractional), amplitude a
    for (let k = 0; k <= N / 2; k++) {
      const ph = -2 * Math.PI * k / N * FS * t, cr = Math.cos(ph), ci = Math.sin(ph);
      let xr = sr[k], xi = si[k];
      if (p.spk) {                        // a phone speaker: weak below ~450 Hz, rolls off above 3.5 kHz
        const f = k / N * FS, hp = (f / 450) ** 2 / (1 + (f / 450) ** 2), lp = 1 / (1 + (f / 3500) ** 4);
        xr *= hp * lp; xi *= hp * lp;
      }
      re[k] += a * (xr * cr - xi * ci); im[k] += a * (xr * ci + xi * cr);
    }
  };
  const lead = 0.2 + 0.0003 * rnd();      // the stick does not know when the phone starts
  const rep = 0.6 * (1 + p.ppm * 1e-6);
  for (let s = 0; s < 4; s++) {
    const t0 = lead + s * rep, tau = 2 * p.dist / c + (p.jitter ? p.jitter * gauss() : 0);
    add(t0, 1);
    if (!p.noEcho) {
      add(t0 + tau, p.echoAmp);
      add(t0 + 2 * tau, p.echoAmp * p.mouth);
    }
    p.holes.forEach(h => add(t0 + 2 * h.dist / c, h.amp));
  }
  for (let k = 1; k < N / 2; k++) { re[N - k] = re[k]; im[N - k] = -im[k]; }
  re[N / 2] = 0; im[N / 2] = 0;
  E.fft(re, im, true);
  const n = Math.round(p.dur * FS), x = new Float64Array(n);
  let mx = 0;
  for (let i = 0; i < n; i++) { x[i] = re[i] / N; mx = Math.max(mx, Math.abs(x[i])); }
  const g = p.dirAmp / mx;
  const out = new Int16Array(n);
  let lp1 = 0;
  for (let i = 0; i < n; i++) {
    let v = x[i] * g + p.noise * gauss();
    lp1 += 0.05 * (gauss() - lp1);        // brown-ish rumble of machinery
    v += p.pump * (Math.sin(2 * Math.PI * 120 * i / FS) + 0.5 * Math.sin(2 * Math.PI * 240 * i / FS + 1) + 2 * lp1);
    out[i] = Math.max(-32768, Math.min(32767, Math.round(v * 32767)));
  }
  return out;
}

let fails = 0, total = 0;
function check(name, cond, info) {
  total++;
  if (!cond) { fails++; console.log('FAIL', name, info === undefined ? '' : info); }
  else console.log('ok  ', name, info === undefined ? '' : info);
}

// 1. Accuracy over distance, quiet pipe.
{
  let worst = 0;
  for (const L of [0.6, 1, 2, 3.5, 5, 8, 10, 14, 18]) {
    const r = E.analyze(simulate({ dist: L }));
    const err = r.ok ? Math.abs(r.dist - L) : 9;
    worst = Math.max(worst, err);
    if (err > 0.02) console.log('   L', L, 'got', r.dist, r.reason);
  }
  check('accuracy 0.6..18 m, echo -30 dB, quiet', worst < 0.02, `worst error ${(worst * 100).toFixed(1)} cm`);
}

// 2. Temperature: ignoring a 35 C pipe costs 2.6 %, telling the right figure removes it.
{
  const rec = simulate({ dist: 10, tempC: 35 });
  const wrong = E.analyze(rec), right = E.analyze(rec, { tempC: 35 });
  check('temperature ignored: -2.6 % at 35 C (reads short)', Math.abs((wrong.dist - 10) / 10 + 0.0265) < 0.003, `${wrong.dist.toFixed(3)} m`);
  check('temperature given: error < 2 cm', Math.abs(right.dist - 10) < 0.02, `${right.dist.toFixed(3)} m`);
}

// 3. Calibration by a known length: scale factor absorbs speed of sound and the offset of the speaker.
{
  const ref = E.analyze(simulate({ dist: 4, tempC: 31 }));
  const scale = 4 / ref.dist;
  const r = E.analyze(simulate({ dist: 9, tempC: 31 }), { scale });
  check('calibrated on 4 m, measures 9 m at the wrong temperature', Math.abs(r.dist - 9) < 0.03, `${r.dist.toFixed(3)} m`);
}

// 4. Noise: a pump hum, white noise, a weak echo. Reports where it stops working.
{
  const rows = [];
  for (const [label, q] of [['quiet', { noise: 0.005, pump: 0 }], ['pump room', { noise: 0.02, pump: 0.05 }], ['loud pump', { noise: 0.03, pump: 0.2 }]]) {
    for (const amp of [0.1, 0.03, 0.01, 0.003]) {
      let good = 0; const n = 10;
      for (let i = 0; i < n; i++) {
        const L = 2 + 9 * rnd();
        const r = E.analyze(simulate(Object.assign({ dist: L, echoAmp: amp }, q)));
        if (r.ok && Math.abs(r.dist - L) < 0.03) good++;
      }
      rows.push({ label, amp, good: good + '/' + n });
    }
  }
  console.log('   detection (echo level vs direct, 10 random lengths 2..11 m):');
  console.table(rows);
  const mid = rows.find(r => r.label === 'pump room' && r.amp === 0.03);
  check('pump room, echo -30 dB: 10 of 10', mid.good === '10/10', mid.good);
}

// 5. Nothing there: no false length.
{
  let false_ = 0; const n = 40;
  for (let i = 0; i < n; i++) {
    const r = E.analyze(simulate({ dist: 5, noEcho: true, noise: 0.02, pump: 0.1 }));
    if (r.ok) false_++;
  }
  check('no echo at all: false lengths <= 1 of 40', false_ <= 1, false_ + '/40');
}

// 6. Side holes and joints give weaker echoes nearer than the surface.
{
  const r = E.analyze(simulate({ dist: 7, echoAmp: 0.04, holes: [{ dist: 2.2, amp: 0.006 }, { dist: 4.1, amp: 0.008 }] }));
  check('weak side echoes ignored, surface found', r.ok && Math.abs(r.dist - 7) < 0.02, r.dist && r.dist.toFixed(3));
  const w = E.analyze(simulate({ dist: 7, echoAmp: 0.02, holes: [{ dist: 3, amp: 0.02 }] }));
  check('a hole as strong as the surface: reported as several echoes', w.ok && w.dist === null && w.echoes.length >= 2 && w.reason === 'several echoes',
        w.echoes.map(e => e.dist.toFixed(2)).join(' / '));
}

// 7. Phone clock 100 ppm off, surface moving (swell): few cm.
{
  const a = E.analyze(simulate({ dist: 9, ppm: 100 }));
  check('phone clock +100 ppm', a.ok && Math.abs(a.dist - 9) < 0.02, a.dist && a.dist.toFixed(3));
  const b = E.analyze(simulate({ dist: 9, jitter: 0.0005 }));   // 0.5 ms = 8.6 cm of path
  check('surface moving +-8 cm: error no bigger than the motion', b.ok && Math.abs(b.dist - 9) < 0.12, b.dist && b.dist.toFixed(3));
}

// 7b. Yuri's pipes: 14 m, bends (small echoes), a few holes near the bottom that show when the tank is nearly empty.
{
  const bends = [{ dist: 3.1, amp: 0.004 }, { dist: 8.7, amp: 0.004 }];
  const full = E.analyze(simulate({ dist: 6, echoAmp: 0.03, holes: bends }));
  check('14 m pipe, tank half full (6 m): bends ignored', full.ok && Math.abs(full.dist - 6) < 0.02, full.dist && full.dist.toFixed(3));
  const holes = bends.concat([{ dist: 12.9, amp: 0.012 }, { dist: 13.2, amp: 0.012 }]);
  const empty = E.analyze(simulate({ dist: 13.8, echoAmp: 0.025, holes }));
  check('almost empty (13.8 m): holes at 12.9/13.2 m are weaker, all three echoes listed, bottom among them',
        empty.ok && empty.dist === null && empty.reason === 'several echoes' && empty.echoes.some(e => Math.abs(e.dist - 13.8) < 0.03),
        empty.echoes.map(e => e.dist.toFixed(2)).join(' / '));
  const hinted = E.analyze(simulate({ dist: 13.8, echoAmp: 0.025, holes }), { hint: 13.6 });
  check('same, the previous reading (13.6 m) only suggests the bottom, no final number', hinted.dist === null && Math.abs(hinted.echoes[hinted.suggest].dist - 13.8) < 0.03);
  const bad = E.analyze(simulate({ dist: 13.8, echoAmp: 0.012, holes: holes.map(h => ({ dist: h.dist, amp: h.amp * 1.5 })) }));
  console.log('   holes stronger than the bottom echo: found', bad.ok ? bad.echoes.map(e => e.dist.toFixed(2)).join(' / ') : bad.reason);
}

// 8. Too loud: the microphone clips, the analysis says so.
{
  const r = E.analyze(simulate({ dist: 5, dirAmp: 3 }));
  check('clipping flagged', r.clipped === true);
  const q = E.analyze(simulate({ dist: 5 }));
  check('no clipping flag at a normal level', q.clipped === false);
}

// 9. Silence and a recording with no sweeps.
{
  check('silence', E.analyze(new Int16Array(48000)).reason === 'silence');
  const noise = new Int16Array(48000).map(() => Math.round(gauss() * 300));
  check('noise only: no sweeps heard', !E.analyze(noise).ok);
}

// 10. Without the phone speaker shaping (flat): same answer.
{
  const r = E.analyze(simulate({ dist: 12, spk: false }));
  check('flat speaker', r.ok && Math.abs(r.dist - 12) < 0.02, r.dist && r.dist.toFixed(3));
}

console.log(fails ? `\n${fails} of ${total} FAILED` : `\nall ${total} passed`);
process.exit(fails ? 1 : 0);
