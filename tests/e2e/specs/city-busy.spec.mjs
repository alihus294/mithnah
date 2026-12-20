import { test, expect, pairedPage, chooseCity, tab, requireMock } from '../harness/fixtures.mjs';

// Ruling 473 (plan 3 of 1.0.2): the wall reads its city list in the background and, until it is ready, answers the three city commands with
// `busy` + retryAfterSec (and no reason). The page asks again by itself, only for that answer, after the wall's own wait.
// The mock's `cityBusy` hook models the wall; the real testhost always has the list, so these specs are mock-only.
requireMock(test);

const WAITING = 'جارٍ تجهيز قائمة المدن…';
const count = (wall, type) => wall.mock.commands.filter((c) => c.type === type).length;
const toastErr = (page) => page.locator('#toast.err.show');
const waiting = (page) => page.locator('#toast.show', { hasText: WAITING });   // shown, not just text left in the DOM

async function openLocation(page, wall) {
  await pairedPage(page, wall);
  await tab(page, 'set');
}
async function search(page, q) {
  await page.fill('#city-q', q);
  await page.click('#city-search');
}

test('busy, busy, answer: asks again after the wall\'s own wait, shows the neutral toast and the busy control, then lists the cities', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 2, retryAfterSec: 1 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await expect(page.locator('#toast.err.show')).toHaveCount(0);
  await expect(page.locator('#city-search')).toHaveAttribute('aria-busy', 'true');
  await expect(page.locator('#city-list .item').first()).toBeVisible({ timeout: 10_000 });
  expect(count(wall, 'location.searchCities')).toBe(3);
  expect(wall.mock.cityBusySent).toBe(2);
  await expect(page.locator('#city-search')).not.toHaveAttribute('aria-busy', 'true');
  await expect(page.locator('#toast.show')).toHaveCount(0);   // the held toast is gone with the answer
});

test('five busy answers: five sends in all, then the existing red error', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 1 };
  await search(page, 'القطيف');
  await expect(toastErr(page)).toContainText('مشغولة', { timeout: 12_000 });
  expect(count(wall, 'location.searchCities')).toBe(5);
  await expect(page.locator('#city-search')).not.toHaveAttribute('aria-busy', 'true');
  await page.waitForTimeout(1500);
  expect(count(wall, 'location.searchCities')).toBe(5);   // and no sixth
});

test('a dropped connection during the wait ends it: nothing is re-sent after reconnecting', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 2 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  expect(count(wall, 'location.searchCities')).toBe(1);
  await wall.mock.restart();
  await expect(toastErr(page)).toContainText('انقطع الاتصال قبل وصول الرد');   // else the person thinks the city was set
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15_000 });
  await page.waitForTimeout(3500);
  expect(count(wall, 'location.searchCities')).toBe(1);
  await expect(waiting(page)).toHaveCount(0);
  await expect(page.locator('#city-search')).not.toHaveAttribute('aria-busy', 'true');
});

test('the same control tapped during the wait does nothing', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 3 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await page.click('#city-search');
  await page.fill('#city-q', 'القطيف');
  await page.press('#city-q', 'Enter');
  await page.waitForTimeout(600);
  expect(count(wall, 'location.searchCities')).toBe(1);   // not sent again, and the wait went on
  await expect(waiting(page)).toBeVisible();
  await tab(page, 'home');
});

test('a new search text during the wait replaces it: the old retry is gone, the new one is sent', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 1, retryAfterSec: 3 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await search(page, 'الدمام');   // the wall is ready by now (left 0): answered at once
  await expect(page.locator('#city-list .item').first()).toContainText('الدمام');
  await page.waitForTimeout(3500);   // past the first retry's time
  const sent = wall.mock.commands.filter((c) => c.type === 'location.searchCities').map((c) => c.payload.query);
  expect(sent).toEqual(['القطيف', 'الدمام']);
  await expect(page.locator('#city-list .item').first()).toContainText('الدمام');
});

