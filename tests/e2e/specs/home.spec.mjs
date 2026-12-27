import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test, expect, pairedPage, requireMock, tab, PHONE_VIEWS, phoneView, expectNoSidewaysScroll } from '../harness/fixtures.mjs';

// remote/protocol/vectors.json: the sentence for an unset wall time, shared with the page's unit test and the wall's panel.
const MSG = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'remote', 'protocol', 'vectors.json'), 'utf8'));

test('home shows the next prayer, countdown, Hijri date, today list, events and mosque name', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await expect(page.locator('#mosque-name')).toHaveText('مسجد الإمام الحسين عليه السلام');
  await expect(page.locator('#next-name')).toHaveText('الظهر');
  await expect(page.locator('#hijri-date')).toHaveText('٢٠ جمادى الآخرة ١٤٤٧ هـ');
  // the countdown runs against the wall's clock: about 1:23:xx at load, and it ticks
  const cd1 = await page.locator('#next-countdown').textContent();
  expect(cd1).toMatch(/^٠١:٢[٠-٣]:[٠-٩]{2}$/);
  await expect.poll(async () => page.locator('#next-countdown').textContent(), { timeout: 4000 }).not.toBe(cd1);
  await expect(page.locator('#prayer-list .p span:first-child')).toHaveText(['الفجر', 'الشروق', 'الظهر', 'المغرب', 'منتصف الليل']);   // the wall's five
  await expect(page.locator('#prayer-list .p.next')).toContainText('الظهر');
  await expect(page.locator('#events-today-list')).toContainText('ولادة السيدة فاطمة الزهراء');
  await expect(page.locator('#events-today-list')).not.toContainText('ولادة:');   // the kind is not said twice
  await expect(page.locator('#upcoming-list')).toContainText('بعد ٢٣ يوماً');
  await expect(page.locator('#warn')).toBeHidden();
});

test('clock format 12/24 follows the wall and is shown in Arabic-Indic digits', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await expect(page.locator('#next-time')).toHaveText(/^[٠-٩]{1,2}:[٠-٩]{2} [صم]$/);
  wall.mock.setDashboard({ clockFormat: '24' });
  await expect(page.locator('#next-time')).toHaveText(/^[٠-٩]{1,2}:[٠-٩]{2}$/);
});

test('clock warnings show a banner that leads to the time settings', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await wall.setClockWarning('clock_behind');
  await expect(page.locator('#warn')).toContainText(MSG.clockDoubt.banner);
  await page.click('#warn');
  await expect(page.locator('#panel-set')).toBeVisible();
  await wall.setClockWarning('tz_mismatch');
  await tab(page, 'home');
  await expect(page.locator('#warn')).toContainText('المنطقة الزمنية');
  await wall.setClockWarning('none');
  await expect(page.locator('#warn')).toBeHidden();
});

test('prayer times unavailable: no crash, a clear message', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.setDashboard({ prayerStatus: 'unavailable' });
  await expect(page.locator('#prayer-list')).toContainText('غير متاحة');
  await expect(page.locator('#next-name')).toHaveText('—');
  await expect(page.locator('#next-countdown')).toHaveText('أوقات الصلاة غير متاحة');   // ruling 710: G46's word, not the retired «مواقيت»
});

test('a push from the wall (location changed on the wall) updates the settings tab', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  await expect(page.locator('#set-loc')).toHaveText('القطيف');
  wall.mock.setDashboard({ location: { nameAr: 'النجف', lat: 32, lng: 44.3361, cityId: 200001 } });
  await expect(page.locator('#set-loc')).toHaveText('النجف');
  await expect(page.locator('#set-url')).toHaveText(wall.url);
});

