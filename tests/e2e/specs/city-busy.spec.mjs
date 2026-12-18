import { test, expect, pairedPage, tab, requireMock } from '../harness/fixtures.mjs';

// Ruling 473 (plan 3 of 1.0.2): the wall reads its city list in the background and, until it is ready, answers the three city commands with
// `busy` + retryAfterSec (and no reason). The page asks again by itself, only for that answer, after the wall's own wait.
// The mock's `cityBusy` hook models the wall; the real testhost always has the list, so these specs are mock-only.
requireMock(test);

const WAITING = 'جارٍ تجهيز قائمة المدن…';
const count = (wall, type) => wall.mock.commands.filter((c) => c.type === type).length;
const toastErr = (page) => page.locator('#toast.err');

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
  await expect(page.locator('#toast')).toContainText(WAITING);
  await expect(page.locator('#toast.err')).toHaveCount(0);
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
  await expect(page.locator('#toast')).toContainText(WAITING);
  expect(count(wall, 'location.searchCities')).toBe(1);
  await wall.mock.restart();
  await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 15_000 });
  await page.waitForTimeout(3500);
  expect(count(wall, 'location.searchCities')).toBe(1);
  await expect(page.locator('#toast.show', { hasText: WAITING })).toHaveCount(0);
  await expect(page.locator('#city-search')).not.toHaveAttribute('aria-busy', 'true');
});

test('the same control tapped during the wait does nothing', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 3 };
  await search(page, 'القطيف');
  await expect(page.locator('#toast')).toContainText(WAITING);
  await page.click('#city-search');
  await page.fill('#city-q', 'القطيف');
  await page.press('#city-q', 'Enter');
  await page.waitForTimeout(600);
  expect(count(wall, 'location.searchCities')).toBe(1);   // not sent again, and the wait went on
  await expect(page.locator('#toast')).toContainText(WAITING);
  await tab(page, 'home');
});

test('a new search text during the wait replaces it: the old retry is gone, the new one is sent', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 1, retryAfterSec: 3 };
  await search(page, 'القطيف');
  await expect(page.locator('#toast')).toContainText(WAITING);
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
  await expect(page.locator('#toast')).toContainText(WAITING);
  await page.locator('#city-list .item').first().click();   // location.setCity for the Dammam row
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
  await expect(page.locator('#toast')).toContainText(WAITING);
  await tab(page, 'home');
  await expect(page.locator('#toast.show', { hasText: WAITING })).toHaveCount(0);
  await page.waitForTimeout(2200);
  expect(count(wall, 'location.searchCities')).toBe(1);
});

test('busy with reason "restarting" is not retried: the red error at once', async ({ page, wall }) => {
  await openLocation(page, wall);
  wall.mock.cityBusy = { left: 99, retryAfterSec: 1, reason: 'restarting' };
  await search(page, 'القطيف');
  await expect(toastErr(page)).toBeVisible();
  await expect(page.locator('#toast')).not.toContainText(WAITING);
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
