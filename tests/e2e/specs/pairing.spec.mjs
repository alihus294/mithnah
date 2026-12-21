import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test, expect, submitPair, pairByFragment, pairByCode, toArabic, toPersian, requireMock, PHONE_VIEWS, phoneView, expectNoSidewaysScroll } from '../harness/fixtures.mjs';

// remote/protocol/vectors.json pairingMessages: the refusals of the pairing path, as the real server words them (the C++ server test reads the same file).
const MSG = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'remote', 'protocol', 'vectors.json'), 'utf8')).pairingMessages;


test('pairs by the QR fragment, clears it at once and never stores it', async ({ page, wall }) => {
  const { token } = await wall.openPairing();
  await page.goto(`${wall.url}#p=${token}`);
  await expect(page.locator('#screen-pair')).toBeVisible();       // UX-C15: it waits for «إقران» (and the name)
  // the fragment is gone before anything is sent
  expect(page.url()).toBe(wall.url);
  expect(await page.evaluate(() => location.hash)).toBe('');
  await submitPair(page);
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');

  // the fragment is gone from the address bar and from the history entry
  expect(page.url()).toBe(wall.url);
  expect(await page.evaluate(() => location.hash)).toBe('');
  // the pair token is nowhere in page storage or cookies; only the device token is stored
  const dump = await page.evaluate(() => JSON.stringify({ ...localStorage }) + JSON.stringify({ ...sessionStorage }) + document.cookie);
  expect(dump).not.toContain(token);
  const stored = await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'));
  expect(stored).toMatch(/^[A-Za-z0-9_-]{43}$/);
  expect(page.url()).not.toContain(stored);
  expect(await wall.deviceCount()).toBe(1);
  // going back does not bring the fragment back
  await page.goBack().catch(() => {});
  expect(await page.evaluate(() => location.hash)).toBe('');
});

// Ruling 726: the page waits for a name after the scan, and the wall's QR changes every two minutes whatever the phone does. A person who types slowly
// must still pair with the QR they scanned (one timed rotation), and no longer than that (two). Time is moved on the wall's own clock, on both walls.
test('a name typed past one rotation of the QR still pairs, and the wall gets the typed name', async ({ page, wall }) => {
  const { token } = await wall.openPairing();
  await page.goto(`${wall.url}#p=${token}`);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await wall.advanceClock(120000);
  const now = await wall.pairing();
  expect(now.open).toBe(true);
  expect(now.token, 'the wall shows another QR by now').not.toBe(token);
  await page.fill('#pair-name', 'هاتف الإمام');
  await page.click('#pair-submit');
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');
  await expect(page.locator('#set-device')).toHaveText('هاتف الإمام');
  expect(await wall.deviceCount()).toBe(1);
  expect((await wall.pairing()).token, 'a pairing with the old QR spends the one on the wall too').not.toBe(now.token);
});

test('a name typed past two rotations of the QR is refused, and nothing is paired', async ({ page, wall }) => {
  const { token } = await wall.openPairing();
  await page.goto(`${wall.url}#p=${token}`);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await wall.advanceClock(120000);
  await wall.advanceClock(120000);
  await page.fill('#pair-name', 'هاتف الإمام');
  await page.click('#pair-submit');
  await expect(page.locator('#pair-status.err')).toContainText('امسح الصورة الظاهرة الآن');
  expect(await wall.deviceCount()).toBe(0);
});

test('QR pairing sends the token once, inside auth.pair, with the typed device name', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock frame log');
  const token = await pairByFragment(page, wall);
  const frames = wall.mock.frames;
  expect(frames).toHaveLength(1);
  const m = JSON.parse(frames[0]);
  expect(m.type).toBe('auth.pair');
  expect(m.payload.method).toBe('qr');
  expect(m.payload.pairToken).toBe(token);
  expect(m.payload.deviceName).toBe('هاتف الإمام');   // typed by the person (ruling 738: no invented name)
  expect(wall.mock.httpRequests.every((r) => !r.url.includes('?') && !r.url.includes('#'))).toBe(true);
});

test('pairs by typing the 6-digit code (ASCII, Arabic-Indic and Persian digits all work)', async ({ page, wall }) => {
  await pairByCode(page, wall, { convert: toArabic });
  await expect(page.locator('#set-device')).not.toHaveText('—');
  await page.evaluate(() => localStorage.clear());
  await page.reload();
  await expect(page.locator('#screen-pair')).toBeVisible();
  await pairByCode(page, wall, { convert: toPersian });
  expect(await wall.deviceCount()).toBe(2);
});

