import { test, expect, pairedPage, useFont, expectFontDrawn, waitOutTwoTapGap, openDeckViaLibrary, requireMock, tab, chooseCity, expectNoSidewaysScroll } from '../harness/fixtures.mjs';
import { D } from '../harness/data.mjs';

// Fit specs for the labels of the phone page that were clipped on narrow phones (ruling 858: F6, D1, F14/F15, E1). A label FITS when
//   - the button's own box holds its text (scrollWidth <= clientWidth, scrollHeight <= clientHeight, and every line of the text lies inside the button's padding box),
//   - the button lies inside its parent (and the parent does not scroll sideways, so its siblings did not push it out),
//   - the document has no sideways scroll,
//   - the hit target is still at least 56 px by 56 px (the F3 hit-band specs in controls.spec.mjs and settings.spec.mjs assume the buttons keep that size).
// Measured at 320 px and 360 px wide, at the normal font and at 200 % text, in the page's own font and in DejaVu Sans (the wide font the CI runner draws).
const FIT_VIEWS = [
  { name: '320 px', width: 320, height: 640, font: 100 },
  { name: '320 px, 200 % font', width: 320, height: 640, font: 200 },
  { name: '360 px', width: 360, height: 740, font: 100 },
  { name: '360 px, 200 % font', width: 360, height: 740, font: 200 },
];
const FIT_FONTS = [['the page font', null], ['DejaVu Sans', 'DejaVu Sans']];

async function fitView(page, v, font) {
  await page.setViewportSize({ width: v.width, height: v.height });
  if (font) await useFont(page, font);
  // "200 % text" as a phone's larger-text setting does it: EVERY font size doubles. The shared PHONE_VIEWS scale only the root (rem), but the page's body is `font: 20px/1.6`, so
  // the buttons (font: inherit) stayed at 20 px there and these labels never clipped; here the body scales with the root.
  await page.addInitScript((pct) => {
    const s = new CSSStyleSheet();
    s.replaceSync(`html { font-size: ${pct}% !important; } body { font-size: ${(20 * pct) / 100}px !important; }`);
    document.adoptedStyleSheets = [...document.adoptedStyleSheets, s];
  }, v.font);
}

/** The label of `selector` fits (see the header). `what` names the text in the failure message. */
async function expectFits(page, selector, what) {
  await page.locator(selector).scrollIntoViewIfNeeded();
  const m = await page.evaluate((sel) => {
    const el = document.querySelector(sel), par = el.parentElement;
    const r = el.getBoundingClientRect(), pr = par.getBoundingClientRect();
    const range = document.createRange(); range.selectNodeContents(el);
    const lines = [...range.getClientRects()];
    const cs = getComputedStyle(el);
    const padL = parseFloat(cs.paddingLeft) + parseFloat(cs.borderLeftWidth), padR = parseFloat(cs.paddingRight) + parseFloat(cs.borderRightWidth);
    return {
      text: el.textContent, scrollW: el.scrollWidth, clientW: el.clientWidth, scrollH: el.scrollHeight, clientH: el.clientHeight,
      w: r.width, h: r.height, left: r.left, right: r.right, parLeft: pr.left, parRight: pr.right, parScrollW: par.scrollWidth, parClientW: par.clientWidth,
      textLeft: Math.min(...lines.map((l) => l.left)), textRight: Math.max(...lines.map((l) => l.right)), boxLeft: r.left + padL, boxRight: r.right - padR,
      viewW: document.documentElement.clientWidth,
    };
  }, selector);
  const id = `${what} «${m.text}»`;
  expect(m.scrollW, `${id}: its text is not wider than its button`).toBeLessThanOrEqual(m.clientW);
  expect(m.scrollH, `${id}: its text is not taller than its button`).toBeLessThanOrEqual(m.clientH);
  expect(m.textLeft, `${id}: the text starts inside the button`).toBeGreaterThanOrEqual(m.boxLeft - 0.5);
  expect(m.textRight, `${id}: the text ends inside the button`).toBeLessThanOrEqual(m.boxRight + 0.5);
  expect(m.left, `${id}: the button is inside its parent (left)`).toBeGreaterThanOrEqual(m.parLeft - 0.5);
  expect(m.right, `${id}: the button is inside its parent (right)`).toBeLessThanOrEqual(m.parRight + 0.5);
  expect(m.parScrollW, `${id}: its parent does not scroll sideways`).toBeLessThanOrEqual(m.parClientW);
  expect(m.right, `${id}: the button is inside the screen`).toBeLessThanOrEqual(m.viewW + 0.5);
  expect(m.left, `${id}: the button is inside the screen`).toBeGreaterThanOrEqual(-0.5);
  expect(m.w, `${id}: hit target width`).toBeGreaterThanOrEqual(55.5);
  expect(m.h, `${id}: hit target height`).toBeGreaterThanOrEqual(55.5);
  await expectNoSidewaysScroll(page);
}