test('another city command during the wait replaces it: the search is not retried, the city command is', async ({ page, wall }) => {
  await openLocation(page, wall);
  await search(page, 'الدمام');
  await expect(page.locator('#city-list .item').first()).toBeVisible();
  wall.mock.cityBusy = { left: 99, retryAfterSec: 2 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await chooseCity(page.locator('#city-list .item').first());   // location.setCity for the Dammam row
  await expect.poll(() => count(wall, 'location.setCity')).toBe(1);
  wall.mock.cityBusy.left = 0;                              // the list is ready
  await expect.poll(() => count(wall, 'location.setCity'), { timeout: 8_000 }).toBe(2);   // the retry of the city command
  await expect(page.locator('#set-loc')).toContainText('الدمام');
  await page.waitForTimeout(2500);
  expect(count(wall, 'location.searchCities')).toBe(2);     // the first (answered) and the busy one: never retried
  expect(count(wall, 'location.setCity')).toBe(2);
});

test('leaving the location screen ends the wait', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 1 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await tab(page, 'home');
  await expect(waiting(page)).toHaveCount(0);
  await page.waitForTimeout(2200);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

test('busy with reason "restarting" is not retried: the red error at once', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 1, reason: 'restarting' };
  await search(page, 'القطيف');
  await expect(toastErr(page)).toBeVisible();
  await expect(waiting(page)).toHaveCount(0);
  await page.waitForTimeout(2200);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

test('busy without retryAfterSec is not retried: the red error at once', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99 };
  await search(page, 'القطيف');
  await expect(toastErr(page)).toBeVisible();
  await page.waitForTimeout(1500);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

test('the toast stays until the answer: still shown at about 4 s of a 5 s wait, gone with the list', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 1, retryAfterSec: 5 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  await page.waitForTimeout(4000);   // past the 3 s of an ordinary toast
  await expect(waiting(page)).toBeVisible();
  expect(count(wall, 'location.searchCities')).toBe(1);
  await expect(page.locator('#city-list .item').first()).toBeVisible({ timeout: 4_000 });
  expect(count(wall, 'location.searchCities')).toBe(2);
  await expect(waiting(page)).toHaveCount(0);
});

test('setCoords busy, then the retry: the wall asks at the wall (wall_confirm), nothing is saved by the phone', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 1, retryAfterSec: 1 };
  await page.locator('#coords-box summary').click();
  await page.fill('#coord-lat', '26.43');
  await page.fill('#coord-lng', '50.09');
  await page.fill('#coord-name', 'حي قريب');
  await page.click('#coord-save');
  await expect(waiting(page)).toBeVisible();
  await expect(page.locator('#coord-save')).toHaveAttribute('aria-busy', 'true');
  await expect.poll(() => count(wall, 'location.setCoords'), { timeout: 5_000 }).toBe(2);
  await expect(page.locator('#wall-box')).toBeVisible();
  await expect(waiting(page)).toHaveCount(0);
  await expect(page.locator('#coord-save')).not.toHaveAttribute('aria-busy', 'true');
  await expect(page.locator('#set-loc')).not.toHaveText('حي قريب');
  expect(wall.mock.pendingLoc && wall.mock.pendingLoc.point.nameAr).toBe('حي قريب');
  await wall.wallDo('locationDecide', { outcome: 'confirmed' });
  await expect(page.locator('#set-loc')).toHaveText('حي قريب');
  await expect(page.locator('#wall-box')).toBeHidden();
});

// The wait is retryAfterSec clamped to 1-10 s. The schema allows 1-3600 whole numbers; the rest is sent off schema on purpose (offSchema).
async function secondSendAfter(page, wall, hook, window) {
  wall.mock.cityBusy = { left: 1, ...hook };
  const t0 = Date.now();
  await search(page, 'القطيف');
  await expect.poll(() => count(wall, 'location.searchCities'), { timeout: 15_000, intervals: [50] }).toBe(2);
  const waited = Date.now() - t0;
  expect(waited).toBeGreaterThanOrEqual(window[0]);
  expect(waited).toBeLessThanOrEqual(window[1]);
}

test('retryAfterSec 0 waits 1 s', async ({ page, wall }) => {
  await openLocation(page, wall);
  await secondSendAfter(page, wall, { retryAfterSec: 0, offSchema: true }, [900, 2500]);
});

