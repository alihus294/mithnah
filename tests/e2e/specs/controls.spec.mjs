import { test, expect, pairedPage, confirmTap, pauseClock, putHalfBehindTheBar, useFont, expectFontDrawn, waitOutTwoTapGap, stepAgain, openDeckViaLibrary, requireMock, tab, PHONE_VIEWS, phoneView, expectNoSidewaysScroll } from '../harness/fixtures.mjs';
import { D, pageText } from '../harness/data.mjs';

const page_ = (p) => p.locator('#ss-page');

test('slideshow controls: next, prev, goto (clamped), blank, close with two taps', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  // nothing open: the buttons are disabled and the hint says what to do
  await expect(page.locator('#ss-title')).toHaveText('لا يوجد عرض مفتوح');
  await expect(page.locator('#ss-next')).toBeDisabled();
  await expect(page.locator('#ss-hint')).toBeVisible();

  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText(D.kumayl.title);
  await expect(page_(page)).toContainText(pageText(1, D.kumayl.pages));
  await expect(page.locator('#ss-hint')).toBeHidden();

  await page.click('#ss-next');
  await expect(page_(page)).toContainText(pageText(2, D.kumayl.pages));
  await stepAgain(page, '#ss-next');
  await expect(page_(page)).toContainText(pageText(3, D.kumayl.pages));
  await page.click('#ss-prev');
  await expect(page_(page)).toContainText(pageText(2, D.kumayl.pages));
  await page.fill('#ss-goto-input', String(D.kumayl.pages));
  await page.click('#ss-goto');
  await expect(page_(page)).toContainText(pageText(D.kumayl.pages, D.kumayl.pages));
  await stepAgain(page, '#ss-next');                             // at the end: stays, no error
  await expect(page_(page)).toContainText(pageText(D.kumayl.pages, D.kumayl.pages));
  await page.fill('#ss-goto-input', '٧');                        // Arabic-Indic digits accepted
  await page.click('#ss-goto');
  await expect(page_(page)).toContainText(pageText(7, D.kumayl.pages));
  await expect(page.locator('#ss-goto-input')).toHaveValue('');
  await page.fill('#ss-goto-input', '9999');                     // clamped by the page to the last page
  await page.click('#ss-goto');
  await expect(page_(page)).toContainText(pageText(D.kumayl.pages, D.kumayl.pages));

  // blank: explicit on/off, and navigation clears it
  await page.click('#ss-blank');
  await expect(page.locator('#ss-blank')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('#ss-blank')).toHaveText('إظهار الشاشة');
  await expect(page_(page)).toContainText('الشاشة مخفية');
  await page.click('#ss-blank');
  await expect(page.locator('#ss-blank')).toHaveAttribute('aria-pressed', 'false');
  await page.click('#ss-blank');
  await expect(page.locator('#ss-blank')).toHaveAttribute('aria-pressed', 'true');
  await page.click('#ss-prev');
  await expect(page.locator('#ss-blank')).toHaveAttribute('aria-pressed', 'false');

  // close: first tap only arms
  const before = (await wall.state()).slideshow;
  expect(before.active).toBe(true);
  await page.click('#ss-close');
  await expect(page.locator('#ss-close')).toHaveText('اضغط مرة أخرى للإغلاق');
  expect((await wall.state()).slideshow.active).toBe(true);
  await waitOutTwoTapGap(page);
  await page.click('#ss-close');
  await expect(page.locator('#ss-title')).toHaveText('لا يوجد عرض مفتوح');
  expect((await wall.state()).slideshow.active).toBe(false);
  await expect(page.locator('#ss-close')).toBeDisabled();
});

test('the armed close button disarms by itself', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.tawassul);
  await tab(page, 'ctrl');
  const ms = await page.evaluate(() => window.MithnahCore.TWO_TAP_MS);   // ruling 711: the one constant, on the fake clock
  await pauseClock(page);
  await page.click('#ss-close');
  await expect(page.locator('#ss-close')).toHaveText('اضغط مرة أخرى للإغلاق');
  await page.clock.fastForward(ms - 1500);
  await expect(page.locator('#ss-close')).toHaveText('اضغط مرة أخرى للإغلاق');
  await page.clock.fastForward(3000);
  await expect(page.locator('#ss-close')).toHaveText('إغلاق العرض');
  expect((await wall.state()).slideshow.active).toBe(true);
});

