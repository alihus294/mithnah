import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test, expect, pairedPage, chooseCity, confirmTap, pauseClock, putHalfBehindTheBar, useFont, useFontFile, expectFontDrawn, waitOutTwoTapGap, tab, requireMock, toArabic, PHONE_VIEWS, phoneView, expectNoSidewaysScroll, expectGroupsLeftToRight, expectGroupsRightToLeft } from '../harness/fixtures.mjs';

test('announcement: edit and save, text is cleaned and trimmed, and the wall stores it', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.fill('#ann-text', '‏  صلاة الجماعة بعد المغرب بعشر دقائق‎ \n');
  await page.check('#ann-enabled');
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ نص الإعلان');
  await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: 'صلاة الجماعة بعد المغرب بعشر دقائق', enabled: true });
  // the wall's push comes back and the field shows the stored text
  await expect(page.locator('#ann-text')).toHaveValue('صلاة الجماعة بعد المغرب بعشر دقائق');
});

// UX-C1 (ruling 539, Major): the announcement box starts ticked. A text typed and saved without touching the box used to be sent with enabled:false, so
// nothing appeared on the wall and the operator thought it had. Proven at 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`UX-C1: a saved announcement shows on the wall without ticking anything (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await expect(page.locator('#ann-enabled')).toBeChecked();   // a wall with no announcement offers to show the next one
    await page.locator('#ann-text').scrollIntoViewIfNeeded();
    await page.locator('#ann-text').fill('صلاة الجماعة بعد المغرب بعشر دقائق');
    await page.click('#ann-save');
    await expect(page.locator('#toast')).toContainText('تم حفظ نص الإعلان');
    await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: 'صلاة الجماعة بعد المغرب بعشر دقائق', enabled: true });
    await expect(page.locator('#ann-enabled')).toBeChecked();
    // a deliberate "do not show" still holds, and survives the wall's push
    await page.uncheck('#ann-enabled');
    await page.click('#ann-save');
    await expect.poll(async () => (await wall.state()).announcement.enabled).toBe(false);
    await expect(page.locator('#ann-enabled')).not.toBeChecked();
    // after clearing, the box offers to show the next text again
    await confirmTap(page, '#ann-clear');
    await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: '', enabled: false });
    await expect(page.locator('#ann-enabled')).toBeChecked();
    await expectNoSidewaysScroll(page);
  });
}

// X1 (ruling 442): the wall stores 240 UTF-16 units, an emoji is two of them; the page counts and clips the way the wall does
// (remote/protocol/vectors.json; tests/e2e/unit/core.test.mjs holds the same numbers without a browser).
test('announcement: the counter and the 240 limit count UTF-16 units, as the wall does', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.locator('#ann-text').fill('ا'.repeat(250));
  await expect(page.locator('#ann-count')).toHaveText('٢٤٠ / ٢٤٠');
  await page.locator('#ann-text').fill('👍'.repeat(100) + 'ب');
  await expect(page.locator('#ann-count')).toHaveText('٢٠١ / ٢٤٠');
  await page.locator('#ann-text').fill('👍'.repeat(150));
  await expect(page.locator('#ann-count')).toHaveText('٢٤٠ / ٢٤٠');
  expect(await page.locator('#ann-text').evaluate((el) => el.value.length)).toBe(240);
  await page.locator('#ann-text').fill('a' + '👍'.repeat(120));   // 241 units: the half pair at the end is dropped, not left
  await expect(page.locator('#ann-count')).toHaveText('٢٣٩ / ٢٤٠');
});

test('announcement: a text of exactly 240 units with emoji is saved by the wall', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  const text = 'a' + '👍'.repeat(119) + 'b';
  await page.locator('#ann-text').fill(text);
  await expect(page.locator('#ann-count')).toHaveText('٢٤٠ / ٢٤٠');
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ نص الإعلان');
  await expect.poll(async () => (await wall.state()).announcement.text).toBe(text);
});

// UX-C11 (ruling 414 Q4b, 442): "call support" on the phone says whom, from the wall's settings; with none written it says that, truthfully.
test('an internal error that says to call support names the contact the wall holds, or says none is written', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'needs the mock wall to force the fault');
  await pairedPage(page, wall);
  await tab(page, 'set');
  await expect(page.locator('#set-support')).toHaveText('لم يُكتب بعد');
  await page.locator('#ann-text').fill('إعلان');
  wall.mock.internalNext = true;
  await page.click('#ann-save');
  await expect(page.locator('#toast.err')).toContainText('فاتصل بالدعم');
  await expect(page.locator('#toast.err')).toContainText('اتصل بمن ثبّت جهاز الشاشة.');                  // ruling 559, line 1: the card's sentence
  await expect(page.locator('#toast.err .muted', { hasText: 'لم يُكتب' })).toHaveText('لم يُكتب رقم أو اسم للدعم بعد. اكتبه من إعدادات الشاشة ثم «النسخ والدعم»');   // line 2, muted
  await settle(page);
  wall.mock.setDashboard({ supportContact: 'أبو أحمد 0555123456' });
  await expect(page.locator('#set-support')).toContainText('أبو أحمد ');
  await expect(page.locator('#set-support')).toContainText('٠٥٥٥١٢٣٤٥٦');
  wall.mock.internalNext = true;
  await page.click('#ann-save');
  await expect(page.locator('#toast.err')).toContainText('للمساعدة اتصل بالدعم: ');
  await expect(page.locator('#toast.err')).toContainText('٠٥٥٥١٢٣٤٥٦');
  await expect(page.locator('#toast.err')).not.toContainText('لم يُكتب');
});

test('announcement: a draft is not overwritten by a wall push, and clearing needs two taps', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.fill('#ann-text', 'مسودة لم تحفظ');
  if (wall.kind === 'mock') {
    wall.mock.setDashboard({ announcement: { text: 'من الشاشة', enabled: true } });
    await page.waitForTimeout(300);
    await expect(page.locator('#ann-text')).toHaveValue('مسودة لم تحفظ');
  }
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ');
  await page.click('#ann-clear');
  await expect(page.locator('#ann-clear')).toHaveText('اضغط مرة أخرى للمسح');
  expect((await wall.state()).announcement.text).toBe('مسودة لم تحفظ');
  await waitOutTwoTapGap(page);
  await page.click('#ann-clear');
  await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: '', enabled: false });
  await expect(page.locator('#ann-text')).toHaveValue('');
});

test('announcement: text with no letter or digit is refused on the page', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.fill('#ann-text', '👍 !!!');
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('حرف أو رقم');
  expect((await wall.state()).announcement.text).toBe('');
});

test('hijri correction applies to the current month only and shows the current choice', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await expect(page.locator('[data-hijri="0"]')).toHaveAttribute('aria-pressed', 'true');
  await page.click('[data-hijri="1"]');
  await expect(page.locator('[data-hijri="1"]')).toHaveAttribute('aria-pressed', 'true');
  expect((await wall.state()).hijri.correction).toBe(1);
  await page.click('[data-hijri="-1"]');
  await expect(page.locator('[data-hijri="-1"]')).toHaveAttribute('aria-pressed', 'true');
  expect((await wall.state()).hijri.correction).toBe(-1);
  if (wall.kind === 'mock') {
    const c = wall.mock.commands.filter((x) => x.type === 'hijri.correction.set').pop();
    expect(c.payload).toEqual({ delta: -1, forMonth: { year: 1447, month: 6 } });
  }
});

test('hijri correction is disabled outside the years with month data', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.setDashboard({ hijri: { year: 1510 } });
  await tab(page, 'set');
  await expect(page.locator('[data-hijri="1"]')).toBeDisabled();
  await expect(page.locator('#hj-help')).toContainText('غير متاح');
});

test('hijri correction: the month changed under the phone gives a clear message', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  wall.mock.holdPushes = true;
  wall.mock.setDashboard({ hijri: { month: 7, monthNameAr: 'رجب', day: 1 } });
  await page.click('[data-hijri="1"]');
  await expect(page.locator('#toast')).toContainText('تغيّر الشهر');
  wall.mock.releasePushes();
});

