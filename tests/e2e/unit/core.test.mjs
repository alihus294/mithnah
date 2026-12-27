// Pure-logic tests for remote/web/core.js (no browser). Run: node --test unit/
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
import { readFileSync } from 'node:fs';

const require = createRequire(import.meta.url);
const here = dirname(fileURLToPath(import.meta.url));
const C = require(join(here, '..', '..', '..', 'remote', 'web', 'core.js'));

// remote/protocol/vectors.json: the example data every side of the protocol is held to (ruling 404; README 8).
// tests/data/phone_number_vectors.json: the wall's rows of the telephone-number rule (rulings 629, 630, 653), the same file the wall's C++ test reads
const PHONE = JSON.parse(readFileSync(join(here, '..', '..', 'data', 'phone_number_vectors.json'), 'utf8'));
const VECTORS = JSON.parse(readFileSync(join(here, '..', '..', '..', 'remote', 'protocol', 'vectors.json'), 'utf8'));
const expand = (parts) => parts.map(([s, n]) => s.repeat(n)).join('');

test('digits', () => {
  assert.equal(C.toArabicDigits('2026'), '٢٠٢٦');
  assert.equal(C.toAsciiDigits('١٢٣٤٥٦'), '123456');
  assert.equal(C.toAsciiDigits('۱۲۳'), '123');
  assert.equal(C.cleanCode(' ١٢٣ ٤٥٦ '), '123456');
  assert.equal(C.cleanCode('12-34a56'), '123456');
});

test('sanitizeWallText strips invisible code points and trims', () => {
  assert.equal(C.sanitizeWallText('‏مرحبا‎ ‫بكم‬  '), 'مرحبا بكم');
  assert.equal(C.sanitizeWallText('a​b­c﻿d'), 'abcd');
  assert.equal(C.sanitizeWallText('x\ny\tz'), 'x y z');
  assert.equal(C.sanitizeWallText('\u{E0041}hi'), 'hi');
  assert.equal(C.sanitizeWallText('a۝b'), 'ab');
  assert.equal(C.sanitizeWallText('ab\uD800cd'), 'abcd');          // lone surrogate
  assert.equal(C.sanitizeWallText('👍 ok'), '👍 ok');                // emoji pair kept (server decides)
  assert.equal(C.sanitizeWallText('ZWNJ‌ok'), 'ZWNJ‌ok'); // ZWNJ allowed
});

test('code point length and clipping', () => {
  assert.equal(C.codePointLength('abc'), 3);
  assert.equal(C.codePointLength('👍👍'), 2);
  assert.equal(C.clipCodePoints('👍👍👍', 2), '👍👍');
  assert.equal(C.clipCodePoints('abc', 5), 'abc');
});

test('default device name is valid WallText', () => {
  const n = C.defaultDeviceName(0.5);
  assert.ok(C.codePointLength(n) <= 40 && C.hasLetterOrDigit(n));
  assert.equal(C.sanitizeWallText(n), n);
});

test('strictParse rejects duplicate keys at any depth and lone surrogates', () => {
  assert.equal(C.strictParse('{"a":1,"a":2}').ok, false);
  assert.equal(C.strictParse('{"a":{"b":1,"b":2}}').ok, false);
  assert.equal(C.strictParse('{"a":1,"\\u0061":2}').ok, false);          // same name after unescaping
  assert.equal(C.strictParse('{"a":"\\uD800"}').ok, false);
  assert.equal(C.strictParse('{"a":"\\uD83D\\uDC4D"}').ok, true);
  assert.equal(C.strictParse('{"a":[1,2,{"b":null}]} ').ok, true);
  assert.equal(C.strictParse('{"a":1,}').ok, false);
  assert.equal(C.strictParse('{"a":1} x').ok, false);
  assert.deepEqual(C.strictParse('{"a":[1,true,"x"]}').value, { a: [1, true, 'x'] });
  assert.equal(C.strictParse('{"__proto__":1,"__proto__":2}').ok, false);
});

test('envelope check', () => {
  assert.ok(C.checkEnvelope({ v: 1, type: 'ack', id: 'x', payload: {} }));
  assert.equal(C.checkEnvelope({ v: 2, type: 'ack', id: 'x', payload: {} }), null);
  assert.equal(C.checkEnvelope({ v: 1, type: 'ack', id: 'x' }), null);
  assert.equal(C.checkEnvelope([]), null);
});

test('RevTracker: per topic, one counter (README 2)', () => {
  const t = new C.RevTracker();
  // the README example: unsent dashboard rev 10 replaced by 12; slideshow 11 arrives after 12
  assert.equal(t.acceptPush('dashboard', 'E', 12), true);
  assert.equal(t.acceptPush('slideshow', 'E', 11), true, 'other topic must not be discarded');
  assert.equal(t.acceptPush('dashboard', 'E', 10), false, 'older push of the same topic is dropped');
  assert.equal(t.acceptPush('dashboard', 'E', 12), false, 'equal rev is dropped for pushes');
  // snapshot at R=11: applies to slideshow (11 >= 11) and tracker, not dashboard (12)
  assert.deepEqual(t.acceptSnapshot('E', 11), { dashboard: false, slideshow: true, tracker: true });
  assert.equal(t.last.dashboard, 12);
  // new epoch resets everything
  assert.deepEqual(t.acceptSnapshot('F', 3), { dashboard: true, slideshow: true, tracker: true });
  assert.equal(t.acceptPush('tracker', 'F', 4), true);
  assert.equal(t.acceptPush('tracker', 'G', 1), true, 'a new epoch restarts rev at any value');
});

