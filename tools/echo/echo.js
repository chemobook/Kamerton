// Echo ranging in a pipe: the phone plays short sweeps, the stick's microphone records them,
// this code finds the delay between the direct sound and the echo from the surface.
// Pure maths, no DOM: runs in the page (the phone does the work, the stick only records)
// and in node for the tests. Model, limits and numbers: DESIGN.md.
(function (root) {
'use strict';

const FS = 16000;                       // the stick's microphone rate
const DEF = {
  f0: 500, f1: 2500,                    // Hz: below the first cross mode of a 70 mm pipe (~2.9 kHz), above the phone speaker's weak bass
  dur: 0.25,                            // s per sweep: time-bandwidth product 500, ~27 dB of matched-filter gain
  rep: 0.6,                             // s between sweeps (longer than the sweep plus the echo of a 40 m pipe)
  shots: 4,
  minDist: 0.5, maxDist: 20,            // m: the sweep resolves ~9 cm; closer than 0.5 m the direct sidelobes hide the echo
  peakFrac: 0.35,                       // an echo counts when it is at least this share of the strongest one
  snrMin: 6,                            // the echo must stand this many times above the noise floor of the envelope
};

// Speed of sound in dry air, m/s (Cramer's simple form is good to 0.1 % in 0..40 C).
function soundSpeed(tC) { return 331.3 + 0.606 * tC; }

function nextPow2(n) { let p = 1; while (p < n) p <<= 1; return p; }

// In-place radix-2 FFT. inverse: unscaled, caller divides by n.
function fft(re, im, inverse) {
  const n = re.length;
  for (let i = 1, j = 0; i < n; i++) {
    let bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) { let t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
  }
  for (let len = 2; len <= n; len <<= 1) {
    const ang = 2 * Math.PI / len * (inverse ? 1 : -1);
    const wr = Math.cos(ang), wi = Math.sin(ang);
    for (let i = 0; i < n; i += len) {
      let cr = 1, ci = 0;
      for (let k = 0; k < len / 2; k++) {
        const a = i + k, b = a + len / 2;
        const xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
        re[b] = re[a] - xr; im[b] = im[a] - xi; re[a] += xr; im[a] += xi;
        const t = cr * wr - ci * wi; ci = cr * wi + ci * wr; cr = t;
      }
    }
  }
}

// One sweep: a linear chirp f0..f1 with a Hann-tapered start and end (low sidelobes). fs is the
// rate of whoever plays it (the phone: 44100 or 48000); the analysis uses the same function at FS.
function chirp(fs, o) {
  o = Object.assign({}, DEF, o);
  const n = Math.round(o.dur * fs), k = (o.f1 - o.f0) / o.dur;
  const out = new Float32Array(n);
  for (let i = 0; i < n; i++) {
    const t = i / fs;
    out[i] = Math.sin(2 * Math.PI * (o.f0 * t + 0.5 * k * t * t)) * (0.5 - 0.5 * Math.cos(2 * Math.PI * i / (n - 1)));
  }
  return out;
}

// The whole playback: `shots` sweeps `rep` apart, 0.2 s of silence first.
function playback(fs, o) {
  o = Object.assign({}, DEF, o);
  const c = chirp(fs, o), lead = Math.round(0.2 * fs), step = Math.round(o.rep * fs);
  const out = new Float32Array(lead + step * o.shots);
  for (let s = 0; s < o.shots; s++) out.set(c, lead + s * step);
  return out;
}

// Matched filter: |analytic cross-correlation| of rec with the sweep, sample i = a sweep that starts at i.
function matched(rec, o) {
  const ref = chirp(FS, o);
  const N = nextPow2(rec.length + ref.length);
  const ar = new Float64Array(N), ai = new Float64Array(N), br = new Float64Array(N), bi = new Float64Array(N);
  ar.set(rec); br.set(ref);
  fft(ar, ai, false); fft(br, bi, false);
  // correlation = A * conj(B); keep positive frequencies only: the analytic signal, so |.| is the envelope
  for (let k = 0; k < N; k++) {
    const r = ar[k] * br[k] + ai[k] * bi[k], i = ai[k] * br[k] - ar[k] * bi[k];
    const w = k === 0 || k === N / 2 ? 1 : (k < N / 2 ? 2 : 0);
    ar[k] = r * w; ai[k] = i * w;
  }
  fft(ar, ai, true);
  const env = new Float32Array(rec.length);
  for (let i = 0; i < rec.length; i++) env[i] = Math.hypot(ar[i], ai[i]) / N;
  return env;
}

// Peak position to a fraction of a sample (parabola through the three points around it).
function refine(e, i) {
  if (i <= 0 || i >= e.length - 1) return i;
  const a = e[i - 1], b = e[i], c = e[i + 1], d = a - 2 * b + c;
  return d === 0 ? i : i + 0.5 * (a - c) / d;
}

function median(a) { const s = Array.from(a).sort((x, y) => x - y); return s[s.length >> 1] || 0; }

// rec: Float32Array / Int16Array at FS, the stick's recording of the whole playback.
// opts: tempC (default 20), scale (calibration factor, default 1), offset (m, default 0), hint (previous reading, m).
// Returns { ok, dist, delay, snr, echoes: [{dist, level}], suggest, clipped, direct, reason }.
// dist is null when there are several echoes (reason 'several echoes'): the caller shows them all.
function analyze(rec, opts) {
  const o = Object.assign({}, DEF, opts);
  const c = soundSpeed(o.tempC === undefined ? 20 : o.tempC);
  const scale = o.scale || 1, offset = o.offset || 0;
  const res = { ok: false, dist: null, delay: null, snr: 0, echoes: [], clipped: false, direct: 0, reason: '' };
  const x = new Float32Array(rec.length);
  let mx = 0, clip = 0;
  const big = rec instanceof Int16Array ? 32767 : 1;
  for (let i = 0; i < rec.length; i++) {
    x[i] = rec[i] / big; mx = Math.max(mx, Math.abs(x[i]));
    if (Math.abs(rec[i]) >= 0.999 * big) clip++;
  }
  res.clipped = clip >= 3;     // a few samples at the rail already bend the sweep
  if (mx === 0) { res.reason = 'silence'; return res; }
  const env = matched(x, o);
  // The direct sound: the strongest peak; the other shots follow at multiples of `rep`.
  const rep = Math.round(o.rep * FS), tol = Math.round(0.01 * FS);
  let i0 = 0;
  for (let i = 1; i < env.length; i++) if (env[i] > env[i0]) i0 = i;
  // that peak may be shot 2 or 3: step back to the first
  while (i0 - rep > -tol) i0 -= rep;
  const maxLag = Math.round(2 * o.maxDist / c * FS), minLag = Math.round(2 * o.minDist / c * FS);
  const shots = [];
  for (let s = 0; s < o.shots; s++) {
    const c0 = i0 + s * rep;
    if (c0 - tol < 0 || c0 + maxLag + tol >= env.length) break;
    let p = Math.max(0, c0 - tol);
    for (let i = p; i <= c0 + tol; i++) if (env[i] > env[p]) p = i;
    shots.push(p);
  }
  if (shots.length < 2) { res.reason = 'no sweeps heard'; return res; }
  const peak0 = shots.map(p => env[p]);
  res.direct = Math.max(...peak0);
  if (res.direct < 2 * median(env) + 1e-9) { res.reason = 'no sweeps heard'; return res; }
  // average the envelopes of the shots, each aligned on its own direct peak and scaled by it
  const L = maxLag + 1;
  const avg = new Float32Array(L);
  shots.forEach((p, s) => { for (let k = 0; k < L; k++) avg[k] += env[p + k] / peak0[s] / shots.length; });
  // noise floor of the averaged envelope beyond the possible echo: the median of its quiet part
  const lo = Math.min(minLag, L - 1);
  const floor = median(avg.subarray(lo)) + 1e-9;
  // local maxima in the search window
  const peaks = [];
  for (let k = Math.max(lo, 1); k < L - 1; k++)
    if (avg[k] > avg[k - 1] && avg[k] >= avg[k + 1] && avg[k] > o.snrMin * floor) peaks.push(k);
  if (!peaks.length) { res.reason = 'no echo'; return res; }
  const top = Math.max(...peaks.map(k => avg[k]));
  const keep = peaks.filter(k => avg[k] >= o.peakFrac * top);
  // one peak per ~2 sweep resolutions: neighbours of a strong one are its ripple
  const sep = Math.round(FS / (o.f1 - o.f0) * 2);
  const list = [];
  keep.forEach(k => { const last = list[list.length - 1]; if (last && k - last.k < sep) { if (avg[k] > avg[last.k]) last.k = k; } else list.push({ k }); });
  // A repeat of the surface echo (the sound bounces off the open mouth and comes again at 2x, 3x the
  // delay, weaker) is not a second candidate. Limit: a real echo at exactly twice a hole's delay is
  // taken for a repeat when it is weaker than that hole (see DESIGN.md).
  for (let i = list.length - 1; i > 0; i--)
    for (let j = 0; j < i; j++) {
      const r = list[i].k / list[j].k, m = Math.round(r);
      if (m >= 2 && m <= 3 && Math.abs(r - m) < 0.02 * m && avg[list[i].k] < avg[list[j].k]) { list.splice(i, 1); break; }
    }
  res.echoes = list.map(e => {
    const d = (refine(avg, e.k)) / FS;
    return { dist: (d * c / 2) * scale + offset, level: avg[e.k] };
  });
  // Several echoes: no single answer. All are listed and `dist` stays null (the page says "check with a tape").
  // The previous reading (o.hint, m) only marks the nearest one as `suggest`: filling a tank moves the
  // level fast, a confident wrong number is worse than none.
  const several = list.length > 1;
  let pick = 0;
  if (several && o.hint !== undefined)
    res.echoes.forEach((e, i) => { if (Math.abs(e.dist - o.hint) < Math.abs(res.echoes[pick].dist - o.hint)) pick = i; });
  const first = list[pick];
  res.delay = refine(avg, first.k) / FS;
  if (several) res.suggest = o.hint !== undefined ? pick : -1;
  else res.dist = res.echoes[0].dist;
  res.snr = avg[first.k] / floor;
  res.ok = true;
  res.profile = avg;   // averaged envelope, 0 = the direct sound: for the page's chart
  if (list.length > 1) res.reason = 'several echoes';
  return res;
}

const api = { FS, DEF, soundSpeed, fft, chirp, playback, matched, analyze, nextPow2 };
if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.Echo = api;
})(typeof self !== 'undefined' ? self : this);
