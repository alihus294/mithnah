import { readFileSync } from 'node:fs';
import { test as base, expect } from '@playwright/test';
import { createWall, WALL_KIND } from './walls.mjs';

export { expect, WALL_KIND };

/** Skip a spec that needs the mock's extra controls when running against the real testhost. */
export function requireMock(test) {
  test.skip(WALL_KIND !== 'mock', 'needs mock-only controls');
}

export const test = base.extend({
  // A fresh wall per test: no leftover devices, no per-IP limiter state.
  wall: async ({}, use) => {
    const wall = await createWall();
    await use(wall);
    await wall.stop();
  },

  // Network watch (autouse): every request and socket must stay on the wall's origin,
  // no CSP violation may be reported, and the mock must have seen no protocol violation.
  net: [async ({ page, wall }, use) => {
    const origin = new URL(wall.url).origin;
    const net = { requests: [], sockets: [], csp: [], consoleCsp: [], pageErrors: [] };
    page.on('request', (r) => net.requests.push(r.url()));
    page.on('websocket', (w) => net.sockets.push(w.url()));
    page.on('console', (m) => { if (/Content Security Policy|Refused to/i.test(m.text())) net.consoleCsp.push(m.text()); });
    page.on('pageerror', (e) => net.pageErrors.push(String(e)));
    await page.exposeFunction('__cspReport', (s) => net.csp.push(s));
    await page.addInitScript(() => {
      document.addEventListener('securitypolicyviolation', (e) => window.__cspReport(`${e.violatedDirective} ${e.blockedURI}`));
    });
    await use(net);
    const external = net.requests.filter((u) => !/^(data|blob|about):/.test(u) && new URL(u).origin !== origin);
    const wsOrigin = origin.replace(/^http/, 'ws');
    const extSockets = net.sockets.filter((u) => new URL(u).origin !== wsOrigin);
    expect(external, 'requests to other origins').toEqual([]);
    expect(extSockets, 'sockets to other origins').toEqual([]);
    expect(net.csp, 'CSP violations').toEqual([]);
    expect(net.consoleCsp, 'CSP console messages').toEqual([]);
    expect(net.pageErrors, 'uncaught page errors').toEqual([]);
    if (wall.kind === 'mock') expect(wall.mock.violations, 'protocol violations seen by the mock').toEqual([]);
  }, { auto: true }],
});

/** Tap «إقران» as a person does who has typed a name (ruling 738: an empty name is refused): fills the name field when it is empty, then taps. */
export async function submitPair(page, name = 'هاتف الإمام') {
  if (!(await page.inputValue('#pair-name'))) await page.fill('#pair-name', name);
  await page.click('#pair-submit');
}

/** Pair by the QR route: the URL fragment #p=<token>. Since UX-C15 the page stops on the pairing screen (name field shown) and pairs when «إقران» is tapped. */
export async function pairByFragment(page, wall, { name = 'هاتف الإمام' } = {}) {   // since ruling 738 the field starts empty and an empty name is refused: a test types one
  const { token } = await wall.openPairing();
  await page.goto(`${wall.url}#p=${token}`);
  await expect(page.locator('#screen-pair')).toBeVisible();
  if (name !== undefined) await page.fill('#pair-name', name);
  await page.click('#pair-submit');
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');
  return token;
}

