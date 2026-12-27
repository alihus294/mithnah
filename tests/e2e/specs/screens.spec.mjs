// Ruling 901: the phone shows the text of the page on the wall, changes its size, and chooses the prayer and the imam, so that the operator need not look at the wall.
import { test, expect, pairedPage, tab, requireMock, openDeckViaLibrary, waitOutTwoTapGap } from '../harness/fixtures.mjs';
import { D } from '../harness/data.mjs';

/** The drawn strings of the page's text, exactly as they are in the document (toHaveText would fold the spaces). */
const drawn = (page) => page.locator('#ss-text > div').evaluateAll((els) => els.map((e) => e.textContent));
/** A made-up line: the ayah sign U+06DD, stacked marks, two spaces together and the space a cut leaves at the end. */
const MARKED = 'وَهُوَ  الْعَلِيُّ الْعَظِيْمُ۝۲۵۵ اَللّٰهُمَّ لِلّٰهِ ۗ ۚ ۖ ';

async function openOnCtrl(page, wall, deck = D.kumayl) {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, deck);
  await tab(page, 'ctrl');
}

test('page text: the title page shows its subtitle and Latin line, every other page its lines, and a new page replaces the old', async ({ page, wall }) => {
  await openOnCtrl(page, wall);
  const first = wall.mock._pageText();
  expect(first.subtitle, 'content/decks has a subtitle on the title page').toBeTruthy();
  await expect(page.getByRole('heading', { name: 'الصفحة المعروضة' })).toBeVisible();
  await expect.poll(() => drawn(page)).toEqual([...first.lines, first.subtitle]);
  await page.click('#ss-next');
  await expect.poll(() => drawn(page)).toEqual(wall.mock._pageText().lines);
  expect(wall.mock._pageText().lines.length).toBeGreaterThan(0);

  // the wall turns the page: letter for letter, whole
  wall.mock.pageTextOf = () => ({ heading: 'آيت الكرسي', lines: [MARKED, 'سطر <b>ليس</b> وسمًا'] });
  await wall.wallDo('next');
  await expect.poll(() => drawn(page)).toEqual(['آيت الكرسي', MARKED, 'سطر <b>ليس</b> وسمًا']);
  await expect(page.locator('#ss-text b')).toHaveCount(0);

  wall.mock.pageTextOf = () => ({ heading: '', lines: ['زيارة'], latin: "Ziyarat al-Arba'in" });
  await wall.wallDo('next');
  await expect.poll(() => drawn(page)).toEqual(['زيارة', "Ziyarat al-Arba'in"]);
  await expect(page.locator('#ss-text > [dir="ltr"]')).toHaveText("Ziyarat al-Arba'in");
});

test('page text: nothing at all for a blanked wall, a page the wall could not send, or a closed deck', async ({ page, wall }) => {
  await openOnCtrl(page, wall);
  const box = page.locator('#ss-textbox');
  await expect(box).toBeVisible();
  await page.click('#ss-blank');
  await expect(box).toBeHidden();
  await expect(page.locator('#ss-text > div')).toHaveCount(0);
  await page.click('#ss-blank');
  await expect(box).toBeVisible();
  wall.mock.pageTextOf = () => null;                              // over the limit: the whole text or none of it
  await wall.wallDo('next');
  await expect(box).toBeHidden();
  wall.mock.pageTextOf = null;
  await wall.wallDo('close');
  await expect(box).toBeHidden();
  await expect(page.locator('#ss-controls')).toBeHidden();
});

test('text size: a step each way with the wall\'s percentage, the two ends, one command at a time, and the wall\'s own change', async ({ page, wall }) => {
  await openOnCtrl(page, wall);
  const pct = page.locator('#ss-font');
  const larger = page.getByRole('button', { name: 'تكبير الخط' });
  const smaller = page.getByRole('button', { name: 'تصغير الخط' });
  const sent = () => wall.mock.commands.filter((c) => c.type === 'slideshow.font').length;
  await expect(pct).toHaveText('١٠٠٪');
  await larger.click();
  await expect(pct).toHaveText('١١٥٪');
  await expect(larger).toBeFocused();
  await smaller.click();
  await expect(pct).toHaveText('١٠٠٪');

  wall.mock.delayNext = { type: 'ack', ms: 400 };                  // a slow wall: the buttons wait, a second tap sends nothing
  const before = sent();
  await larger.click();
  await expect(larger).toBeDisabled();
  await expect(smaller).toBeDisabled();
  await larger.click({ force: true });
  await expect(larger).toBeEnabled();
  expect(sent()).toBe(before + 1);

  wall.mock.wallFont(200);                                         // the wall's own buttons
  await expect(pct).toHaveText('٢٠٠٪');
  await expect(larger).toBeDisabled();
  await expect(smaller).toBeEnabled();
  await larger.click({ force: true });
  expect(sent()).toBe(before + 1);
  wall.mock.wallFont(70);
  await expect(pct).toHaveText('٧٠٪');
  await expect(smaller).toBeDisabled();
  await expect(larger).toBeEnabled();
});

test('text size: refused when the wall closed the deck first (no_deck), said where errors are said', async ({ page, wall }) => {
  await openOnCtrl(page, wall);
  wall.mock.holdPushes = true;
  await wall.wallDo('close');
  await page.click('#ss-larger');
  await expect(page.locator('#toast')).toContainText('لا يوجد عرض مفتوح');
  await expect(page.locator('#ss-larger')).toBeEnabled();
  wall.mock.releasePushes();
  await expect(page.locator('#ss-controls')).toBeHidden();
});