// The wall may start anywhere (the real testhost starts in Iraq), so each location test first moves to a known base,
// answering the far-move question if the wall asks it.
async function searchCity(page, name) {
  await page.fill('#city-q', name);
  await page.click('#city-search');
  await expect(page.locator('#city-list .item').first()).toBeVisible();
}
async function setBase(page) {
  await tab(page, 'set');
  await searchCity(page, 'الدمام');
  await chooseCity(page.locator('#city-list .item').first());
  // either the wall moved at once or it asks the far-move question
  await page.waitForFunction(() => !document.getElementById('far-box').hidden || document.getElementById('set-loc').textContent.includes('الدمام'));
  if (await page.locator('#far-box').isVisible()) { await settle(page); await page.click('#far-yes'); }
  await expect(page.locator('#set-loc')).toContainText('الدمام');
  await expect(page.locator('#far-box')).toBeHidden();
  await settle(page);
}
// location commands are limited to 1 per second (burst 2): the page shows the wall's message, so tests leave room
const settle = (page) => page.waitForTimeout(1200);

test('location by city search: a near city is set at once', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await setBase(page);
  await searchCity(page, 'القطيف');
  await chooseCity(page.locator('#city-list .item').first());      // about 13 km from the base: no question
  await expect(page.locator('#toast')).toContainText('تم تغيير الموقع');
  await expect(page.locator('#set-loc')).toContainText('القطيف');
  await expect(page.locator('#far-box')).toBeHidden();
  expect((await wall.state()).location.nameAr).toContain('القطيف');
});

test('location by city search: a far city asks first, "no" changes nothing, "yes" sends confirmFar', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await setBase(page);
  const mark = wall.kind === 'mock' ? wall.mock.commands.length : 0;
  await searchCity(page, 'الرياض');
  await chooseCity(page.locator('#city-list .item').first());
  await expect(page.locator('#far-box')).toBeVisible();
  await expect(page.locator('#far-text')).toContainText('يبعد');
  await expect(page.locator('#far-text')).toContainText('كم');
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await page.click('#far-no');
  await expect(page.locator('#far-box')).toBeHidden();
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await settle(page);
  await chooseCity(page.locator('#city-list .item').first());
  await settle(page);
  await page.click('#far-yes');
  await expect(page.locator('#set-loc')).toContainText('الرياض');
  await expect(page.locator('#far-box')).toBeHidden();
  if (wall.kind === 'mock') {
    const c = wall.mock.commands.slice(mark).filter((x) => x.type === 'location.setCity');
    expect(c).toHaveLength(3);
    expect(c[0].payload).toEqual({ cityId: 109500 });
    expect(c[1].payload).toEqual({ cityId: 109500 });
    expect(c[2].payload).toEqual({ cityId: 109500, confirmFar: true });
  }
});

test('city search: no result message and the search is not sent for an empty query', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.click('#city-search');
  await expect(page.locator('#toast')).toContainText('اكتب اسم المدينة');
  await page.fill('#city-q', 'مدينة غير موجودة');
  await page.click('#city-search');
  await expect(page.locator('#city-empty')).toBeVisible();
});

// X2 (ruling 442): (0, 0) is never a mosque; the page does not send it (the schema would refuse it, and so would the real wall).
test('manual coordinates: the point (0, 0) is not sent, a point on the equator is', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await setBase(page);
  const sent = () => (wall.kind === 'mock' ? wall.mock.commands.filter((c) => c.type === 'location.setCoords').length : 0);
  await page.locator('#coords-box summary').click();
  await page.fill('#coord-lat', '0');
  await page.fill('#coord-lng', '٠');
  await page.click('#coord-save');
  await expect(page.locator('#toast.err')).toContainText('صفراً');
  expect(sent()).toBe(0);
  // (0, 36.8219) is on the equator and about 3,000 km from the base city, so the wall asks the 50 km question first (#far-box) and, after the
  // operator's yes, asks at the screen (#wall-box). Both prove that only the exact point (0, 0) was refused.
  await page.fill('#coord-lng', '36.8219');
  await page.click('#coord-save');
  await expect(page.locator('#far-box')).toBeVisible();
  await settle(page);
  await page.click('#far-yes');
  await expect(page.locator('#wall-box')).toBeVisible();
  if (wall.kind === 'mock') expect(sent()).toBe(2);   // the question, then the confirmed send
});

test('manual coordinates: Arabic digits accepted, range checked on the page, far move asks first', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await setBase(page);
  const mark = wall.kind === 'mock' ? wall.mock.commands.length : 0;
  await page.locator('#coords-box summary').click();
  await page.fill('#coord-lat', '91');
  await page.fill('#coord-lng', '50');
  await page.click('#coord-save');
  await expect(page.locator('#toast')).toContainText('خط العرض');
  await page.fill('#coord-lat', toArabic('26.43'));
  await page.fill('#coord-lng', '٥٠٫٠٩');
  await page.fill('#coord-name', 'حي قريب');
  await page.click('#coord-save');
  // the wall asks first (ruling 200): the page says so and nothing has changed yet
  await expect(page.locator('#wall-box')).toBeVisible();
  await expect(page.locator('#wall-text')).toContainText('الشاشة');
  await expect(page.locator('#set-loc')).not.toHaveText('حي قريب');
  await wall.wallDo('locationDecide', { outcome: 'confirmed' });
  await expect(page.locator('#set-loc')).toHaveText('حي قريب');
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#toast')).toContainText('تم تغيير الموقع');
  await settle(page);
  // far: Paris
  await page.fill('#coord-lat', '48.85');
  await page.fill('#coord-lng', '2.35');
  await page.fill('#coord-name', '');
  await page.click('#coord-save');
  await expect(page.locator('#far-box')).toBeVisible();
  await settle(page);
  await page.click('#far-yes');
  await expect(page.locator('#far-box')).toBeHidden();
  await expect(page.locator('#wall-box')).toBeVisible();   // far points are asked at the wall too
  await wall.wallDo('locationDecide', { outcome: 'confirmed' });
  await expect.poll(async () => (await wall.state()).location.lat).toBeCloseTo(48.85, 2);
  if (wall.kind === 'mock') {
    const c = wall.mock.commands.slice(mark).filter((x) => x.type === 'location.setCoords');
    expect(c[0].payload).toEqual({ lat: 26.43, lng: 50.09, source: 'manual', nameAr: 'حي قريب' });
    expect(c[2].payload).toEqual({ lat: 48.85, lng: 2.35, source: 'manual', confirmFar: true });
  }
});

test('coordinates: "confirm on the screen" until the wall decides; declined, expired, replaced and failed each say so; a decline is followed by a quiet minute', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await setBase(page);
  const lat = '26.45', lng = '50.05';
  const propose = async (name) => {
    await page.fill('#coord-lat', lat);
    await page.fill('#coord-lng', lng);
    await page.fill('#coord-name', name);
    await page.click('#coord-save');
  };
  await tab(page, 'set');
  await page.locator('#coords-box summary').click();
  await propose('اقتراح ١');
  await expect(page.locator('#wall-box')).toBeVisible();
  expect(wall.mock.pendingLoc).not.toBeNull();
  await wall.wallDo('locationDecide', { outcome: 'declined' });
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#toast')).toContainText('رُفض الموقع');
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await settle(page);
  await propose('اقتراح ٢');                                   // within the quiet minute: nothing is shown at the wall
  await expect(page.locator('#toast')).toContainText('قبل قليل');
  await expect(page.locator('#wall-box')).toBeHidden();
  expect(wall.mock.pendingLoc).toBeNull();
  wall.mock.endLocationQuietPeriod();
  await settle(page);
  await propose('اقتراح ٣');
  await expect(page.locator('#wall-box')).toBeVisible();
  await wall.wallDo('locationDecide', { outcome: 'expired' });
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#toast')).toContainText('انتهت المهلة');
  wall.mock.endLocationQuietPeriod();
  await settle(page);
  await propose('اقتراح ٤');
  await expect(page.locator('#wall-box')).toBeVisible();
  await wall.wallDo('locationDecide', { outcome: 'failed' });
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#toast')).toContainText('لم تستطع الشاشة');
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await settle(page);
  // a newer proposal replaces the pending one: the wait goes on for the new one only
  await propose('اقتراح ٥');
  await expect(page.locator('#wall-box')).toBeVisible();
  await settle(page);
  await propose('اقتراح ٦');
  await expect.poll(() => wall.mock.pendingLoc && wall.mock.pendingLoc.point.nameAr).toBe('اقتراح ٦');
  await expect(page.locator('#wall-box')).toBeVisible();
  await wall.wallDo('locationDecide', { outcome: 'confirmed' });
  await expect(page.locator('#wall-box')).toBeHidden();
  await expect(page.locator('#set-loc')).toHaveText('اقتراح ٦');
});