test('tracker controls: open, rakahs 2/3/4, next through tasbih, prev, reset and close with two taps', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await expect(page.locator('#tr-status')).toHaveText('مغلقة');
  for (const id of ['#tr-close', '#tr-prev', '#tr-next', '#tr-reset']) await expect(page.locator(id)).toBeHidden();   // closed: not there, not dimmed

  await page.click('[data-rakahs="3"]');                 // closed: opens with 3 rakahs
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٣');
  await expect(page.locator('[data-rakahs="3"]')).toHaveAttribute('aria-pressed', 'true');
  await page.waitForTimeout(750);                        // the rows came and the rakah choice moved down: a press there is ignored for a double tap's length
  await page.click('#tr-next');
  await stepAgain(page, '#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٣ من ٣');
  await stepAgain(page, '#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('تسبيح الزهراء');
  await page.click('#tr-prev');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٣ من ٣');
  await page.click('[data-rakahs="2"]');                 // open: changes the rakah count, no second open
  await expect(page.locator('[data-rakahs="2"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('#tr-status')).toContainText('من ٢');
  await stepAgain(page, '#tr-next');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٢');

  await page.click('#tr-reset');                         // first tap arms, nothing changes
  await expect(page.locator('#tr-reset')).toHaveText('اضغط مرة أخرى للإعادة');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٢');
  await waitOutTwoTapGap(page);
  await page.click('#tr-reset');
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٢');

  await page.click('#tr-close');
  await expect(page.locator('#tr-status')).not.toHaveText('مغلقة');
  await waitOutTwoTapGap(page);
  await page.click('#tr-close');
  await expect(page.locator('#tr-status')).toHaveText('مغلقة');
  expect((await wall.state()).tracker.open).toBe(false);
  await expect(page.locator('#tr-next')).toBeHidden();
  await page.waitForTimeout(750);                        // the rows left
  await page.click('#tr-open');                          // open keeps the rakahs
  await expect(page.locator('#tr-status')).toHaveText('الركعة ١ من ٢');
});

test('commands carry ifRev only where a stale screen is dangerous (close, reset) and blank is explicit', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  await page.click('#ss-next');
  await page.click('#ss-blank');
  await expect(page.locator('#ss-blank')).toHaveAttribute('aria-pressed', 'true');
  await confirmTap(page, '#ss-close');
  await expect(page.locator('#ss-next')).toBeHidden();
  await page.waitForTimeout(750);                        // the rows left and the prayer card moved up: a press there is ignored for a double tap's length
  await page.click('#tr-open');
  await page.waitForTimeout(750);                        // the counter's rows came
  await confirmTap(page, '#tr-reset');
  await expect(page.locator('#tr-status')).toContainText('الركعة ١');
  const cmds = wall.mock.commands;
  const find = (t) => cmds.filter((c) => c.type === t);
  expect(find('slideshow.next')[0].payload).toEqual({});
  expect(find('slideshow.blank')[0].payload).toEqual({ on: true });
  expect(typeof find('slideshow.close')[0].payload.ifRev).toBe('number');
  expect(typeof find('tracker.reset')[0].payload.ifRev).toBe('number');
});

test('the wall keys change the slideshow: the page follows by push', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  await wall.wallDo('open', { kind: 'ziyarah', id: 'ashura' });
  await expect(page.locator('#ss-title')).toHaveText(D.ashura.title);
  await wall.wallDo('goto', { page: 9 });
  await expect(page_(page)).toContainText(pageText(10, D.ashura.pages));
  await wall.wallDo('next');
  await expect(page_(page)).toContainText(pageText(11, D.ashura.pages));
  await wall.wallDo('close');
  await expect(page.locator('#ss-title')).toHaveText('لا يوجد عرض مفتوح');
  await expect(page.locator('#ss-next')).toBeDisabled();
});