/** The counter open on the control tab, past the double-tap guard of the rows that just came. */
async function openCounter(page, wall) {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await page.click('#tr-open');
  await expect(page.locator('#tr-next')).toBeVisible();
  await page.waitForTimeout(750);
}
const prayer = (page, name) => page.locator('[data-prayer]').filter({ hasText: name });
const chosen = (page) => page.locator('[data-prayer][aria-pressed="true"]');
const picks = (wall) => wall.mock.commands.filter((c) => c.type === 'tracker.selectPrayer').length;

test('prayer: at the first rakah one tap, the rakahs follow, the chosen one sends nothing, the wall\'s choice is marked', async ({ page, wall }) => {
  await openCounter(page, wall);
  await expect(page.getByRole('heading', { name: 'الصلاة', exact: true }).or(page.locator('#tr-prayer-label'))).toHaveText('الصلاة');
  await expect(page.locator('[data-prayer]:visible')).toHaveText(['الفجر', 'الظهر', 'العصر', 'المغرب', 'العشاء']);   // the mock's date is a Saturday
  await expect(chosen(page)).toHaveCount(0);
  await prayer(page, 'المغرب').click();
  await expect(chosen(page)).toHaveText(['المغرب']);
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٣');
  await expect(page.locator('[data-rakahs="3"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(prayer(page, 'المغرب')).toBeFocused();
  expect(picks(wall)).toBe(1);
  await prayer(page, 'المغرب').click();
  await page.waitForTimeout(200);
  expect(picks(wall)).toBe(1);
  wall.mock.wallTracker((t) => { t.prayer = 'fajr'; t.rakahs = 2; });
  await expect(chosen(page)).toHaveText(['الفجر']);
  await page.click('#tr-close');
  await waitOutTwoTapGap(page);
  await page.click('#tr-close');
  await expect(page.locator('#tr-prayer-label')).toBeHidden();
});

test('prayer: with a count to lose it takes two taps, as «إعادة» does; a tap elsewhere disarms', async ({ page, wall }) => {
  await openCounter(page, wall);
  await prayer(page, 'العشاء').click();
  await expect(chosen(page)).toHaveText(['العشاء']);
  await page.click('#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٤');
  const asr = page.locator('#tr-p-asr');
  const box = await asr.boundingBox();
  await asr.click();
  await expect(asr).toHaveText('اضغط مرة أخرى للإعادة');
  await expect(page.locator('#arm-note')).toHaveText('اضغط مرة أخرى للإعادة');
  const armed = await asr.boundingBox();
  expect([armed.y, armed.height], 'arming moves nothing').toEqual([box.y, box.height]);
  await asr.click();                                               // the second half of a double tap: ignored
  await page.waitForTimeout(200);
  expect(picks(wall)).toBe(1);
  await page.click('#tr-status');                                  // elsewhere: disarmed
  await expect(asr).toHaveText('العصر');
  await asr.click();
  await waitOutTwoTapGap(page);
  await asr.click();
  await expect(chosen(page)).toHaveText(['العصر']);
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٤');
  expect(picks(wall)).toBe(2);
  // at the tasbih too; and a count the wall takes back to the first rakah disarms
  wall.mock.wallTracker((t) => { t.phase = 'tasbih'; t.rakah = 4; });
  await expect(page.locator('#tr-status')).toHaveText('تسبيح الزهراء');
  await prayer(page, 'الفجر').click();
  await expect(page.locator('#tr-p-fajr')).toHaveText('اضغط مرة أخرى للإعادة');
  wall.mock.wallTracker((t) => { t.phase = 'rakah'; t.rakah = 1; });
  await expect(page.locator('#tr-p-fajr')).toHaveText('الفجر');
  expect(picks(wall)).toBe(2);
});

test('prayer: refused when the wall closed the counter first (tracker_closed)', async ({ page, wall }) => {
  await openCounter(page, wall);
  wall.mock.holdPushes = true;
  wall.mock.wallTracker((t) => { t.open = false; });
  await page.locator('#tr-p-fajr').click();
  await expect(page.locator('#toast')).toContainText('متابعة الصلاة مغلقة');
  wall.mock.releasePushes();
  await expect(page.locator('#tr-prayer-label')).toBeHidden();
});

test('prayer: «الجمعة» is offered on the wall\'s Friday, when the wall has no date, and when it is the one chosen', async ({ page, wall }) => {
  await openCounter(page, wall);
  const jumuah = page.locator('#tr-p-jumuah');
  await expect(jumuah).toBeHidden();
  wall.mock.setDashboard({ prayerDate: '2026-12-11' });            // a Friday
  await expect(jumuah).toBeVisible();
  await expect(page.locator('[data-prayer]:visible')).toHaveText(['الفجر', 'الظهر', 'الجمعة', 'العصر', 'المغرب', 'العشاء']);
  wall.mock.setDashboard({ prayerDate: '2026-12-12' });
  await expect(jumuah).toBeHidden();
  wall.mock.setDashboard({ prayerStatus: 'unavailable', prayerReason: 'clock_unset', clockWarning: 'clock_behind' });
  await expect(jumuah).toBeVisible();
  wall.mock.setDashboard({ prayerStatus: 'ok', prayerReason: null, clockWarning: 'none' });
  await expect(jumuah).toBeHidden();
  wall.mock.wallTracker((t) => { t.prayer = 'jumuah'; t.rakahs = 2; });
  await expect(jumuah).toBeVisible();
  await expect(jumuah).toHaveAttribute('aria-pressed', 'true');
});
