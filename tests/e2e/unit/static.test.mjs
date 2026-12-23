// Static rules for remote/web (CSP-compatible, no external requests, no forbidden APIs, size budget).
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readdirSync, readFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { gzipSync } from 'node:zlib';

const dir = join(dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'remote', 'web');
const files = readdirSync(dir).filter((f) => /\.(html|css|js|svg|png|ico|woff2|json|webmanifest)$/.test(f));
const read = (f) => readFileSync(join(dir, f), 'utf8');
const stripComments = (s) => s.replace(/\/\*[\s\S]*?\*\//g, '').replace(/^\s*\/\/.*$/gm, '');

test('exactly the expected flat file set, plain ASCII names (the server embeds and serves these)', () => {
  assert.deepEqual(files.sort(), ['app.css', 'app.js', 'core.js', 'index.html']);
});

test('total size is within 150 KB', () => {
  const total = files.reduce((a, f) => a + readFileSync(join(dir, f)).length, 0);
  assert.ok(total <= 150 * 1024, `total ${total}`);
  for (const f of files) assert.ok(readFileSync(join(dir, f)).length <= 512 * 1024);
  assert.ok(gzipSync(Buffer.from(files.map(read).join(''))).length < total);
});

test('html: no inline script, no inline style, no style attribute, no external reference', () => {
  const h = read('index.html');
  assert.ok(!/<script(?![^>]*\bsrc=)[^>]*>/i.test(h), 'inline <script>');
  assert.ok(!/<style[\s>]/i.test(h), 'inline <style>');
  assert.ok(!/\sstyle\s*=/i.test(h), 'style attribute');
  assert.ok(!/\son[a-z]+\s*=/i.test(h), 'inline event handler');
  assert.ok(!/(href|src|action)\s*=\s*["']?(https?:)?\/\//i.test(h), 'external URL');
  assert.ok(!/\?v=|\.(js|css)\?/.test(h), 'query string on an asset URL');
  for (const m of h.matchAll(/(?:src|href)="([^"]+)"/g)) assert.ok(/^(\/[a-z.]+|data:,)$/.test(m[1]), `unexpected URL ${m[1]}`);
  assert.match(h, /<html lang="ar" dir="rtl">/);
});

test('css: no import, no external url(), no font download', () => {
  const c = stripComments(read('app.css'));
  assert.ok(!/@import|@font-face/.test(c));
  assert.ok(!/url\(/.test(c));
});

test('js: no innerHTML/eval/document.write, no geolocation, no wake lock, no http(s) URLs, no token in URLs', () => {
  for (const f of ['app.js', 'core.js']) {
    const s = stripComments(read(f));
    for (const bad of [/innerHTML/, /outerHTML/, /insertAdjacentHTML/, /\beval\s*\(/, /new Function/, /document\.write/, /geolocation/i, /wakeLock/i, /https?:\/\//, /XMLHttpRequest/, /\bfetch\s*\(/, /sendBeacon/, /importScripts/, /\bWorker\s*\(/, /setAttribute\(\s*['"]style/, /\.cssText/]) {
      assert.ok(!bad.test(s), `${f}: ${bad}`);
    }
  }
});

test('js: the pairing fragment is read and cleared first, and only the device token is stored', () => {
  const s = stripComments(read('app.js'));
  assert.match(s, /history\.replaceState/);
  const keys = [...s.matchAll(/ls(?:Set|Get|Del)\(([A-Z_]+)/g)].map((m) => m[1]);
  assert.deepEqual([...new Set(keys)].sort(), ['LS_NAME', 'LS_TOKEN']);
  assert.ok(!/sessionStorage|document\.cookie/.test(s));
  // the websocket URL is a fixed path with nothing appended
  assert.match(s, /host \+ '\/ws'/);
});

test('js: ES2015 only (no optional chaining, nullish, async, modules) for older phone browsers', () => {
  for (const f of ['app.js', 'core.js']) {
    const s = stripComments(read(f));
    assert.ok(!/\?\.[a-zA-Z(\[]/.test(s.replace(/'[^']*'|"[^"]*"/g, '')), `${f}: optional chaining`);
    assert.ok(!/\?\?/.test(s.replace(/'[^']*'|"[^"]*"/g, '')), `${f}: nullish`);
    assert.ok(!/\basync\b|\bawait\b|^\s*import\s|^\s*export\s/m.test(s), `${f}: async/modules`);
  }
});

test('the four removed settings (decision 3) are not on the page: no switch, no label, no command', () => {
  const all = files.map((f) => stripComments(read(f))).join('\n');
  for (const gone of [/autoLaunch/i, /kioskLock/i, /qiblaDisplay/i, /ramadanCountdown/i, /قبلة|القبلة/, /رمضان/, /التشغيل التلقائي|بدء التشغيل/, /قفل (الشاشة|الكشك)/]) {
    assert.ok(!gone.test(all), `still on the page: ${gone}`);
  }
  // the only switch on the settings tab is the announcement's own
  assert.deepEqual([...read('index.html').matchAll(/<input[^>]*type="checkbox"[^>]*>/g)].map((m) => /id="([^"]+)"/.exec(m[0])[1]), ['ann-enabled']);
});

// F13b of the page review (glossary R-TAN): the tanween of the fathatan is written after the alef, «اً» (تلقائياً), never «ًا». One spelling across the page.
test('the page writes the tanween after the alef (R-TAN), in html and in the script', () => {
  const bad = /\u064b\u0627(?![\u0621-\u064a\u064b-\u0652])/g;
  for (const f of ['index.html', 'app.js', 'core.js']) assert.deepEqual(read(f).match(bad), null, f);
});

// Ruling 768 (G46): the page says «أوقات الصلاة», never the retired «مواقيت»; this is the check that keeps a copied line from bringing the word back.
// Ruling 771: the sweep covers all of the page's files (it once looked at one file and was taken for the page), and the retired «شبكة المسجد» (G38) with it.
test('the page has no «مواقيت» and no «شبكة المسجد» left, in html, css and both scripts', () => {
  for (const f of ['index.html', 'app.css', 'app.js', 'core.js']) for (const word of ['مواقيت', 'شبكة المسجد']) assert.equal(read(f).includes(word), false, `${f}: ${word}`);
});

// Ruling 738 (M2) and ruling 771: the words 1.0.4 retired (GLOSSARY G01, G02, G22, G32, G36, G25, G46, G24, G39, G05, G16) stay out of the page's four files together, comments left out
// (the lint reads strings, not comments). The one place that must still name the old shape is the regex that recognises a name an older page invented («هاتف ٤٢٧»).
test('the page has none of the words 1.0.4 retired, in html, css and both scripts (comments aside)', () => {
  const words = ['هاتف', 'ربط', 'اربط', 'اقتران', 'فصل', 'فُصل', 'إنهاء العرض', 'شاشة سوداء', 'الشاشة سوداء', 'المتابعة مغلقة', 'مواعيد اليوم', 'أدعيتي', 'أعد المحاولة', 'القائم عليها', 'يُعتمد'];
  const code = (f) => read(f).replace(/<!--[\s\S]*?-->/g, '').replace(/\/\*[\s\S]*?\*\//g, '').replace(/(^|[\s;{}()])\/\/[^\n]*/g, '$1')
    .split('\n').filter((l) => !l.includes('[٠-٩]{3}')).join('\n');   // the legacy-name regex of core.js
  for (const f of ['index.html', 'app.css', 'app.js', 'core.js']) {
    const text = code(f);
    for (const w of words) assert.equal(text.includes(w), false, `${f}: ${w}`);
  }
});

// P-14: an engine without `inset-inline` must still place the tab bar and the toast across the screen. A-13: one spelling of «جارٍ».
test('the tab bar and the toast use left and right, and «جارٍ» is written one way', () => {
  const css = read('app.css');
  assert.equal(css.includes('inset-inline'), false);
  assert.match(css, /\.nav \{[^}]*\bleft: 0; right: 0;/);
  assert.match(css, /\.toast \{[^}]*\bleft: 14px; right: 14px;/);
  for (const f of ['app.js', 'core.js', 'index.html']) assert.equal(read(f).includes('جاري'), false, f);
});