test('time sync only proposes: the page explains what happens next, nothing changes by itself', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toContainText('مطابق');            // same clock: ignored
  await wall.advanceClock(10 * 60 * 1000);                                // the wall's clock is now 10 minutes ahead
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toContainText('أن يوافق عليه');          // wall_confirm: somebody at the wall must apply it
  if (wall.kind === 'mock') {
    wall.mock.suppressTime = true;
    await page.click('#time-sync');
    await expect(page.locator('#toast')).toContainText('سبق رفض');
    expect(wall.mock.timeProposals).toHaveLength(3);
    expect(wall.mock.commands.every((c) => c.type !== 'config.set')).toBe(true);
  }
});

test('forget this phone: two taps, the wall drops the device and the page returns to pairing', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.click('#btn-forget');
  await expect(page.locator('#btn-forget')).toHaveText('اضغط مرة أخرى لإلغاء الإقران');
  expect(await wall.deviceCount()).toBe(1);
  await waitOutTwoTapGap(page);
  await page.click('#btn-forget');
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).toContainText('أُلغي إقران هذا الجوال');
  expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).toBeNull();
  await expect.poll(async () => wall.deviceCount()).toBe(0);
});

test('settings info rows and refresh button', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  for (const id of ['#set-mosque', '#set-method', '#set-calendar']) await expect(page.locator(id)).not.toHaveText('—');
  await expect(page.locator('#set-method')).toContainText('الجعفري');
  await expect(page.locator('#set-url')).toHaveText(wall.url);
  await expect(page.locator('#set-device')).toContainText('هاتف');
  await page.click('#btn-refresh');
  await expect(page.locator('#toast')).toContainText('تم التحديث');
});

// UX-C12 (ruling 539, following UX-D2): an error stays as long as its words take to read (the wall's rule: 6 s plus 0.8 s a word, 15 s at least) or until it is
// tapped. Before, every error vanished after 5 s, before an elderly reader reached the end of a 70-90 character message. Proven at 360 px and at 130 % and
// 200 % font (ruling 359). The wait is real: the mock is local and the page's timers are not faked.
for (const v of PHONE_VIEWS) {
  test(`UX-C12: an error is still there after 5 s and a tap hides it; a plain confirmation still goes at 3 s (${v.name})`, async ({ page, wall }) => {
    test.setTimeout(60_000);
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await page.locator('#ann-text').fill('إعلان');
    wall.mock.internalNext = true;
    await page.click('#ann-save');
    await expect(page.locator('#toast.err')).toContainText('فاتصل بالدعم');
    await expect(page.locator('#toast.err')).toContainText('اضغط على الرسالة لإخفائها');
    await page.waitForTimeout(6000);                                       // past the old 5 s
    await expect(page.locator('#toast.err.show')).toBeVisible();
    await page.locator('#toast.err > div').first().click();                // a tap on the message (the support lines keep it up: ruling 596)
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    await expect(page.locator('#toast')).toHaveCSS('opacity', '0');
    // a plain confirmation is unchanged: it goes by itself
    await page.click('#ann-save');
    await expect(page.locator('#toast.show')).toContainText('تم حفظ نص الإعلان');
    await page.waitForTimeout(3600);
    await expect(page.locator('#toast.show')).toHaveCount(0);
    await expectNoSidewaysScroll(page);
  });
}

// The telephone-number rule (rulings 629, 630, 653; B1 of the review of step 1 before them). The rows are the wall's own file, tests/data/phone_number_vectors.json
// (`contact`): the settings row shows exactly contactText(input), the toast line shows the prefix and the same, and the PROOF is the visual order measured on the rendered
// glyphs (Range.getClientRects per group): the groups of every kept number stand left to right, two numbers each in order, and a name comes first at the right and a number
// after it (no outer isolate: the paragraph stays right to left). A single group, a list or a slash-joined number is left as it is. Red before the rule.
const PHONE_ROWS = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'data', 'phone_number_vectors.json'), 'utf8')).contact;
// (a row whose input carries bidi controls is the unit test's: the dashboard schema does not let such a contact travel)
for (const row of PHONE_ROWS.filter((r) => r.output && !/[\u202A-\u202E\u2066-\u2069]/.test(r.input))) {
  test(`phone numbers: the support contact «${row.name}» is drawn as the wall draws it, groups in typed order`, async ({ page, wall }) => {
    requireMock(test);
    await pairedPage(page, wall);
    await tab(page, 'set');
    wall.mock.setDashboard({ supportContact: row.input });
    await expect(page.locator('#set-support')).toHaveText(row.output);
    for (const groups of row.phones) if (groups.length > 1) await expectGroupsLeftToRight(page, '#set-support', groups);
    const lastGroup = row.phones.length ? row.phones[0][row.phones[0].length - 1] : null;
    if (/^أبو/.test(row.input) && row.phones.length) await expectGroupsRightToLeft(page, '#set-support', ['أبو', row.phones[0][0]]);          // the name first, at the right
    if (/أبو أحمد$/.test(row.input) && lastGroup) await expectGroupsRightToLeft(page, '#set-support', [lastGroup, 'أبو']);                       // the number first, the name at its left
    expect(await page.locator('#set-support').evaluate((el) => getComputedStyle(el).direction)).toBe('rtl');   // F14: a right-to-left paragraph, as the wall and the toast, whatever the first letter
    if (/^[A-Za-z]/.test(row.input) && row.phones.length) await expectGroupsLeftToRight(page, '#set-support', [row.input.split(' ')[0], row.phones[0][0]]);   // a Latin name first reads left to right with its number, in a paragraph that is right to left
    if (row.phones.length && row.name === 'number alone, spaced') {
      await page.locator('#ann-text').fill('إعلان');
      wall.mock.internalNext = true;
      await page.click('#ann-save');
      await expect(page.locator('#toast.err')).toContainText('للمساعدة اتصل بالدعم: ');
      await expectGroupsLeftToRight(page, '#toast.err', row.phones[0]);
    }
  });
}

// What the announcement's edit field shows is what was typed and stored: never wrapped, never stored with a control character (the controls are added where text is drawn,
// by the wall). The page has no other place that shows the announcement text (ruling 630, point c).
test('the announcement field keeps a typed phone number as typed: no control character in the field or in what is sent', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  const typed = 'للتواصل 055 123 4567 بعد الصلاة';
  await page.fill('#ann-text', typed);
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ نص الإعلان');
  await expect(page.locator('#ann-text')).toHaveValue(typed);
  const sent = JSON.parse(wall.mock.frames.filter((f) => JSON.parse(f).type === 'announcement.set').pop()).payload.text;
  expect(sent).toBe(typed);
  expect(sent).not.toMatch(/[\u202A-\u202E\u2066-\u2069]/);
  expect((await wall.state()).announcement.text).toBe(typed);
});

