import { test, expect, pairedPage, pairByFragment, tab, requireMock, openDeckViaLibrary } from '../harness/fixtures.mjs';
import { D, pageText } from '../harness/data.mjs';
import { captureSockets } from '../harness/ws-capture.mjs';

// Wording after a revoke (rulings 302, 365). The wall tells the phone session.closing{revoked} and closes 4403; the page then shows
// «أُلغي ربط هذا الهاتف…». KNOWN ISSUE until 1.0.2's server fix lands: against the real server the close frame can be lost (Chromium reports 1006 /
// wasClean=false after the page already received session.closing{revoked}); the page then falls to its auth_failed path and shows the "expired"
// text. That one case, and only when the capture proves it, accepts the expired text. Every other outcome requires the revoked text.
const REVOKED_TEXT = 'أُلغي ربط هذا الهاتف';
const EXPIRED_TEXT = 'انتهت صلاحية الربط. اربط الهاتف من جديد.';

test('revoked on the wall: the phone returns to pairing at once and does not retry', async ({ page, wall }, testInfo) => {
  const cap = await captureSockets(page);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.tawassul);
  // openDeckViaLibrary ends with page.fill('#lib-search', ''), which arms the page's 350 ms debounce (remote/web/app.js) that sends library.browse.
  // That frame, racing the server's close, made the server reset the TCP connection (the old 1006 failure). Revoke only after it was sent and answered.
  const idle = await cap.libraryIdle();
  console.log(`revoke test: the debounced library request was sent at ${idle.sentAtMs} ms and answered (id ${idle.repliedToId}); revoking now`);
  await wall.revoke();
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).not.toHaveText('');
  const outcome = await cap.revokeOutcome();
  await cap.attach(testInfo);
  const accepted = outcome.lostCloseFrame ? [REVOKED_TEXT, EXPIRED_TEXT] : [REVOKED_TEXT];
  console.log(`revoke test: capture ${JSON.stringify({ closingRevoked: outcome.closingRevoked, closeCode: outcome.closeCode, wasClean: outcome.wasClean, lostCloseFrame: outcome.lostCloseFrame })}; `
    + (outcome.lostCloseFrame
      ? `LOST CLOSE FRAME (session.closing{revoked} received, close 1006 / wasClean false): the "expired" wording is accepted for this run (known issue, fix in 1.0.2)`
      : 'close frame arrived: only the revoked wording is accepted'));
  testInfo.annotations.push({ type: 'revoke-wording', description: outcome.lostCloseFrame ? 'lost close frame: expired text accepted' : 'revoked text required' });
  const shown = (await page.locator('#pair-status').textContent()) || '';
  expect(accepted.some((t) => shown.includes(t)), `pair-status was "${shown}"; accepted: ${accepted.join(' | ')}; capture: ${JSON.stringify(outcome)}`).toBe(true);
  expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).toBeNull();
  expect(await wall.deviceCount()).toBe(0);
  if (wall.kind === 'mock') {
    const n = wall.mock.frames.length;
    await page.waitForTimeout(3500);               // longer than the first backoff step
    expect(wall.mock.frames.length).toBe(n);
    expect(wall.mock.authedConnections).toHaveLength(0);
  }
  // pairing again works and the old state is not shown
  const { code } = await wall.openPairing();
  await page.fill('#pair-code', code);
  await page.click('#pair-submit');
  await expect(page.locator('#screen-app')).toBeVisible();
});

test('wall restart: the phone reconnects by itself, resumes, and follows the new epoch', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.ashura);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText(D.ashura.title);

  await wall.restart();                            // new epoch; the device table survives
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15000 });
  await expect(page.locator('#screen-app')).toBeVisible();
  // the new epoch has its own state: the deck is no longer open (the mock boots clean)
  if (wall.kind === 'mock') await expect(page.locator('#ss-title')).toHaveText('لا يوجد عرض مفتوح');
  // commands work again, and pushes after the restart are applied (rev restarted from a lower value)
  await openDeckViaLibrary(page, D.tawassul);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText(D.tawassul.title);
  await page.click('#ss-next');
  await expect(page.locator('#ss-page')).toContainText(pageText(2, D.tawassul.pages));
  expect(await wall.deviceCount()).toBe(1);
  expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).not.toBeNull();
});