test('out-of-order pushes: each topic keeps its own rev (README section 2)', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  const m = wall.mock;
  const dash = (text) => ({ ...m._dashboard(), announcement: { text, enabled: true } });
  const ss = (page_) => ({ active: true, deck: { kind: 'dua', id: 'tawassul', titleAr: 'دعاء التوسل' }, page: page_, pageCount: 40, blanked: false, pageText: null, fontPercent: 100 });
  // dashboard 1000 arrives first, then slideshow 999 (lower rev, other topic): both must be applied
  m.pushTopicAt('dashboard', 1000, dash('إعلان أول'));
  m.pushTopicAt('slideshow', 999, ss(3));
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText('دعاء التوسل');
  await expect(page.locator('#ss-page')).toContainText('الصفحة ٤ من ٤٠');
  await tab(page, 'set');
  await expect(page.locator('#ann-text')).toHaveValue('إعلان أول');
  // an older dashboard push (rev 990) and an equal one (1000) are dropped
  m.pushTopicAt('dashboard', 990, dash('قديم'));
  m.pushTopicAt('dashboard', 1000, dash('مكرر'));
  m.pushTopicAt('slideshow', 1001, ss(7));    // marker that the earlier ones were processed
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-page')).toContainText('الصفحة ٨ من ٤٠');
  await tab(page, 'set');
  await expect(page.locator('#ann-text')).toHaveValue('إعلان أول');
});

// Ruling 624: when the wall does not know the time it sends the prayer status `unavailable` (with the clock warning `clock_behind`) instead of times. The page then
// says in one sentence that the wall's time must be set first and where, keeps no stale time (list, next prayer, countdown), and sends no one to the location, which would
// be untrue. The sentence is the shared vector's. At 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`prayer times unavailable because the wall's time is not set: the sentence says to set it first, and no time stays on the page (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await expect(page.locator('#prayer-list .p').first()).toBeVisible();                   // times first
    await expect(page.locator('#hijri-card')).toBeVisible();
    await expect(page.locator('#events-today')).toBeVisible();
    wall.mock.setDashboard({ prayerStatus: 'unavailable', clockWarning: 'clock_behind', eventsEmpty: true });   // what the wall sends for an Unset one (rulings 624, 681)
    await expect(page.locator('#prayer-list')).toHaveText(MSG.prayerUnavailable.unset);
    // the three effects together: no times, no events, no Hijri date, no Hijri correction
    await expect(page.locator('#hijri-card')).toBeHidden();
    await expect(page.locator('#events-today')).toBeHidden();
    await expect(page.locator('#upcoming')).toBeHidden();
    await expect(page.locator('#prayer-list .p')).toHaveCount(0);                          // no stale row
    await expect(page.locator('#prayer-list')).not.toContainText('الموقع');
    await expect(page.locator('#next-name')).toHaveText('—');
    await expect(page.locator('#next-time')).toHaveText('—');
    expect(await page.locator('#next-countdown').textContent()).not.toMatch(/[٠-٩0-9]/);
    await expectNoSidewaysScroll(page);
    await tab(page, 'set');
    await expect(page.locator('[data-hijri]')).toHaveCount(3);
    for (const b of await page.locator('[data-hijri]').all()) await expect(b).toBeDisabled();
    await expect(page.locator('#hj-help')).toHaveText('التصحيح غير متاح الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.');   // ruling 740: one sentence, true for an unset wall and for a far-north mosque in Doubt alike
    await tab(page, 'home');
    // another cause (no prayer data): the old sentence, which sends to the location, and nothing else changes
    wall.mock.setDashboard({ prayerStatus: 'unavailable', clockWarning: 'none', eventsEmpty: false });
    await expect(page.locator('#hijri-card')).toBeVisible();
    await expect(page.locator('#prayer-list')).toContainText('أوقات الصلاة غير متاحة الآن. تأكّد من الموقع');   // ruling 768: the same word as the countdown line
    await expect(page.locator('#prayer-list')).not.toContainText('غير مضبوط');
  });
}

