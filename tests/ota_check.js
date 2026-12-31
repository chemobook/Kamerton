// The update check of the web page (main/web/index.html, otaFailed): a successful update must not show an error.
// Run by tests/run.sh; reads the function from the page so the test follows the real code.
const fs = require('fs');
const path = require('path');
const html = fs.readFileSync(path.join(__dirname, '..', 'main', 'web', 'index.html'), 'utf8');
const m = html.match(/function otaFailed\(s,want,old\)\{[^\n]*\}/);
if (!m) { console.error('otaFailed not found in index.html'); process.exit(1); }
const otaFailed = new Function(m[0] + '; return otaFailed;')();
let bad = 0, cases = 0;
function check(name, got, want) {
    cases++;
    if (got !== want) { bad++; console.error('FAIL ' + name + ': got ' + got + ', want ' + want); }
}
// old = version before the update, want = version uploaded (or '' for a manual file)
check('new version runs, nothing stale', otaFailed({ version: '0.3.8' }, '0.3.8', '0.3.7'), false);
check('new version runs, stale upd_failed from an earlier image', otaFailed({ version: '0.3.8', upd_failed: '0.3.6' }, '0.3.8', '0.3.7'), false);
check('new version runs, manual file, stale upd_failed', otaFailed({ version: '0.3.8', upd_failed: '0.3.6' }, '', '0.3.7'), false);
check('reinstall of the same version succeeded', otaFailed({ version: '0.3.8' }, '0.3.8', '0.3.8'), false);
check('image rejected, back on the old version', otaFailed({ version: '0.3.7', upd_failed: '0.3.8' }, '0.3.8', '0.3.7'), true);
check('image rejected, manual file', otaFailed({ version: '0.3.7', upd_failed: '0.3.8' }, '', '0.3.7'), true);
check('reinstall of the same version, rolled back', otaFailed({ version: '0.3.8', upd_failed: '0.3.8' }, '0.3.8', '0.3.8'), true);
check('manual file of the same version, rolled back', otaFailed({ version: '0.3.8', upd_failed: '0.3.8' }, '', '0.3.8'), true);
check('back on the old version, no reason given', otaFailed({ version: '0.3.7' }, '0.3.8', '0.3.7'), true);
check('back on the old version, manual file, no reason', otaFailed({ version: '0.3.7' }, '', '0.3.7'), false);
check('back on the old version, a stale upd_failed, wanted 0.3.8', otaFailed({ version: '0.3.7', upd_failed: '0.3.6' }, '0.3.8', '0.3.7'), true);
check('back on the old version, reinstall of it', otaFailed({ version: '0.3.7' }, '0.3.7', '0.3.7'), false);
// Release candidates (idf.py -DKMTN_BUILD_TAG=-c1): the device reports 0.5.3-c1, and the image header of a rejected
// candidate says the same (tools/version.cmake; tests/run.sh checks that header and device agree).
check('candidate reinstalled from a file, rolled back', otaFailed({ version: '0.5.3-c1', upd_failed: '0.5.3-c1' }, '', '0.5.3-c1'), true);
check('candidate reinstalled, rolled back', otaFailed({ version: '0.5.3-c1', upd_failed: '0.5.3-c1' }, '0.5.3-c1', '0.5.3-c1'), true);
check('candidate reinstalled, runs', otaFailed({ version: '0.5.3-c1' }, '0.5.3-c1', '0.5.3-c1'), false);
check('next candidate from a file, rolled back', otaFailed({ version: '0.5.3-c1', upd_failed: '0.5.3-c2' }, '', '0.5.3-c1'), true);
check('next candidate from a file, runs', otaFailed({ version: '0.5.3-c2', upd_failed: '0.5.3-c1' }, '', '0.5.3-c1'), false);
check('candidate to the release, rolled back', otaFailed({ version: '0.5.3-c1', upd_failed: '0.5.3' }, '0.5.3', '0.5.3-c1'), true);
check('candidate to the release, runs', otaFailed({ version: '0.5.3' }, '0.5.3', '0.5.3-c1'), false);
check('release to a candidate from a file, rolled back', otaFailed({ version: '0.5.3', upd_failed: '0.5.3-c1' }, '', '0.5.3'), true);
if (bad) process.exit(1);
console.log('ok: ' + cases + ' update-check cases');