test('retryAfterSec 99 waits 10 s, not 99', async ({ page, wall }) => {
  await openLocation(page, wall);
  await secondSendAfter(page, wall, { retryAfterSec: 99 }, [9500, 12_500]);
});

test('a fractional retryAfterSec is waited as it is (1.5 s)', async ({ page, wall }) => {
  await openLocation(page, wall);
  await secondSendAfter(page, wall, { retryAfterSec: 1.5, offSchema: true }, [1300, 3000]);
});

test('a retryAfterSec that is a string is no retry hint: the red error at once', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: '2', offSchema: true };
  await search(page, 'القطيف');
  await expect(toastErr(page)).toBeVisible();
  await expect(waiting(page)).toHaveCount(0);
  await page.waitForTimeout(2500);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

test('in the normal path a quick double tap, and Enter together with a tap, send once', async ({ page, wall }) => {
  await openLocation(page, wall);
  await page.fill('#city-q', 'القطيف');
  await page.evaluate(() => { const b = document.getElementById('city-search'); b.click(); b.click(); });   // one task: the answer cannot come between
  await expect(page.locator('#city-list .item').first()).toBeVisible();
  await page.waitForTimeout(300);
  expect(count(wall, 'location.searchCities')).toBe(1);
  await page.evaluate(() => {
    const q = document.getElementById('city-q');
    q.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true, cancelable: true }));
    document.getElementById('city-search').click();
  });
  await page.waitForTimeout(500);
  expect(count(wall, 'location.searchCities')).toBe(2);
});

test('a tap on the same city row during the wait does nothing', async ({ page, wall }) => {
  await openLocation(page, wall);
  await search(page, 'الدمام');
  const row = page.locator('#city-list .item').first();
  await expect(row).toBeVisible();
  wall.mock.cityBusy = { left: 99, retryAfterSec: 3 };
  await chooseCity(row);
  await expect(waiting(page)).toBeVisible();
  await expect(row).toHaveAttribute('aria-busy', 'true');
  await row.click();
  await row.click();
  await page.waitForTimeout(600);
  expect(count(wall, 'location.setCity')).toBe(1);
  await expect(row).not.toHaveClass(/armed/);                      // a busy row does not arm either
  await expect(waiting(page)).toBeVisible();
  await expect(row).toHaveAttribute('aria-busy', 'true');
});

test('a late busy for a replaced request is swallowed: no toast of its own, no retry, the new request stays busy', async ({ page, wall }) => {
  await openLocation(page, wall);
  // the first busy (for the first search) is answered 1.5 s late; the second search's busy comes at once
  wall.mock.cityBusy = { left: 2, retryAfterSec: 6, delayMs: 1500 };   // a wide margin: the check at 1.8 s is far from the 6 s retry
  await search(page, 'القطيف');
  await search(page, 'الدمام');
  await expect(waiting(page)).toBeVisible();
  await expect.poll(() => wall.mock.cityBusySent).toBe(2);
  await page.waitForTimeout(1800);   // the late busy of the first search has arrived by now
  await expect(waiting(page)).toBeVisible();
  await expect(page.locator('#city-search')).toHaveAttribute('aria-busy', 'true');   // not stripped by the replaced run's reply
  expect(count(wall, 'location.searchCities')).toBe(2);                              // the late busy started no retry
  wall.mock.cityBusy.left = 0;
  await expect(page.locator('#city-list .item').first()).toContainText('الدمام', { timeout: 9_000 });
  expect(wall.mock.commands.filter((c) => c.type === 'location.searchCities').map((c) => c.payload.query)).toEqual(['القطيف', 'الدمام', 'الدمام']);
  await expect(page.locator('#city-search')).not.toHaveAttribute('aria-busy', 'true');
});