test('formatLocal', () => {
  assert.equal(C.formatLocal('05:50', '24'), '٥:٥٠');
  assert.equal(C.formatLocal('05:50', '12'), '٥:٥٠ ص');
  assert.equal(C.formatLocal('12:45', '12'), '١٢:٤٥ م');
  assert.equal(C.formatLocal('00:05', '12'), '١٢:٠٥ ص');
  assert.equal(C.formatLocal('19:45', '12'), '٧:٤٥ م');
  assert.equal(C.formatLocal('bad', '12'), '—');
});

test('formatCountdown and retry', () => {
  assert.equal(C.formatCountdown(5000), '٠٠:٠٠:٠٥');
  assert.equal(C.formatCountdown(3600 * 1000 + 61000), '٠١:٠١:٠١');
  assert.equal(C.formatCountdown(-10), '٠٠:٠٠:٠٠');
  assert.equal(C.formatRetry(30), '٣٠ ثانية');
  assert.equal(C.formatRetry(61), 'دقيقتين');
});

test('a counted hour, minute or second agrees with its number (ruling 865 U3)', () => {
  const rows = VECTORS.countedUnit.vectors;
  assert.ok(rows.length >= 15);
  for (const r of rows) assert.equal(C.countedUnit(r.unit, r.n), r.text, `${r.unit} ${r.n}`);
  assert.equal(C.formatRetry(1), 'ثانية');
  assert.equal(C.formatRetry(5), '٥ ثوانٍ');
  assert.equal(C.formatRetry(300), '٥ دقائق');
});

test('closeAction follows README 3.3', () => {
  assert.equal(C.closeAction(4401), 'pair');
  assert.equal(C.closeAction(4403), 'pair');
  assert.equal(C.closeAction(4409), 'manual');
  assert.equal(C.closeAction(4503), 'wait');
  for (const c of [1000, 1001, 1006, 1009, 4400, 4429]) assert.equal(C.closeAction(c), 'backoff');
});

// Rulings 301(i), 305: a close frame lost on the way (1006) must not hide a reason the page already heard.
test('effectiveClose: a received session.closing reason stands for the lost close code', () => {
  for (const [reason, want] of [['revoked', 4403], ['forgotten', 4403], ['evicted', 4409], ['replaced', 4409], ['server_shutdown', 1001]]) {
    assert.equal(C.effectiveClose(1006, reason, null), want, reason);
    assert.equal(C.effectiveClose(1005, reason, null), want, reason + ' (no status)');
    assert.equal(C.effectiveClose(1000, reason, null), want, reason + ' (1000 is not a code the wall sends)');
  }
});

test('effectiveClose: a received refusal stands for the lost close code (README 6)', () => {
  const cases = [['auth_failed', 4401], ['pair_expired', 4401], ['pair_code_locked', 4401], ['rate_limited', 4401], ['auth_required', 4401],
    ['busy', 4401], ['server_full', 4503], ['token_revoked', 4403], ['bad_json', 4400], ['bad_envelope', 4400], ['invalid_payload', 4400],
    ['unsupported_version', 4400], ['unknown_type', 4400]];
  for (const [code, want] of cases) assert.equal(C.effectiveClose(1006, null, { code, messageAr: 'x' }), want, code);
  // busy keeps its retryAfterSec: the page reads it from the refusal itself, the code only picks the 4401 path
  assert.equal(C.closeAction(C.effectiveClose(1006, null, { code: 'busy', retryAfterSec: 30 })), 'pair');
});

test('effectiveClose: a code the wall sent is never overridden', () => {
  for (const real of [1001, 1002, 1003, 1007, 1009, 4400, 4401, 4403, 4409, 4429, 4503]) {
    assert.equal(C.effectiveClose(real, 'revoked', null), real);
    assert.equal(C.effectiveClose(real, 'replaced', { code: 'auth_failed' }), real);
    assert.equal(C.effectiveClose(real, null, { code: 'server_full' }), real);
  }
  assert.equal(C.effectiveClose(4409, 'revoked', null), 4409);
  assert.equal(C.effectiveClose(4403, 'evicted', null), 4403);
});

test('effectiveClose: nothing heard, or something unknown, keeps the code', () => {
  assert.equal(C.effectiveClose(1006, null, null), 1006);
  assert.equal(C.effectiveClose(1006, undefined, undefined), 1006);
  assert.equal(C.effectiveClose(1006, 'something_new', { code: 'something_new' }), 1006);
  assert.equal(C.effectiveClose(1006, '__proto__', { code: 'constructor' }), 1006);
  assert.equal(C.effectiveClose(1006, 'toString', { code: 'hasOwnProperty' }), 1006);
  assert.equal(C.effectiveClose(1006, null, {}), 1006);
});

