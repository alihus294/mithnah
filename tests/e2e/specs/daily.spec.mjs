// Lane P of 1.0.6 (PLAN-106 section 2): the phone page in daily use.
import { test, expect, pairedPage, pauseClock, openDeckViaLibrary, requireMock, tab, phoneView, PHONE_VIEWS } from '../harness/fixtures.mjs';
import { D, pageText } from '../harness/data.mjs';

const sent = (wall, type) => wall.mock.commands.filter((c) => c.type === type).length;

// P-1: a habitual double tap (250 ms) turned two pages on the wall, and skipped a rakah. The gap is 450 ms per button, counted from the last ACCEPTED tap.
test('P-1: a double tap on next turns one page; previous at once still works; a steady pace is never swallowed', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await pauseClock(page);
  const now = async (n) => expect(page.locator('#ss-page')).toContainText(pageText(n, D.kumayl.pages));
  await page.click('#ss-next');
  await expect(page.locator('#ss-next')).toHaveAttribute('aria-busy', 'true');   // the sign that the tap was taken
  await page.clock.fastForward(250);
  await page.click('#ss-next');                       // the second half of a double tap
  await now(2);
  await expect(page.locator('#ss-next')).toBeEnabled();
  await page.click('#ss-prev');                       // the other button has its own gap: not swallowed
  await now(1);
  expect(sent(wall, 'slideshow.next')).toBe(1);
  await page.clock.fastForward(250);                  // 500 ms after the accepted tap, 250 after the ignored one
  await page.click('#ss-next');
  await now(2);
  await expect.poll(() => sent(wall, 'slideshow.next')).toBe(2);
  await page.clock.fastForward(500);
  await page.click('#ss-next');                       // steady paging, two taps a second
  await now(3);
  await page.clock.fastForward(500);
  await expect(page.locator('#ss-next')).not.toHaveAttribute('aria-busy', 'true');
});

test('P-1: a double tap in prayer follow-up counts one rakah, and previous keeps its own gap', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await page.click('[data-rakahs="4"]');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٤');
  await pauseClock(page);
  await page.click('#tr-next');
  await page.clock.fastForward(250);
  await page.click('#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٤');
  await page.click('#tr-prev');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٤');
  await page.clock.fastForward(100);
  await page.click('#tr-prev');
  await page.clock.fastForward(500);
  await page.click('#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٤');
  expect(sent(wall, 'tracker.next')).toBe(2);
  expect(sent(wall, 'tracker.prev')).toBe(1);
});

// Lane T switches an ended notice off, so typing a new text must tick the box again, or the new text is saved and never shown.
test('tick: editing the announcement text ticks «show»; a box he set himself stays as he set it', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.setDashboard({ announcement: { text: 'إعلان انتهى وقته', enabled: false } });
  await tab(page, 'set');
  await expect(page.locator('#ann-text')).toHaveValue('إعلان انتهى وقته');
  await expect(page.locator('#ann-enabled')).not.toBeChecked();
  await page.fill('#ann-text', 'إعلان جديد');
  await expect(page.locator('#ann-enabled')).toBeChecked();
  await page.click('#ann-save');
  await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: 'إعلان جديد', enabled: true });
  await page.uncheck('#ann-enabled');                       // his own choice
  await page.fill('#ann-text', 'إعلان جديد معدّل');
  await expect(page.locator('#ann-enabled')).not.toBeChecked();
  await page.click('#ann-save');
  await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: 'إعلان جديد معدّل', enabled: false });
});

// C-6: the wall 100 s wrong is not «matches».
test('C-6: a wall 100 s wrong is not said to match this phone; 30 s is', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'set');
  wall.mock.setWallClockOffset(100000);
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toHaveText('بين الشاشة وهذا الجوال فرق أقل من دقيقتين، ولا حاجة إلى ضبط الوقت.');
  wall.mock.setWallClockOffset(30000);
  await page.click('#time-sync');
  await expect(page.locator('#toast')).toHaveText('وقت الشاشة مطابق لهذا الجوال');
});

// P-2: the advice to scan again comes after 3 failed retries (about 7 s), stays while the page keeps trying, and a busy wall never gets it.
const SCAN_AGAIN = 'امسح الصورة المربعة من جديد';

test('P-2: after 3 failed retries the banner says to scan again, and it goes when the wall answers', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await wall.mock.stop();
  const conn = page.locator('#conn');
  await expect(conn).toContainText('انقطع الاتصال');
  await expect(conn).not.toContainText(SCAN_AGAIN);
  await expect(conn).toContainText(SCAN_AGAIN, { timeout: 20000 });
  await expect(conn).toContainText('انقطع الاتصال بالشاشة');
  await page.evaluate(() => window.dispatchEvent(new Event('online')));   // coming back to the page starts the delays over, not the advice
  await page.waitForTimeout(300);
  await expect(conn).toContainText(SCAN_AGAIN);
  await wall.mock.start();
  await expect(conn).toHaveText('متصل', { timeout: 30000 });
});

test('P-2: a busy wall is never told to scan again', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  wall.mock.failAuthWithFull = true;
  await wall.restart();
  await expect(page.locator('#conn')).toContainText('الشاشة مشغولة');
  await page.waitForTimeout(12000);
  await expect(page.locator('#conn')).not.toContainText(SCAN_AGAIN);
});