// UX-C16 (ruling 801): the banner names the card «ضبط الوقت»; a tap brings that card into view, below the page's top bar and above its tab bar, and focuses its button, and proposes nothing
// (the proposal is the button's own press). switchTab scrolls to the top, so the scroll comes after it. Only clock_behind does it: a wrong zone (tz_mismatch) is mended in Windows, so that banner
// only opens the settings tab as before and the focus is not put on a button that proposes the phone's time. At 360 px and at 130 % and 200 % font (ruling 359); the other engine is CI's.
const timeProposals = (wall) => wall.mock.commands.filter((c) => c.type === 'time.sync').length;
const geometry = (page) => page.evaluate(() => {
  const r = (sel) => { const b = document.querySelector(sel).getBoundingClientRect(); return { top: b.top, bottom: b.bottom, cx: (b.left + b.right) / 2, cy: (b.top + b.bottom) / 2 }; };
  const btn = document.getElementById('time-sync');
  const at = document.elementFromPoint(r('#time-sync').cx, r('#time-sync').cy);
  return { top: r('.top'), nav: r('.nav'), card: r('#time-card'), heading: r('#time-card h2'), btn: r('#time-sync'), btnIsOnTop: at === btn || btn.contains(at),
           focused: document.activeElement === btn, tab: document.getElementById('panel-set').hidden === false };
});
async function expectTheCardInView(page) {
  await expect(page.locator('#time-sync')).toBeFocused();
  const g = await geometry(page);
  expect(g.tab).toBe(true);
  expect(g.focused).toBe(true);
  expect(g.heading.top, 'the card heading is below the top bar').toBeGreaterThanOrEqual(g.top.bottom - 0.5);
  expect(g.btn.bottom, 'the button is above the tab bar').toBeLessThanOrEqual(g.nav.top + 0.5);
  expect(g.btn.top, 'the button is below the top bar').toBeGreaterThanOrEqual(g.top.bottom - 0.5);
  expect(g.btnIsOnTop, 'nothing lies over the button').toBe(true);
  expect(await page.locator('#time-card h2').textContent()).toBe(MSG.clockDoubt.bannerTarget);
  await expectNoSidewaysScroll(page);
}

for (const v of PHONE_VIEWS) {
  test(`only the banner over a doubtful clock brings the time card into view with its button focused, and proposes nothing (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    const S = MSG.clockDoubt;
    // a wrong zone: the settings tab opens as before, the button is not focused, nothing is proposed
    await tab(page, 'home');
    wall.mock.setDashboard({ clockWarning: 'tz_mismatch' });
    await expect(page.locator('#warn')).toContainText('المنطقة الزمنية');
    await page.locator('#warn').click();
    await expect(page.locator('#panel-set')).toBeVisible();
    expect((await geometry(page)).focused, 'a zone warning does not put the focus on the proposal button').toBe(false);
    expect(timeProposals(wall), 'the tap proposes nothing').toBe(0);
    // a doubtful clock: the card
    await tab(page, 'home');
    wall.mock.setDashboard({ clockWarning: 'clock_behind' });
    await expect(page.locator('#warn')).toHaveText(S.banner);
    expect(S.banner).toContain(`«${S.bannerTarget}»`);                                   // the banner names the card by its own heading
    await page.locator('#warn').click();
    await expectTheCardInView(page);
    expect(timeProposals(wall), 'the tap proposes nothing').toBe(0);
    await page.waitForTimeout(800);                                                      // past the double-tap window
    await page.click('#time-sync');                                                      // the button's own press is what proposes
    await expect.poll(() => timeProposals(wall)).toBe(1);
  });

  // The second tap of a double tap lands at the same point, where the card's button may now be: it sends nothing. Also with something above the card (a filled city list), which moves the button.
  for (const withCities of [false, true]) {
    test(`a double tap on the banner over a doubtful clock proposes nothing${withCities ? ', with a city list above the card' : ''} (${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await pairedPage(page, wall);
      if (withCities) {
        await tab(page, 'set');
        await page.fill('#city-q', 'القطيف');
        await page.click('#city-search');
        await expect(page.locator('#city-list .item').first()).toBeVisible({ timeout: 10_000 });
      }
      await tab(page, 'home');
      wall.mock.setDashboard({ clockWarning: 'clock_behind' });
      await expect(page.locator('#warn')).toHaveText(MSG.clockDoubt.banner);
      const box = await page.locator('#warn').boundingBox();
      const x = box.x + box.width / 2, y = box.y + box.height / 2;
      await page.mouse.click(x, y);
      const b = await geometry(page);                                                    // the card is in place by now: the handler is synchronous
      await page.mouse.click(x, y);                                                      // the same point again, at once
      await page.mouse.click(b.btn.cx, b.btn.cy);                                        // and the button itself, still inside the same double tap
      await expectTheCardInView(page);
      await page.waitForTimeout(300);
      expect(timeProposals(wall), 'a double tap proposes nothing').toBe(0);
      await page.waitForTimeout(700);
      await page.mouse.click(b.btn.cx, b.btn.cy);                                        // later, the button's own press proposes
      await expect.poll(() => timeProposals(wall)).toBe(1);
    });
  }
}