test('the tracker follows pushes from the wall, with the prayer and display-only flag', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await tab(page, 'ctrl');
  wall.mock.wallTracker((t) => { t.open = true; t.rakahs = 4; t.rakah = 2; t.prayer = 'isha'; t.displayOnly = true; });
  await expect(page.locator('#tr-status')).toHaveText('الركعة ٢ من ٤ (عرض فقط)');
  await expect(page.locator('#tr-p-isha')).toHaveAttribute('aria-pressed', 'true');   // the prayer is said once, by its button
});

test('a stale close is refused by the wall (ifRev conflict) and the page shows the fresh state', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  // the phone stops hearing pushes; someone opens another deck on the wall
  wall.mock.holdPushes = true;
  wall.mock.wallOpen('dua', 'tawassul');
  await confirmTap(page, '#ss-close');
  await expect(page.locator('#toast')).toContainText('تغيّر العرض قبل وصول طلبك');
  expect(wall.mock.slideshow.active).toBe(true);
  expect(wall.mock.slideshow.deck.id).toBe('tawassul');
  wall.mock.releasePushes();
  await expect(page.locator('#ss-title')).toHaveText(D.tawassul.title);
});

test('no deck open: a stale next gets the friendly no_deck message', async ({ page, wall }) => {
  requireMock(test);
  await pairedPage(page, wall);
  await openDeckViaLibrary(page, D.kumayl);
  await tab(page, 'ctrl');
  wall.mock.holdPushes = true;
  wall.mock.wallSlideshow((s) => { s.active = false; s.deck = null; s.pageCount = 0; s.page = 0; });
  await page.click('#ss-next');
  await expect(page.locator('#toast')).toContainText('لا يوجد عرض مفتوح');
  wall.mock.releasePushes();
  await expect(page.locator('#ss-next')).toBeDisabled();
});

// Finding 29 (1.0.12, was UX-C20): the two cards' steps have different names, so no arrow is needed to tell them apart. «previous» stays before «next»: at its right, or above it when a
// large text stacks the two. Proven at 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`finding 29: the slideshow's and the prayer tracker's steps have distinct names, previous before next (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    await pairedPage(page, wall);
    await openDeckViaLibrary(page, D.kumayl);   // UX-C18: with nothing open the slideshow's buttons are not there
    await tab(page, 'ctrl');
    await page.click('#tr-open');               // nor are the tracker's while it is closed
    await expect(page.locator('#tr-next')).toBeVisible();
    for (const [prev, next, pt, nt] of [['#ss-prev', '#ss-next', 'الصفحة السابقة', 'الصفحة التالية'], ['#tr-prev', '#tr-next', 'الركعة السابقة', 'الركعة التالية']]) {
      await expect(page.locator(prev)).toHaveText(pt);
      await expect(page.locator(next)).toHaveText(nt);
      await page.locator(prev).scrollIntoViewIfNeeded();
      const [p, n] = [await page.locator(prev).boundingBox(), await page.locator(next).boundingBox()];
      expect(p.x > n.x || p.y + p.height <= n.y, `${prev} is to the right of ${next}, or above it`).toBe(true);
    }
    await expectNoSidewaysScroll(page);
  });
}

