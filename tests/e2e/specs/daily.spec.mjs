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
  await page.waitForTimeout(3300);                       // thirteen words: longer than the three seconds of a short line
  await expect(page.locator('#toast')).toHaveClass(/show/);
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

// P-8: while the wall is away the controls looked alive and the warning scrolled off.
for (const v of [PHONE_VIEWS[0], PHONE_VIEWS[2]]) {
  test(`P-8: a lost connection dims the controls without disabling them and the warning stays readable (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await openDeckViaLibrary(page, D.kumayl);
    await tab(page, 'ctrl');
    const opacity = () => page.locator('#ss-next').evaluate((el) => Number(getComputedStyle(el).opacity));
    await expect.poll(opacity).toBe(1);
    await wall.mock.stop();
    await expect(page.locator('#conn')).toHaveClass(/bad/);
    await expect.poll(opacity).toBeLessThan(0.6);
    await expect(page.locator('#ss-next')).toBeEnabled();
    await page.evaluate(() => window.scrollTo(0, document.documentElement.scrollHeight));
    const g = await page.evaluate(() => {
      const c = document.getElementById('conn').getBoundingClientRect(), h = document.getElementById('head').getBoundingClientRect();
      return { top: c.top, bottom: c.bottom, headBottom: h.bottom, sticky: getComputedStyle(document.getElementById('head')).position === 'sticky', vh: window.innerHeight };
    });
    if (g.sticky) {                                            // a warning that stays takes at most 2/5 of the screen
      expect(g.top).toBeGreaterThanOrEqual(0);
      expect(g.bottom).toBeLessThanOrEqual(g.vh * 0.4 + 1);
    }
    if (v.font === 100) expect(g.sticky, 'at the normal text size the warning stays').toBe(true);
    await wall.mock.start();
    await expect(page.locator('#conn')).toHaveText('متصل', { timeout: 30000 });
    await expect.poll(opacity).toBe(1);
  });
}

// P-M4: a toast lay over the prayer follow-up buttons (an error one also took the tap).
const overlaps = (page) => page.evaluate(() => {
  const t = document.getElementById('toast').getBoundingClientRect();
  return [...document.querySelectorAll('#tr-open, #tr-close, #tr-prev, #tr-next, #tr-reset, [data-rakahs]')].filter((b) => {
    const r = b.getBoundingClientRect();
    return r.bottom > t.top && r.top < t.bottom;
  }).map((b) => b.id || b.getAttribute('data-rakahs'));
});
test('P-M4: a toast, neutral or error, leaves the prayer follow-up buttons clear', async ({ page, wall }) => {
  requireMock(test);
  await page.setViewportSize({ width: 360, height: 740 });
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await page.click('#tr-open');
  await expect(page.locator('#tr-next')).toBeVisible();
  // at the top of the page; with the step buttons in the middle of the screen; and at the very end, where the rakah buttons are (the page is longer than the screen since the prayers stand on it)
  for (const where of ['top', 'steps', 'end']) {
    await page.click('#btn-refresh');
    await expect(page.locator('#toast')).toHaveClass(/show/);
    await page.evaluate((w) => (w === 'steps' ? document.getElementById('tr-reset').scrollIntoView({ block: 'center' }) : window.scrollTo(0, w === 'end' ? document.documentElement.scrollHeight : 0)), where);
    await page.waitForTimeout(250);                             // the toast's own slide
    const under = await overlaps(page);
    const must = { top: /./, steps: /^tr-(prev|next|reset)$/, end: /^\d$/ }[where];   // scrolled, what has gone up under the message is not in use
    expect(under.filter((id) => must.test(id)), where).toEqual([]);
  }
  await wall.mock.stop();
  await expect(page.locator('#conn')).toHaveClass(/bad/);
  await page.click('#btn-refresh');
  await expect(page.locator('#toast')).toHaveClass(/err/);
  await page.evaluate(() => window.scrollTo(0, document.documentElement.scrollHeight));
  await page.waitForTimeout(250);
  // with no connection no button works; at the very end of the page the message may lie on «فتح» and «إغلاق», never on the rakah buttons
  expect((await overlaps(page)).filter((id) => !/^tr-/.test(id))).toEqual([]);
});

// UX-C17: after opening a dua he is on its controls. The second half of a double tap on the list does nothing there.
test('UX-C17: a dua opened from the library shows its controls, and a double tap does not act on them', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.fill('#lib-search', D.kumayl.query);
  const item = page.locator('#lib-list .item', { hasText: D.kumayl.title });
  await expect(item).toHaveCount(1);
  await pauseClock(page);
  await item.click();
  await expect(page.locator('#panel-ctrl')).toBeVisible();
  await expect(page.locator('#tab-ctrl')).toBeFocused();   // the pressed row is hidden now: the focus goes with him
  await expect(page.locator('#ss-title')).toHaveText(D.kumayl.title);
  await page.clock.fastForward(250);
  await page.click('#ss-next');
  await page.click('[data-rakahs="4"]');
  await expect(page.locator('#ss-page')).toContainText(pageText(1, D.kumayl.pages));
  expect(sent(wall, 'slideshow.next') + sent(wall, 'tracker.open')).toBe(0);
  await page.clock.fastForward(500);
  await page.click('#ss-next');
  await expect(page.locator('#ss-page')).toContainText(pageText(2, D.kumayl.pages));
});

test('UX-C17: a dua that did not open leaves him on the list', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.fill('#lib-search', D.kumayl.query);
  const item = page.locator('#lib-list .item', { hasText: D.kumayl.title });
  await expect(item).toHaveCount(1);
  await item.evaluate((el) => el.setAttribute('data-deck-id', 'no-such-deck'));
  await item.click();
  await expect(page.locator('#toast')).toHaveClass(/err/);
  await expect(page.locator('#panel-lib')).toBeVisible();
});

// UX-C18: with nothing open the slideshow card held seven dead buttons over the prayer card.
test('UX-C18: with nothing open the dead buttons are gone and prayer follow-up is in reach', async ({ page, wall }) => {
  await page.setViewportSize({ width: 360, height: 740 });
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  for (const id of ['#ss-prev', '#ss-next', '#ss-goto', '#ss-goto-input', '#ss-blank', '#ss-close', '#tr-prev', '#tr-next', '#tr-reset', '#tr-close']) await expect(page.locator(id)).toBeHidden();
  await expect(page.locator('#ss-hint')).toBeVisible();
  const [seg, nav] = [await page.locator('[data-rakahs="2"]').boundingBox(), await page.locator('.nav').boundingBox()];
  expect(seg.y + seg.height).toBeLessThanOrEqual(nav.y);
});

// UX-C19: help lines, status and tab labels were 13.6 px, and the body was fixed at 20 px whatever the phone's text size.
test('UX-C19: nothing is under 16 px, and larger text grows the buttons too', async ({ page, wall }) => {
  await pairedPage(page, wall);
  const size = (sel) => page.locator(sel).first().evaluate((el) => parseFloat(getComputedStyle(el).fontSize));
  for (const sel of ['#conn', '.nav__btn', '.btn__word', '#hj-help', '#ann-count']) expect(await size(sel), sel).toBeGreaterThanOrEqual(16);
  expect(await size('#ss-next')).toBe(20);
  expect(await size('.nav__btn')).toBe(20);              // finding 30: the tabs are words only, at the body's size
  await expect(page.locator('.nav__btn')).toHaveText(['الرئيسية', 'التحكم', 'المكتبة', 'الإعدادات']);
  await page.evaluate(() => document.documentElement.style.setProperty('font-size', '200%'));
  expect(await size('#ss-next')).toBe(40);
});

// P-13: the dua list touched both screen edges.
test('P-13: the dua list keeps its margin from the screen edges', async ({ page, wall }) => {
  await page.setViewportSize({ width: 360, height: 740 });
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await expect(page.locator('#lib-list .item').first()).toBeVisible();
  const b = await page.locator('#lib-list .item').first().boundingBox();
  expect(b.x).toBeGreaterThanOrEqual(14);
  expect(b.x + b.width).toBeLessThanOrEqual(346);
});

test('P-M4: a long error at 200 % text stays on the screen', async ({ page, wall }) => {
  requireMock(test);
  await phoneView(page, PHONE_VIEWS[2]);
  await pairedPage(page, wall);
  wall.mock.setDashboard({ supportContact: 'أبو أحمد 055 123 4567 أو 050 111 2222' });
  await tab(page, 'set');
  wall.mock.internalNext = true;
  await page.fill('#ann-text', 'إعلان');
  await page.click('#ann-save');
  await expect(page.locator('#toast.err.show')).toBeVisible();
  await page.waitForTimeout(250);
  const b = await page.locator('#toast').boundingBox();
  expect(b.y).toBeGreaterThanOrEqual(0);
  expect(b.y + b.height).toBeLessThanOrEqual(740);
});

// Review of lane P: the error toast under the header lay over the only button that brings the page back.
for (const v of PHONE_VIEWS) {
  test(`P-M4: an error toast leaves «إعادة الاتصال» free to press (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'ctrl');
    wall.mock.authTimeout = {};
    await page.reload();
    await expect(page.locator('#btn-reconnect')).toBeVisible();
    await tab(page, 'ctrl');
    await page.evaluate(() => { document.getElementById('tr-open').disabled = false; document.getElementById('tr-open').click(); window.scrollTo(0, 0); });
    await expect(page.locator('#toast.err.show')).toBeVisible();
    await page.waitForTimeout(250);
    expect(await page.evaluate(() => {
      const r = document.getElementById('btn-reconnect').getBoundingClientRect();
      return document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2).id;
    })).toBe('btn-reconnect');
  });
}