test('backoff grows and is capped', () => {
  assert.equal(C.backoffDelay(0, 0.5), 1000);
  assert.equal(C.backoffDelay(3, 0.5), 8000);
  assert.equal(C.backoffDelay(20, 0.5), 30000);
  assert.ok(C.backoffDelay(0, 0) >= 800 && C.backoffDelay(0, 1) <= 1200);
});

test('ids fit the envelope rule', () => {
  for (let i = 0; i < 200; i++) assert.match(C.newId('c'), /^[A-Za-z0-9_-]{1,36}$/);
});

// Ruling 192: the phone page and the wall read pasted coordinates with the same rules; both are held to one set of vectors.
test('parseCoordinateText answers the shared vectors (tests/data/coordinate_text_vectors.json)', async () => {
  const { readFileSync } = await import('node:fs');
  const doc = JSON.parse(readFileSync(join(here, '..', '..', 'data', 'coordinate_text_vectors.json'), 'utf8'));
  assert.ok(doc.vectors.length > 30);
  for (const v of doc.vectors) {
    const r = C.parseCoordinateText(v.input);
    if (v.error) {
      assert.equal(r.error, v.error, JSON.stringify(v.input));
    } else {
      assert.equal(r.error, undefined, JSON.stringify(v.input) + ' -> ' + r.error);
      assert.ok(Math.abs(r.lat - v.lat) <= doc.tolerance, JSON.stringify(v.input) + ' lat ' + r.lat);
      assert.ok(Math.abs(r.lng - v.lng) <= doc.tolerance, JSON.stringify(v.input) + ' lng ' + r.lng);
    }
  }
});

test('parseCoordinateText is total: odd input gives an answer, never an exception', () => {
  for (const s of ['', '   ', '%', '%E0%A4%A', 'geo:', 'http://', '????', '\u0000', 'x'.repeat(600), '+', '8FVC0000+', null, undefined, 42]) {
    const r = C.parseCoordinateText(s);
    assert.ok(r && (r.error || (typeof r.lat === 'number' && typeof r.lng === 'number')), JSON.stringify(s));
  }
});

// X1 (ruling 442): the page counts an announcement as the wall's config does, in UTF-16 units, so what it lets through is never refused for length.
test('announcement length: the page counts and clips in UTF-16 units (remote/protocol/vectors.json)', () => {
  const section = VECTORS.announcement;
  assert.equal(C.ANNOUNCEMENT_MAX_UNITS, section.maxUtf16Units);
  assert.ok(section.vectors.length >= 8);
  for (const v of section.vectors) {
    const text = expand(v.parts);
    assert.equal(C.utf16Length(text), v.utf16Units, v.name);
    assert.equal(Array.from(text).length, v.codePoints, v.name);
    const clipped = C.clipUtf16(text, C.ANNOUNCEMENT_MAX_UNITS);
    assert.equal(C.utf16Length(clipped), v.pageClipUnits, v.name);
    assert.ok(text.startsWith(clipped), v.name);
    assert.doesNotMatch(clipped, /[\uD800-\uDBFF]$/, v.name + ': no half pair is left');
    // what the page lets through is exactly what the wall answers ack to (the schema's code-point bound is the outer one)
    assert.equal(C.utf16Length(clipped) === C.utf16Length(text), v.reply === 'ack', v.name);
    if (v.reply === 'ack') assert.equal(clipped, text, v.name);
  }
});

// X2 (ruling 442): the page does not propose (0, 0), the only point the wall can never keep.
test('coordinates: the page proposes every point of the shared vectors except (0, 0)', () => {
  const section = VECTORS.coordinates;
  assert.ok(section.vectors.length >= 5);
  for (const v of section.vectors) assert.equal(C.isProposablePoint(v.lat, v.lng), v.reply === 'ack', v.name);
});

// Ruling 624: what the home tab says when the prayer times are unavailable, by the shared rows.
test('prayer unavailable: the page gives each pair of fields the notice remote/protocol/vectors.json names', () => {
  const s = VECTORS.prayerUnavailable;
  assert.equal(C.PRAYER_UNSET, s.unset);
  for (const r of s.rows) {
    const prayer = r.reason ? { status: r.status, reason: r.reason } : { status: r.status };   // a row without reason: a wall of 1.0.3 or older
    const got = C.prayerNotice(prayer, r.clockWarning);
    const want = r.notice === 'unset' ? s.unset : r.notice === 'generic' ? C.PRAYER_UNAVAILABLE : '';
    assert.equal(got, want, r.name);
  }
  assert.equal(C.prayerNotice(undefined, 'clock_behind'), '');
  // the state the three effects hang on: unavailable together with clock_behind
  for (const r of s.rows) {
    const prayer = r.reason ? { status: r.status, reason: r.reason } : { status: r.status };
    assert.equal(C.clockUnknown({ prayer, clockWarning: r.clockWarning }), r.hijriDate === 'hidden', r.name);
  }
  assert.equal(C.clockUnknown(undefined), false);
});