// UX-C7 (Major): at a large text size the tab bar must stay usable. The bar reaches both edges of the screen, no label touches its button's edge or is cut, every tab
// opens its panel, and the last thing of the settings panel (forget this phone) can be scrolled above the bar instead of hiding under it. 360 px at 100 %, 130 %, 200 %
// (ruling 359). Measured on the rendered boxes: Chrome here draws the 200 % bar inside the screen with its labels touching their buttons, so the checks are the gaps
// and the room kept for the bar, not only "inside the viewport".
for (const v of PHONE_VIEWS) {
  test(`UX-C7: the tab bar keeps its four tabs inside the screen with room around each label, opens each panel and leaves nothing under it (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    await pairedPage(page, wall);
    const boxes = await page.evaluate(() => {
      const vw = window.innerWidth;
      return [...document.querySelectorAll('.nav__btn')].map((b) => {
        const r = b.getBoundingClientRect(), label = b.querySelector('span:last-child'), lr = document.createRange();
        lr.selectNodeContents(label);
        const t = lr.getBoundingClientRect();
        return { id: b.id, left: r.left, right: r.right, vw, gapLeft: t.left - r.left, gapRight: r.right - t.right };
      });
    });
    expect(boxes.length).toBe(4);
    for (const b of boxes) {
      expect(b.left, `${b.id} starts inside the screen`).toBeGreaterThanOrEqual(0);
      expect(b.right, `${b.id} ends inside the screen`).toBeLessThanOrEqual(b.vw + 0.5);
      expect(b.gapLeft, `${b.id}: room left of its label`).toBeGreaterThanOrEqual(5);
      expect(b.gapRight, `${b.id}: room right of its label`).toBeGreaterThanOrEqual(5);
    }
    for (const name of ['ctrl', 'lib', 'set', 'home']) {
      await page.click(`#tab-${name}`);
      await expect(page.locator(`#panel-${name}`)).toBeVisible();
    }
    await page.click('#tab-set');
    await page.locator('#btn-forget').scrollIntoViewIfNeeded();
    await page.evaluate(() => window.scrollTo(0, document.documentElement.scrollHeight));
    const clear = await page.evaluate(() => document.querySelector('.nav').getBoundingClientRect().top - document.getElementById('btn-forget').getBoundingClientRect().bottom);
    expect(clear, 'the last button is above the tab bar, not under it').toBeGreaterThanOrEqual(0);
    await expectNoSidewaysScroll(page);
  });
}