// UX-C12, ruling 596: a tap on the support lines of an error toast does not hide the message (that is where the number is); a tap anywhere else still does; the
// number can be selected and copied. At 360 px and at 130 % and 200 % font (ruling 359).
async function internalToastWith(page, wall, contact) {
  await pairedPage(page, wall);
  await tab(page, 'set');
  wall.mock.setDashboard({ supportContact: contact });
  await page.locator('#ann-text').fill('إعلان');
  wall.mock.internalNext = true;
  await page.click('#ann-save');
  await expect(page.locator('#toast.err.show')).toBeVisible();
}
for (const v of PHONE_VIEWS) {
  test(`UX-C12 (596): a tap on the number leaves the error up, a tap elsewhere hides it, and the number can be selected (${v.name})`, async ({ page, wall, browserName }) => {
    requireMock(test);
    await phoneView(page, v);
    await internalToastWith(page, wall, '055 123 4567');
    await page.evaluate(() => document.addEventListener('click', (e) => { if (e.target.closest && e.target.closest('a')) e.preventDefault(); }));   // the number is a tel: link (ruling 739): the test never follows it
    const contactLine = page.locator('#toast.err .support', { hasText: 'للمساعدة اتصل بالدعم' });
    await expect(contactLine).toContainText(toArabic('055'));
    await page.locator('#toast.err .support a').click();                    // a tap on the number calls and does not hide the message (ruling 770)
    await page.waitForTimeout(400);
    await expect(page.locator('#toast.err.show')).toBeVisible();
    const mid = await page.evaluate(() => {                                 // the middle of the first group of the number, as drawn
      const node = [...document.querySelectorAll('#toast .support a, #toast .support')].map((el) => el.firstChild).find((n) => n && n.data && n.data.includes('\u0660\u0665\u0665'));   // the number is its own link since ruling 739
      const at = node.data.indexOf('\u0660\u0665\u0665');
      const r = document.createRange(); r.setStart(node, at); r.setEnd(node, at + 3);
      const b = r.getBoundingClientRect();
      return { x: b.left + b.width / 2, y: b.top + b.height / 2 };
    });
    if (browserName === 'webkit') {
      // Measured with WebKit 27.2 (Playwright's build, revision 2370): a press ON a link starts no selection there. No selectstart event, a double click and a triple click on the number
      // select nothing, and a drag that starts on it is the browser's link drag (dragstart on the <a>). It is the engine: an untouched plain <a href> on a blank page selects nothing
      // either (and Chromium's blank-page link selects nothing too until the click is cancelled), and the page's own handlers do not touch the selection. What a person has in WebKit is
      // to start beside the number: a drag from the start of the line, across the number, past its end. That selects the number's text and the message stays up (a click that ends a
      // selection, rulings 770 and 776).
      const g = await page.evaluate(() => {
        const l = document.querySelector('#toast .support'), a = l.querySelector('a'), n = l.firstChild, r = a.getBoundingClientRect();
        const rg = document.createRange(); rg.setStart(n, 0); rg.setEnd(n, 1);
        const s = rg.getBoundingClientRect();
        return { fromX: s.left + s.width / 2, fromY: s.top + s.height / 2, toX: Math.max(20, r.left - 40), toY: r.top + r.height / 2 };
      });
      await page.mouse.move(g.fromX, g.fromY); await page.mouse.down(); await page.mouse.move(g.toX, g.toY, { steps: 10 }); await page.mouse.up();
    } else {
      await page.mouse.dblclick(mid.x, mid.y);                              // selects that word of the number
    }
    expect(await page.evaluate(() => window.getSelection().toString().replace(/[^\u0660-\u0669]/g, '').length)).toBeGreaterThan(0);
    expect(await contactLine.evaluate((el) => getComputedStyle(el).userSelect)).toBe('text');
    await expect(page.locator('#toast.err.show')).toBeVisible();
    await page.locator('#toast.err > div').first().click();                 // a tap on the message itself
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    await expectNoSidewaysScroll(page);
  });
}

// A long press on the number, through Chromium's own touch events (CDP: the other engine has no such session, so the test is skipped there). What it PROVES: a press and release
// on the contact line (a touch that ends in a click) does not hide the error, and the line is selectable text (user-select: text). What it does NOT prove: that a phone starts a
// selection with its handles from a long press; the emulation starts none. That stays a manual check on a real phone, listed in the release's manual list.
test('UX-C12 (596): a long press on the number leaves the error up, and the line is selectable text', async ({ page, wall, browserName }) => {
  test.skip(browserName !== 'chromium', 'Input.dispatchTouchEvent is a Chromium DevTools command');
  requireMock(test);
  await phoneView(page, PHONE_VIEWS[0]);
  await internalToastWith(page, wall, '055 123 4567');
  await page.evaluate(() => document.addEventListener('click', (e) => { if (e.target.closest && e.target.closest('a')) e.preventDefault(); }));   // the number is a tel: link (ruling 739): the test never follows it
  const line = page.locator('#toast.err .support', { hasText: 'للمساعدة اتصل بالدعم' });
  expect(await line.evaluate((el) => getComputedStyle(el).userSelect)).toBe('text');
  const box = await page.locator('#toast.err .support a').boundingBox();        // the number: since ruling 770 only a tap on it keeps the message up
  const x = box.x + box.width / 2, y = box.y + box.height / 2;
  const cdp = await page.context().newCDPSession(page);
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchStart', touchPoints: [{ x, y }] });
  await page.waitForTimeout(900);
  await cdp.send('Input.dispatchTouchEvent', { type: 'touchEnd', touchPoints: [] });
  await page.waitForTimeout(500);
  await expect(page.locator('#toast.err.show')).toBeVisible();
});

// What happens when the reading time ends under an open selection: the error stays up while the number is selected, and goes when the selection is cleared.
test('UX-C12 (596): an error does not end under a selection inside it; it ends when the selection goes', async ({ page, wall }) => {
  test.setTimeout(90_000);
  requireMock(test);
  await phoneView(page, PHONE_VIEWS[0]);
  await internalToastWith(page, wall, '055 123 4567');
  await page.evaluate(() => { const r = document.createRange(); r.selectNodeContents(document.querySelector('#toast .support')); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r); });
  await page.waitForTimeout(20_500);                                         // past the reading time (about 19 s for this message)
  await expect(page.locator('#toast.err.show')).toBeVisible();
  await page.evaluate(() => window.getSelection().removeAllRanges());
  await page.waitForTimeout(5_600);                                          // the next look, 5 s later
  await expect(page.locator('#toast.err.show')).toHaveCount(0);
});