// Rulings 696, 697: the doubt state, by the shared rows.
test('clock doubt: the page gives each clockWarning the countdown, highlight and banner remote/protocol/vectors.json names', () => {
  const s = VECTORS.clockDoubt;
  assert.equal(C.TIME_UNCERTAIN, s.uncertain);
  assert.equal(C.CLOCK_DOUBT_BANNER, s.banner);
  // UX-C16 (ruling 801): the banner quotes the heading of a card the page really has, and the tap goes there instead of only to the tab
  assert.ok(s.banner.includes(`«${s.bannerTarget}»`), 'the banner names the card');
  assert.ok(!s.banner.includes('لاقتراح'), 'the old sentence promised a proposal the tap does not make');
  const html = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'index.html'), 'utf8');
  assert.match(html, new RegExp(`<div class="card" id="time-card">\\s*<h2>${s.bannerTarget}</h2>[\\s\\S]*?id="time-sync"`), 'the card with that heading holds the time button');
  const app = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'app.js'), 'utf8');
  assert.match(app, /onTap\('warn', function \(\) \{\s*var d = data\.dashboard;\s*if \(d && d\.clockWarning === 'clock_behind'\) showTimeCard\(\);\s*else switchTab\('set'\);/, 'only clock_behind goes to the card; a zone warning opens the tab as before');
  assert.match(app, /var timeCardGuard = C\.tapGuard\(C\.TIME_CARD_TAP_GAP_MS, false\)/, 'the banner guard only ignores a double tap');
  assert.match(app, /if \(timeCardGuard\.tooSoon\(\)\) return;/, 'the second tap of a double tap does not press the button');
  for (const r of s.rows) {   // ruling 709: both values; from 1.0.4 the wall's countdown field decides where it is sent (item 70)
    const d = 'countdownField' in r ? { clockWarning: r.clockWarning, countdown: r.countdownField } : { clockWarning: r.clockWarning };
    assert.equal(C.timeUncertain(d), r.countdown === 'uncertain', r.name);
  }
  assert.equal(C.timeUncertain(undefined), false);
});

// Ruling 711: one time for every two-tap button, and no literal 4000 left beside it in the page.
test('two-tap time: one constant of 10 s, used by the page for every two-tap button', () => {
  assert.equal(C.TWO_TAP_MS, 10000);
  const app = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'app.js'), 'utf8');
  assert.equal(C.TWO_TAP_MIN_GAP_MS, 1000);   // ruling 737: the shortest gap, one number for every two-tap button (the two-tap handler and the city arm both read it)
  assert.equal((app.match(/C\.TWO_TAP_MIN_GAP_MS/g) || []).length >= 2, true);
  assert.equal((app.match(/C\.TWO_TAP_MS/g) || []).length >= 2, true);
  assert.equal(/setTimeout\(disarm\w*, \d+\)/.test(app), false);
});

// UX-C12 (ruling 539): the phone reads an error for as long as the wall does (UX-D2's rule); the rows are shared with the C++ ErrorPresenter test.
test('error reading time: the page follows the wall\'s rule, by remote/protocol/vectors.json', () => {
  const s = VECTORS.errorToast;
  assert.deepEqual(C.ERROR_READ, { baseMs: s.baseMs, perWordMs: s.perWordMs, minMs: s.minMs, maxMs: s.maxMs });
  for (const r of s.rows) assert.equal(C.errorReadingMs(Array.from({ length: r.words }, () => 'كلمة').join(' ')), r.ms, `${r.words} words`);
  assert.equal(C.wordCount('  تعذّر   حفظ  الإعدادات '), 3);
  assert.equal(C.wordCount('a\tb\nc d'), 4);
  assert.equal(C.wordCount(''), 0);
  // a support line counts with the rest, so the two-line message of UX-C11 is read for longer, up to the ceiling
  const internal = 'حدث خلل في شاشة المسجد. حاول مرة أخرى، وإن تكرّر فاتصل بالدعم.\n' + C.supportLine('');
  assert.ok(C.errorReadingMs(internal) > 15000 && C.errorReadingMs(internal) <= 60000);
});

