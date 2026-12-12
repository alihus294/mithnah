import { test, expect, pairedPage, tab } from '../harness/fixtures.mjs';

test('library: tabs, paging by 60, folded search and open on the wall', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'lib');
  // dua tab: 130 decks, first page 60, then "more"
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  await expect(page.locator('#lib-count')).toHaveText('العدد: ١٣٠');
  await expect(page.locator('#lib-list .item').first()).toContainText('دعاء كُمَيل');
  await expect(page.locator('#lib-list .item').first()).toContainText('مفاتيح الجنان');
  await expect(page.locator('#lib-more')).toBeVisible();
  await page.click('#lib-more');
  await expect(page.locator('#lib-list .item')).toHaveCount(120);
  await page.click('#lib-more');
  await expect(page.locator('#lib-list .item')).toHaveCount(130);
  await expect(page.locator('#lib-more')).toBeHidden();

  // the unreviewed badge
  await expect(page.locator('#lib-list .item', { hasText: 'التوسل' })).toContainText('غير مراجع');

  // other tabs
  await page.click('[data-libtab="ziyarah"]');
  await expect(page.locator('#lib-list .item')).toHaveCount(3);
  await expect(page.locator('[data-libtab="ziyarah"]')).toHaveAttribute('aria-pressed', 'true');
  await expect(page.locator('[data-libtab="dua"]')).toHaveAttribute('aria-pressed', 'false');
  await page.click('[data-libtab="taqib"]');
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  await page.click('[data-libtab="tasbih"]');
  await expect(page.locator('#lib-list .item')).toContainText('تسبيح الزهراء');
  await page.click('[data-libtab="custom"]');
  await expect(page.locator('#lib-list .item')).toContainText('دعاء خاص بالمسجد');

  // search without tashkeel finds the voweled title (folded on the server)
  await page.click('[data-libtab="dua"]');
  await page.fill('#lib-search', 'كميل');
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  await expect(page.locator('#lib-list .item')).toContainText('كُمَيل');
  await expect(page.locator('#lib-count')).toHaveText('العدد: ١');
  await page.fill('#lib-search', 'لا شيء مطابق');
  await expect(page.locator('#lib-empty')).toBeVisible();
  await page.fill('#lib-search', '');
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  await expect(page.locator('#lib-empty')).toBeHidden();

  // open on the wall: replaces any deck, page 0
  await page.fill('#lib-search', 'كميل');
  await page.locator('#lib-list .item').first().click();
  await expect(page.locator('#toast')).toContainText('فُتح على الشاشة: دعاء كُمَيل');
  const s = (await wall.state()).slideshow;
  expect(s.active && s.deck.id === 'kumayl' && s.page === 0).toBe(true);
  await tab(page, 'ctrl');
  await expect(page.locator('#ss-title')).toHaveText('دعاء كُمَيل');
});

test('opening the tasbih and a custom deck uses the right kind and id', async ({ page, wall }) => {
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.click('[data-libtab="tasbih"]');
  await page.locator('#lib-list .item').first().click();
  await expect(page.locator('#toast')).toContainText('فُتح على الشاشة');
  expect((await wall.state()).slideshow.deck.id).toBe('tasbih-zahra');
  await page.click('[data-libtab="custom"]');
  await page.locator('#lib-list .item').first().click();
  await expect.poll(async () => (await wall.state()).slideshow.deck.id).toBe('custom-abc123');
});

test('typing fast sends few searches and shows only the latest result', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock command log');
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await expect(page.locator('#lib-list .item')).toHaveCount(60);
  const before = wall.mock.commands.length;
  await page.locator('#lib-search').pressSequentially('كميل', { delay: 40 });
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  const searches = wall.mock.commands.slice(before).filter((c) => c.type === 'library.search');
  expect(searches.length).toBeLessThanOrEqual(2);
  expect(searches[searches.length - 1].payload).toMatchObject({ query: 'كميل', kind: 'dua', offset: 0, limit: 60 });
});

test('invisible characters pasted into the search box are removed before sending', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock command log');
  await pairedPage(page, wall);
  await tab(page, 'lib');
  await page.fill('#lib-search', '‏كميل‎');
  await expect(page.locator('#lib-list .item')).toHaveCount(1);
  const last = wall.mock.commands.filter((c) => c.type === 'library.search').pop();
  expect(last.payload.query).toBe('كميل');
});