/** Pair by typing the 6-digit code. `digits` converts the code first (e.g. to Arabic-Indic). */
export async function pairByCode(page, wall, { name = 'هاتف الإمام', convert = (s) => s } = {}) {
  const { code } = await wall.openPairing();
  await page.goto(wall.url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await page.fill('#pair-code', convert(code));
  if (name !== undefined) await page.fill('#pair-name', name);
  await page.click('#pair-submit');
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');
  return code;
}

/**
 * The phone views every page fix is proven in (ruling 359): a 360 px screen at the normal font and at 130 % and 200 % of it. Call phoneView(page, v)
 * BEFORE the first page.goto; the font scale is applied to the root element, as the phone's "larger text" setting does.
 */
export const PHONE_VIEWS = [
  { name: '360 px', width: 360, height: 740, font: 100 },
  { name: '360 px, 130 % font', width: 360, height: 740, font: 130 },
  { name: '360 px, 200 % font', width: 360, height: 740, font: 200 },
];
export async function phoneView(page, v) {
  await page.setViewportSize({ width: v.width, height: v.height });
  if (process.env.E2E_FONT) await useFont(page, process.env.E2E_FONT);   // `E2E_FONT="DejaVu Sans" npx playwright test`: every phone-page spec drawn in a wide system font (the CI runner draws DejaVu Sans)
  await page.addInitScript((pct) => {
    const apply = () => document.documentElement.style.setProperty('font-size', `${pct}%`, 'important');
    if (document.documentElement) apply();   // the init script can run before the root element exists
    else new MutationObserver((_, o) => { if (document.documentElement) { apply(); o.disconnect(); } }).observe(document, { childList: true });
  }, v.font);
}
/**
 * Nothing of the page is wider than the screen (no sideways scrolling at any font size). Measured against the CONFIGURED width, not window.innerWidth: Chromium grows innerWidth with
 * the content, so a page that overflowed compared equal to itself and the check could never fail there (the reviewer's T1; WebKit keeps innerWidth, which is why it found W1 first).
 */
export async function expectNoSidewaysScroll(page) {
  const w = page.viewportSize().width;
  const m = await page.evaluate(() => ({ scroll: document.documentElement.scrollWidth, inner: window.innerWidth }));
  expect(m.inner, 'the layout viewport is as wide as the screen (nothing made it grow)').toBe(w);
  expect(m.scroll, 'nothing is wider than the screen').toBeLessThanOrEqual(w + 1);
}

/**
 * The VISUAL order of the groups of a number inside `selector`: the left edge of each group, measured with Range.getClientRects on the rendered text, must grow
 * from the first group to the last (a number reads left to right). The string alone cannot show a bidi fault: `055 123 4567` was the right string and showed as
 * `4567 123 055` (B1). `groups` are the digit groups as shown, in logical order. Resolves to the left edges.
 */
export async function groupLefts(page, selector, groups) {
  return page.evaluate(({ selector, groups }) => {
    const root = document.querySelector(selector);
    const walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT);
    const nodes = [];
    for (let n = walker.nextNode(); n; n = walker.nextNode()) nodes.push(n);   // a number may be a link of its own (ruling 739): the groups are searched in the text nodes in order
    const lefts = [];
    let ni = 0, from = 0;
    for (const g of groups) {
      let at = -1;
      while (ni < nodes.length && (at = nodes[ni].data.indexOf(g, from)) < 0) { ni++; from = 0; }
      if (ni >= nodes.length) return null;
      const r = document.createRange();
      r.setStart(nodes[ni], at); r.setEnd(nodes[ni], at + g.length);
      lefts.push(r.getBoundingClientRect().left);
      from = at + g.length;
    }
    return lefts;
  }, { selector, groups });
}
export async function expectGroupsLeftToRight(page, selector, groups) {
  const lefts = await groupLefts(page, selector, groups);
  expect(lefts, `the groups ${groups.join(' | ')} are in ${selector}`).not.toBeNull();
  for (let i = 1; i < lefts.length; i++) expect(lefts[i], `group ${i + 1} (${groups[i]}) is right of group ${i} (${groups[i - 1]}): ${lefts.join(', ')}`).toBeGreaterThan(lefts[i - 1]);
}

/** The words of a line in reading order (right to left): each next one's left edge is to the left of the one before. `groups` in logical order. */
export async function expectGroupsRightToLeft(page, selector, groups) {
  const lefts = await groupLefts(page, selector, groups);
  expect(lefts, `the groups ${groups.join(' | ')} are in ${selector}`).not.toBeNull();
  for (let i = 1; i < lefts.length; i++) expect(lefts[i], `${groups[i]} is left of ${groups[i - 1]}: ${lefts.join(', ')}`).toBeLessThan(lefts[i - 1]);
}

export const toArabic = (s) => String(s).replace(/[0-9]/g, (d) => '٠١٢٣٤٥٦٧٨٩'[d]);
export const toPersian = (s) => String(s).replace(/[0-9]/g, (d) => '۰۱۲۳۴۵۶۷۸۹'[d]);

export async function tab(page, name) { await page.click(`#tab-${name}`); await expect(page.locator(`#panel-${name}`)).toBeVisible(); }

/** Pair (fragment route) and land on the app. Returns the pair token. */
export async function pairedPage(page, wall) { return pairByFragment(page, wall); }

/** Open a deck on the wall from the library tab: search for it (unvoweled), tap the result. `deck` is an entry of data.mjs. */
export async function openDeckViaLibrary(page, deck) {
  await tab(page, 'lib');
  await page.click(`[data-libtab="${deck.kind}"]`);
  await page.fill('#lib-search', deck.query);
  const item = page.locator('#lib-list .item', { hasText: deck.title });
  await expect(item).toHaveCount(1);
  await item.click();
  await expect(page.locator('#toast')).toContainText('فُتح على الشاشة');
  await expect(page.locator('#panel-ctrl')).toBeVisible();   // UX-C17: a dua that opened shows its controls
  await page.waitForTimeout(await page.evaluate(() => window.MithnahCore.TIME_CARD_TAP_GAP_MS) + 50);   // the double-tap length in which the controls ignore a press
  await tab(page, 'lib');
  await page.fill('#lib-search', '');
}

/** Choose a city in the search results: since UX-C2 the first tap arms the result and the second one sets it. */
export async function chooseCity(item) {
  await item.click();
  await waitOutTwoTapGap(item.page());
  await item.click();
}

/** Ruling 737: a second tap sooner than the page's shortest gap is ignored, so a test that confirms waits that gap (read from the page) between the two taps. */
export async function waitOutTwoTapGap(page) {
  const gap = await page.evaluate(() => window.MithnahCore.TWO_TAP_MIN_GAP_MS);
  await page.waitForTimeout(gap + 150);
}