test('a list that arrives for a replaced search is dropped', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.delayNext = { type: 'location.cities', ms: 1500 };   // the first list is late
  await search(page, 'الدمام');
  await search(page, 'القطيف');                                  // replaces it: answered at once
  await expect(page.locator('#city-list .item').first()).toContainText('القطيف');
  await page.waitForTimeout(2000);                               // the late list of the replaced search has arrived by now
  await expect(page.locator('#city-list .item')).toHaveCount(1);
  await expect(page.locator('#city-list .item').first()).toContainText('القطيف');
  expect(count(wall, 'location.searchCities')).toBe(2);
});

test('a setCoords result of a replaced run is kept: the wall_confirm still shows', async ({ page, wall }) => {
  await openLocation(page, wall);
  await page.locator('#coords-box summary').click();
  await page.fill('#coord-lat', '26.43');
  await page.fill('#coord-lng', '50.09');
  wall.mock.delayNext = { type: 'ack', ms: 1000 };
  await page.click('#coord-save');
  await search(page, 'الدمام');                                  // replaces the setCoords run while its answer is on the way
  await expect(page.locator('#city-list .item').first()).toContainText('الدمام');
  await expect(page.locator('#wall-box')).toBeVisible({ timeout: 4_000 });   // the ack arrived for the replaced run, and the person is told
});

test('a late busy for a replaced setCity starts no retry', async ({ page, wall }) => {
  await openLocation(page, wall);
  await search(page, 'الدمام');
  await expect(page.locator('#city-list .item').first()).toContainText('الدمام');
  wall.mock.cityBusy = { left: 1, retryAfterSec: 1, delayMs: 800 };
  await chooseCity(page.locator('#city-list .item').first());   // setCity: its busy comes late
  await search(page, 'القطيف');                              // replaces the setCity run (the list is ready: answered at once)
  await expect(page.locator('#city-list .item').first()).toContainText('القطيف');
  await page.waitForTimeout(2200);
  expect(count(wall, 'location.setCity')).toBe(1);          // its late busy was swallowed, and the retry time has passed
  await expect(waiting(page)).toHaveCount(0);
  await expect(page.locator('#toast.err.show')).toHaveCount(0);   // swallowed, not turned into a red error
});

test('a QR opened in the loaded page ends the wait: the retry is not sent on the new connection', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 2 };
  await search(page, 'القطيف');
  await expect(waiting(page)).toBeVisible();
  const { token } = await wall.openPairing();
  await page.evaluate((t) => { window.location.hash = '#p=' + t; }, token);
  await expect(page.locator('#screen-pair')).toBeVisible();    // UX-C15: the page stops on the pairing screen
  await expect(waiting(page)).toHaveCount(0);
  await page.waitForTimeout(3200);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

// README 4.4 item 8: nothing is promised between the ack of setCoords and location.decided; a dashboard may arrive there (the city list becoming ready
// makes location.cityId non-null and the wall pushes it; the clock warning stands for any other change). The page must read on to the decision.
test('the confirm flow survives a dashboard between the ack and the decision, also after a busy and a retry', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 1, retryAfterSec: 1 };
  await page.locator('#coords-box summary').click();
  await page.fill('#coord-lat', '26.43');
  await page.fill('#coord-lng', '50.09');
  await page.fill('#coord-name', 'حي قريب');
  await page.click('#coord-save');
  await expect(waiting(page)).toBeVisible();
  await expect.poll(() => count(wall, 'location.setCoords'), { timeout: 5_000 }).toBe(2);
  await expect(page.locator('#wall-box')).toBeVisible();          // wall_confirm: the wall asks
  await expect(page.locator('#warn')).toHaveAttribute('hidden', '');   // (on the home tab, which is not the one shown now)
  wall.mock.setDashboard({ location: { cityId: 109436 }, clockWarning: 'clock_behind' });   // a dashboard in between
  await expect(page.locator('#warn')).not.toHaveAttribute('hidden', '');   // it arrived and was drawn ...
  await expect(page.locator('#wall-box')).toBeVisible();          // ... and the wait went on
  await expect(page.locator('#set-loc')).not.toHaveText('حي قريب');
  await wall.wallDo('locationDecide', { outcome: 'confirmed' });
  await expect(page.locator('#set-loc')).toHaveText('حي قريب');
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#toast')).toContainText('تم تغيير الموقع');
});