test('the device name field is cleaned of invisible characters before sending', async ({ page, wall }) => {
  test.skip(wall.kind !== 'mock', 'reads the mock frame log');
  await pairByCode(page, wall, { name: '‏  هاتف الإمام‎ ' });
  const m = JSON.parse(wall.mock.frames[0]);
  expect(m.payload.deviceName).toBe('هاتف الإمام');
  await expect(page.locator('#set-device')).toHaveText('هاتف الإمام');
});

test('a wrong code shows the attempts left and a right code still works afterwards', async ({ page, wall }) => {
  const { code } = await wall.openPairing();
  await page.goto(wall.url);
  const wrong = code === '000000' ? '111111' : '000000';
  await page.fill('#pair-code', wrong);
  await submitPair(page);
  await expect(page.locator('#pair-status')).toContainText('المحاولات المتبقية: ٤');
  await expect(page.locator('#pair-submit')).toBeEnabled();
  await page.fill('#pair-code', code);
  await submitPair(page);
  await expect(page.locator('#screen-app')).toBeVisible();
});

test('a short code is refused on the page without contacting the wall', async ({ page, wall }) => {
  await wall.openPairing();
  await page.goto(wall.url);
  await page.fill('#pair-code', '123');
  await submitPair(page);
  await expect(page.locator('#pair-status')).toContainText('ستة أرقام');
  if (wall.kind === 'mock') expect(wall.mock.frames).toHaveLength(0);
});

test('pairing closed on the wall: the QR route shows the friendly message and the form stays usable', async ({ page, wall }) => {
  await page.goto(`${wall.url}#p=${'A'.repeat(43)}`);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await submitPair(page);
  await expect(page.locator('#pair-status.err')).toContainText('رمز');   // the wall's own messageAr
  await expect(page.locator('#pair-submit')).toBeEnabled();
  await expect(page.locator('#pair-code')).toBeVisible();                // and the code field is back to type the code instead (UX-C15)
  expect(page.url()).toBe(wall.url);
});

test('a malformed fragment is ignored and removed', async ({ page, wall }) => {
  await page.goto(`${wall.url}#p=short`);
  await expect(page.locator('#screen-pair')).toBeVisible();
  expect(page.url()).toBe(wall.url);
  if (wall.kind === 'mock') expect(wall.mock.frames).toHaveLength(0);
});

test('five wrong codes lock the code, the next try is rate limited and the button waits', async ({ page, wall }) => {
  requireMock(test);
  const { code } = await wall.openPairing();
  await page.goto(wall.url);
  const wrong = code === '000000' ? '111111' : '000000';
  for (let i = 0; i < 5; i++) {
    await page.fill('#pair-code', wrong);
    await submitPair(page);
    await expect(page.locator('#pair-submit')).toBeEnabled();
  }
  await expect(page.locator('#pair-status')).toContainText('أُغلق');
  await page.fill('#pair-code', wrong);
  await submitPair(page);
  await expect(page.locator('#pair-status')).toContainText('ثانية');
  await expect(page.locator('#pair-submit')).toBeDisabled();
});

test('a paired phone resumes after a reload without asking again', async ({ page, wall }) => {
  await pairByFragment(page, wall);
  await page.reload();
  await expect(page.locator('#screen-app')).toBeVisible();
  await expect(page.locator('#conn')).toHaveText('متصل');
  if (wall.kind === 'mock') {
    const types = wall.mock.frames.map((f) => JSON.parse(f).type);
    expect(types.filter((t) => t === 'auth.resume')).toHaveLength(1);
    // the device token is only ever in the first frame of a resume, never in a URL
    expect(wall.mock.httpRequests.every((r) => !r.url.includes('mithnah') && !r.url.includes('?'))).toBe(true);
  }
});

test('a token the wall no longer knows sends the phone back to pairing, with no retry loop', async ({ page, wall }) => {
  await pairByFragment(page, wall);
  await page.goto('about:blank');
  await wall.revoke();
  await page.goto(wall.url);
  await expect(page.locator('#screen-pair')).toBeVisible();
  await expect(page.locator('#pair-status')).toHaveText(`لم تعد الشاشة تعرف هذا الجوال. اضغط «${(await page.locator('#pair-submit').innerText()).trim()}» لإقرانه من جديد.`);   // ruling 741: the button as labelled today
  expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).toBeNull();
  if (wall.kind === 'mock') {
    const before = wall.mock.frames.length;
    await page.waitForTimeout(2500);
    expect(wall.mock.frames.length).toBe(before);
  }
});

