#!/usr/bin/env node
// The machine scheme of «Замер вибрации» on a phone: measures the REAL boxes of the texts (getBoundingClientRect) in ru, en, de, fil
// at 360, 390 and 430 px wide, horizontal and vertical pump. Fails (exit 1) on: two texts of the scheme that touch, a text that touches
// a dot that is not its own, a text outside the picture, a list line wider than its box, a page wider than the screen.
//   python3 tools/sim_stick.py --port 8099 &      (the simulator serves main/web/index.html)
//   NODE_PATH=<dir with puppeteer-core>/node_modules node tools/check_phone_layout.js [http://localhost:8099/]
// Needs puppeteer-core and Chrome (CHROME=path to override). Not part of tests/run.sh: it needs a browser.
const puppeteer = require('puppeteer-core');
const URL = process.argv[2] || 'http://localhost:8099/';
const CHROME = process.env.CHROME || '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome';
const sleep = ms => new Promise(r => setTimeout(r, ms));
(async () => {
  const b = await puppeteer.launch({ executablePath: CHROME, headless: 'new', args: ['--no-sandbox'] });
  let bad = 0, checked = 0;
  for (const lang of ['ru', 'en', 'de', 'fil']) for (const w of [360, 390, 430]) {
    const p = await b.newPage();
    await p.setViewport({ width: w, height: 844, deviceScaleFactor: 1 });
    await p.evaluateOnNewDocument(l => { try { localStorage.setItem('vibro_lang', l) } catch (e) {} }, lang);
    await p.goto(URL, { waitUntil: 'load' }); await sleep(1800);
    const ctl = async (a, s) => { await p.evaluate(async (a, s) => { await fetch('/api/control', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Kamerton': '1' }, body: JSON.stringify({ action: a, seconds: s }) }) }, a, s); await sleep(1300) };
    await p.evaluate(() => document.querySelector('#ftabs [data-f="8"]').click()); await sleep(800);
    for (const [name, opt] of [['horizontal', 0], ['vertical', 1]]) {
      await ctl('guide_reset', 0); await ctl('guide_take', opt);
      await p.evaluate(() => { const d = document.getElementById('gHelp'); d.open = true; d.scrollIntoView() }); await sleep(500);
      const r = await p.evaluate(() => {
        const out = [], pic = document.getElementById('gHelpPic'); if (!pic) return { err: 'no scheme' };
        const svg = pic.querySelector('svg'), R = e => e.getBoundingClientRect(), box = R(svg);
        const hit = (a, c, m = 0) => a.left < c.right - m && c.left < a.right - m && a.top < c.bottom - m && c.top < a.bottom - m;
        const texts = [...svg.querySelectorAll('text')], dots = [...svg.querySelectorAll('circle')].filter(c => c.getAttribute('r') === '6.5');
        texts.forEach((t, i) => {
          const a = R(t); if (a.left < box.left - 0.5 || a.right > box.right + 0.5 || a.top < box.top - 0.5 || a.bottom > box.bottom + 0.5) out.push('text outside the picture: ' + t.textContent);
          texts.forEach((u, j) => { if (j > i && hit(a, R(u))) out.push('texts touch: ' + t.textContent + ' / ' + u.textContent) });
          dots.forEach((d, j) => { if (String(j + 1) !== t.textContent && hit(a, R(d))) out.push('text ' + t.textContent + ' on dot ' + (j + 1)) });
        });
        const dr = dots.map(R); dr.forEach((a, i) => dr.forEach((c, j) => { if (j > i && hit(a, c)) out.push('dots touch: ' + (i + 1) + '/' + (j + 1)) }));
        const lis = [...pic.querySelectorAll('.gleg li')]; if (lis.length !== 4) out.push('list has ' + lis.length + ' lines');
        lis.forEach(l => { if (l.scrollWidth > l.clientWidth + 1 || R(l).right > innerWidth) out.push('list line too wide: ' + l.textContent) });
        const de = document.documentElement; if (de.scrollWidth > innerWidth + 1) out.push('page wider than the screen: ' + de.scrollWidth + ' > ' + innerWidth);
        return { out, n: texts.length, names: lis.map(l => l.textContent) };
      });
      checked++;
      if (r.err || r.out.length) { bad++; console.log(`FAIL ${lang} ${w} ${name}:`, r.err || r.out.join('; ')) }
      else if (w === 390 && name === 'horizontal') console.log(`ok ${lang}: ${r.names.join(' | ')}`);
    }
    await p.close();
  }
  await b.close();
  console.log(`${checked} layouts checked, ${bad} with overlaps`);
  process.exit(bad ? 1 : 0);
})();
