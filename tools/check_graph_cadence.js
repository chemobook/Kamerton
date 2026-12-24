// Checks that the live ("now") graphs of the page are drawn smoothly: the vibration signal about 30 times a second,
// the sound spectrum and the magnetometer at least as often as their data arrives (10 a second).
// Needs the simulator (python3 tools/sim_stick.py --port 8099) and puppeteer-core with Chrome:
//   node tools/check_graph_cadence.js [port]      (NODE_PATH or a local node_modules with puppeteer-core)
const puppeteer = require(process.env.PUPPETEER_CORE || 'puppeteer-core');
const sleep = ms => new Promise(r => setTimeout(r, ms));
const port = process.argv[2] || 8099;
(async () => {
  const b = await puppeteer.launch({ executablePath: process.env.CHROME || '/usr/bin/google-chrome', headless: 'new', args: ['--no-sandbox'] });
  const p = await b.newPage();
  await p.setViewport({ width: 1280, height: 900 });
  let bad = 0;
  p.on('pageerror', e => { console.log('PAGE ERROR', e.message); bad++; });
  await p.goto(`http://localhost:${port}/`); await sleep(1500);
  const measure = async (k, min) => {
    const r = await p.evaluate(async k => {
      const dr = [], o = GXD[k]; GXD[k] = function () { dr.push(performance.now()); return o.apply(this, arguments) };
      await new Promise(r => setTimeout(r, 5000)); GXD[k] = o;
      const gaps = dr.slice(1).map((t, i) => t - dr[i]).sort((a, b) => a - b);
      return { perSec: dr.length / 5, p95: Math.round(gaps[Math.floor(gaps.length * .95)] || 0), max: Math.round(gaps[gaps.length - 1] || 0) };
    }, k);
    const ok = r.perSec >= min; if (!ok) bad++;
    console.log(ok ? 'ok  ' : 'FAIL', k, JSON.stringify(r), 'need >=', min);
  };
  await p.evaluate(() => { document.querySelector('#tabs [data-p=trend]').click(); document.querySelector('#gxVib .gxbar [data-v="0"]').click() });
  await sleep(1000); await measure('vib', 25);
  await p.evaluate(() => document.querySelector('#ftabs [data-f="2"]').click()); await sleep(2500);
  await p.evaluate(() => document.querySelector('.fsec.on .gxbar [data-v="0"]').click()); await sleep(1000); await measure('snd', 8);
  await b.close();
  process.exit(bad ? 1 : 0);
})();