// Ruling 558, P2, a guard (the real server never answers `internal` before authentication): were a message that says to call support to reach the pairing
// screen, where there is no dashboard and so no contact, it gets the card's line only, never a promise of a contact (and never the "none written" line,
// which would be untrue when we simply do not know).
test('an internal error on the pairing screen says to call support and then whom, without promising a contact', async ({ page, wall }) => {
  requireMock(test);
  wall.mock.internalOnPair = true;
  const { code } = await wall.openPairing();
  await page.goto(wall.url);
  await page.fill('#pair-code', code);
  await submitPair(page);
  await expect(page.locator('#pair-status.err')).toContainText('فاتصل بالدعم');
  await expect(page.locator('#pair-status.err')).toContainText('اتصل بمن ثبّت جهاز الشاشة.');
  await expect(page.locator('#pair-status')).not.toContainText('لم يُكتب');
  await expect(page.locator('#pair-status')).not.toContainText('للمساعدة اتصل بالدعم:');
});

// UX-C3 and UX-C4 (ruling 539): the pairing refusals say what is true. After the pairing screen closes there is no code or picture on the wall, and the old
// text («scan the one now shown») sent the operator to look for something that was not there. A mistyped or rotated code was told to «open the pairing screen»
// although it was open. The page shows the server's text as it is; this holds the three cases at 360 px and at 130 % and 200 % font (ruling 359): the words
// are whole, say what to do next, and nothing scrolls sideways. The words are the shared vectors', which the C++ server test holds the server to.
for (const v of PHONE_VIEWS) {
  test(`UX-C3: a code typed after the pairing screen closed says how to open it, not to scan what is not there (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    const { code } = await wall.openPairing();
    await page.goto(wall.url);
    await wall.closePairing();
    await page.fill('#pair-code', code);
    await submitPair(page);
    await expect(page.locator('#pair-status.err')).toHaveText(MSG.closed.messageAr);
    await expect(page.locator('#pair-status')).not.toContainText('الظاهرة الآن');
    await expect(page.locator('#pair-status')).toContainText('إقران الجوال');
    await expect(page.locator('#pair-status')).toBeInViewport({ ratio: 1 });
    await expectNoSidewaysScroll(page);
  });

  test(`UX-C3: a QR scanned after the pairing screen closed says the same (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    const { token } = await wall.openPairing();
    await wall.closePairing();
    await page.goto(`${wall.url}#p=${token}`);
    await submitPair(page);
    await expect(page.locator('#pair-status.err')).toHaveText(MSG.closed.messageAr);
    await expectNoSidewaysScroll(page);
  });

  // UX-C15: the QR route stops on the pairing screen with the name field, so the person at the wall can tell phones apart; nothing is sent until «إقران»; the name typed is the name
  // the wall gets; the code field (not needed, the QR holds it) is hidden and comes back if the wall refuses. Before, it paired at once with a random «هاتف ٤٢٧».
  test(`UX-C15: the QR route shows the name field, waits for the tap and sends the typed name (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    const { token } = await wall.openPairing();
    await page.goto(`${wall.url}#p=${token}`);
    await expect(page.locator('#screen-pair')).toBeVisible();
    await expect(page.locator('#pair-name')).toBeVisible();
    await expect(page.locator('#pair-name')).toHaveValue('');                         // ruling 738: empty, never an invented name to accept
    await expect(page.locator('#pair-code')).toBeHidden();
    await expect(page.locator('#pair-help')).toContainText('اكتب اسماً يعرفه القائم على الشاشة');
    await expect(page.locator('#pair-submit')).toBeEnabled();
    await expect(page.locator('#pair-submit')).toBeInViewport({ ratio: 1 });
    await expectNoSidewaysScroll(page);
    await page.waitForTimeout(600);
    expect(wall.mock.frames).toHaveLength(0);                                        // nothing sent yet
    await page.fill('#pair-name', 'هاتف الإمام');
    await submitPair(page);
    await expect(page.locator('#screen-app')).toBeVisible();
    const m = JSON.parse(wall.mock.frames[0]);
    expect(m.payload.method).toBe('qr');
    expect(m.payload.pairToken).toBe(token);
    expect(m.payload.deviceName).toBe('هاتف الإمام');
    await expect(page.locator('#pair-code')).toBeHidden();
  });

  test(`UX-C4: a wrong code says the code changes and to type the one now shown; the screen is not said to be closed (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    const { code } = await wall.openPairing();
    await page.goto(wall.url);
    await page.fill('#pair-code', code === '000000' ? '111111' : '000000');
    await submitPair(page);
    await expect(page.locator('#pair-status.err')).toContainText(MSG.wrongCode.messageAr);
    await expect(page.locator('#pair-status')).toContainText('المحاولات المتبقية: ٤');
    await expect(page.locator('#pair-status')).toContainText('كل دقيقتين');
    await expect(page.locator('#pair-status')).not.toContainText('افتح شاشة');
    await expect(page.locator('#pair-status')).toBeInViewport({ ratio: 1 });
    await expectNoSidewaysScroll(page);
    // and the right code still pairs: the screen was open all along
    await page.fill('#pair-code', code);
    await submitPair(page);
    await expect(page.locator('#screen-app')).toBeVisible();
  });
}

// The sixth digit of the pairing code was clipped at 200 % font (found while testing UX-C3/C4): six digits with the wide letter spacing did not fit the field. At 360 px and at 130 %
// and 200 % font (ruling 359) the whole code must fit inside the field without scrolling it.
for (const v of PHONE_VIEWS) {
  test(`the six digits of the pairing code fit in the code field (${v.name})`, async ({ page, wall }) => {
    await phoneView(page, v);
    await page.goto(wall.url);
    await expect(page.locator('#screen-pair')).toBeVisible();
    await page.fill('#pair-code', '٠٥٥١٢٣');
    for (const code of ['123456', '٩٨٧٦٥٤']) {
      await page.fill('#pair-code', code);
      const w = await page.locator('#pair-code').evaluate((el) => ({ scroll: el.scrollWidth, client: el.clientWidth }));
      expect(w.scroll, code + ' ' + w.scroll + ' against ' + w.client).toBeLessThanOrEqual(w.client);
    }
    const m = await page.locator('#pair-code').evaluate((el) => ({ scroll: el.scrollWidth, client: el.clientWidth }));
    expect(m.scroll, `scrollWidth ${m.scroll} against clientWidth ${m.client}`).toBeLessThanOrEqual(m.client);
    await expectNoSidewaysScroll(page);
  });
}

// L1 of the page review: a refusal that uses nothing on the wall (busy, a dropped socket, server_full, a back-off) must not cost the phone its QR token: the next tap sends the same
// token again, and the code field stays away. The token is dropped only on success or pair_expired (the closed-screen test above shows the code field back). It is kept in the page's
// variable only: never in storage, the address or the page's HTML.
for (const v of PHONE_VIEWS) {
  test(`L1: a busy answer keeps the QR token for the next tap, and the token is nowhere else (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    const { token } = await wall.openPairing();
    await page.goto(`${wall.url}#p=${token}`);
    await expect(page.locator('#screen-pair')).toBeVisible();
    wall.mock.pairBusy = { retryAfterSec: 1 };
    await submitPair(page);
    await expect(page.locator('#pair-status.err')).toContainText('مشغولة');
    await expect(page.locator('#pair-code')).toBeHidden();                           // still the QR route: no six digits asked
    const where = await page.evaluate(() => JSON.stringify({ ...localStorage }) + JSON.stringify({ ...sessionStorage }) + document.cookie + location.href + document.documentElement.outerHTML);
    expect(where).not.toContain(token);
    await expect(page.locator('#pair-submit')).toBeEnabled({ timeout: 5000 });       // the wall's wait is over
    await submitPair(page);
    await expect(page.locator('#screen-app')).toBeVisible();
    const pairs = wall.mock.frames.map((f) => JSON.parse(f)).filter((m) => m.type === 'auth.pair');
    expect(pairs).toHaveLength(2);
    expect(pairs[1].payload.method).toBe('qr');
    expect(pairs[1].payload.pairToken).toBe(token);
  });
}