// W1 (the e2e-testhost run of l103-p at 8777742): the fonts of the machine are not the fonts of a phone. At 200 % in DejaVu Sans (what the CI runner draws, and a wide system font on a
// phone) the next prayer's name and time did not fit their row, the home page grew wider than the screen, and the fixed tab bar grew with it: the first tab started at -34 px, the tabs
// could not be tapped (the clicks timed out) and WebKit scrolled sideways. The mock's own next prayer is always short (the time of day), so the widest real case is written into
// the card, the way the wall shows «الشروق» at noon. Every tab, every view, a wide and the widest font: the page is as wide as the screen, the four tabs and their words are inside it,
// the refresh button too, and a tap on each tab opens its panel.
for (const font of ['DejaVu Sans', 'DejaVu Sans Mono']) {
  for (const v of PHONE_VIEWS) {
    test(`W1: in ${font} the page is no wider than the screen and the four tabs can be tapped (${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await useFont(page, font);
      await pairedPage(page, wall);
      await expectFontDrawn(page, font);   // the premise: the font is really the one drawn, a missing one fails here and not by passing for another
      await page.evaluate(() => { document.getElementById('next-name').textContent = 'الشروق'; document.getElementById('next-time').textContent = '١٢:٠٥ م'; });
      if (v.font >= 200) {   // the premise, so the test cannot pass because the font did not load: at 200 % the name and the time do not fit one line side by side
        const fits = await page.evaluate(() => { const r = document.querySelector('.hero__row'); return [...r.children].reduce((s, c) => s + c.getBoundingClientRect().width, 0) + 10 <= r.clientWidth; });
        expect(fits, font + ' is wider than the row at 200 %').toBe(false);
      }
      for (const name of ['home', 'ctrl', 'lib', 'set']) {
        await tab(page, name);
        const m = await page.evaluate(() => {
          const w = document.documentElement.clientWidth;
          const tabs = [...document.querySelectorAll('.nav__btn')].map((b) => {
            const r = b.getBoundingClientRect(), lr = document.createRange();
            lr.selectNodeContents(b.querySelector('span:last-child'));
            const t = lr.getBoundingClientRect();
            return { id: b.id, left: r.left, right: r.right, labelIn: t.left >= r.left - 0.5 && t.right <= r.right + 0.5 };
          });
          const rf = document.getElementById('btn-refresh').getBoundingClientRect();
          return { inner: window.innerWidth, w, scroll: document.documentElement.scrollWidth, tabs, rf: [rf.left, rf.right] };
        });
        expect(m.inner, name + ': the layout viewport did not grow past the screen').toBe(v.width);
        expect(m.scroll, name + ': nothing makes the page wider than the screen').toBeLessThanOrEqual(m.w);
        expect(m.tabs.length).toBe(4);
        for (const b of m.tabs) {
          expect(b.left, `${name}: ${b.id} starts inside the screen`).toBeGreaterThanOrEqual(0);
          expect(b.right, `${name}: ${b.id} ends inside the screen`).toBeLessThanOrEqual(m.w + 0.5);
          expect(b.labelIn, `${name}: the word of ${b.id} is inside its button`).toBe(true);
        }
        expect(m.rf[0], name + ': the refresh button starts inside the screen').toBeGreaterThanOrEqual(0);
        expect(m.rf[1], name + ': the refresh button ends inside the screen').toBeLessThanOrEqual(m.w + 0.5);
      }
      await expectNoSidewaysScroll(page);
    });
  }
}

// UX-C10: the refresh button carries its word (before, a bare icon with an aria-label only), so the person who is told to refresh finds it; it stays inside the screen with the
// mosque name beside it, and a tap still asks the wall for its state (state.get). At 360 px and at 130 % and 200 % font (ruling 359). The server's three messages that said
// «حدّث الصفحة» now say close and reopen the page (a reload is what they need): the C++ test errorCodesMatchTheSchema pins that, the mock uses the real conflict text.
for (const v of PHONE_VIEWS) {
  test(`UX-C10: the refresh button says its word and stays on the screen (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    await pairedPage(page, wall);
    const b = page.locator('#btn-refresh');
    await expect(b).toBeVisible();
    await expect(b).toContainText('تحديث');
    const box = await b.boundingBox();
    const vw = await page.evaluate(() => document.documentElement.clientWidth);
    expect(box.x).toBeGreaterThanOrEqual(0);
    expect(box.x + box.width).toBeLessThanOrEqual(vw);
    expect(box.height).toBeGreaterThanOrEqual(44);
    await expect(page.locator('#mosque-name')).toBeVisible();
    await expectNoSidewaysScroll(page);
    await b.click();
    await expect(page.locator('#toast')).toContainText('تم التحديث');
  });
}

// Phase 2, ruling 682: while the wall's time is Unset the tracker's `prayer` arrives as null (NONE) on every open, and noon and Friday are both offered by the wall. The page has no
// prayer chooser of its own (the prayer is the wall's; the phone steps and sets the rakahs): it must show a null prayer without a name, without «undefined» or «null», keep the rakah
// buttons working, and name the prayer when the wall sets noon or Friday. At 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  test(`tracker with no prayer chosen (an Unset wall): no name, nothing broken, a rakah choice reaches the wall; noon and Friday are marked when set (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'ctrl');
    await page.click('#tr-open');
    await expect(page.locator('#tr-status')).toContainText('الركعة');
    await page.waitForTimeout(750);                        // the counter's rows came: a press is ignored for a double tap's length
    const shown = await page.locator('#tr-status').textContent();
    expect(shown).not.toMatch(/undefined|null|NONE|none/);
    await expect(page.locator('[data-prayer][aria-pressed="true"]')).toHaveCount(0);   // no prayer chosen: none is marked
    await expect(page.locator('#tr-status')).not.toBeEmpty();
    await page.click('[data-rakahs="3"]');
    await expect.poll(() => wall.mock.tracker.rakahs).toBe(3);                // the choice reaches the wall
    await expect(page.locator('[data-rakahs="3"]')).toHaveAttribute('aria-pressed', 'true');
    for (const [id, name] of [['dhuhr', 'الظهر'], ['jumuah', 'الجمعة']]) {
      wall.mock.wallTracker((t) => { t.prayer = id; });
      await expect(page.getByRole('button', { name, exact: true })).toHaveAttribute('aria-pressed', 'true');
    }
    wall.mock.wallTracker((t) => { t.prayer = null; });                        // cleared again: the name goes
    await expect(page.locator('[data-prayer][aria-pressed="true"]')).toHaveCount(0);
    await expectNoSidewaysScroll(page);
  });
}

