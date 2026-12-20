// The real phone page against the real wall process: pair by the code the app wrote to its pairing file, see the five prayer cells, search a city,
// send one command that changes the wall (blank screen) and see the page report it. The wall is started by run_e2e_app.py.
import { test, expect } from '@playwright/test';

const url = process.env.E2E_APP_URL;          // http://127.0.0.1:<port>/
const code = process.env.E2E_APP_CODE;        // the pairing code from the file the app wrote
test.skip(!url || !code, 'E2E_APP_URL / E2E_APP_CODE are set by tests/acceptance/e2e-app/run_e2e_app.py');

test('pair by code, five prayer cells, city search, one command', async ({ page }) => {
  await page.goto(url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  const sockets = [];
  page.on('websocket', (ws) => sockets.push(ws.url()));
  await page.fill('#pair-code', code);
  // Ruling 738: the name field starts empty and an empty name is refused. The first tap, with the code but no name, says so with the page's sentence (the button quoted as labelled) and
  // sends nothing: no socket is opened, so no attempt of the code is spent.
  const label = (await page.locator('#pair-submit').innerText()).trim();
  await page.click('#pair-submit');
  await expect(page.locator('#pair-status')).toHaveText(`اكتب اسمك أو اسم الجوال، ثم اضغط «${label}».`);
  await page.waitForTimeout(500);                       // a socket would open at once; look after a short moment, not at the instant of the text
  expect(sockets).toHaveLength(0);
  await page.fill('#pair-name', 'جوال القبول');
  await page.click('#pair-submit');
  await expect(page.locator('#conn')).toHaveText('متصل');

  // method Auto: the list shows the five prayers (the page also lists sunrise and midnight: seven rows, five of them the daily prayers)
  const rows = page.locator('#prayer-list .p');
  await expect(rows.first()).toBeVisible();
  expect(await rows.count()).toBeGreaterThanOrEqual(5);
  await expect(page.locator('#prayer-list')).not.toContainText('غير متاحة');

  // city search answers
  await page.click('#tab-set');
  await expect(page.locator('#panel-set')).toBeVisible();
  await page.fill('#city-q', 'القطيف');
  await page.click('#city-search');
  await expect(page.locator('#city-list li').first()).toBeVisible();
  await expect(page.locator('#city-list li').first()).not.toBeEmpty();

  // one command that changes the wall: the announcement, then it survives a reload (the wall holds it, not the page)
  await page.fill('#ann-text', 'اختبار القبول');
  await page.click('#ann-save');
  await expect(page.locator('#toast')).toContainText('تم حفظ');
  await page.reload();
  await expect(page.locator('#conn')).toHaveText('متصل');
  await page.click('#tab-set');
  await expect(page.locator('#ann-text')).toHaveValue('اختبار القبول');
});
