import { test, expect, submitPair, pairedPage, pairByFragment, tab, requireMock, openDeckViaLibrary, PHONE_VIEWS, phoneView, expectNoSidewaysScroll } from '../harness/fixtures.mjs';
import { D, pageText } from '../harness/data.mjs';
import { captureSockets } from '../harness/ws-capture.mjs';

// Wording after a revoke (rulings 302, 365). The wall tells the phone session.closing{revoked} and closes 4403; the page then shows
// «أُلغي إقران هذا الجوال…». Strict again since 1.0.2 (ruling 302): the server now waits for the phone's close frame before it closes TCP, so the
// close frame is no longer lost (rulings 301, 314), and the test asserts the clean 4403 itself, so that the page's own rule (a received reason
// stands for a lost close code, ruling 305) cannot hide a server regression. That page rule has its own test below, with the frame dropped.
const REVOKED_TEXT = 'أُلغي إقران هذا الجوال';
const ELSEWHERE_TEXT = 'فُتحت الصفحة من مكان آخر';

test('revoked on the wall: the phone returns to pairing at once and does not retry', async ({ page, wall }, testInfo) => {
  const cap = await captureSockets(page);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.tawassul);
  // openDeckViaLibrary ends with page.fill('#lib-search', ''), which arms the page's 350 ms debounce (remote/web/app.js) that sends library.browse.
  // Before 1.0.2 that frame, racing the server's close, made the server reset the TCP connection (the old 1006 failure). The server now waits for
  // the phone's close frame; revoking only after it was sent and answered keeps the timeline of this test unambiguous.
  const idle = await cap.libraryIdle();
  console.log(`revoke test: the debounced library request was sent at ${idle.sentAtMs} ms and answered (id ${idle.repliedToId}); revoking now`);
  await wall.revoke();
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).not.toHaveText('');
  const outcome = await cap.revokeOutcome();
  await cap.attach(testInfo);
  console.log(`revoke test: capture ${JSON.stringify({ closingRevoked: outcome.closingRevoked, closeCode: outcome.closeCode, wasClean: outcome.wasClean })}`);
  expect(outcome.closingRevoked, `capture: ${JSON.stringify(outcome)}`).toBe(true);
  expect({ closeCode: outcome.closeCode, wasClean: outcome.wasClean }, `the close frame must arrive (rulings 302, 314); capture: ${JSON.stringify(outcome)}`)
    .toEqual({ closeCode: 4403, wasClean: true });
  await expect(page.locator('#pair-status')).toContainText(REVOKED_TEXT);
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
  await submitPair(page);
  await expect(page.locator('#screen-app')).toBeVisible();
});

test('revoked with the close frame dropped still shows the revoked wording', async ({ page, wall }, testInfo) => {
  requireMock(test);
  const cap = await captureSockets(page);
  await pairedPage(page, wall);
  wall.mock.dropCloseFrame = true;                 // session.closing{revoked} arrives, the 4403 frame does not
  await wall.revoke();
  await expect(page.locator('#screen-pair')).toBeVisible();
  const outcome = await cap.revokeOutcome();
  await cap.attach(testInfo);
  expect({ closingRevoked: outcome.closingRevoked, closeCode: outcome.closeCode, wasClean: outcome.wasClean }, JSON.stringify(outcome))
    .toEqual({ closingRevoked: true, closeCode: 1006, wasClean: false });
  await expect(page.locator('#pair-status')).toContainText(REVOKED_TEXT);
  expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).toBeNull();
  const n = wall.mock.frames.length;
  await page.waitForTimeout(3500);                 // longer than the first backoff step: no reconnect
  expect(wall.mock.frames.length).toBe(n);
});