// Ruling 711: every two-tap button of the page (the first tap arms, the second acts) stays armed for ONE time, core.js TWO_TAP_MS (10 s; 4 s was too short for an elderly reader to read
// the armed label and tap again), and a tap elsewhere within that time disarms it. The wait uses the fake clock, not a real 10 s. The tests read the constant from the page, so a change
// of the value moves them; the unit test pins that it is one number for the whole page. At 360 px and at 130 % and 200 % font (ruling 359).
for (const v of PHONE_VIEWS) {
  for (const id of ['btn-forget', 'ann-clear']) {
    test(`two-tap buttons: #${id} stays armed for the one constant and a tap elsewhere disarms it (${v.name})`, async ({ page, wall }) => {
      requireMock(test);
      await phoneView(page, v);
      await pairedPage(page, wall);
      await tab(page, 'set');
      const ms = await page.evaluate(() => window.MithnahCore.TWO_TAP_MS);
      expect(ms).toBeGreaterThanOrEqual(10_000);
      await pauseClock(page);
      const b = page.locator('#' + id);
      await b.scrollIntoViewIfNeeded();
      await b.click();
      await expect(b).toHaveClass(/armed/);
      await page.clock.fastForward(ms - 1500);
      await expect(b).toHaveClass(/armed/);                                  // still there after more than the old 4 s
      await page.clock.fastForward(3000);
      await expect(b).not.toHaveClass(/armed/);                              // gone past the constant
      await b.click();                                                       // arm again, then a tap elsewhere within the window
      await expect(b).toHaveClass(/armed/);
      await page.locator('#panel-set h2').first().click();
      await expect(b).not.toHaveClass(/armed/);
      expect(wall.mock.frames.map((f) => JSON.parse(f).type)).not.toContain('device.forget');   // nothing acted on a single tap
      await expectNoSidewaysScroll(page);
    });
  }
}

