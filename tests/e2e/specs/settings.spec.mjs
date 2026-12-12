import { test, expect, pairedPage, tab, requireMock, toArabic } from '../harness/fixtures.mjs';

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

test('announcement: the counter and the 240 limit count code points', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.locator('#ann-text').fill('ا'.repeat(250));
  await expect(page.locator('#ann-count')).toHaveText('٢٤٠ / ٢٤٠');
  await page.locator('#ann-text').fill('👍'.repeat(100) + 'ب');
  await expect(page.locator('#ann-count')).toHaveText('١٠١ / ٢٤٠');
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
  await page.locator('#city-list .item').first().click();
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
  await page.locator('#city-list .item').first().click();      // about 13 km from the base: no question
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
  await page.locator('#city-list .item').first().click();
  await expect(page.locator('#far-box')).toBeVisible();
  await expect(page.locator('#far-text')).toContainText('يبعد');
  await expect(page.locator('#far-text')).toContainText('كم');
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await page.click('#far-no');
  await expect(page.locator('#far-box')).toBeHidden();
  expect((await wall.state()).location.nameAr).toContain('الدمام');
  await settle(page);
  await page.locator('#city-list .item').first().click();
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
  await expect(page.locator('#set-loc')).toHaveText('حي قريب');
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
  await expect.poll(async () => (await wall.state()).location.lat).toBeCloseTo(48.85, 2);
  if (wall.kind === 'mock') {
    const c = wall.mock.commands.slice(mark).filter((x) => x.type === 'location.setCoords');
    expect(c[0].payload).toEqual({ lat: 26.43, lng: 50.09, source: 'manual', nameAr: 'حي قريب' });
    expect(c[2].payload).toEqual({ lat: 48.85, lng: 2.35, source: 'manual', confirmFar: true });
  }
});

test('time sync only proposes: the page explains what happens next, nothing changes by itself', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'set');
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toContainText('مطابق');            // same clock: ignored
  await wall.advanceClock(10 * 60 * 1000);                                // the wall's clock is now 10 minutes ahead
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toContainText('اعتماده');          // wall_confirm: somebody at the wall must apply it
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
  await expect(page.locator('#btn-forget')).toHaveText('اضغط مرة أخرى للفصل');
  expect(await wall.deviceCount()).toBe(1);
  await page.click('#btn-forget');
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).toContainText('تم فصل هذا الهاتف');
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
