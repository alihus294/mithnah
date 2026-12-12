import { test, expect, pairedPage, pairByFragment, tab, requireMock, openDeckViaLibrary } from '../harness/fixtures.mjs';

test('revoked on the wall: the phone returns to pairing at once and does not retry', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, 'dua', 'الندبة');
  await wall.revoke();
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).toContainText('أُلغي ربط هذا الهاتف');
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
  await tab(page, 'lib');
  await page.click('[data-libtab="ziyarah"]');
  await page.locator('#lib-list .item').first().click();
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText('زيارة عاشوراء');

  await wall.restart();                            // new epoch; the device table survives
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15000 });
  await expect(page.locator('#screen-app')).toBeVisible();
  // the new epoch has its own state: the deck is no longer open (the mock boots clean)
  if (wall.kind === 'mock') await expect(page.locator('#ss-title')).toHaveText('لا يوجد عرض مفتوح');
  // commands work again, and pushes after the restart are applied (rev restarted from a lower value)
  await tab(page, 'lib');
  await page.click('[data-libtab="dua"]');
  await page.locator('#lib-list .item', { hasText: 'الندبة' }).click();
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText('دعاء الندبة');
  await page.click('#ss-next');
  await expect(page.locator('#ss-page')).toContainText('الصفحة ٢ من ٤٠');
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
  await openDeckViaLibrary(page, 'dua', 'الندبة');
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
  await openDeckViaLibrary(page, 'dua', 'كُمَيل');
  await tab(p2, 'ctrl');
  await expect(p2.locator('#ss-title')).toHaveText('دعاء كُمَيل');
  await tab(page, 'ctrl');
  await page.click('#ss-next');
  await expect(p2.locator('#ss-page')).toContainText('الصفحة ٢ من ٨٧');
  await ctx2.close();
});
