// Ruling 901: the phone shows the text of the page on the wall, changes its size, and chooses the prayer and the imam, so that the operator need not look at the wall.
import { test, expect, pairedPage, tab, requireMock, openDeckViaLibrary } from '../harness/fixtures.mjs';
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