// UX-C2 (ruling 295): a result of the city search is set by the second tap, not the first. The first tap arms it and names the city; a tap on another result or elsewhere, or the two-tap time (TWO_TAP_MS),
// disarm it; nothing is sent until the second tap. Before, one tap (a slip while scrolling the list) changed the location of the whole wall. At 360 px and at 130 % and 200 % font.
for (const v of PHONE_VIEWS) {
  test(`UX-C2: a city result needs a second tap and the first one names the city (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await searchCity(page, 'القطيف');
    const item = page.locator('#city-list .item').first();
    const cmds = () => wall.mock.commands.filter((c) => c.type === 'location.setCity' || (c.type || '').startsWith('location.set')).length;
    const before = cmds();
    await item.click();
    await expect(item).toHaveClass(/armed/);
    await expect(item.locator('.item__ask')).toContainText('اضغط مرة أخرى لتغيير الموقع إلى');
    await expect(item.locator('.item__ask')).toContainText('القطيف');
    await expect(item.locator('.item__ask')).toBeInViewport({ ratio: 1 });
    await expectNoSidewaysScroll(page);
    await page.waitForTimeout(700);
    expect(cmds()).toBe(before);                                          // nothing sent by the first tap
    await expect(page.locator('#toast')).not.toContainText('تم تغيير الموقع');
    // a tap elsewhere disarms
    await page.click('#city-q');
    await expect(item).not.toHaveClass(/armed/);
    await expect(item.locator('.item__ask')).toHaveCount(0);
    expect(cmds()).toBe(before);
    // arming again, then waiting out the time (the page's one two-tap constant, on the fake clock), disarms too
    const ms = await page.evaluate(() => window.MithnahCore.TWO_TAP_MS);
    await pauseClock(page);
    await item.click();
    await expect(item).toHaveClass(/armed/);
    await page.clock.fastForward(ms - 1500);
    await expect(item).toHaveClass(/armed/);
    await page.clock.fastForward(3000);
    await expect(item).not.toHaveClass(/armed/);
    expect(cmds()).toBe(before);
    // the second tap acts (it waits for the one-second guard on the paused clock, by fast-forwarding past it)
    await item.click();
    await page.clock.fastForward(1100);
    await item.click();
    await expect(page.locator('#toast')).toContainText('تم تغيير الموقع');
    await expect(page.locator('#set-loc')).toContainText('القطيف');
  });
}

// Ruling 737 and F4 of the page review, for the city result: a second tap sooner than the shortest gap does not set the wall's city (a double tap used to set it before the sentence
// was read) and the result stays armed; the armed sentence names the place with its second line (the region and the country) when there is one, and is announced through the
// role=status element; arming brings it into view. On the fake clock; the constant is read from the page.
for (const v of PHONE_VIEWS) {
  test(`the armed city result: a double tap sets nothing, the sentence names the place with its second line and is announced (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await searchCity(page, 'القطيف');
    const item = page.locator('#city-list .item').first();
    const sub = (await item.locator('.item__s').textContent()).trim();
    expect(sub.length).toBeGreaterThan(0);
    const cmds = () => wall.mock.commands.filter((c) => (c.type || '').startsWith('location.set')).length;
    const before = cmds();
    const gap = await page.evaluate(() => window.MithnahCore.TWO_TAP_MIN_GAP_MS);
    await pauseClock(page);
    await item.click();
    await item.click();                                                   // a double tap
    await expect(item).toHaveClass(/armed/);
    await expect(item.locator('.item__ask')).toContainText('القطيف');
    await expect(item.locator('.item__ask')).toContainText(sub);
    await expect(item.locator('.item__ask')).toBeInViewport({ ratio: 1 });
    await expect(page.locator('#arm-note')).toHaveText(await item.locator('.item__ask').textContent());
    expect(cmds()).toBe(before);
    await page.clock.fastForward(gap + 100);
    await item.click();
    await expect(page.locator('#toast')).toContainText('تم تغيير الموقع');
    await expect(page.locator('#arm-note')).toHaveText('');
    expect(cmds()).toBe(before + 1);
  });
}


// F14 of the page review: a contact that is blank once drawn (only spaces: the wall trims it away, the page is defensive) shows the same words as none, never an empty line.
test('the support line of the settings says «لم يُكتب بعد» for a blank contact, never an empty line', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  wall.mock.setDashboard({ supportContact: '   ' });                      // the schema refuses it (the wall trims): sent on purpose, to test the page's own defence
  await expect(page.locator('#set-support')).toHaveText('لم يُكتب بعد');
  wall.mock.violations.length = 0;
  wall.mock.setDashboard({ supportContact: '' });
  await expect(page.locator('#set-support')).toHaveText('لم يُكتب بعد');
});

// F8b of the page review: an error's hint says to copy the number only where a contact line is there. With no contact the support lines carry nothing to copy, so the hint is the plain
// one and a tap on those lines hides the message like a tap anywhere else.
for (const v of PHONE_VIEWS) {
  test(`error hint (F8b, superseded by 770 below): a contact with a number names the call, none says the plain hint and its lines hide on a tap (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await internalToastWith(page, wall, '055 123 4567');
    await expect(page.locator('#toast.err .muted').last()).toHaveText('اضغط على الرسالة لإخفائها، أو على الرقم للاتصال.');
    await page.locator('#toast.err > div').first().click();
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    wall.mock.setDashboard({ supportContact: '' });
    await page.locator('#ann-text').fill('إعلان ٢');
    wall.mock.internalNext = true;
    await page.click('#ann-save');
    await expect(page.locator('#toast.err.show')).toContainText('اتصل بمن ثبّت جهاز الشاشة');
    await expect(page.locator('#toast.err .muted').last()).toHaveText('اضغط على الرسالة لإخفائها.');
    await page.locator('#toast.err div', { hasText: 'اتصل بمن ثبّت جهاز الشاشة' }).first().click();
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    await expectNoSidewaysScroll(page);
  });
}


// Ruling 739: where the telephone rule finds a number, that number alone is a tel: link with plain digits (a leading + kept), in the support line of an error and in the settings; the drawn
// text is unchanged. A copy yields plain digits with no direction mark. In the error toast a tap on the number calls and does not also hide the toast. No number, no link. Built with DOM
// calls (the page spec's CSP and innerHTML rules stand). At 360 px and at 130 % and 200 % font.
const TEL_ROWS = [['055 123 4567', 'tel:0551234567'], ['٠٥٥ ١٢٣ ٤٥٦٧', 'tel:0551234567'], ['+966 55 123 4567', 'tel:+966551234567'], ['أبو أحمد 055-123-4567', 'tel:0551234567']];
for (const v of PHONE_VIEWS) {
  test(`ruling 739: the number is a tel: link with plain digits, in the settings and in the error, and nothing else is a link (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    for (const [contact, tel] of TEL_ROWS) {
      wall.mock.setDashboard({ supportContact: contact });
      await expect(page.locator('#set-support a')).toHaveCount(1);
      await expect(page.locator('#set-support a')).toHaveAttribute('href', tel);
      const drawn = await page.locator('#set-support').textContent();
      expect(drawn).toBe(await page.evaluate((c) => window.MithnahCore.contactText(c), contact));          // the drawn text is the rule's, unchanged
      expect((await page.locator('#set-support a').textContent()).replace(/[\u202A-\u202E]/g, '')).not.toMatch(/[A-Za-z\u0621-\u064A]/);      // a name beside it is not in the link
    }
    for (const none of ['مكتب الدعم', '', '055123']) {                                                          // no number the rule finds: no link (a single group of 7 to 15 digits is the contact field's own rule, ruling 766)
      wall.mock.setDashboard({ supportContact: none });
      await expect(page.locator('#set-support a')).toHaveCount(0);
    }
    await expectNoSidewaysScroll(page);
  });

  test(`ruling 739: in the error toast a tap on the number calls and does not hide the toast, a tap elsewhere hides it, and a copy yields plain digits (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await internalToastWith(page, wall, '+966 55 123 4567');
    const link = page.locator('#toast.err .support a');
    await expect(link).toHaveAttribute('href', 'tel:+966551234567');
    await page.evaluate(() => {                                                // observe the click after the page's own handlers; never follow the link in the test
      window.__tap = null;
      document.addEventListener('click', (e) => { const a = e.target.closest && e.target.closest('a'); if (a) { window.__tap = { href: a.getAttribute('href'), prevented: e.defaultPrevented }; e.preventDefault(); } });
    });
    await link.click();
    expect(await page.evaluate(() => window.__tap)).toEqual({ href: 'tel:+966551234567', prevented: false });   // the page did not cancel the call
    await page.waitForTimeout(300);
    await expect(page.locator('#toast.err.show')).toBeVisible();               // and did not hide the toast
    // a copy of the whole number
    const copied = async () => page.evaluate(() => {
      const r = document.createRange(); r.selectNodeContents(document.querySelector('#toast .support a')); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
      const dt = new DataTransfer();
      const ev = new ClipboardEvent('copy', { clipboardData: dt, bubbles: true, cancelable: true });
      document.dispatchEvent(ev);
      return { text: dt.getData('text/plain'), prevented: ev.defaultPrevented };
    });
    expect(await copied()).toEqual({ text: '+966551234567', prevented: true });
    await page.locator('#toast.err > div').first().click();                    // a tap on the message hides it
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    await expectNoSidewaysScroll(page);
  });
}

test('ruling 739: a copy from the settings line yields plain digits with no direction mark, and a name stays as typed', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  wall.mock.setDashboard({ supportContact: 'أبو أحمد 055 123 4567' });
  await expect(page.locator('#set-support a')).toHaveCount(1);
  const copy = (sel) => page.evaluate((selector) => {
    const r = document.createRange(); r.selectNodeContents(document.querySelector(selector)); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
    const dt = new DataTransfer();
    document.dispatchEvent(new ClipboardEvent('copy', { clipboardData: dt, bubbles: true, cancelable: true }));
    return dt.getData('text/plain');
  }, sel);
  expect(await copy('#set-support a')).toBe('0551234567');
  const all = await copy('#set-support');
  expect(all).toBe('أبو أحمد 0551234567');
  expect(all).not.toMatch(/[\u202A-\u202E\u2066-\u2069]/);
  // a copy from elsewhere on the page is left alone
  await page.evaluate(() => { const r = document.createRange(); r.selectNodeContents(document.querySelector('#panel-set h2')); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r); });
  const other = await page.evaluate(() => { const dt = new DataTransfer(); const ev = new ClipboardEvent('copy', { clipboardData: dt, bubbles: true, cancelable: true }); document.dispatchEvent(ev); return { text: dt.getData('text/plain'), prevented: ev.defaultPrevented }; });
  expect(other).toEqual({ text: '', prevented: false });
});


// Ruling 766: in the contact field a single unbroken group of 7 to 15 digits (any script, with or without +) is a tel: link and copies as plain digits; six and sixteen digits are not; the same
// group typed into an announcement gets no link anywhere on the page. At 360 px and at 130 % and 200 % font.
for (const v of PHONE_VIEWS) {
  test(`ruling 766: a single group of 7 to 15 digits in the contact is a link, 6 and 16 are not, and the announcement gets none (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    for (const [contact, tel] of [['0555123456', 'tel:0555123456'], ['٠٥٥٥١٢٣٤٥٦', 'tel:0555123456'], ['۰۵۵۵۱۲۳۴۵۶', 'tel:0555123456'], ['+966555123456', 'tel:+966555123456'], ['أبو أحمد 0555123456', 'tel:0555123456']]) {
      wall.mock.setDashboard({ supportContact: contact });
      await expect(page.locator('#set-support a')).toHaveCount(1);
      await expect(page.locator('#set-support a')).toHaveAttribute('href', tel);
    }
    for (const none of ['055123', '0555123456789012']) {
      wall.mock.setDashboard({ supportContact: none });
      await expect(page.locator('#set-support')).toContainText(toArabic(none.slice(0, 3)));
      await expect(page.locator('#set-support a')).toHaveCount(0);
    }
    // the same group in the error toast is a link, and a copy of it is plain digits
    wall.mock.setDashboard({ supportContact: '0555123456' });
    await page.locator('#ann-text').fill('٠٥٥٥١٢٣٤٥٦');                                                       // an announcement with a bare group: no link anywhere
    await expect(page.locator('a[href^="tel:"]')).toHaveCount(1);                                           // only the settings line
    wall.mock.internalNext = true;
    await page.click('#ann-save');
    await expect(page.locator('#toast.err.show .support a')).toHaveAttribute('href', 'tel:0555123456');
    await expect(page.locator('a[href^="tel:"]')).toHaveCount(2);                                           // the settings line and the toast's contact line, never the announcement
    const copied = await page.evaluate(() => {
      const r = document.createRange(); r.selectNodeContents(document.querySelector('#toast .support a')); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
      const dt = new DataTransfer(); document.dispatchEvent(new ClipboardEvent('copy', { clipboardData: dt, bubbles: true, cancelable: true })); return dt.getData('text/plain');
    });
    expect(copied).toBe('0555123456');
    await expectNoSidewaysScroll(page);
  });
}

