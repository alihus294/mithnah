import { test, expect, pairedPage, tab } from '../harness/fixtures.mjs';
import { D, ar } from '../harness/data.mjs';

test('library: tabs, paging by 60, folded search and open on the wall', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'lib');
  // dua tab: more than one page of 60, then "more"
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  await expect(page.locator('#lib-count')).toHaveText(`العدد: ${ar(D.duaTotal)}`);
  await expect(page.locator('#lib-more')).toBeVisible();
  await page.click('#lib-more');
  await expect(page.locator('#lib-list .item')).toHaveCount(D.duaTotal);
  await expect(page.locator('#lib-more')).toBeHidden();

  // the unreviewed badge and the subtitle
  await expect(page.locator('#lib-list .item', { hasText: D.tawassul.title })).toContainText('غير مراجع');
  await expect(page.locator('#lib-list .item', { hasText: D.kumayl.title })).toContainText(D.kumayl.subtitle);
  await expect(page.locator('#lib-list .item', { hasText: D.kumayl.title })).not.toContainText('غير مراجع');

  // other tabs
  await page.click('[data-libtab="ziyarah"]');
  await expect(page.locator('#lib-list .item')).toHaveCount(D.ziyarahTotal);
  await expect(page.locator('[data-libtab="ziyarah"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('[data-libtab="dua"]')).toHaveAttribute('aria-pressed', 'false');
  await page.click('[data-libtab="taqib"]');
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  await page.click('[data-libtab="tasbih"]');
  await expect(page.locator('#lib-list .item')).toContainText('تسبيح');
  await page.click('[data-libtab="custom"]');
  await expect(page.locator('#lib-list .item')).toContainText('دعاء مخصص');

  // search without tashkeel finds the voweled title (folded on the server)
  await page.click('[data-libtab="dua"]');
  await page.fill('#lib-search', D.kumayl.query);
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  await expect(page.locator('#lib-list .item')).toContainText(D.kumayl.title);
  await expect(page.locator('#lib-count')).toHaveText('العدد: ١');
  await page.fill('#lib-search', 'لا شيء مطابق');
  await expect(page.locator('#lib-empty')).toBeVisible();
  await page.fill('#lib-search', '');
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  await expect(page.locator('#lib-empty')).toBeHidden();

  // open on the wall: replaces any deck, page 0
  await page.fill('#lib-search', D.kumayl.query);
  await page.locator('#lib-list .item').first().click();
  await expect(page.locator('#toast')).toContainText(`فُتح على الشاشة: ${D.kumayl.title}`);
  await expect.poll(async () => { const s = (await wall.state()).slideshow; return s.active && s.deck.id === D.kumayl.id && s.page === 0; }).toBe(true);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText(D.kumayl.title);
});

test('opening the tasbih and a custom deck uses the right kind and id', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.click('[data-libtab="tasbih"]');
  await page.locator('#lib-list .item').first().click();
  await expect(page.locator('#toast')).toContainText('فُتح على الشاشة');
  await expect.poll(async () => (await wall.state()).slideshow.deck.id).toBe('tasbih-zahra');
  await expect(page.locator('#panel-ctrl')).toBeVisible();
  await tab(page, 'lib');
  await page.click('[data-libtab="custom"]');
  await page.locator('#lib-list .item').first().click();
  await expect.poll(async () => (await wall.state()).slideshow.deck.id).toMatch(/^custom-[a-z0-9]+$/);
});

test('typing fast sends few searches and shows only the latest result', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock command log');
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  const before = wall.mock.commands.length;
  await page.locator('#lib-search').pressSequentially(D.kumayl.query, { delay: 40 });
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  const searches = wall.mock.commands.slice(before).filter((c) => c.type === 'library.search');
  expect(searches.length).toBeLessThanOrEqual(2);
  expect(searches[searches.length - 1].payload).toMatchObject({ query: D.kumayl.query, kind: 'dua', offset: 0, limit: 60 });
});

test('invisible characters pasted into the search box are removed before sending', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock command log');
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.fill('#lib-search', `‏${D.kumayl.query}‎`);
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  const last = wall.mock.commands.filter((c) => c.type === 'library.search').pop();
  expect(last.payload.query).toBe(D.kumayl.query);
});