// ... also when the button comes after the toast, and when the message is too long for the room under the header.
for (const v of PHONE_VIEWS) {
  test(`P-M4: a long error that was up first leaves «إعادة الاتصال» free to press (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'ctrl');
    wall.mock.authTimeout = {};
    await page.reload();
    await tab(page, 'ctrl');
    const free = () => page.evaluate(() => {
      window.scrollTo(0, 0);
      const b = document.getElementById('btn-reconnect'), was = b.hidden;
      const t = document.getElementById('toast');
      t.textContent = 'تعذّر تنفيذ الطلب. '.repeat(30);
      t.className = 'toast show err';
      b.hidden = true;
      window.dispatchEvent(new Event('resize'));
      b.hidden = was;
      window.dispatchEvent(new Event('resize'));
      const r = b.getBoundingClientRect(), tr = t.getBoundingClientRect();
      return { id: document.elementFromPoint(r.left + r.width / 2, r.top + r.height / 2).id, bottom: tr.bottom <= window.innerHeight, height: tr.height > 80 };
    });
    await expect(page.locator('#btn-reconnect')).toBeVisible();
    expect(await free()).toEqual({ id: 'btn-reconnect', bottom: true, height: true });
  });
}

// Finding 29: the counter's rows come under the finger that pressed «فتح»: the second half of a double tap does nothing.
test('finding 29: a press right after the counter opens is ignored, and «فتح» is dimmed while it is open', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await page.evaluate(() => {                               // pressed in the same instant as the rows come
    new MutationObserver((_, o) => { o.disconnect(); document.getElementById('tr-next').click(); }).observe(document.getElementById('tr-controls'), { attributes: true, attributeFilter: ['hidden'] });
  });
  await page.click('#tr-open');
  await expect(page.locator('#tr-next')).toBeVisible();
  await expect(page.locator('#tr-open')).toBeDisabled();
  await page.waitForTimeout(750);
  expect(wall.mock.tracker.rakah).toBe(1);
  await page.click('#tr-next');
  await expect.poll(() => wall.mock.tracker.rakah).toBe(2);
  wall.mock.wallTracker((t) => { t.displayOnly = true; });
  await expect(page.locator('#tr-open')).toBeEnabled();
});

// UX-C18: when the dua's buttons leave, the prayer card moves up under the finger.
test('UX-C18: a press right after the dua closes does not move the prayer card', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await page.click('#tr-open');
  await expect(page.locator('#tr-next')).toBeVisible();
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-controls')).toBeVisible();
  await page.waitForTimeout(750);
  await wall.wallDo('close');
  await page.waitForFunction(() => {                        // pressed in the same instant as the change
    if (!document.getElementById('ss-controls').hidden) return false;
    document.getElementById('tr-next').click();
    return true;
  }, null, { polling: 'raf' });
  await page.waitForTimeout(300);
  expect(sent(wall, 'tracker.next')).toBe(0);
  await page.waitForTimeout(500);
  await page.click('#tr-next');
  await expect.poll(() => sent(wall, 'tracker.next')).toBe(1);
});