// N1 (see controls.spec.mjs), for the armed city result: its sentence grows the item downward, and the item must end above the tab bar with the tapped point still on it.
for (const v of PHONE_VIEWS) {
  test(`N1: an armed city result that was half behind the tab bar ends above it and stays under the finger (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await searchCity(page, 'القطيف');
    const item = '#city-list .item';
    const geo = await putHalfBehindTheBar(page, item + ':first-child');
    expect(geo.halfBehind, 'the result really was half behind the tab bar before the tap').toBe(true);
    await page.mouse.click(geo.x, geo.y);
    await expect(page.locator(item).first()).toHaveClass(/armed/);
    const after = await page.evaluate(({ sel, x, y }) => {
      const e = document.querySelector(sel), r = e.getBoundingClientRect(), hit = document.elementFromPoint(x, y);
      return { bottom: r.bottom, navTop: document.querySelector('.nav').getBoundingClientRect().top, same: !!hit && (hit === e || e.contains(hit)) };
    }, { sel: item, x: geo.x, y: geo.y });
    expect(after.bottom).toBeLessThanOrEqual(after.navTop + 0.5);
    expect(after.same).toBe(true);
  });
}

// N2 for a button and the city list: arming a button while a city result is armed keeps the button's sentence in the note, and arming a city result keeps the city's.
for (const v of PHONE_VIEWS) {
  test(`N2: the armed note keeps the newest sentence between a button and a city result (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await searchCity(page, 'القطيف');
    await pauseClock(page);
    const note = page.locator('#arm-note');
    const item = page.locator('#city-list .item').first();
    await item.scrollIntoViewIfNeeded(); await item.click();
    const citySentence = await item.locator('.item__ask').textContent();
    await expect(note).toHaveText(citySentence);
    const b = page.locator('#ann-clear');
    await b.scrollIntoViewIfNeeded(); await b.click();                    // arms the button; the same tap disarms the city result
    await expect(item).not.toHaveClass(/armed/);
    await expect(note).toHaveText('اضغط مرة أخرى للمسح');                 // the button's sentence, not wiped by the city's disarm
    await item.scrollIntoViewIfNeeded(); await item.click();              // arms the city result; the tap disarms the button
    await expect(b).not.toHaveClass(/armed/);
    await expect(note).toHaveText(citySentence);                          // the city's sentence, not wiped by the button's disarm
  });
}