// The shared rows of the telephone-number rule (the wall's C++ test reads the same file).
test('telephone numbers: keepPhoneNumbers and contactText give the strings of tests/data/phone_number_vectors.json', () => {
  assert.ok(PHONE.freeText.length >= 64 && PHONE.contact.length >= 29);
  // Rows with `knownGap` (no-break space, en dash: ruling 755) pin what is true today, a number not recognised and the text unchanged, until both sides learn the separators in 1.0.4; they carry
  // a `note`, and `phones` empty. Their fields (knownGap, note) are read here and by nobody else: the test never trips on an unknown one.
  for (const r of [...PHONE.freeText, ...PHONE.contact].filter((x) => x.knownGap)) {
    assert.equal(r.knownGap, true, r.name);
    assert.ok(typeof r.note === 'string' && r.note.length > 0, r.name);
    assert.deepEqual(r.phones, [], r.name);
  }
  assert.equal([...PHONE.freeText, ...PHONE.contact].filter((x) => x.knownGap).length, 4);
  for (const r of PHONE.freeText) assert.equal(C.keepPhoneNumbers(r.input), r.output, r.name);
  for (const r of PHONE.contact) assert.equal(C.contactText(r.input), r.output, r.name);
  // the support line is the prefix and contactText, or the none lines
  for (const r of PHONE.contact) {
    const want = r.output ? 'للمساعدة اتصل بالدعم: ' + r.output : C.supportLine('');
    assert.equal(C.supportLine(r.input), want, r.name);
  }
  // every number kept is one forced run and nothing else carries a control
  for (const r of PHONE.freeText) assert.equal((r.output.match(/\u202D/g) || []).length, (r.output.match(/\u202C/g) || []).length, r.name);
});

// UX-C11 (ruling 414 Q4b, 442): where a message says to call support the page adds whom, from the dashboard's supportContact.
test('support contact: the page names the same codes and builds the same lines as remote/protocol/vectors.json', () => {
  const s = VECTORS.supportContact;
  assert.deepEqual([...C.SUPPORT_CODES].sort(), [...s.codesThatPointToSupport].sort());
  for (const code of s.codesThatPointToSupport) assert.equal(C.pointsToSupport(code), true, code);
  for (const code of ['busy', 'rate_limited', 'invalid_payload', 'unauthorized']) assert.equal(C.pointsToSupport(code), false, code);
  for (const l of s.lines) assert.equal(C.supportLine(l.contact), l.line, l.name);
  assert.equal(C.supportLine(undefined), s.noneLine);   // the dashboard is not known yet (pre-auth): the first line only, no promise of a contact
  assert.equal(C.SUPPORT_NONE_DETAIL, s.noneDetail);
  // Rulings 629, 630, 653: the page keeps a telephone number's groups in typed order by the same bound as the wall; the cases are the wall's file, tests/data/phone_number_vectors.json
  for (const l of s.lines) if (l.contact && l.contact.trim()) assert.ok(!l.line.includes('\u2066') && !l.line.includes('\u2069'), l.name);   // no outer isolate any more
  for (const d of s.dashboard) assert.ok(typeof d.dashboard === 'string' || Array.isArray(d.dashboard.parts), d.name);
});

// Ruling 738: the name field starts empty unless a person typed a name before; the sentence for an empty name quotes the pairing button's label as the page has it.
test('device name: only a typed name is carried, and the empty-name sentence quotes the pairing button as the page labels it', () => {
  assert.equal(C.typedDeviceName('أبو أحمد'), 'أبو أحمد');
  assert.equal(C.typedDeviceName('Ali'), 'Ali');
  for (const gen of ['هاتف ٤٢٧', 'جوال ٤٢٧', C.defaultDeviceName(0.5), C.defaultDeviceName(0.999)]) assert.equal(C.typedDeviceName(gen), '', gen);
  for (const none of [null, undefined, '', '  ', '٭٭', 5]) assert.equal(C.typedDeviceName(none), '');
  const html = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'index.html'), 'utf8');
  const label = /<button id="pair-submit"[^>]*>([^<]*)<\/button>/.exec(html)[1].trim();
  assert.equal(label, C.PAIR_BUTTON_LABEL);
  assert.equal(C.PAIR_NAME_REQUIRED, 'اكتب اسمك أو اسم الجوال، ثم اضغط «' + label + '».');
});

// Ruling 739: where the telephone rule finds a number, that number alone is a tel: link with plain digits (a leading + kept); the drawn text is unchanged; a copy yields plain digits and
// no direction mark. Targets for a number typed in each script and with +; no number, no link; a name beside a number is not in the link.
test('telephone links: the target of each number, the drawn text unchanged, no number no link', () => {
  const rows = [
    ['055 123 4567', 'tel:0551234567'],
    ['٠٥٥ ١٢٣ ٤٥٦٧', 'tel:0551234567'],
    ['۰۵۵ ۱۲۳ ۴۵۶۷', 'tel:0551234567'],
    ['055-123-4567', 'tel:0551234567'],
    ['+966 55 123 4567', 'tel:+966551234567'],
    ['+٩٦٦ ٥٥ ١٢٣ ٤٥٦٧', 'tel:+966551234567'],
    ['+966551234567', 'tel:+966551234567'],
    ['(055) 123 4567', 'tel:0551234567'],
  ];
  for (const [input, tel] of rows) {
    const drawn = C.contactText(input);
    const parts = C.phoneSegments(drawn);
    const numbers = parts.filter((p) => p.number);
    assert.equal(numbers.length, 1, input);
    assert.equal(numbers[0].tel, tel, input);
    assert.equal(parts.map((p) => p.number || p.text).join(''), drawn, input);          // the drawn text is unchanged
  }
  // a name beside the number is a text part, not in the link; two numbers are two links
  const named = C.phoneSegments(C.contactText('أبو أحمد 055 123 4567'));
  assert.deepEqual(named.map((p) => (p.number ? 'N' : p.text)), ['أبو أحمد ', 'N']);
  assert.equal(C.phoneSegments(C.contactText('Ali 055 123 4567 / 055 999 8888')).filter((p) => p.number).length, 2);
  // no number, no link
  // (the general rule has no link for one unbroken group: that is the contact field's own rule, ruling 766, below)
  for (const input of ['', 'مكتب الدعم', 'أبو أحمد', '1 2 3', '0551234567', '12 03 2026']) assert.equal(C.phoneSegments(C.contactText(input)).some((p) => p.number), false, input);
});