// Rulings 696, 697: while the wall's time is in doubt (clockWarning clock_behind) the page keeps the next prayer's name and time, shows «الوقت غير مؤكد» in place of the countdown
// (nothing ticks), highlights no prayer, and the banner says the screen's time is unconfirmed (it no longer calls the clock «متأخرة»); a zone-only warning and no warning keep
// today's behaviour. Rows are vectors.json clockDoubt. At 360 px and at 130 % and 200 % font (ruling 359); the other engine is CI's.
for (const v of PHONE_VIEWS) {
  test(`clock in doubt: no ticking countdown, no highlight, the sentence and the banner of the shared rows (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    const S = MSG.clockDoubt;
    const countdown = page.locator('#next-countdown');
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(1);
    await expect(countdown).toHaveText(/[٠-٩]/);                                   // ticking
    await expect(page.locator('#warn')).toBeHidden();
    wall.mock.setDashboard({ clockWarning: 'clock_behind' });
    await expect(countdown).toHaveText(S.uncertain);
    await expect(page.locator('#warn')).toHaveText(S.banner);
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(0);
    await expect(page.locator('#next-name')).not.toHaveText('—');                    // the name and the time stay
    await expect(page.locator('#next-time')).not.toHaveText('—');
    await page.waitForTimeout(2300);
    await expect(countdown).toHaveText(S.uncertain);                                // it does not tick back
    await expectNoSidewaysScroll(page);
    wall.mock.setDashboard({ clockWarning: 'tz_mismatch' });                        // the zone only (ruling 709): no countdown and no highlight either, but the zone's own banner
    await expect(countdown).toHaveText(S.uncertain);
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(0);
    await expect(page.locator('#warn')).toContainText('المنطقة الزمنية');
    await expect(page.locator('#warn')).not.toHaveText(S.banner);
    await expect(page.locator('#next-name')).not.toHaveText('—');
    wall.mock.setDashboard({ clockWarning: 'tz_mismatch', countdown: true });       // 1.0.4, item 70: a phone's time under a zone warning counts down, as on the wall
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(1);
    await expect(countdown).toHaveText(/[٠-٩]/);
    await expect(page.locator('#warn')).toContainText('المنطقة الزمنية');             // the zone's banner stays
    wall.mock.setDashboard({ clockWarning: 'tz_mismatch', countdown: false });      // 1.0.4, a plain wall under the same warning
    await expect(countdown).toHaveText(S.uncertain);
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(0);
    wall.mock.setDashboard({ clockWarning: 'none', countdown: null });
    await expect(page.locator('#warn')).toBeHidden();
    await expect(page.locator('#prayer-list .p.next')).toHaveCount(1);
    await expect(countdown).toHaveText(/[٠-٩]/);                                    // and the countdown ticks again
  });
}

// Ruling 854 D7 (ruling 695's field): a 1.0.4 wall says why it has no times. A far-north mosque in Doubt (`not_here` with clock_behind) keeps its Hijri date and the
// older sentence, which an Unset wall (`clock_unset`) does not: the overlap the page could not tell apart on 1.0.3 ends. Rows are vectors.json prayerUnavailable.
test('prayer times unavailable at a far-north mosque in doubt: the Hijri date stays, the sentence is not the unset one', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await expect(page.locator('#prayer-list .p').first()).toBeVisible();
  wall.mock.setDashboard({ prayerStatus: 'unavailable', clockWarning: 'clock_behind', prayerReason: 'not_here' });
  await expect(page.locator('#prayer-list')).toContainText('الموقع');
  await expect(page.locator('#prayer-list')).not.toHaveText(MSG.prayerUnavailable.unset);
  await expect(page.locator('#hijri-card')).toBeVisible();
  wall.mock.setDashboard({ prayerReason: 'clock_unset', eventsEmpty: true });
  await expect(page.locator('#prayer-list')).toHaveText(MSG.prayerUnavailable.unset);
  await expect(page.locator('#hijri-card')).toBeHidden();
});