test('replaced with the close frame dropped (three tabs, ruling 305): each says so, and nothing loops', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  const ctx = page.context();
  const p2 = await ctx.newPage();
  await p2.goto(wall.url);
  await expect(p2.locator('#conn')).toHaveText('متصل');
  wall.mock.dropCloseFrame = true;                 // every 4409 from here on reaches the page as 1006, after session.closing{replaced}
  const p3 = await ctx.newPage();
  await p3.goto(wall.url);
  await expect(p3.locator('#conn')).toHaveText('متصل');
  await expect(page.locator('#conn')).toContainText(ELSEWHERE_TEXT);   // the first tab was replaced
  await expect(page.locator('#btn-reconnect')).toBeVisible();
  await page.click('#btn-reconnect');                                // it takes its place back: now the second tab is replaced
  await expect(page.locator('#conn')).toHaveText('متصل');
  await expect(p2.locator('#conn')).toContainText(ELSEWHERE_TEXT);
  await expect(p2.locator('#btn-reconnect')).toBeVisible();
  const n = wall.mock.frames.length;
  await page.waitForTimeout(5000);                 // no loop: a page that reconnected by itself would replace another in turn
  expect(wall.mock.frames.length).toBe(n);
  expect(wall.mock.authedConnections).toHaveLength(2);
  await expect(p2.locator('#conn')).toContainText(ELSEWHERE_TEXT);
  await expect(page.locator('#conn')).toHaveText('متصل');
  await expect(p3.locator('#conn')).toHaveText('متصل');
  await p2.close();
  await p3.close();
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
  await expect(page.locator('#pair-status')).toContainText('لإقرانه من جديد');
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
  await expect(page.locator('#conn')).toHaveText('الشاشة مشغولة. سيعود الاتصال وحده بعد قليل.');   // ruling 742: busy, no Wi-Fi advice
  await expect(page.locator('#conn')).not.toContainText('الواي فاي');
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

// UX-C8 (ruling 539): a login that timed out (close 4401 for a reason other than a lost pairing) said «تعذّر الدخول، حاول.», a sentence with no end. Now it says
// what to do, with or without the wait the wall named. Proven at 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`UX-C8: a login that timed out says what to do, with or without a wait (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    wall.mock.authTimeout = {};
    await page.reload();
    await expect(page.locator('#conn')).toContainText('تعذّر الدخول');
    await expect(page.locator('#conn')).not.toHaveText('تعذّر الدخول، حاول.');
    await expect(page.locator('#conn')).toHaveText('تعذّر الدخول. اضغط «إعادة الاتصال» للمحاولة مرة أخرى.');
    await expect(page.locator('#btn-reconnect')).toBeVisible();
    await expectNoSidewaysScroll(page);
    // with a wait named by the wall
    wall.mock.authTimeout = { retryAfterSec: 30 };
    await page.click('#btn-reconnect');
    await expect(page.locator('#conn')).toHaveText('تعذّر الدخول. حاول مرة أخرى بعد ٣٠ ثانية.');
    await expect(page.locator('#btn-reconnect')).toBeVisible();
    // and the button works: once the wall lets the phone in, it is connected
    wall.mock.authTimeout = null;
    await page.click('#btn-reconnect');
    await expect(page.locator('#conn')).toHaveText('متصل');
  });
}

// UX-C9: the connection-loss banner says what to check, not only what happened, and is read at body size (before: «انقطع الاتصال، جاري إعادة المحاولة…» in 13.6 px).
// A lost wall and a lost network each say the next step in the banner's own words (G38 «نفس الواي فاي»). At 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`UX-C9: a lost connection says what to check, at a readable size, inside the screen (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await wall.mock.stop();
    const c = page.locator('#conn');
    await expect(c).toContainText('انقطع الاتصال بالشاشة');
    await expect(c).toHaveText('انقطع الاتصال بالشاشة. تأكّد أن الشاشة تعمل وأنك على نفس الواي فاي، وستُعاد المحاولة تلقائياً.');   // ruling 742: the commonest cause first
    await expect(c).toHaveClass(/bad/);
    const px = await c.evaluate((el) => parseFloat(getComputedStyle(el).fontSize));
    const rootPx = await page.evaluate(() => parseFloat(getComputedStyle(document.documentElement).fontSize));
    expect(px).toBeGreaterThanOrEqual(rootPx);                       // body size or more, not 0.85 of it
    const r = await c.boundingBox();
    const vw = await page.evaluate(() => document.documentElement.clientWidth);
    expect(r.x).toBeGreaterThanOrEqual(0);
    expect(r.x + r.width).toBeLessThanOrEqual(vw);
    await expectNoSidewaysScroll(page);
    // the same banner with no network at all
    await page.evaluate(() => window.dispatchEvent(new Event('offline')));
    await expect(c).toContainText('لا توجد شبكة. شغّل الواي فاي وتأكّد أنه نفس واي فاي الشاشة');
  });
}

