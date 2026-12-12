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

/** Pair by the QR route: the URL fragment #p=<token>. */
export async function pairByFragment(page, wall) {
  const { token } = await wall.openPairing();
  await page.goto(`${wall.url}#p=${token}`);
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');
  return token;
}

/** Pair by typing the 6-digit code. `digits` converts the code first (e.g. to Arabic-Indic). */
export async function pairByCode(page, wall, { name, convert = (s) => s } = {}) {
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
  await page.fill('#lib-search', '');
}