// L2 of the page review: a back-off countdown of an earlier refusal must not survive a new QR in the same page and write over the fresh screen while its button is enabled. A new QR
// is a new secret and a new attempt, so the page ends the old countdown (if the wall still wants a wait it says so again at the next tap, with its own countdown).
for (const v of PHONE_VIEWS) {
  test(`L2: a new QR ends an old back-off countdown, so it cannot write over the fresh screen (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    const { code } = await wall.openPairing();
    await page.goto(wall.url);
    const wrong = code === '000000' ? '111111' : '000000';
    for (let i = 0; i < 5; i++) { await page.fill('#pair-code', wrong); await submitPair(page); await expect(page.locator('#pair-submit')).toBeEnabled(); }
    await page.fill('#pair-code', wrong);
    await submitPair(page);
    await expect(page.locator('#pair-status')).toContainText('ثانية');
    await expect(page.locator('#pair-submit')).toBeDisabled();                       // the old countdown is running
    const { token } = await wall.openPairing();
    await page.evaluate((t) => { window.location.hash = '#p=' + t; }, token);
    await expect(page.locator('#pair-help')).toContainText('اكتب اسماً');            // the fresh QR screen
    await expect(page.locator('#pair-submit')).toBeEnabled();
    await page.waitForTimeout(2300);                                                  // two ticks of the old countdown
    await expect(page.locator('#pair-status')).toHaveText('');
    await expect(page.locator('#pair-submit')).toBeEnabled();
  });
}


// Ruling 738: after a scan AND on the six-digit route the name field starts empty unless this phone carries a name a PERSON typed before (a stored name of the invented shape, «هاتف ٤٢٧»,
// as phones paired before the rule hold, does not count). An empty name (or one with no letter or digit) is refused with one sentence that names the button as the page labels it
// (the test ties the two); nothing is sent, so nothing counts toward the wall's pairing limit. Both routes, at 360 px and at 130 % and 200 % font.
const NAME_KEY = 'mithnah.deviceName';
for (const v of PHONE_VIEWS) {
  test(`ruling 738: an empty name is refused on the QR route and sends nothing (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    const { token } = await wall.openPairing();
    await page.goto(`${wall.url}#p=${token}`);
    await expect(page.locator('#pair-name')).toHaveValue('');
    const label = (await page.locator('#pair-submit').innerText()).trim();
    for (const typed of ['', '   ', '٭٭']) {
      await page.fill('#pair-name', typed);
      await page.click('#pair-submit');
      await expect(page.locator('#pair-status.err')).toHaveText(`اكتب اسمك أو اسم الجوال، ثم اضغط «${label}».`);   // the sentence quotes the label as the page shows it today
      await expect(page.locator('#pair-name')).toBeFocused();
      await expect(page.locator('#pair-submit')).toBeEnabled();
      await expect(page.locator('#pair-status')).toBeInViewport({ ratio: 1 });
    }
    expect(wall.mock.frames).toHaveLength(0);
    expect(await page.evaluate((k) => localStorage.getItem(k), NAME_KEY)).toBeNull();
    await page.fill('#pair-name', 'مو');                                              // two letters are enough
    await page.click('#pair-submit');
    await expect(page.locator('#screen-app')).toBeVisible();
    expect(JSON.parse(wall.mock.frames[0]).payload.deviceName).toBe('مو');
    await expectNoSidewaysScroll(page);
  });

  test(`ruling 738: on the six-digit route an empty name is refused, sends nothing and costs no attempt (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    const { code } = await wall.openPairing();
    await page.goto(wall.url);
    await expect(page.locator('#pair-name')).toHaveValue('');
    const wrong = code === '000000' ? '111111' : '000000';
    await page.fill('#pair-code', wrong);
    for (let i = 0; i < 6; i++) {                                                     // more than the five attempts a code has
      await page.click('#pair-submit');
      await expect(page.locator('#pair-status.err')).toContainText('اكتب اسمك أو اسم الجوال');
    }
    expect(wall.mock.frames).toHaveLength(0);
    await page.fill('#pair-name', 'الإمام');
    await page.click('#pair-submit');
    await expect(page.locator('#pair-status')).toContainText('المحاولات المتبقية: ٤');   // the first attempt the wall ever saw
    expect(wall.mock.frames).toHaveLength(1);
  });

  test(`ruling 738: a name a person typed before is carried, an invented one is not (${v.name})`, async ({ page, wall }) => {
    requireMock(test);
    await phoneView(page, v);
    await wall.openPairing();
    await page.goto(wall.url);
    await page.evaluate((k) => localStorage.setItem(k, 'أبو أحمد'), NAME_KEY);
    await page.reload();
    await expect(page.locator('#pair-name')).toHaveValue('أبو أحمد');
    await page.evaluate((k) => localStorage.setItem(k, 'هاتف ٤٢٧'), NAME_KEY);       // what a phone paired before the rule stored
    await page.reload();
    await expect(page.locator('#pair-name')).toHaveValue('');
  });
}