/** P-1: the next press of the same previous/next button, after the page's gap (read from the page). */
export async function stepAgain(page, selector) {
  await page.waitForTimeout(await page.evaluate(() => window.MithnahCore.NAV_TAP_GAP_MS) + 50);
  await page.click(selector);
}

/** The page's clock, paused: from here time moves only by page.clock.fastForward, so the specs about the one-second guard and the ten-second window cannot be moved by a slow runner (N5).
 *  Taps that must pass the one-second guard then fast-forward past it instead of waiting (a real wait would not move this clock). */
export async function pauseClock(page) {
  await page.clock.install();
  await page.clock.pauseAt(new Date(Date.now() + 5000));   // 5 s ahead: a stalled runner must not find the target already in the past
}

/** First tap arms, the gap passes, the second tap acts. */
export async function confirmTap(page, selector) {
  await page.click(selector);
  await waitOutTwoTapGap(page);
  await page.click(selector);
}

/**
 * Puts `selector`'s element half behind the fixed tab bar and returns the tap point on its visible upper half (N1, R3 of the page review). The page cannot be scrolled far enough to do it
 * (at the top of a tab the content cannot move down), so the viewport is made just short enough that the bar's top cuts the element through the middle. `halfBehind` is measured, not assumed.
 */
export async function putHalfBehindTheBar(page, selector) {
  await page.evaluate(() => window.scrollTo(0, 0));
  const g = await page.evaluate((sel) => {
    const r = document.querySelector(sel).getBoundingClientRect();
    return { top: r.top + window.scrollY, h: r.height, navH: document.querySelector('.nav').getBoundingClientRect().height, w: window.innerWidth };
  }, selector);
  await page.setViewportSize({ width: g.w, height: Math.round(g.top + g.h / 2 + g.navH) });
  return page.evaluate((sel) => {
    const e = document.querySelector(sel), r = e.getBoundingClientRect(), navTop = document.querySelector('.nav').getBoundingClientRect().top;
    return { x: r.left + r.width / 2, y: r.top + r.height / 4, navTop, halfBehind: r.top < navTop - 1 && r.bottom > navTop + 1 };
  }, selector);
}

/**
 * Draws the page in a named system font instead of its own stack (the runner has other fonts than a phone has, and a phone can have any). Set through the CSSOM so the page's
 * no-inline-style rule is not touched. Call before the first navigation. Fonts that are on both this machine and the CI runner: «DejaVu Sans» (wide letters, what the runner's
 * default resolves to), «DejaVu Sans Mono» (the widest case).
 */
export async function useFont(page, family) {
  await page.addInitScript((f) => {
    const s = new CSSStyleSheet();
    s.replaceSync(`:root { --font: "${f}"; } html, body, button, input, textarea, select { font-family: "${f}" !important; }`);
    document.adoptedStyleSheets = [...document.adoptedStyleSheets, s];
  }, family);
}

/** The same, for a font FILE (the bundled ones in app/fonts/data): loaded through the FontFace API from its bytes, so the page's font-src rule is not involved. */
export async function useFontFile(page, family, file) {
  const b64 = readFileSync(file).toString('base64');
  await page.addInitScript(({ family, b64 }) => {
    const bytes = Uint8Array.from(atob(b64), (c) => c.charCodeAt(0));
    const face = new FontFace(family, bytes.buffer);
    document.fonts.add(face);
    face.load();
    const s = new CSSStyleSheet();
    s.replaceSync(`:root { --font: "${family}"; } html, body, button, input, textarea, select { font-family: "${family}" !important; }`);
    document.adoptedStyleSheets = [...document.adoptedStyleSheets, s];
  }, { family, b64 });
}

/** The premise of a font test: the family really is drawn. A family that is not installed would fall back silently and the test would pass for the wrong font; here its Latin text must
 * measure differently from the generic fallbacks, so a missing font fails loudly. */
export async function expectFontDrawn(page, family) {
  await page.evaluate(() => document.fonts.ready);
  // a font loaded from a file (useFontFile) is drawn once the FontFace says it is loaded
  const loaded = await page.evaluate((f) => [...document.fonts].some((x) => x.family.replace(/"/g, '') === f && x.status === 'loaded'), family);
  if (loaded) return;
  const w = await page.evaluate((f) => {
    const c = document.createElement('canvas').getContext('2d'), s = 'Hamburgefonstiv 0123456789 mmmmWWWW';
    const m = (font) => { c.font = font; return c.measureText(s).width; };
    return { it: m(`24px "${f}", serif`), serif: m('24px "__none__", serif'), mono: m('24px "__none__", monospace') };
  }, family);
  expect(Math.abs(w.it - w.serif), family + ' is drawn (not the serif fallback)').toBeGreaterThan(0.5);
  if (!/mono/i.test(family)) expect(Math.abs(w.it - w.mono), family + ' is drawn (not the monospace fallback)').toBeGreaterThan(0.5);   // a mono family may be the machine's monospace default
}