// Ruling 737 (F3 of the page review): the shortest gap between arming and acting. A second tap sooner than core.js TWO_TAP_MIN_GAP_MS (1000 ms) after the first is ignored and the button
// stays armed (a double tap used to act before the sentence was read); after the gap the second tap acts. On the fake clock; the constant is read from the page. F4: the armed sentence
// is announced through a role=status element, and goes again when the button disarms.
for (const v of PHONE_VIEWS) {
  test(`two-tap buttons: a second tap inside the shortest gap is ignored, after it the button acts, and the sentence is announced (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    const gap = await page.evaluate(() => window.MithnahCore.TWO_TAP_MIN_GAP_MS);
    expect(gap).toBe(1000);
    await pauseClock(page);
    await page.fill('#ann-text', 'مسودة');
    const b = page.locator('#ann-clear');
    await b.scrollIntoViewIfNeeded();
    await b.click();
    await expect(b).toHaveClass(/armed/);
    await expect(page.locator('#arm-note')).toHaveAttribute('role', 'status');
    await expect(page.locator('#arm-note')).toHaveText('اضغط مرة أخرى للمسح');
    await b.click();                                                    // at once: inside the gap
    await b.click();
    await expect(b).toHaveClass(/armed/);
    expect(await page.inputValue('#ann-text')).toBe('مسودة');
    await page.clock.fastForward(gap - 200);
    await b.click();                                                    // still inside
    await expect(b).toHaveClass(/armed/);
    await page.clock.fastForward(400);                                  // now past it
    await b.click();
    await expect(b).not.toHaveClass(/armed/);
    await expect(page.locator('#arm-note')).toHaveText('');
    await expect.poll(async () => (await wall.state()).announcement).toEqual({ text: '', enabled: false });
    await expectNoSidewaysScroll(page);
  });
}

// N1 of the page review: scrollIntoView block:nearest counted the fixed tab bar's area as visible, so an armed sentence could stay behind the bar. html has scroll-padding-bottom of the bar's
// height (exactly that: with more, a tap in the last pixels above the bar would land under the element after it moved). After arming a button or a city result that was half behind the bar:
// its bottom is at or above the bar's top, and the point that was tapped is still on the same element, so the second tap cannot land on another action. 360 px, 130 % and 200 % font.
async function armHalfBehindTheBar(page, selector) {
  const geo = await putHalfBehindTheBar(page, selector);
  expect(geo.halfBehind, 'the element really was half behind the tab bar before the tap').toBe(true);
  await page.mouse.click(geo.x, geo.y);                            // a tap on its visible upper half
  return geo;
}
async function expectAboveTheBarAndUnderTheFinger(page, selector, geo) {
  const after = await page.evaluate(({ sel, x, y }) => {
    const e = document.querySelector(sel), r = e.getBoundingClientRect();
    const hit = document.elementFromPoint(x, y);
    return { bottom: r.bottom, navTop: document.querySelector('.nav').getBoundingClientRect().top, sameElement: !!hit && (hit === e || e.contains(hit)) };
  }, { sel: selector, x: geo.x, y: geo.y });
  expect(after.bottom, 'the armed element ends above the tab bar').toBeLessThanOrEqual(after.navTop + 0.5);
  expect(after.sameElement, 'the point that was tapped is still on the same element').toBe(true);
}
for (const v of PHONE_VIEWS) {
  test(`N1: an armed button that was half behind the tab bar ends above it and stays under the finger (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    const geo = await armHalfBehindTheBar(page, '#ann-clear');
    await expect(page.locator('#ann-clear')).toHaveClass(/armed/);
    await expectAboveTheBarAndUnderTheFinger(page, '#ann-clear', geo);
    await expectNoSidewaysScroll(page);
  });
}

// N2 of the page review: the note for a screen reader is shared, and a disarm used to clear it whoever held it: arming B while A is armed (A disarms on that very tap), or A's timer, wiped
// B's sentence. Now it is cleared only while it is still the button's own. Two two-tap buttons, and one button with the city result. On the paused fake clock (N5).
for (const v of PHONE_VIEWS) {
  test(`N2: the armed note keeps the newest sentence when another button disarms (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await pairedPage(page, wall);
    await tab(page, 'set');
    await pauseClock(page);
    const ms = await page.evaluate(() => window.MithnahCore.TWO_TAP_MS);
    const note = page.locator('#arm-note');
    const a = page.locator('#ann-clear'), b = page.locator('#btn-forget');
    await a.scrollIntoViewIfNeeded(); await a.click();
    await expect(note).toHaveText('اضغط مرة أخرى للمسح');
    await b.scrollIntoViewIfNeeded(); await b.click();                    // arms B; the same tap disarms A
    await expect(a).not.toHaveClass(/armed/);
    await expect(b).toHaveClass(/armed/);
    await expect(note).toHaveText('اضغط مرة أخرى لإلغاء الإقران');                 // B's sentence stays
    await page.clock.fastForward(ms + 100);                               // B's own timer ends it: now the note goes
    await expect(b).not.toHaveClass(/armed/);
    await expect(note).toHaveText('');
    // A's timer firing while B is armed does not touch B's note: A armed first, B armed 2 s later, A's time ends first
    await a.scrollIntoViewIfNeeded(); await a.click();
    await page.clock.fastForward(2000);
    await b.scrollIntoViewIfNeeded(); await b.click();
    await expect(note).toHaveText('اضغط مرة أخرى لإلغاء الإقران');
    await page.clock.fastForward(ms - 1500);                               // past A's end (A was disarmed by B's tap anyway), B still armed
    await expect(note).toHaveText('اضغط مرة أخرى لإلغاء الإقران');
    await expect(b).toHaveClass(/armed/);
  });
}