test('telephone links: a copy yields plain digits, a leading + kept, no direction mark anywhere', () => {
  assert.equal(C.plainForCopy(C.contactText('055 123 4567')), '0551234567');
  assert.equal(C.plainForCopy(C.contactText('+966 55 123 4567')), '+966551234567');
  assert.equal(C.plainForCopy(C.contactText('أبو أحمد 055 123 4567')), 'أبو أحمد 0551234567');
  assert.equal(C.plainForCopy('١٢٣ ٤٥٦٧'), '123 4567');                                      // a partial selection: the digits only change script
  for (const s of ['055 123 4567', '+966 55 123 4567', 'Ali 055 123 4567']) assert.equal(/[\u202A-\u202E\u2066-\u2069]/.test(C.plainForCopy(C.contactText(s))), false, s);
});

// Ruling 740: one sentence under the Hijri correction in both causes of the unknown-clock pair (the page cannot tell them apart: ruling 695), in the form of the prayer-times sentence.
test('hijri correction help: one sentence, the form of the prayer-times one, no word the page cannot know', () => {
  assert.equal(C.HIJRI_UNSET_HELP, 'التصحيح غير متاح الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.');
  assert.equal(C.HIJRI_UNSET_HELP.includes('حتى يُضبط'), false);
  assert.ok(C.HIJRI_UNSET_HELP.endsWith(C.PRAYER_UNSET.slice(C.PRAYER_UNSET.indexOf('إن كان'))));
});

// Ruling 741: the sentence names the button beside it by the label the page has today (tied to index.html), in the glossary's words (G01 «الجوال», G02 «إقران»).
test('unknown phone sentence: quotes the pairing button as labelled on the page, glossary words', () => {
  const html = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'index.html'), 'utf8');
  const label = /<button id="pair-submit"[^>]*>([^<]*)<\/button>/.exec(html)[1].trim();
  assert.equal(C.PAIR_UNKNOWN_PHONE, 'لم تعد الشاشة تعرف هذا الجوال. اضغط «' + label + '» لإقرانه من جديد.');
  assert.equal(/هاتف|اربط|ربط/.test(C.PAIR_UNKNOWN_PHONE), false);
  assert.equal(C.PAIR_BUTTON_LABEL, 'إقران');
});

// Ruling 742: the connection banners. A lost connection names the screen first, then the Wi-Fi; a busy wall (4503) says it is busy and gives no Wi-Fi advice; neither says «شبكة المسجد» (G38).
test('connection banners: the commonest cause first, no Wi-Fi advice for a busy wall', () => {
  assert.equal(C.CONN_LOST, 'انقطع الاتصال بالشاشة. تأكّد أن الشاشة تعمل وأنك على نفس الواي فاي، وستُعاد المحاولة تلقائياً.');
  assert.equal(C.CONN_BUSY, 'الشاشة مشغولة. سيعود الاتصال وحده بعد قليل.');
  assert.equal(C.CONN_BUSY.includes('الواي فاي'), false);
  const app = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'app.js'), 'utf8');
  assert.equal(app.includes('شبكة المسجد'), false);
});