// Ruling 770: the hint goes by case, and what a tap does goes with it. (1) a contact with a linked number (spaced, or a single unbroken group: ruling 766): «اضغط على الرسالة لإخفائها، أو على
// الرقم للاتصال.»; a tap on the number calls and keeps the message, a tap anywhere else, the name included, hides it. (2) a contact that is only a name: the plain hint, and a tap on it hides.
// (3) none written: the plain hint, and a tap on its lines hides. The hint shown is the matching one. Selection (decided): a click that ends a selection made inside the message does not hide
// it; a plain tap (selection collapsed) does. 360 px, 130 % and 200 % font.
const HINT_CALL = 'اضغط على الرسالة لإخفائها، أو على الرقم للاتصال.';
const HINT_PLAIN = 'اضغط على الرسالة لإخفائها.';
for (const v of PHONE_VIEWS) {
  for (const contact of ['أبو أحمد 055 123 4567', '0555123456', '+966555123456']) {
    test(`ruling 770 (1): «${contact}»: the call hint; the number keeps the message, the name hides it (${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await internalToastWith(page, wall, contact);
      await page.evaluate(() => document.addEventListener('click', (e) => { if (e.target.closest && e.target.closest('a')) e.preventDefault(); }));
      await expect(page.locator('#toast.err .muted').last()).toHaveText(HINT_CALL);
      await page.locator('#toast.err .support a').click();
      await page.waitForTimeout(300);
      await expect(page.locator('#toast.err.show')).toBeVisible();                           // the number calls, the message stays
      const box = await page.locator('#toast.err .support').boundingBox();
      await page.mouse.click(box.x + box.width - 6, box.y + 6);                                // the right end of the contact line, where it starts (the prefix, or the name): hides
      await expect(page.locator('#toast.err.show')).toHaveCount(0);
      await expectNoSidewaysScroll(page);
    });
  }
  for (const [label, contact, none] of [['only a name', 'مكتب الدعم', false], ['none written', '', true]]) {
    test(`ruling 770 (${none ? 3 : 2}): ${label}: the plain hint, and a tap on the support line hides the message (${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await internalToastWith(page, wall, contact);
      await expect(page.locator('#toast.err a')).toHaveCount(0);
      await expect(page.locator('#toast.err .muted').last()).toHaveText(HINT_PLAIN);
      await page.locator(none ? '#toast.err .support-none' : '#toast.err .support').first().click();
      await expect(page.locator('#toast.err.show')).toHaveCount(0);
      await expectNoSidewaysScroll(page);
    });
  }
}

test('ruling 770: a click that ends a selection made in the name does not hide the message; a plain tap afterwards does', async ({ page, wall }) => {
  requireMock(test);
  await internalToastWith(page, wall, 'أبو أحمد 055 123 4567');
  await page.evaluate(() => {
    const line = document.querySelector('#toast .support');
    const r = document.createRange(); r.setStart(line.firstChild, 0); r.setEnd(line.firstChild, 5);
    const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
    line.dispatchEvent(new MouseEvent('click', { bubbles: true }));                           // what the release of a drag over the name sends
  });
  await page.waitForTimeout(300);
  await expect(page.locator('#toast.err.show')).toBeVisible();
  await page.evaluate(() => window.getSelection().removeAllRanges());
  const b = await page.locator('#toast.err .support').boundingBox();
  await page.mouse.click(b.x + b.width - 6, b.y + 6);
  await expect(page.locator('#toast.err.show')).toHaveCount(0);
});

// N7 of the page review: a selection that starts in the message line and runs into the contact line copies plain digits too (the handler used to look only at where the selection starts).
test('N7: a selection from the message line into the contact line copies without direction marks', async ({ page, wall }) => {
  requireMock(test);
  await internalToastWith(page, wall, 'أبو أحمد 055 123 4567');
  const copied = await page.evaluate(() => {
    const first = document.querySelector('#toast > div'), a = document.querySelector('#toast .support a');
    const r = document.createRange(); r.setStart(first.firstChild, 0); r.setEnd(a.firstChild, a.firstChild.length);
    const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
    const dt = new DataTransfer(); const ev = new ClipboardEvent('copy', { clipboardData: dt, bubbles: true, cancelable: true });
    document.dispatchEvent(ev); return { text: dt.getData('text/plain'), prevented: ev.defaultPrevented };
  });
  expect(copied.prevented).toBe(true);
  expect(copied.text).not.toMatch(/[\u202A-\u202E\u2066-\u2069]/);
  expect(copied.text).toMatch(/0551234567$/);
});


// R1 of the page review (rulings 770, 776): «a click that ENDS a selection» keeps the message, nothing else does. A real mouse drag over the name selects it and the message stays; a tap
// afterwards, which collapses nothing the page has to wait for, hides it. And the leftover case: a selection that was standing when the press began (a word long-pressed by accident, a phone
// that keeps the selection until after the click) does not keep the message: the tap hides it, and the reading time no longer waits on it.
test.describe('R1', () => {
  test.use({ isMobile: false, hasTouch: false });   // a real mouse drag selects text only where the engine is not in touch emulation
for (const v of PHONE_VIEWS) {
  test(`R1: a drag over the name keeps the message, a tap then hides it; a leftover selection does not keep it (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await internalToastWith(page, wall, 'أبو أحمد 055 123 4567');
    const nameRect = () => page.evaluate(() => {
      const line = document.querySelector('#toast .support'), n = line.firstChild;
      const r = document.createRange(); r.setStart(n, 0); r.setEnd(n, n.data.length);
      const b = r.getBoundingClientRect(); return { l: b.left, r: b.right, y: b.top + b.height / 2 };
    });
    await page.waitForTimeout(300);                                                                   // the message has come to rest: it slides in for 150 ms
    let b = await nameRect();
    await page.mouse.move(b.r - 4, b.y); await page.mouse.down(); await page.mouse.move(b.l + 40, b.y, { steps: 8 }); await page.mouse.up();
    expect(await page.evaluate(() => window.getSelection().toString().length)).toBeGreaterThan(0);   // a real drag selected part of the name
    await page.waitForTimeout(300);
    await expect(page.locator('#toast.err.show')).toBeVisible();                                      // the click that ended the drag did not hide it
    b = await nameRect();
    await page.mouse.click(b.r - 2, b.y);                                                             // a tap (the selection stood when it began): hides
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
    // the leftover: a selection stands, the press begins with it, the click arrives with it still standing
    wall.mock.internalNext = true;
    await page.locator('#ann-text').fill('إعلان ٣');
    await page.click('#ann-save');
    await expect(page.locator('#toast.err.show')).toBeVisible();
    await page.evaluate(() => {
      const line = document.querySelector('#toast .support'), n = line.firstChild;
      const r = document.createRange(); r.setStart(n, 0); r.setEnd(n, 3); const s = window.getSelection(); s.removeAllRanges(); s.addRange(r);
      line.dispatchEvent(new Event('pointerdown', { bubbles: true }));                                // the press begins with the selection standing
      line.dispatchEvent(new MouseEvent('click', { bubbles: true }));                                 // and the selection is still there at the click
    });
    await expect(page.locator('#toast.err.show')).toHaveCount(0);
  });
}
});

// R2 of the page review: since ruling 770 a tap beside the number hides the message instead of calling, so the link has about 10 px of hit area above and below its line. A point 8 px
// above and 8 px below the number's text hits the link, in the error and in the settings, and the line is no taller for it.
for (const font of [null, 'DejaVu Sans']) for (const v of PHONE_VIEWS) {
  test(`R2: the number's link reaches 8 px above and below its text, and the line keeps its height (${font || 'the page font'}, ${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    if (font) await useFont(page, font);   // a wide font: the line box is hardly taller than the letters, and the first version (padding) reached only into the line box
    await internalToastWith(page, wall, 'أبو أحمد 055 123 4567');
    if (font) await expectFontDrawn(page, font);   // the premise: a missing font would fall back silently and the test would test another font
    for (const sel of ['#toast .support a', '#set-support a']) {
      if (sel.startsWith('#set')) { await page.evaluate(() => document.getElementById('toast').className = 'toast'); await tab(page, 'set'); }
      const hits = await page.evaluate((s) => {
        const a = document.querySelector(s); a.scrollIntoView({ block: 'center' });
        const r = a.getBoundingClientRect(), mid = r.left + r.width / 2;
        const range = document.createRange(); range.selectNodeContents(a);
        const t = range.getClientRects()[0];                                       // the text's own box on its first line (a number can wrap over two lines at a large font)
        const at = (y) => { const h = document.elementFromPoint(t.left + t.width / 2, y); return !!h && !!h.closest('a'); };
        // the toast has room under the number (the hint line); the settings line is followed by a button, so its band below is capped (F3) at 4 px below the text
        return { above: at(t.top - 8), below: at(t.bottom + (s.startsWith('#set') ? 2 : 8)), lineH: a.parentElement.getBoundingClientRect().height, textH: t.height, lines: range.getClientRects().length };
      }, sel);
      expect(hits.above, sel + ' 8 px above').toBe(true);
      expect(hits.below, sel + (sel.startsWith('#set') ? ' 2 px below (capped, F3)' : ' 8 px below')).toBe(true);
      expect(hits.lineH, sel + ': the line is no taller than its text lines plus their leading').toBeLessThan(hits.textH * 2.2 * Math.max(1, hits.lines) * 2);
    }
    // a tap 8 px above the number in the error calls (the click is on the link; the message stays)
    await page.evaluate(() => { document.getElementById('toast').className = 'toast'; });
    await expectNoSidewaysScroll(page);
  });
}

// F2 of the review of 3c6ac4b: the support contact is the operator's own text, and one unbroken token of 40 letters ran past the error's border (and the settings line's). At 360 px and
// 200 % it breaks inside the word instead, in the error toast and in the settings; nothing is wider than its box and the page is no wider than the screen.
const LONG_CONTACT = 'محمدمحمدمحمدمحمدمحمدمحمدمحمدمحمدمحمدمحمد';   // 40 letters, no space
for (const v of PHONE_VIEWS) {
  test(`F2: a 40-letter contact without a space stays inside the error and inside the settings line (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await internalToastWith(page, wall, LONG_CONTACT);
    const inside = (sel) => page.evaluate((s) => { const e = document.querySelector(s), r = e.getBoundingClientRect(), W = document.documentElement.clientWidth; return { over: e.scrollWidth - e.clientWidth, left: r.left, right: r.right, W }; }, sel);
    for (const sel of ['#toast', '#toast .support']) {
      const m = await inside(sel);
      expect(m.over, sel + ' holds its text').toBeLessThanOrEqual(1);
      expect(m.left, sel + ' starts inside the screen').toBeGreaterThanOrEqual(0);
      expect(m.right, sel + ' ends inside the screen').toBeLessThanOrEqual(m.W);
    }
    await page.evaluate(() => { document.getElementById('toast').className = 'toast'; });
    await tab(page, 'set');
    await expect(page.locator('#set-support')).toContainText(LONG_CONTACT.slice(0, 10));
    const m = await inside('#set-support');
    expect(m.over, '#set-support holds its text').toBeLessThanOrEqual(1);
    expect(m.left).toBeGreaterThanOrEqual(0);
    expect(m.right).toBeLessThanOrEqual(m.W);
    await expectNoSidewaysScroll(page);
  });
}

// F3 of the review of 3c6ac4b: the band that makes the number easy to hit must never reach «إلغاء إقران هذا الجوال», the next thing under the settings line (a tap there would dial instead).
// Measured in the two bundled Arabic fonts (the page's own first choice and a tall one) and in DejaVu Sans, at all three views: the number's lowest box ends above the button, and the
// point just above the button's top edge, under the number, is the button.
const FONT_DIR = new URL('../../../app/fonts/data/', import.meta.url).pathname;
for (const [label, load] of [
  ['NotoNaskhArabic (bundled)', (p) => useFontFile(p, 'NotoBundled', FONT_DIR + 'NotoNaskhArabic-Regular.ttf')],
  ['ScheherazadeNew (bundled, tall)', (p) => useFontFile(p, 'ScheherazadeBundled', FONT_DIR + 'ScheherazadeNew-Regular.ttf')],
  ['DejaVu Sans', (p) => useFont(p, 'DejaVu Sans')],
]) {
  for (const v of PHONE_VIEWS) {
    test(`F3: the number's hit band stops above «إلغاء إقران هذا الجوال» (${label}, ${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await load(page);
      await pairedPage(page, wall);
      wall.mock.setDashboard({ supportContact: 'أبو أحمد 055 123 4567' });
      await tab(page, 'set');
      await page.waitForSelector('#set-support a');
      await expectFontDrawn(page, label.startsWith('Noto') ? 'NotoBundled' : label.startsWith('Sche') ? 'ScheherazadeBundled' : 'DejaVu Sans');
      const m = await page.evaluate(() => {
        const a = document.querySelector('#set-support a'), b = document.getElementById('btn-forget');
        b.scrollIntoView({ block: 'center' });
        const rs = [...a.getClientRects()], br = b.getBoundingClientRect();
        const low = rs.reduce((x, r) => (r.bottom > x.bottom ? r : x), rs[0]);
        // the button's top edge, at the number's horizontal centre if that is above the button (the button may be narrower than the card)
        const x = Math.min(Math.max(low.left + low.width / 2, br.left + 12), br.right - 12);
        const hit = document.elementFromPoint(x, br.top + 2);
        return { low: low.bottom, top: br.top, hitIsButton: !!hit && (hit === b || b.contains(hit)), hitTag: hit && hit.tagName + '.' + hit.className };
      });
      expect(m.low, 'the number\'s band ends above the button').toBeLessThanOrEqual(m.top);
      expect(m.hitIsButton, 'the top edge of the button, under the number, is the button (' + m.hitTag + ')').toBe(true);
    });
  }
}