async function start(page, wall, v, [label, font]) {
  await fitView(page, v, font);
  await pairedPage(page, wall);
  if (font) await expectFontDrawn(page, font);
}

const searchCity = async (page, name) => {
  await page.fill('#city-q', name);
  await page.click('#city-search');
  await expect(page.locator('#city-list .item').first()).toBeVisible();
};

for (const f of FIT_FONTS) {
  for (const v of FIT_VIEWS) {
    const where = `${v.name}, ${f[0]}`;

    // F6: «لا، أبقِ الموقع» (and its neighbour «نعم، غيّر الموقع») under the far-move question.
    test(`F6: «لا، أبقِ الموقع» fits (${where})`, async ({ page, wall }) => {
      requireMock(test);
      await start(page, wall, v, f);
      await tab(page, 'set');
      await searchCity(page, 'الدمام');
      await chooseCity(page.locator('#city-list .item').first());
      await page.waitForFunction(() => !document.getElementById('far-box').hidden || document.getElementById('set-loc').textContent.includes('الدمام'));
      if (await page.locator('#far-box').isVisible()) { await page.waitForTimeout(1200); await page.click('#far-yes'); }
      await expect(page.locator('#set-loc')).toContainText('الدمام');
      await page.waitForTimeout(1200);
      await searchCity(page, 'الرياض');
      await chooseCity(page.locator('#city-list .item').first());
      await expect(page.locator('#far-box')).toBeVisible();
      await expectFits(page, '#far-no', 'F6');
      await expectFits(page, '#far-yes', 'F6 neighbour');
    });

    // D1: «إخفاء الشاشة» / «إظهار الشاشة» (one toggle, both texts) and its neighbour «إغلاق العرض» with its armed text.
    test(`D1: «إخفاء الشاشة» and «إظهار الشاشة» fit (${where})`, async ({ page, wall }) => {
      requireMock(test);
      await start(page, wall, v, f);
      await openDeckViaLibrary(page, D.kumayl);
      await tab(page, 'ctrl');
      await expect(page.locator('#ss-blank')).toHaveText('إخفاء الشاشة');
      await expectFits(page, '#ss-blank', 'D1 hide');
      await expectFits(page, '#ss-close', 'D1 neighbour');
      await page.click('#ss-blank');
      await expect(page.locator('#ss-blank')).toHaveText('إظهار الشاشة');
      await expectFits(page, '#ss-blank', 'D1 show');
      await expectFits(page, '#ss-close', 'D1 neighbour');
      await page.click('#ss-close');
      await expect(page.locator('#ss-close')).toHaveText('اضغط مرة أخرى للإغلاق');
      await expectFits(page, '#ss-close', 'D1 neighbour armed');
      await expectFits(page, '#ss-blank', 'D1 show');
    });

    // F14 / F15: the forget button, plain and armed (ruling 858 point 7: a text that does not fit at 320 px and 200 % is replaced by «إلغاء الإقران»).
    test(`F14/F15: the forget button fits, plain and armed (${where})`, async ({ page, wall }) => {
      await start(page, wall, v, f);
      await tab(page, 'set');
      await expectFits(page, '#btn-forget', 'F14');
      await page.click('#btn-forget');
      await expect(page.locator('#btn-forget')).toHaveClass(/armed/);
      await expectFits(page, '#btn-forget', 'F15');
    });

    // E1: the five tabs of the library, «الأدعية المضافة» among them.
    test(`E1: the library tabs fit, «الأدعية المضافة» among them (${where})`, async ({ page, wall }) => {
      await start(page, wall, v, f);
      await tab(page, 'lib');
      for (const kind of ['dua', 'ziyarah', 'taqib', 'tasbih', 'custom']) await expectFits(page, `[data-libtab="${kind}"]`, 'E1');
      await expectFits(page, '[aria-label="تصنيف المحتوى"]', 'E1 row');
    });
  }
}