// Ruling 766: in the CONTACT field a single unbroken group of 7 to 15 digits, with or without a leading +, is a telephone number for the link and the copy. A rule of the link only: the
// general segmenting (phoneSegments, the drawing rule) does not find it, and a run of digits anywhere else (an announcement) gets no link.
test('contact field: a single unbroken group of 7 to 15 digits is a link, with or without +, in each script; 6 and 16 digits are not', () => {
  const nums = (input) => C.contactSegments(C.contactText(input)).filter((p) => p.number).map((p) => p.tel);
  for (const [input, tel] of [
    ['0555123456', 'tel:0555123456'], ['٠٥٥٥١٢٣٤٥٦', 'tel:0555123456'], ['۰۵۵۵۱۲۳۴۵۶', 'tel:0555123456'],
    ['+966555123456', 'tel:+966555123456'], ['+٩٦٦٥٥٥١٢٣٤٥٦', 'tel:+966555123456'],
    ['1234567', 'tel:1234567'], ['123456789012345', 'tel:123456789012345'], ['+1234567', 'tel:+1234567'],
    ['أبو أحمد 0555123456', 'tel:0555123456'], ['0555123456 مكتب', 'tel:0555123456'], ['الدعم: 0555123456', 'tel:0555123456'],
  ]) assert.deepEqual(nums(input), [tel], input);
  for (const input of ['123456', '1234567890123456', '+123456', '+1234567890123456', 'مكتب', '', '2026', '12.3456789', '1234567/8']) assert.deepEqual(nums(input), [], input);
  // the name beside it is not in the link, and the drawn text is unchanged
  const parts = C.contactSegments(C.contactText('أبو أحمد 0555123456'));
  assert.deepEqual(parts.map((p) => (p.number ? 'N' : p.text)), ['أبو أحمد ', 'N']);
  assert.equal(parts.map((p) => p.number || p.text).join(''), C.contactText('أبو أحمد 0555123456'));
  // the spaced numbers of ruling 739 are still found, once each
  assert.deepEqual(nums('055 123 4567'), ['tel:0551234567']);
  // the general segmenting (used for nothing but the contact field here, and by any other text) finds no single group
  assert.equal(C.phoneSegments('0555123456').some((p) => p.number), false);
  // a copy of a single group is its plain digits
  assert.equal(C.plainForCopy(C.contactText('0555123456')), '0555123456');
  assert.equal(C.plainForCopy(C.contactText('+٩٦٦٥٥٥١٢٣٤٥٦')), '+966555123456');
});

// Ruling 770: the hint goes by case, and «linked» comes from the function that makes the link, so a single unbroken group (ruling 766) counts and no second rule can drift.
test('message hint: by case, decided by contactSegments', () => {
  const line = (c) => C.supportLine(c);
  for (const c of ['055 123 4567', '+966 55 123 4567', 'أبو أحمد 055-123-4567', '0555123456', '+966555123456']) assert.equal(C.messageHint(line(c)), C.HINT_CALL, c);
  for (const c of ['مكتب الدعم', '', '   ', '055123', '1234567890123456']) assert.equal(C.messageHint(line(c)), C.HINT_PLAIN, c);
  assert.equal(C.messageHint(C.supportLine(undefined)), C.HINT_PLAIN);
  assert.equal(C.messageHint('رسالة بلا دعم'), C.HINT_PLAIN);
  assert.equal(C.HINT_CALL, 'اضغط على الرسالة لإخفائها، أو على الرقم للاتصال.');
  assert.equal(C.HINT_PLAIN, 'اضغط على الرسالة لإخفائها.');
  // a number in the message text itself is no linked contact
  assert.equal(C.messageHint('الرمز 0555123456'), C.HINT_PLAIN);
});

// The guards of a second tap read the phone's clock: a step back (or forward) must neither silence a press for minutes nor let a double tap act.
function clockAt(t0) { const c = { t: t0, now: () => c.t }; return c; }
test('insideGap: only 0 <= elapsed < gap is inside', () => {
  assert.equal(C.insideGap(0, 700), true);
  assert.equal(C.insideGap(699, 700), true);
  assert.equal(C.insideGap(700, 700), false);
  assert.equal(C.insideGap(-1, 700), false);
  assert.equal(C.insideGap(-3600000, 700), false);
});

test('the banner guard (the time card button): ignores a double tap, never goes silent when the clock steps', () => {
  assert.equal(C.TIME_CARD_TAP_GAP_MS, 700);
  assert.ok(C.TIME_CARD_TAP_GAP_MS < C.TWO_TAP_MIN_GAP_MS, 'a trip to a card needs less than a sentence to read');
  const k = clockAt(1_000_000);
  const g = C.tapGuard(C.TIME_CARD_TAP_GAP_MS, false, k.now);
  assert.equal(g.tooSoon(), false, 'before any tap');
  g.mark();
  k.t += 100;
  assert.equal(g.tooSoon(), true, 'the second tap of a double tap');
  k.t += C.TIME_CARD_TAP_GAP_MS;
  assert.equal(g.tooSoon(), false, 'a deliberate press later');
  g.mark();
  k.t -= 5 * 60 * 1000;   // the phone's clock steps back five minutes
  assert.equal(g.tooSoon(), false, 'a step back does not silence the button');
  g.mark();
  k.t += 60 * 60 * 1000;  // and forward an hour
  assert.equal(g.tooSoon(), false, 'a step forward ends the gap');
});

for (const [name, what] of [['a two-tap button', 'the second tap'], ['the city list', 'the second tap on a city']]) {
  test(`${name}: ${what} is ignored inside the gap, and a clock step never lets a double tap act`, () => {
    const k = clockAt(5_000_000);
    const g = C.tapGuard(C.TWO_TAP_MIN_GAP_MS, true, k.now);   // as app.js builds it
    g.mark();
    k.t += 200;
    assert.equal(g.tooSoon(), true, 'a double tap is ignored');
    k.t += C.TWO_TAP_MIN_GAP_MS;
    assert.equal(g.tooSoon(), false, 'a second tap after the gap acts');
    g.mark();
    k.t -= 60 * 60 * 1000;   // a step back right after the first tap: the elapsed time is unknown
    assert.equal(g.tooSoon(), true, 'the second tap does not act at once (the button disarms by its own timer within TWO_TAP_MS)');
    g.mark();                // armed again: a new stamp on the new clock
    k.t += C.TWO_TAP_MIN_GAP_MS + 1;
    assert.equal(g.tooSoon(), false, 'and a second tap after the gap on the stepped clock acts');
  });
}