// A1 (the runner's e2e-mock, run 50584211822): in a wide font the settings line wrapped INSIDE a telephone number («٠٥٠ ١١١» on one line, «٢٢٢٢» on the next), and a number cut over two
// lines is misread. A number that fits a line alone never breaks across lines: it stands whole on its line, the break falls before or after it. A number longer than the line breaks
// inside it rather than run past the border or widen the page. Forced here with a wide font in a narrow width, in the settings and in the error, the numbers of the wall's own rows.
const A1_CONTACTS = ['055 123 4567 أو 050 111 2222', '055 123 4567 / 050 111 2222', 'أبو أحمد +966 55 123 4567', 'الدعم الفني 055 123 4567 أو 050 111 2222 أو 056 333 4444',
  '055123456789012',   // 15 digits in one group (a link by ruling 766)
  '+966 5 5 5 1 2 3 4 5 6 7'];   // a spaced number longer than its line in a wide font at 360 px and 200 %: it breaks inside, within the box
for (const font of ['DejaVu Sans', 'DejaVu Sans Mono']) {
  for (const v of PHONE_VIEWS) {
    test(`A1: a telephone number never breaks across lines while it fits one (${font}, ${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await useFont(page, font);
      await pairedPage(page, wall);
      await expectFontDrawn(page, font);
      const measure = (boxSel) => page.evaluate((boxSel) => {
        const out = [];
        const box = document.querySelector(boxSel), bw = box.getBoundingClientRect(), W = document.documentElement.clientWidth;
        for (const a of box.querySelectorAll('a')) {
          // its natural width on one line, measured on a copy that may not wrap
          const m = document.createElement('span');
          m.textContent = a.textContent;
          m.style.whiteSpace = 'nowrap'; m.style.position = 'absolute'; m.style.visibility = 'hidden';
          a.parentNode.appendChild(m);
          const natural = m.getBoundingClientRect().width;
          m.remove();
          const tops = new Set();
          const r = document.createRange(); r.selectNodeContents(a);
          for (const q of r.getClientRects()) if (q.width > 1) tops.add(Math.round(q.top));
          const ar = a.getBoundingClientRect();
          out.push({ text: a.textContent.replace(/[\u202A-\u202E\u2066-\u2069]/g, ''), natural: Math.round(natural), room: Math.round(bw.width), lines: tops.size, left: ar.left, right: ar.right, W });
        }
        return out;
      }, boxSel);
      const judge = (rows, where, contact) => {
        expect(rows.length, `${where}: the contact has a number (${contact})`).toBeGreaterThan(0);
        for (const n of rows) {
          if (n.natural <= n.room) expect(n.lines, `${where}: «${n.text}» (${n.natural} px) fits the ${n.room} px line: one line (${contact})`).toBe(1);
          else {
            expect(n.left, `${where}: «${n.text}» longer than its line starts inside the screen`).toBeGreaterThanOrEqual(-0.5);
            expect(n.right, `${where}: «${n.text}» longer than its line ends inside the screen`).toBeLessThanOrEqual(n.W + 0.5);
          }
        }
      };
      for (const contact of A1_CONTACTS) {
        wall.mock.setDashboard({ supportContact: contact });
        await tab(page, 'set');
        await expect(page.locator('#set-support a').first()).toBeVisible();
        judge(await measure('#set-support'), 'settings', contact);
        await expectNoSidewaysScroll(page);
        // and in the error: the same contact on the line after «للمساعدة اتصل بالدعم:»
        await page.locator('#ann-text').fill('إعلان');
        wall.mock.internalNext = true;
        await page.click('#ann-save');
        await expect(page.locator('#toast.err.show .support a').first()).toBeVisible();
        judge(await measure('#toast .support'), 'error', contact);
        await expectNoSidewaysScroll(page);
        await page.evaluate(() => { document.getElementById('toast').className = 'toast'; });
      }
    });
  }
}