// UX-C21: a phone that was cut off to make room (4409) is offered «إعادة الاتصال»; if the wall removed the phone meanwhile, the tap answers auth_failed and the page goes to
// pairing. That second screen must not contradict the first: it said «انتهت صلاحية الربط», which is not true (a pairing never expires by time, README 3.2) and made the person
// think the phone had waited too long. It now says what is true after any removal, eviction or reset: the screen no longer knows this phone. At 360 px and at 130 % and 200 % font.
for (const v of PHONE_VIEWS) {
  test(`UX-C21: cut off, then removed on the wall: the pairing screen says the screen no longer knows the phone, not that the pairing expired (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    const ctx = page.context();
    const p2 = await ctx.newPage();
    await p2.goto(wall.url);
    await expect(p2.locator('#conn')).toHaveText('متصل');
    const p3 = await ctx.newPage();
    await p3.goto(wall.url);
    await expect(p3.locator('#conn')).toHaveText('متصل');
    await expect(page.locator('#btn-reconnect')).toBeVisible();      // the first screen: a button to reconnect
    await p2.close(); await p3.close();                               // (the other pages share the phone's storage: their own removal would clear the token first)
    await wall.revoke();                                              // the wall removes the phone before the tap
    await page.click('#btn-reconnect');
    await expect(page.locator('#screen-pair')).toBeVisible();
    await expect(page.locator('#pair-status')).toHaveText(`لم تعد الشاشة تعرف هذا الجوال. اضغط «${(await page.locator('#pair-submit').innerText()).trim()}» لإقرانه من جديد.`);   // ruling 741
    await expect(page.locator('#pair-status')).not.toContainText('انتهت صلاحية');
    await expect(page.locator('#pair-status')).toBeInViewport({ ratio: 1 });
    await expectNoSidewaysScroll(page);
  });
}

// The same second screen when the pairing is gone from the phone's own storage before the tap: another tab of this page heard the removal first and cleared it (the tabs share
// the storage). The page then opened the pairing screen with no word of why; seen once in ci, as the test above lost that race (run 50592789769).
test('UX-C21: cut off, and another tab has already cleared the pairing: the pairing screen still says why', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  const ctx = page.context();
  const others = [];
  for (let i = 0; i < 2; i++) {
    const p = await ctx.newPage();
    await p.goto(wall.url);
    await expect(p.locator('#conn')).toHaveText('متصل');
    others.push(p);
  }
  await expect(page.locator('#btn-reconnect')).toBeVisible();
  await wall.revoke();                                              // the other tabs are connected: they hear it and clear the shared pairing
  for (const p of others) await expect(p.locator('#screen-pair')).toBeVisible();
  await expect.poll(() => page.evaluate((k) => localStorage.getItem(k), 'mithnah.deviceToken')).toBeNull();   // one tab's write reaches the others a moment later
  await page.click('#btn-reconnect');
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).toContainText('لم تعد الشاشة تعرف هذا الجوال');
});

// F5 of the page review: the browser says offline and then online while the socket itself survived (a short Wi-Fi drop). The «no network» banner must not stay up after that: the page asks
// the wall when the network is back (the probe), and the answer, like any snapshot, proves the connection and takes the banner down. The events are dispatched on the page, so the
// socket stays open, which is the case that was left with the false banner.
for (const v of PHONE_VIEWS) {
  test(`no network banner: offline then online with the socket alive ends with the connected line (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await expect(page.locator('#conn')).toHaveText('متصل');
    await page.evaluate(() => window.dispatchEvent(new Event('offline')));
    await expect(page.locator('#conn')).toContainText('لا توجد شبكة');
    await expect(page.locator('#conn')).toHaveClass(/bad/);
    const socketsBefore = wall.mock.frames.length;
    await page.evaluate(() => window.dispatchEvent(new Event('online')));
    await expect(page.locator('#conn')).toHaveText('متصل');
    await expect(page.locator('#conn')).not.toHaveClass(/bad/);
    expect(wall.mock.frames.slice(socketsBefore).map((f) => JSON.parse(f).type)).toContain('state.get');   // the probe asked, the answer took the banner down
    await expectNoSidewaysScroll(page);
  });
}

// Ruling 742: when the pairing socket cannot even open, the sentence says the same Wi-Fi in the glossary's words (G38), not «شبكة المسجد».
test('pairing with the wall unreachable says to check the Wi-Fi in the glossary words', async ({ page, wall }) => {
  requireMock(test);
  await wall.openPairing();
  await page.goto(wall.url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await page.fill('#pair-code', '123456');
  await page.fill('#pair-name', 'هاتف الإمام');
  await wall.mock.stop();
  await page.click('#pair-submit');
  await expect(page.locator('#pair-status.err')).toHaveText('تعذّر الاتصال بالشاشة. تأكّد أنك على نفس الواي فاي ثم حاول مرة أخرى.');
});