test('app.js builds its guards from the shared helper and keeps no raw clock subtraction', () => {
  const app = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'app.js'), 'utf8');
  assert.equal((app.match(/C\.tapGuard\(C\.TWO_TAP_MIN_GAP_MS, true\)/g) || []).length, 2, 'the two-tap handler and the city arm');
  assert.equal((app.match(/C\.tapGuard\(C\.TIME_CARD_TAP_GAP_MS, false\)/g) || []).length, 3, 'the time card, the moved controls tab and the moved counter card');
  assert.equal((app.match(/C\.tapGuard\(C\.NAV_TAP_GAP_MS, false\)/g) || []).length, 1, 'one builder, called once per previous/next button');
  assert.equal(/Date\.now\(\) - \w+ </.test(app), false, 'no guard compares Date.now() - stamp by itself');
});

// G48 (rulings 458, 466, 858 point 8): the phone's half of the one day-count rule; the wall's half (common::dayCountText) reads the same rows, so neither side can change the text alone.
test('dayCountText answers every row of remote/protocol/vectors.json dayCount', () => {
  const rows = VECTORS.dayCount.vectors;
  assert.ok(rows.length >= 21, 'the rows must be there');
  for (const r of rows) assert.equal(C.dayCountText(r.n), r.text, r.name);
  // a count the wall never sends is still a sentence, not «بعد NaN»
  for (const bad of [NaN, undefined, null, Infinity, 'x']) assert.equal(C.dayCountText(bad), 'اليوم', String(bad));
});

// Row 74: the page keeps its own two tables of prayer names; the words are written out here, never read from a shared table. The night is «منتصف الليل» in full.
const pageTable = (name) => {
  const app = readFileSync(join(here, '..', '..', '..', 'remote', 'web', 'app.js'), 'utf8');
  const found = [...app.matchAll(new RegExp(`var ${name} = (\\{[^}]*\\});`, 'g'))];
  assert.equal(found.length, 1, name);
  return new Function(`return ${found[0][1]};`)();
};
test('prayer names: the page says these words', () => {
  assert.deepEqual(pageTable('PRAYER_AR'), { fajr: 'الفجر', sunrise: 'الشروق', dhuhr: 'الظهر', asr: 'العصر', maghrib: 'المغرب', isha: 'العشاء', midnight: 'منتصف الليل' });
  assert.deepEqual(pageTable('TRACKER_PRAYER_AR'), { fajr: 'الفجر', dhuhr: 'الظهر', jumuah: 'الجمعة', asr: 'العصر', maghrib: 'المغرب', isha: 'العشاء' });
});
test('prayer names: the page\'s two tables equal remote/protocol/vectors.json prayerNames', () => {
  const rows = VECTORS.prayerNames.vectors;
  assert.equal(rows.length, 8);
  const but = (...keys) => Object.fromEntries(rows.filter((r) => !keys.includes(r.name)).map((r) => [r.name, r.text]));
  assert.deepEqual(pageTable('PRAYER_AR'), but('jumuah'));
  assert.deepEqual(pageTable('TRACKER_PRAYER_AR'), but('sunrise', 'midnight'));
});

// C-6: the wall ignores a proposal under 2 minutes, so from 60 s on «matches» would not be true.
test('time proposal ignored: «matches» only under a minute', () => {
  for (const ms of [0, 59999, -59999]) assert.equal(C.timeIgnoredText(ms), 'وقت الشاشة مطابق لهذا الجوال');
  for (const ms of [60000, -60000, 100000, 119999]) assert.equal(C.timeIgnoredText(ms), 'بين الشاشة وهذا الجوال فرق أقل من دقيقتين، ولا حاجة إلى ضبط الوقت.');
});

// P-2: a PC with a new address leaves the old page retrying for ever; after 3 failed retries it says to scan again.
test('the lost-connection banner gains its second sentence, the first one unchanged', () => {
  assert.equal(C.CONN_LOST_LONG, C.CONN_LOST + ' وإن طال الانقطاع فافتح «إقران الجوال» على الشاشة وامسح الصورة المربعة من جديد.');
});

test('eventKindLabel: the kind is left out where the title says it', () => {
  assert.equal(C.eventKindLabel('ولادة', 'ولادة السيدة فاطمة الزهراء'), '');
  assert.equal(C.eventKindLabel('ولادة', 'مولد الإمام المهدي'), '');
  assert.equal(C.eventKindLabel('شهادة', 'شهادة الإمام الكاظم'), '');
  assert.equal(C.eventKindLabel('مناسبة', 'عيد الغدير'), 'مناسبة');
  assert.equal(C.eventKindLabel('عيد', undefined), 'عيد');
});
