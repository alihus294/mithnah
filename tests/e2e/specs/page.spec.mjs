import { test, expect, submitPair, pairedPage, openDeckViaLibrary, tab } from '../harness/fixtures.mjs';
import { D, pageText } from '../harness/data.mjs';
import { readdirSync, readFileSync, statSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const webDir = join(dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'remote', 'web');

test('zero external requests: a full tour of every tab, command and screen stays on the wall origin', async ({ page, wall, net }) => {
  const origin = new URL(wall.url).origin;
  // pairing screen first (also loads every asset)
  await page.goto(wall.url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  const { code } = await wall.openPairing();
  await page.fill('#pair-code', code);
  await submitPair(page);
  await expect(page.locator('#conn')).toHaveText('متصل');
  for (const t of ['home', 'ctrl', 'lib', 'set']) await tab(page, t);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await page.click('#ss-next');
  await page.click('[data-rakahs="2"]');
  await tab(page, 'set');
  await page.fill('#city-q', 'الدمام');
  await page.click('#city-search');
  await page.fill('#ann-text', 'اختبار');
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ');
  await page.reload();
  await expect(page.locator('#conn')).toHaveText('متصل');

  expect(net.requests.length).toBeGreaterThan(3);
  for (const u of net.requests) {
    if (/^(data|blob|about):/.test(u)) continue;
    expect(new URL(u).origin, u).toBe(origin);
    expect(u, 'no query string, no fragment on any request').not.toMatch(/[?#]/);
  }
  const paths = [...new Set(net.requests.filter((u) => u.startsWith(origin)).map((u) => new URL(u).pathname))].sort();
  const served = readdirSync(webDir).filter((f) => statSync(join(webDir, f)).isFile() && /\.(html|css|js)$/.test(f)).map((f) => (f === 'index.html' ? '/' : `/${f}`));
  for (const p of paths) expect(served, p).toContain(p);
  // every socket is the wall's own /ws
  expect(net.sockets.length).toBeGreaterThan(0);
  for (const s of net.sockets) expect(s).toBe(`${origin.replace('http', 'ws')}/ws`);
});

test('the page response carries the CSP and the other S9 headers, and the page runs under them', async ({ page, wall }) => {
  const res = await page.goto(wall.url);
  const h = res.headers();
  expect(h['content-security-policy']).toBe(`default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self' ws://${new URL(wall.url).host}; base-uri 'none'; form-action 'none'; frame-ancestors 'none'`);
  expect(h['x-content-type-options']).toBe('nosniff');
  expect(h['referrer-policy']).toBe('no-referrer');
  expect(h['cache-control']).toBe('no-store');
  // the ws handshake (connect-src 'self') is allowed on the engine under test: pairing works end to end
  await pairedPage(page, wall);       // the net fixture fails the test on any CSP violation
});

test('no inline script, no inline style and no style attribute in the live DOM, in any tab', async ({ page, wall }) => {
  await pairedPage(page, wall);
  for (const t of ['home', 'ctrl', 'lib', 'set']) await tab(page, t);
  const r = await page.evaluate(() => ({
    inlineScripts: [...document.scripts].filter((s) => !s.src).length,
    styleTags: document.querySelectorAll('style').length,
    styleAttrs: document.querySelectorAll('[style]').length,
    dir: document.documentElement.dir, lang: document.documentElement.lang,
    externalLinks: [...document.querySelectorAll('[src],[href]')].map((e) => e.getAttribute('src') || e.getAttribute('href')).filter((u) => /^(https?:)?\/\//.test(u)),
  }));
  expect(r).toEqual({ inlineScripts: 0, styleTags: 0, styleAttrs: 0, dir: 'rtl', lang: 'ar', externalLinks: [] });
});

test('all buttons and inputs are large touch targets in every tab', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  const small = [];
  for (const t of ['home', 'ctrl', 'lib', 'set']) {
    await tab(page, t);
    if (t === 'set') { await page.locator('#coords-box summary').click(); }
    const found = await page.evaluate(() => [...document.querySelectorAll('button, input:not([type=checkbox]), textarea, summary, .nav__btn')]
      .filter((e) => e.offsetParent !== null)
      .map((e) => { const r = e.getBoundingClientRect(); return { id: e.id || e.className || e.tagName, w: Math.round(r.width), h: Math.round(r.height) }; })
      .filter((x) => x.h < 52 || x.w < 52));
    small.push(...found.map((x) => ({ tab: t, ...x })));
  }
  expect(small, 'targets under 52 px').toEqual([]);
});

test('the base text is large (at least 18 px) and nothing overflows the phone width', async ({ page, wall }) => {
  await pairedPage(page, wall);
  expect(await page.evaluate(() => parseFloat(getComputedStyle(document.body).fontSize))).toBeGreaterThanOrEqual(18);
  for (const t of ['home', 'ctrl', 'lib', 'set']) {
    await tab(page, t);
    const over = await page.evaluate(() => document.documentElement.scrollWidth - document.documentElement.clientWidth);
    expect(over, `horizontal overflow in ${t}`).toBeLessThanOrEqual(0);
  }
});

test('the page never asks for geolocation or a wake lock', async ({ page, wall, context }) => {
  await context.addInitScript(() => {
    window.__calls = [];
    if (navigator.geolocation) for (const k of ['getCurrentPosition', 'watchPosition']) navigator.geolocation[k] = function () { window.__calls.push(k); };
    if (navigator.wakeLock) navigator.wakeLock.request = function () { window.__calls.push('wakeLock'); return Promise.reject(new Error('no')); };
  });
  await pairedPage(page, wall);
  for (const t of ['home', 'ctrl', 'lib', 'set']) await tab(page, t);
  expect(await page.evaluate(() => window.__calls)).toEqual([]);
});

test('text from the wall is shown as text, never as markup', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'needs the mock to push hostile text');
  await pairedPage(page, wall);
  wall.mock.setDashboard({ announcement: { text: '<img src=x onerror="window.__pwn=1"> <b>x</b>', enabled: true }, location: { nameAr: '<script>window.__pwn=2</script>', lat: 1, lng: 1, cityId: null } });
  await tab(page, 'set');
  await expect(page.locator('#ann-text')).toHaveValue('<img src=x onerror="window.__pwn=1"> <b>x</b>');
  await expect(page.locator('#set-loc')).toHaveText('<script>window.__pwn=2</script>');
  expect(await page.evaluate(() => window.__pwn)).toBeUndefined();
  expect(await page.locator('#panel-set img, #panel-set b').count()).toBe(0);
});

test('an unknown path is a 404, a query string is refused, other methods are refused (wall side)', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'covers the mock stand-in of the HTTP rules the page relies on');
  const base = wall.url;
  expect((await page.request.get(`${base}nothing`)).status()).toBe(404);
  expect((await page.request.get(`${base}?x=1`)).status()).toBe(400);
  expect((await page.request.post(base)).status()).toBe(405);
});

test('the Arabic-Indic UI digits: page numbers and counts', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-page')).toContainText(pageText(1, D.kumayl.pages));
});

// F10 of the page review: the tab bar is hidden on the pairing screen and measures 0 there; that is no height to keep. The default stays until the bar shows, and then the variable
// holds the bar's real height (the toast and the room under the content use it).
test('the tab bar height variable is not written as 0 while the bar is hidden, and holds the real height once it shows', async ({ page, wall }) => {
  await page.goto(wall.url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  const before = await page.evaluate(() => getComputedStyle(document.documentElement).getPropertyValue('--nav-h').trim());
  expect(before).not.toBe('0px');
  expect(before).not.toBe('');
  await pairedPage(page, wall);
  await expect.poll(() => page.evaluate(() => getComputedStyle(document.documentElement).getPropertyValue('--nav-h').trim())).toBe(
    await page.evaluate(() => Math.ceil(document.querySelector('.nav').getBoundingClientRect().height) + 'px'));
});