test('a restart that loses the device table sends the phone back to pairing', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.devices.clear();
  await wall.restart();
  await expect(page.locator('#screen-pair')).toBeVisible({ timeout: 15000 });
  await expect(page.locator('#pair-status')).toContainText('اربط الهاتف من جديد');
});

test('while the wall is down the page says so and keeps trying with backoff', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await wall.mock.stop();
  await expect(page.locator('#conn')).toContainText('انقطع الاتصال');
  await expect(page.locator('#conn')).toHaveClass(/bad/);
  await page.waitForTimeout(2500);                 // at least one failed attempt, still not on the pairing screen
  await expect(page.locator('#screen-app')).toBeVisible();
  await wall.mock.start();                         // same port: the phone finds it again
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 20000 });
});

test('a command while disconnected tells the operator instead of failing silently', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.tawassul);
  await tab(page, 'ctrl');
  await wall.mock.stop();
  await expect(page.locator('#conn')).toHaveClass(/bad/);
  await page.click('#ss-next');
  await expect(page.locator('#toast')).toContainText('لا يوجد اتصال');
  await wall.mock.start();
});

test('opened from a second place (4409 replaced): no automatic reconnect, a button reconnects', async ({ browser, page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  // two more pages of the same device (same storage): the third connection replaces the oldest
  const ctx = page.context();
  const p2 = await ctx.newPage();
  await p2.goto(wall.url);
  await expect(p2.locator('#conn')).toHaveText('متصل');
  const p3 = await ctx.newPage();
  await p3.goto(wall.url);
  await expect(p3.locator('#conn')).toHaveText('متصل');
  await expect(page.locator('#btn-reconnect')).toBeVisible();
  await expect(page.locator('#conn')).toContainText('فُتحت الصفحة من مكان آخر');
  const n = wall.mock.frames.length;
  await page.waitForTimeout(3000);                 // no loop: a loop would evict the others in turn
  expect(wall.mock.frames.length).toBe(n);
  expect(wall.mock.authedConnections).toHaveLength(2);
  await p3.close();
  await page.click('#btn-reconnect');
  await expect(page.locator('#conn')).toHaveText('متصل');
  await expect(page.locator('#btn-reconnect')).toBeHidden();
  await p2.close();
});

test('server full (4503): the phone waits retryAfterSec, then connects', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.failAuthWithFull = true;
  await page.reload();
  await expect(page.locator('#conn')).toContainText('انقطع الاتصال');
  await expect(page.locator('#screen-app')).toBeVisible();       // not the pairing screen
  await page.waitForTimeout(1000);
  wall.mock.failAuthWithFull = false;
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15000 });
  expect(wall.mock.frames.filter((f) => JSON.parse(f).type === 'auth.resume').length).toBeGreaterThanOrEqual(2);
});

test('a mute socket after the page was hidden is detected and replaced', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.muteAll();                              // the old socket stays open but never answers
  await page.evaluate(() => document.dispatchEvent(new Event('visibilitychange')));
  await expect(page.locator('#conn')).toContainText('انقطع الاتصال', { timeout: 8000 });
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15000 });
});

test('the page ignores a frame with a duplicated member name', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  const before = await page.locator('#set-loc').textContent();
  // a conforming-looking dashboard push whose payload repeats "rev": must be dropped as a whole
  const raw = `{"v":1,"type":"state.dashboard","id":"x1","payload":{"epoch":"${wall.mock.epoch}","rev":9999,"rev":9998,"dashboard":${JSON.stringify({ ...wall.mock._dashboard(), location: { nameAr: 'مزوّر', lat: 1, lng: 1, cityId: null } })}}}`;
  for (const c of wall.mock.conns) c.ws.send(raw);
  await page.waitForTimeout(500);
  await expect(page.locator('#set-loc')).toHaveText(before);
});

test('two phones paired at once both see the same push', async ({ browser, page, wall }) => {
  await pairedPage(page, wall);
  const ctx2 = await browser.newContext({ ...(test.info().project.use) });
  const p2 = await ctx2.newPage();
  await pairByFragment(p2, wall);
  expect(await wall.deviceCount()).toBe(2);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(p2, 'ctrl');
  await expect(p2.locator('#ss-title')).toHaveText(D.kumayl.title);
  await tab(page, 'ctrl');
  await page.click('#ss-next');
  await expect(p2.locator('#ss-page')).toContainText(pageText(2, D.kumayl.pages));
  await ctx2.close();
});
