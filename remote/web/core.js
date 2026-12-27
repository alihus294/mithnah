/* Mithnah phone page - pure logic (no DOM, no network). Loaded as a classic script
 * (global MithnahCore) and by node:test (module.exports). ES2015 only, no ?. or ??
 * so that older phone browsers work. See remote/protocol/README.md for every rule cited. */
(function (root) {
  'use strict';

  var AR_DIGITS = ['٠', '١', '٢', '٣', '٤', '٥', '٦', '٧', '٨', '٩'];

  /** Western digits to Arabic-Indic. Accepts number or string. */
  function toArabicDigits(v) {
    return String(v).replace(/[0-9]/g, function (d) { return AR_DIGITS[d.charCodeAt(0) - 48]; });
  }

  /** Arabic-Indic and Persian digits to ASCII; everything else untouched. */
  function toAsciiDigits(s) {
    return String(s)
      .replace(/[٠-٩]/g, function (d) { return String(d.charCodeAt(0) - 0x0660); })
      .replace(/[۰-۹]/g, function (d) { return String(d.charCodeAt(0) - 0x06F0); });
  }

  /** The pair code as the operator typed it: ASCII digits only (README 4.1 row 76). */
  function cleanCode(s) {
    return toAsciiDigits(s).replace(/[^0-9]/g, '');
  }

  // Code points that WallText refuses although a user cannot see them (README 2.1).
  // The server stays the judge for everything else; we only strip what pasting adds.
  var INVISIBLE = new RegExp(
    '[\\u0000-\\u001F\\u007F-\\u009F' +        // C0, DEL, C1
    '\\u00AD\\u061C\\u0600-\\u0605\\u06DD' +    // soft hyphen, ALM, number signs, end of ayah
    '\\u115F\\u1160\\u3164\\uFFA0\\u2800' +     // fillers that render as nothing
    '\\u200B\\u200E\\u200F\\u2028-\\u202E' +    // ZWSP, LRM, RLM, separators, embeddings
    '\\u2060-\\u2064\\u2066-\\u2069\\u206A-\\u206F' +
    '\\uFEFF\\uFFF9-\\uFFFB' +
    '\\uD800-\\uDFFF]|[\\u{E0000}-\\u{E007F}]', 'gu');
  // Note: U+D800-U+DFFF inside a "u" regexp only matches lone surrogates, so valid
  // pairs (emoji) are kept and the server decides about them.

  function sanitizeWallText(s) {
    return String(s).replace(/[\r\n\t]+/g, ' ').replace(INVISIBLE, '').replace(/^\s+|\s+$/g, '');
  }

  /** Length in Unicode code points, as JSON Schema maxLength counts. */
  function codePointLength(s) {
    var n = 0;
    for (var i = 0; i < s.length; i++) {
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.length) {
        var d = s.charCodeAt(i + 1);
        if (d >= 0xDC00 && d <= 0xDFFF) i++;
      }
      n++;
    }
    return n;
  }

  /** Cut to at most max code points (never splits a surrogate pair). */
  function clipCodePoints(s, max) {
    var n = 0;
    for (var i = 0; i < s.length; i++) {
      if (n === max) return s.slice(0, i);
      var c = s.charCodeAt(i);
      if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.length) {
        var d = s.charCodeAt(i + 1);
        if (d >= 0xDC00 && d <= 0xDFFF) i++;
      }
      n++;
    }
    return s;
  }

  /**
   * Length in UTF-16 code units: how the wall's config counts the announcement (core/config kMaxAnnouncement, QString::size) and what
   * JavaScript's String.length is. The schema's maxLength counts code points, which is the weaker bound for text with emoji (ruling 442, X1).
   */
  function utf16Length(s) { return String(s).length; }

  /** Cut to at most max UTF-16 units; a surrogate pair is kept whole or dropped, as core/config's truncated() does. */
  function clipUtf16(s, max) {
    s = String(s);
    if (s.length <= max) return s;
    var out = s.slice(0, max);
    var last = out.charCodeAt(out.length - 1);
    if (last >= 0xD800 && last <= 0xDBFF) out = out.slice(0, -1);
    return out;
  }

  /** The announcement bound of the wall, in UTF-16 units (core/config kMaxAnnouncement). */
  var ANNOUNCEMENT_MAX_UNITS = 240;

  /**
   * UX-C11 (ruling 414 Q4b, 442): the error codes whose messageAr says to call support (remote/protocol/vectors.json `supportContact`; the C++ test
   * proves the list against the server's messages). Today only `internal`.
   */
  var SUPPORT_CODES = ['internal'];
  function pointsToSupport(code) { return SUPPORT_CODES.indexOf(code) >= 0; }

  /**
   * UX-C12 (ruling 539; UX-D2's rule, ruling 371): an error stays long enough to read, or until it is tapped. The numbers are the wall's
   * (app/shell/error_presenter.h) and are held equal by remote/protocol/vectors.json `errorToast`: base + per word, between a floor and a ceiling.
   */
  var ERROR_READ = { baseMs: 6000, perWordMs: 800, minMs: 15000, maxMs: 60000 };
  function wordCount(text) {
    var t = String(text).replace(/\s+/g, ' ').replace(/^ | $/g, '');
    return t ? t.split(' ').length : 0;
  }
  function errorReadingMs(text) {
    return Math.max(ERROR_READ.minMs, Math.min(ERROR_READ.maxMs, ERROR_READ.baseMs + ERROR_READ.perWordMs * wordCount(text)));
  }

  /** Line 1 of "nobody is written": the card's sentence (CARD-AR.md) in the phone page's word for the wall's PC, «جهاز الشاشة» (glossary G30: on a phone «الجهاز» can be taken for the phone itself) (ruling 559). */
  var SUPPORT_NONE_LINE = 'اتصل بمن ثبّت جهاز الشاشة.';
  /** Line 2, shown muted: why, and how to write one (G04's «الدعم»). */
  var SUPPORT_NONE_DETAIL = 'لم يُكتب رقم أو اسم للدعم بعد. اكتبه من إعدادات الشاشة ثم «النسخ والدعم»';

  /**
   * The telephone-number rule, shared with the wall (rulings 629, 630, 653; the cases are tests/data/phone_number_vectors.json, read by the wall's C++ test and by this page's
   * unit test). Digits are bidi class AN: in right-to-left text the groups of `055 123 4567` are drawn `4567 123 055`. A TELEPHONE NUMBER is therefore wrapped in U+202D .. U+202C
   * so its groups stand left to right, and nothing else is touched (a text without one comes back byte for byte; there is no outer isolate, the paragraph stays right to left,
   * so a name comes first at the right and the number whole after it). A number: an optional leading +, then two or more groups of digits (ASCII, Arabic-Indic or Persian; a group
   * may be in brackets and may hold a single . or / between digits) joined by ONE space or ONE hyphen each, 7 to 15 digits in all; a leading + alone is enough for one group.
   * It is NOT one when every group has one or two digits (a list), when it is three groups shaped like a date (4+1..2+1..2 or 1..2+1..2+4 digits), when every group is a year
   * (four digits, 1300-1500 or 1900-2100), or when it is joined to more digits by : or a comma before or after (a time, a list). «100 200 300» and «12 345 678» cannot be told
   * apart from a number and are kept as one. This is a port of keepPhoneNumbers (app/text/arabic_digits.cpp); a difference is a bug on one side.
   */
  function isAnyDigit(u) { return (u >= 48 && u <= 57) || (u >= 0x0660 && u <= 0x0669) || (u >= 0x06F0 && u <= 0x06F9); }
  function digitValue(u) { return u <= 57 ? u - 48 : (u <= 0x0669 ? u - 0x0660 : u - 0x06F0); }
  function joinsDigits(u) { return u === 58 || u === 44 || u === 0x066B || u === 0x066C; }   // : , and the Arabic decimal and thousands separators
  function digitsRunEnd(s, at, g) {
    var n = s.length, k = at;
    for (;;) {
      var runStart = k;
      while (k < n && isAnyDigit(s.charCodeAt(k))) {
        g.value = g.value * 10 + digitValue(s.charCodeAt(k));
        if (g.digits >= 6) g.value = 0;   // only four-digit values are used
        g.digits++;
        k++;
      }
      if (k === runStart) return -1;
      if (k + 1 < n && (s.charAt(k) === '.' || s.charAt(k) === '/') && isAnyDigit(s.charCodeAt(k + 1))) { g.value = 0; k++; continue; }
      return k;
    }
  }
  function digitGroupAt(s, at) {
    var n = s.length;
    var bracket = at < n && s.charAt(at) === '(';
    var g = { digits: 0, value: 0 };
    var k = digitsRunEnd(s, bracket ? at + 1 : at, g);
    if (k < 0) return null;
    if (bracket) {
      if (k >= n || s.charAt(k) !== ')') return null;
      k++;
    }
    return { end: k, digits: g.digits, value: g.digits === 4 ? g.value : 0 };
  }
  function isYear(g) { return g.digits === 4 && ((g.value >= 1300 && g.value <= 1500) || (g.value >= 1900 && g.value <= 2100)); }
  function looksLikeAPhoneNumber(groups, plus) {
    var digits = 0, i;
    for (i = 0; i < groups.length; i++) digits += groups[i].digits;
    if (digits < 7 || digits > 15) return false;
    if (plus) return true;
    if (groups.length < 2) return false;
    var anyLong = false, allYears = true;
    for (i = 0; i < groups.length; i++) {
      anyLong = anyLong || groups[i].digits > 2;
      allYears = allYears && isYear(groups[i]);
    }
    if (!anyLong || allYears) return false;
    if (groups.length === 3) {
      var a = groups[0].digits, b = groups[1].digits, c = groups[2].digits;
      if ((a === 4 && b <= 2 && c <= 2) || (a <= 2 && b <= 2 && c === 4)) return false;
    }
    return true;
  }
  function keepPhoneNumbers(text) {
    var s = String(text), n = s.length, out = '', copied = 0, i = 0;
    while (i < n) {
      var ch = s.charAt(i);
      if (!isAnyDigit(s.charCodeAt(i)) && ch !== '+' && ch !== '(') { i++; continue; }
      var j = i, plus = ch === '+';
      if (plus) j++;
      var groups = [];
      var g = digitGroupAt(s, j);
      if (!g) { i++; continue; }
      groups.push(g);
      j = g.end;
      while (j + 1 < n && (s.charAt(j) === ' ' || s.charAt(j) === '-') && (g = digitGroupAt(s, j + 1))) {
        groups.push(g);
        j = g.end;
      }
      var joinedBefore = (i > 0 && isAnyDigit(s.charCodeAt(i - 1))) || (i > 1 && joinsDigits(s.charCodeAt(i - 1)) && isAnyDigit(s.charCodeAt(i - 2)));
      var joinedAfter = j + 1 < n && joinsDigits(s.charCodeAt(j)) && isAnyDigit(s.charCodeAt(j + 1));
      if (!joinedBefore && !joinedAfter && looksLikeAPhoneNumber(groups, plus)) {
        out += s.substring(copied, i) + '\u202D' + s.substring(i, j) + '\u202C';
        copied = j;
      }
      i = j;
    }
    if (copied === 0) return s;
    return out + s.substring(copied);
  }
  /**
   * The support contact the operator typed, ready to draw in a right-to-left paragraph (the wall's contactText, ruling 630): typed bidi controls dropped, trimmed, ASCII digits
   * Eastern Arabic (Persian digits typed as such are kept), then keepPhoneNumbers. Empty or blank gives ''.
   */
  function supportContactText(contact) {
    var s = String(contact).replace(/[\u202A-\u202E\u2066-\u2069]/g, '').replace(/^\s+|\s+$/g, '');
    return s ? keepPhoneNumbers(toArabicDigits(s)) : '';
  }

  /**
   * Ruling 739: where the telephone rule found a number (the run wrapped in U+202D .. U+202C by keepPhoneNumbers), that number and nothing else is a tel: link with plain digits,
   * a leading + kept. Splits a drawn text into parts in order: {text} or {number, tel}. The drawn text of a number part is unchanged (controls included); a name beside it stays
   * a text part; a text with no number is one text part. (A single unbroken group without a +, «0555123456», is not found by the rule and so has no link.)
   */
  function phoneSegments(text) {
    var out = [];
    var re = /\u202D([^\u202C]*)\u202C/g;
    var last = 0, m;
    var s = String(text);
    while ((m = re.exec(s))) {
      if (m.index > last) out.push({ text: s.slice(last, m.index) });
      out.push({ number: m[0], tel: 'tel:' + plainNumber(m[1]) });
      last = m.index + m[0].length;
    }
    if (last < s.length) out.push({ text: s.slice(last) });
    return out;
  }
  /**
   * Ruling 766: in the CONTACT field only, a single unbroken group of 7 to 15 digits (any script), with or without a leading +, standing alone between spaces, an Arabic or Latin comma, a
   * colon, brackets or the ends, is a telephone number too, for the link and the copy. A rule of the link only: the drawing rule (rulings 629, 653) cannot reorder one group, so it is
   * untouched and so is the shared number file; nothing outside the contact field uses this (a run of digits in an announcement is as likely a year or a sum as a number).
   * Same parts as phoneSegments; the number part is the group as drawn.
   */
  function contactSegments(text) {
    var out = [];
    var parts = phoneSegments(text);
    var re = /(^|[\s\u060C,\u061B;:()])(\+?[0-9\u0660-\u0669\u06F0-\u06F9]{7,15})(?=$|[\s\u060C,\u061B;:()])/g;
    for (var i = 0; i < parts.length; i++) {
      if (parts[i].number) { out.push(parts[i]); continue; }
      var s = parts[i].text, last = 0, m;
      re.lastIndex = 0;
      while ((m = re.exec(s))) {
        var start = m.index + m[1].length;
        if (start > last) out.push({ text: s.slice(last, start) });
        out.push({ number: m[2], tel: 'tel:' + plainNumber(m[2]) });
        last = start + m[2].length;
      }
      if (last < s.length) out.push({ text: s.slice(last) });
    }
    return out;
  }
  /**
   * Ruling 770: the hint under an error message goes by case, and «linked» comes from the function that makes the link (contactSegments, so ruling 766's single group counts, and no second
   * rule can drift): a contact line with a linked number says the number calls; a contact that is only a name, or none written, gets the plain hint.
   */
  var HINT_PLAIN = 'اضغط على الرسالة لإخفائها.';
  var HINT_CALL = 'اضغط على الرسالة لإخفائها، أو على الرقم للاتصال.';
  function messageHint(text) {
    var lines = String(text).split('\n');
    for (var i = 0; i < lines.length; i++) {
      if (isContactLine(lines[i]) && contactSegments(lines[i]).some(function (p) { return !!p.number; })) return HINT_CALL;
    }
    return HINT_PLAIN;
  }
  /** The digits of a drawn number, ASCII, with no separator and no direction mark; a leading + is kept. */
  function plainNumber(drawn) {
    var t = String(drawn).replace(/[\u202A-\u202E\u2066-\u2069\s]/g, '');
    return (t.charAt(0) === '+' ? '+' : '') + toAsciiDigits(t).replace(/[^0-9]/g, '');
  }
  /**
   * What a copy of drawn support text puts on the clipboard (ruling 739): every number the rule wrapped becomes its plain digits (no separator, a leading + kept), no direction mark
   * is left anywhere, and the digits of what remains (a partial selection of a number) are ASCII. A name beside a number is copied as it is.
   */
  function plainForCopy(text) {
    var s = String(text).replace(/\u202D([^\u202C]*)\u202C/g, function (all, inner) { return plainNumber(inner); });
    return toAsciiDigits(s.replace(/[\u202A-\u202E\u2066-\u2069]/g, ''));
  }

  /** A line of the support block of a message: the contact line, or the none-case lines. A tap on one keeps the toast up (ruling 596), so the number can be selected. */
  var SUPPORT_CONTACT_PREFIX = 'للمساعدة اتصل بالدعم: ';
  /** Only the line that carries the wall's contact (a number or a name to copy), not the «none» lines (F8b). */
  function isContactLine(line) { return String(line).indexOf(SUPPORT_CONTACT_PREFIX) === 0; }
  function isSupportLine(line) {
    return line === SUPPORT_NONE_LINE || line === SUPPORT_NONE_DETAIL || String(line).indexOf(SUPPORT_CONTACT_PREFIX) === 0;
  }

  /**
   * What follows a message that says to call support, from `dashboard.supportContact` (ruling 559; lines are separated by "\n"):
   *   a contact written: the wall's D3 wording with the contact as contactText gives it (Eastern Arabic digits, a telephone number kept in typed order, no isolate);
   *   none written (the empty string): «اتصل بمن ثبّت جهاز الشاشة.» and, muted, the detail line;
   *   not known (no dashboard yet, so before pairing is done: ruling 558, P2): only the first line, which is true whoever is registered and never
   *   promises a contact the page cannot show.
   */
  function supportLine(contact) {
    if (typeof contact !== 'string') return SUPPORT_NONE_LINE;
    var c = supportContactText(contact);
    if (!c) return SUPPORT_NONE_LINE + '\n' + SUPPORT_NONE_DETAIL;
    return SUPPORT_CONTACT_PREFIX + c;
  }

  /**
   * What the home tab shows when the wall sends `prayer.status: "unavailable"` with `clockWarning: "clock_behind"` (rulings 624, 681, 683): the wall does not know the time
   * (Unset), or it is in Doubt where the times cannot be computed (a far-north place sends the same pair; there is no flag of its own). The page then keeps no prayer time,
   * says one sentence that is true for both, hides the Hijri date and disables the Hijri correction (a day computed from a wrong date is the same error as a prayer
   * time computed from it). The wall sends today's events and the upcoming ones empty. An `unavailable` without that warning (no prayer data) keeps its older sentence, which
   * sends to the location. remote/protocol/vectors.json `prayerUnavailable` pins the rows, all three effects together.
   * KNOWN OVERLAP (ruling 695, accepted for 1.0.3): a far-north mosque in Doubt sends the same pair, so its Hijri date, which may be right, is hidden and its correction disabled too;
   * the page cannot tell the two apart and infers nothing from an empty `upcoming`. The shared vector has the row with its expected result.
   * From 1.0.4 the wall says why in `prayer.reason` (ruling 854 D7): only `clock_unset` has the three effects; `not_here` and `no_data` keep the older sentence and hide nothing,
   * so the overlap ends on a 1.0.4 wall. Without the field (1.0.3 and older) the pair decides, as above.
   */
  var PRAYER_UNAVAILABLE = 'أوقات الصلاة غير متاحة الآن. تأكّد من الموقع في الإعدادات.';
  /** The line under the Hijri correction while the pair clock_behind + unavailable stands (ruling 740): true for an unset or doubtful wall and for a far-north mosque alike, since the page cannot tell them apart (ruling 695). The form of PRAYER_UNSET. */
  var HIJRI_UNSET_HELP = 'التصحيح غير متاح الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.';
  var PRAYER_UNSET = 'أوقات الصلاة غير متاحة الآن. إن كان وقت الشاشة غير صحيح فاضبطه أولاً.';
  /**
   * While `clockWarning` stands, whatever its value (`clock_behind`, or `tz_mismatch`), the wall's time cannot be trusted although the server goes on sending `next` (rulings 696, 709): the
   * page keeps the next prayer's name and time, shows «الوقت غير مؤكد» in place of the countdown (nothing ticks) and highlights no prayer, as the wall does (app/wall/wall_model.cpp).
   * Under a zone warning the instants are right only on a wall whose time a phone set; on a plain wall they are off by the zone's difference, which is the reason for the warning. The
   * banners differ: `clock_behind` says CLOCK_DOUBT_BANNER (rulings 697, 801: it names the card «ضبط الوقت», which a tap on the banner brings into view; the tap proposes nothing), `tz_mismatch` keeps its zone sentence. remote/protocol/vectors.json `clockDoubt` pins the rows.
   * From 1.0.4 the wall sends `countdown` (item 70; rulings 695, 854 D7), its own countsDown(): the page counts down and highlights exactly when it is true (so a phone's
   * time under a zone warning counts down, as the wall does), and falls back on clockWarning only when the field is absent (a wall of 1.0.3 or older). The banners stay on clockWarning.
   */
  var TIME_UNCERTAIN = 'الوقت غير مؤكد';
  var CLOCK_DOUBT_BANNER = 'وقت الشاشة غير مؤكد. اضغط هنا لفتح «ضبط الوقت».';
  /** How long a two-tap button stays armed after its first tap (ruling 711): one number for every two-tap button of the page. 4 s was too short for an elderly reader; a tap elsewhere disarms it. */
  var TWO_TAP_MS = 10000;
  /** The shortest gap between the first tap and the second (ruling 737, the same idea as the wall's guard: an answer counts only for what was read): a second tap sooner than this is ignored and the button stays armed. One number for every two-tap button. */
  var TWO_TAP_MIN_GAP_MS = 1000;
  /** The gap after the banner's tap (ruling 801) in which a press of the time card's button is taken for the second half of a double tap and proposes nothing. Shorter than TWO_TAP_MIN_GAP_MS on purpose: here the first tap is only a trip to the card, nothing to read before acting, so a deliberate press soon after must work; the gap only has to outlast one double tap. */
  var TIME_CARD_TAP_GAP_MS = 700;
  /** P-1: previous and next act on the wall at once, so a double tap turned two pages or skipped a rakah. The gap after a tap that was sent, per button; long enough for a double tap, short enough for steady paging. */
  var NAV_TAP_GAP_MS = 450;
  /** Is a press `elapsedMs` after its first tap inside the gap? True only for 0 <= elapsed < gap: a negative elapsed (the phone's clock stepped back) is outside it, so a guard never goes silent until the clock catches up. */
  function insideGap(elapsedMs, gapMs) { return elapsedMs >= 0 && elapsedMs < gapMs; }
  /**
   * The guard of a second tap, on the phone's clock (`now`, Date.now when not given). mark() stamps the first tap; tooSoon() says whether a press now is to be ignored.
   * When the clock has stepped back since the stamp, the elapsed time is unknown: `ignoreWhenClockStepped` decides. A two-tap button that asks for a second tap AFTER the gap passes true
   * (a step must never turn a double tap into the act; the button disarms by its own timer within TWO_TAP_MS, so nothing stays silent); a guard that only ignores a double tap passes false.
   */
  function tapGuard(gapMs, ignoreWhenClockStepped, now) {
    var stamp = null;
    var clock = now || function () { return Date.now(); };
    return {
      mark: function () { stamp = clock(); },
      tooSoon: function () {
        if (stamp === null) return false;
        var elapsed = clock() - stamp;
        return elapsed < 0 ? !!ignoreWhenClockStepped : insideGap(elapsed, gapMs);
      }
    };
  }
  function timeUncertain(dashboard) {
    if (!dashboard) return false;
    if (typeof dashboard.countdown === 'boolean') return !dashboard.countdown;   // 1.0.4: the wall's own countsDown()
    return dashboard.clockWarning === 'clock_behind' || dashboard.clockWarning === 'tz_mismatch';
  }
  /** Is the unavailable state the wall's unknown time? 1.0.4 says so in `prayer.reason`; an older wall only by the pair (the overlap of ruling 695). */
  function unsetCause(prayer, clockWarning) {
    if (!prayer || prayer.status !== 'unavailable') return false;
    if (typeof prayer.reason === 'string') return prayer.reason === 'clock_unset';
    return clockWarning === 'clock_behind';
  }
  function clockUnknown(dashboard) { return !!dashboard && unsetCause(dashboard.prayer, dashboard.clockWarning); }
  /** '' while there are times; else the sentence for the cause (`not_here` and `no_data` keep the older sentence). */
  function prayerNotice(prayer, clockWarning) {
    if (!prayer || prayer.status !== 'unavailable') return '';
    return unsetCause(prayer, clockWarning) ? PRAYER_UNSET : PRAYER_UNAVAILABLE;
  }

  /**
   * A point the wall can keep: (0, 0) is never a mosque (core/config validLatLng), so the schema refuses a phone that proposes it
   * (ruling 442, X2). Range checks stay with the caller.
   */
  function isProposablePoint(lat, lng) { return !(lat === 0 && lng === 0); }

  /**
   * The line that says when an occasion comes (G48; rulings 458, 466): the same text as the wall's common::dayCountText, and the rows of remote/protocol/vectors.json `dayCount` pin both.
   * n at most 0 gives «اليوم», 1 «غداً», 2 «بعد يومين»; above 2 take r = n mod 100 when n is 100 or more, else r = n: r of 0 to 2 gives «يوم», 3 to 10 «أيام», 11 to 99 «يوماً».
   * The number is in Eastern Arabic digits. The page never joins «يوم» to a number itself.
   */
  function dayCountText(n) {
    n = Math.floor(Number(n));
    if (!isFinite(n) || n <= 0) return 'اليوم';
    if (n === 1) return 'غداً';
    if (n === 2) return 'بعد يومين';
    var r = n >= 100 ? n % 100 : n;
    var unit = r <= 2 ? 'يوم' : (r <= 10 ? 'أيام' : 'يوماً');
    return 'بعد ' + toArabicDigits(n) + ' ' + unit;
  }

  /** Letter or number present (the schema needs at least one; server decides the rest). */
  function hasLetterOrDigit(s) {
    return /[A-Za-z0-9ء-يٮ-ە٠-٩۰-۹]/.test(s);
  }

  /** Default device name for fragment pairing: valid WallText, 1-40 code points. */
  function defaultDeviceName(rand) {
    var r = typeof rand === 'number' ? rand : Math.random();
    return 'جوال ' + toArabicDigits(100 + Math.floor(r * 900));
  }

  /** The shape of the name the page used to invent: «هاتف ٤٢٧» (before 1.0.4) or «جوال ٤٢٧» (the shape defaultDeviceName gives). Both count as not typed (ruling 858 point 7, Q6). */
  function isGeneratedDeviceName(n) { return /^(?:هاتف|جوال) [٠-٩]{3}$/.test(String(n)); }
  /**
   * The name field's starting value (ruling 738): a name a PERSON typed on this phone before, else empty. A stored name of the generated shape does not count as typed, so a phone
   * paired before this rule, which stored the invented name, starts empty too; every other stored name was typed (the page never made another). A person who typed exactly that shape
   * himself is asked again, once: the cost is accepted. A name is how the operator tells one phone from another when he must remove one.
   */
  function typedDeviceName(stored) {
    var n = typeof stored === 'string' ? stored : '';
    return n && !isGeneratedDeviceName(n) && hasLetterOrDigit(n) ? n : '';
  }
  /** What the page says when the name is empty (ruling 738); it quotes the label of the pairing button as it stands on the page, and a test ties the two. */
  var PAIR_BUTTON_LABEL = 'إقران';
  /** Ruling 741: what the pairing screen says when the wall no longer knows this phone; the button it names is the one beside it, quoted by its label (tied to index.html by a test). */
  var PAIR_UNKNOWN_PHONE = 'لم تعد الشاشة تعرف هذا الجوال. اضغط «' + PAIR_BUTTON_LABEL + '» لإقرانه من جديد.';
  /** Ruling 742: the connection banners name the commonest cause first. A lost connection: is the screen working and on the same Wi-Fi; a full screen (4503, «wait»): nothing is wrong with the Wi-Fi, so none is advised. */
  var CONN_LOST = 'انقطع الاتصال بالشاشة. تأكّد أن الشاشة تعمل وأنك على نفس الواي فاي، وستُعاد المحاولة تلقائياً.';
  /** C-6: the wall ignores a proposal under 2 minutes from its own time (`ignored`); only under 1 minute is that a match. */
  function timeIgnoredText(offsetMs) {
    return Math.abs(offsetMs) < 60000 ? 'وقت الشاشة مطابق لهذا الجوال' : 'بين الشاشة وهذا الجوال فرق أقل من دقيقتين، ولا حاجة إلى ضبط الوقت.';
  }
  var CONN_BUSY = 'الشاشة مشغولة. سيعود الاتصال وحده بعد قليل.';
  /** P-2: a PC whose address changed leaves this page retrying the old one for ever; after 3 failed retries it also says how to get back. */
  var CONN_LOST_LONG = CONN_LOST + ' وإن طال الانقطاع فافتح «إقران الجوال» على الشاشة وامسح الصورة المربعة من جديد.';
  var PAIR_NAME_REQUIRED = 'اكتب اسمك أو اسم الجوال، ثم اضغط «' + PAIR_BUTTON_LABEL + '».';

  // ---- strict JSON (README 2.1): duplicate names and lone surrogates -> reject ----
  function StrictError(msg) { this.message = msg; }

  function strictParse(text) {
    var i = 0;
    var n = text.length;
    function fail(m) { throw new StrictError(m); }
    function ws() { while (i < n && ' \t\n\r'.indexOf(text.charAt(i)) >= 0) i++; }
    function str() {
      if (text.charAt(i) !== '"') fail('string expected');
      i++;
      var out = '';
      for (;;) {
        if (i >= n) fail('unterminated string');
        var ch = text.charAt(i);
        if (ch === '"') { i++; break; }
        if (ch === '\\') {
          var e = text.charAt(i + 1);
          i += 2;
          if (e === 'u') {
            var hex = text.substr(i, 4);
            if (!/^[0-9a-fA-F]{4}$/.test(hex)) fail('bad escape');
            out += String.fromCharCode(parseInt(hex, 16));
            i += 4;
          } else if ('"\\/'.indexOf(e) >= 0) { out += e; }
          else if (e === 'b') out += '\b';
          else if (e === 'f') out += '\f';
          else if (e === 'n') out += '\n';
          else if (e === 'r') out += '\r';
          else if (e === 't') out += '\t';
          else fail('bad escape');
        } else {
          if (ch.charCodeAt(0) < 0x20) fail('control char in string');
          out += ch; i++;
        }
      }
      // lone surrogate check on the unescaped value
      for (var k = 0; k < out.length; k++) {
        var c = out.charCodeAt(k);
        if (c >= 0xD800 && c <= 0xDBFF) {
          var d = out.charCodeAt(k + 1);
          if (!(d >= 0xDC00 && d <= 0xDFFF)) fail('lone surrogate');
          k++;
        } else if (c >= 0xDC00 && c <= 0xDFFF) fail('lone surrogate');
      }
      return out;
    }
    function value(depth) {
      if (depth > 8) fail('too deep');
      ws();
      var ch = text.charAt(i);
      if (ch === '{') {
        i++;
        var obj = {};
        var seen = Object.create(null);
        ws();
        if (text.charAt(i) === '}') { i++; return obj; }
        for (;;) {
          ws();
          var key = str();
          if (seen[key]) fail('duplicate member name');
          seen[key] = true;
          ws();
          if (text.charAt(i) !== ':') fail('colon expected');
          i++;
          var v = value(depth + 1);
          Object.defineProperty(obj, key, { value: v, enumerable: true, writable: true, configurable: true });
          ws();
          var sep = text.charAt(i++);
          if (sep === '}') return obj;
          if (sep !== ',') fail('comma expected');
        }
      }
      if (ch === '[') {
        i++;
        var arr = [];
        ws();
        if (text.charAt(i) === ']') { i++; return arr; }
        for (;;) {
          arr.push(value(depth + 1));
          ws();
          var sp = text.charAt(i++);
          if (sp === ']') return arr;
          if (sp !== ',') fail('comma expected');
        }
      }
      if (ch === '"') return str();
      var m = /^-?(0|[1-9][0-9]*)(\.[0-9]+)?([eE][+-]?[0-9]+)?/.exec(text.slice(i, i + 40));
      if (m) { i += m[0].length; return Number(m[0]); }
      if (text.substr(i, 4) === 'true') { i += 4; return true; }
      if (text.substr(i, 5) === 'false') { i += 5; return false; }
      if (text.substr(i, 4) === 'null') { i += 4; return null; }
      fail('unexpected token');
    }
    try {
      var v = value(0);
      ws();
      if (i !== n) fail('trailing data');
      return { ok: true, value: v };
    } catch (e) {
      if (e instanceof StrictError) return { ok: false, error: e.message };
      throw e;
    }
  }

  /** Envelope check for a received message; returns the message or null. */
  function checkEnvelope(m) {
    if (!m || typeof m !== 'object' || Array.isArray(m)) return null;
    if (m.v !== 1 || typeof m.type !== 'string' || typeof m.id !== 'string') return null;
    if (!m.payload || typeof m.payload !== 'object' || Array.isArray(m.payload)) return null;
    return m;
  }

  // ---- revisions (README 2) ----
  var TOPICS = ['dashboard', 'slideshow', 'tracker'];

  function RevTracker() {
    this.epoch = null;
    this.last = { dashboard: -1, slideshow: -1, tracker: -1 };
  }
  RevTracker.prototype._epoch = function (epoch) {
    if (this.epoch !== epoch) {
      this.epoch = epoch;
      this.last = { dashboard: -1, slideshow: -1, tracker: -1 };
    }
  };
  /** A state.<topic> push: apply only if rev is greater than the topic's own lastRev. */
  RevTracker.prototype.acceptPush = function (topic, epoch, rev) {
    this._epoch(epoch);
    if (rev > this.last[topic]) { this.last[topic] = rev; return true; }
    return false;
  };
  /** A snapshot at rev R: per topic, apply when R >= lastRev. Returns {topic: bool}. */
  RevTracker.prototype.acceptSnapshot = function (epoch, rev) {
    this._epoch(epoch);
    var out = {};
    for (var i = 0; i < TOPICS.length; i++) {
      var t = TOPICS[i];
      if (rev >= this.last[t]) { this.last[t] = rev; out[t] = true; } else { out[t] = false; }
    }
    return out;
  };
  RevTracker.prototype.reset = function () {
    this.epoch = null;
    this.last = { dashboard: -1, slideshow: -1, tracker: -1 };
  };

  // ---- time formatting ----
  function pad2(n) { return (n < 10 ? '0' : '') + n; }

  /** "HH:MM" (mosque zone) to Arabic digits, 12 h or 24 h. */
  function formatLocal(hhmm, clockFormat) {
    var m = /^([0-9]{2}):([0-9]{2})$/.exec(hhmm || '');
    if (!m) return '—';
    var h = parseInt(m[1], 10);
    if (clockFormat === '24') return toArabicDigits(h + ':' + m[2]); // no leading zero on the hour, as on the wall's screens
    var suffix = h < 12 ? 'ص' : 'م';
    var h12 = h % 12;
    if (h12 === 0) h12 = 12;
    return toArabicDigits(h12 + ':' + m[2]) + ' ' + suffix;
  }

  /** Remaining milliseconds to "HH:MM:SS" in Arabic digits (never negative). */
  function formatCountdown(ms) {
    var s = Math.max(0, Math.floor(ms / 1000));
    var h = Math.floor(s / 3600);
    var mm = Math.floor((s % 3600) / 60);
    var ss = s % 60;
    return toArabicDigits(pad2(h) + ':' + pad2(mm) + ':' + pad2(ss));
  }

  /** A counted hour, minute or second (ruling 865 U3): the twin of the wall's common::countedUnit; the rows of remote/protocol/vectors.json `countedUnit` pin both. */
  var UNIT_FORMS = { hour: ['ساعة', 'ساعتين', 'ساعات'], minute: ['دقيقة', 'دقيقتين', 'دقائق'], second: ['ثانية', 'ثانيتين', 'ثوانٍ'] };
  function countedUnit(unit, n) {
    var f = UNIT_FORMS[unit];
    if (n === 1) return f[0];
    if (n === 2) return f[1];
    var r = n % 100;
    return toArabicDigits(n) + ' ' + (r >= 3 && r <= 10 ? f[2] : f[0]);
  }

  /** "retry in" text for retryAfterSec. */
  function formatRetry(sec) {
    if (sec < 60) return countedUnit('second', sec);
    return countedUnit('minute', Math.ceil(sec / 60));
  }

  // ---- reconnect (README 3.3 close codes) ----
  /**
   * What the page does after the socket closed.
   * 'pair'      4401, 4403: stop, show pairing screen (never auto-reconnect)
   * 'manual'    4409: replaced/evicted, show a reconnect button only
   * 'wait'      4503: server full, retry after retryAfterSec with backoff
   * 'backoff'   anything else
   */
  function closeAction(code) {
    if (code === 4401 || code === 4403) return 'pair';
    if (code === 4409) return 'manual';
    if (code === 4503) return 'wait';
    return 'backoff';
  }

  // Rulings 301(i), 305: the close code to act on. A close frame can be lost on the way (1006, wasClean false) after the page already heard
  // why: session.closing's reason (authenticated) or the refusal (before auth). That reason then stands for the code the wall sends with it
  // (README 3.3 and 6). A code the wall sent itself is never overridden.
  var WALL_CLOSE_CODES = [1001, 1002, 1003, 1007, 1009, 4400, 4401, 4403, 4409, 4429, 4503];
  var CLOSING_REASON_CODES = { revoked: 4403, forgotten: 4403, evicted: 4409, replaced: 4409, server_shutdown: 1001 };
  var REFUSAL_CODES = {
    bad_json: 4400, bad_envelope: 4400, unsupported_version: 4400, unknown_type: 4400, invalid_payload: 4400,
    auth_required: 4401, auth_failed: 4401, pair_expired: 4401, pair_code_locked: 4401, rate_limited: 4401, busy: 4401,
    token_revoked: 4403, server_full: 4503
  };
  function ownCode(table, key) {
    return typeof key === 'string' && Object.prototype.hasOwnProperty.call(table, key) ? table[key] : null;
  }
  function effectiveClose(code, closingReason, authReplyErr) {
    if (WALL_CLOSE_CODES.indexOf(code) >= 0) return code;
    var heard = ownCode(CLOSING_REASON_CODES, closingReason);
    if (heard === null && authReplyErr) heard = ownCode(REFUSAL_CODES, authReplyErr.code);
    return heard === null ? code : heard;
  }

  /** Delay in ms before reconnect attempt n (0-based): 1,2,4,8,16,30 s capped, +-20 % jitter. */
  function backoffDelay(attempt, rand) {
    var base = Math.min(30000, 1000 * Math.pow(2, attempt));
    var r = typeof rand === 'number' ? rand : Math.random();
    return Math.round(base * (0.8 + 0.4 * r));
  }

  /** Message id: [A-Za-z0-9_-]{1,36}. */
  var idCounter = 0;
  function newId(prefix) {
    idCounter++;
    return (prefix || 'm') + idCounter.toString(36) + Math.floor(Math.random() * 1679616).toString(36);
  }

  // ---- coordinates from whatever a map app copies (ruling 192) ------------------------------------------------------------------
  // The same rules, step by step, as core/geo/coordinate_text.cpp (the wall's parser); tests/data/coordinate_text_vectors.json holds both to
  // the same answers. Offline: nothing is looked up. Result: { lat, lng } or { error: 'geo.<code>' }.

  var GEO_MAX_CHARS = 512;
  var OLC = '23456789CFGHJMPQRVWX';
  var NUM = '[-+]?\\d{1,3}(?:\\.\\d+)?';

  function geoFail(code) { return { error: 'geo.' + code }; }

  function geoNormalised(s) {
    var out = '';
    for (var i = 0; i < s.length; i++) {
      var u = s.charCodeAt(i);
      if (u >= 0x0660 && u <= 0x0669) out += String.fromCharCode(48 + u - 0x0660);
      else if (u >= 0x06F0 && u <= 0x06F9) out += String.fromCharCode(48 + u - 0x06F0);
      else if (u === 0x066B) out += '.';
      else if (u === 0x060C || u === 0x066C) out += ',';
      else if (u === 0x2212) out += '-';
      else if (u === 0x061C || u === 0x200E || u === 0x200F || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u === 0xFEFF) continue;
      else if (u === 0x00A0) out += ' ';
      else out += s.charAt(i);
    }
    return out.replace(/^\s+|\s+$/g, '');
  }

  /** Percent-decoding that never throws: a sequence that is not valid UTF-8 stays as typed (what Qt's fromPercentEncoding does). */
  function geoDecode(s) {
    return s.replace(/(?:%[0-9A-Fa-f]{2})+/g, function (run) {
      try { return decodeURIComponent(run); } catch (e) { return run; }
    });
  }

  function geoChecked(lat, lng) {
    if (!isFinite(lat) || !isFinite(lng) || lat < -90 || lat > 90 || lng < -180 || lng > 180) return geoFail('out_of_range');
    return { lat: lat, lng: lng };
  }

  var PAIR_RE = new RegExp('^\\s*(?:loc:)?\\s*(' + NUM + ')\\s*[,+ ]\\s*\\+?(' + NUM + ')(?![\\d.])', 'i');
  function geoPairIn(value) {
    var m = PAIR_RE.exec(value);
    return m ? { lat: Number(m[1]), lng: Number(m[2]) } : null;
  }

  var SHORT_HOSTS = ['.goo.gl', '.maps.app.goo.gl', '.g.co', '.bit.ly', '.tinyurl.com', '.t.co', '.maps.apple', '.apple.co', '.share.google', '.ow.ly', '.is.gd'];
  function geoIsShortLink(host, path) {
    var h = host.toLowerCase();
    if (h.indexOf('www.') === 0) h = h.substring(4);
    h = '.' + h;
    if (SHORT_HOSTS.indexOf(h) >= 0) return true;
    if ((h === '.osm.org' || h === '.openstreetmap.org') && path.indexOf('/go/') === 0) return true;
    if (h === '.waze.com' && path.indexOf('/ul/h') === 0) return true;
    return false;
  }

  function geoFromGeoUri(t) {
    var body = t.substring(4);
    var q = body.indexOf('?');
    var path = (q < 0 ? body : body.substring(0, q)).split(';')[0];
    var query = q < 0 ? '' : geoDecode(body.substring(q + 1));
    var fromQuery = null;
    var kvs = query.split('&');
    for (var i = 0; i < kvs.length; i++) {
      if (kvs[i].substring(0, 2).toLowerCase() === 'q=') fromQuery = geoPairIn(kvs[i].substring(2));
    }
    var fromPath = geoPairIn(path);
    if (fromQuery && (!fromPath || (fromPath.lat === 0 && fromPath.lng === 0))) return geoChecked(fromQuery.lat, fromQuery.lng);
    if (fromPath) return geoChecked(fromPath.lat, fromPath.lng);
    return geoFail('no_coordinates');
  }

  var PAIR_KEYS = ['q', 'query', 'll', 'sll', 'coordinate', 'daddr', 'destination', 'center', 'saddr'];
  var PIN_RE = new RegExp('!3d(' + NUM + ')!4d(' + NUM + ')');
  var NUM_ONLY_RE = new RegExp('^' + NUM + '$');
  var AT_RE = new RegExp('@(' + NUM + '),(' + NUM + ')');
  var SEG_RE = /\/(?:search|place)\/([^/]+)/;
  var OSM_RE = new RegExp('#map=\\d+(?:\\.\\d+)?/(' + NUM + ')/(' + NUM + ')');

  function geoFromLink(raw) {
    var t = raw;
    if (t.indexOf('://') < 0) t = 'link://' + t;   // only the position of the host matters
    var hostStart = t.indexOf('://') + 3;
    var hostEnd = t.length;
    var stops = ['/', '?', '#'];
    for (var s = 0; s < stops.length; s++) {
      var i0 = t.indexOf(stops[s], hostStart);
      if (i0 >= 0 && i0 < hostEnd) hostEnd = i0;
    }
    var host = t.substring(hostStart, hostEnd);
    var restDecoded = geoDecode(t.substring(hostEnd));
    var qi = restDecoded.indexOf('?');
    var hi = restDecoded.indexOf('#');
    var path = restDecoded.substring(0, qi >= 0 ? qi : (hi >= 0 ? hi : restDecoded.length));
    if (geoIsShortLink(host, path)) return geoFail('short_link');

    var m = PIN_RE.exec(restDecoded);
    if (m) return geoChecked(Number(m[1]), Number(m[2]));

    var query = qi >= 0 ? restDecoded.substring(qi + 1, hi > qi ? hi : restDecoded.length) : '';
    var mlat = '';
    var mlon = '';
    var best = null;
    var bestRank = PAIR_KEYS.length;
    var kvs = query.split('&');
    for (var i = 0; i < kvs.length; i++) {
      var eq = kvs[i].indexOf('=');
      if (eq <= 0) continue;
      var k = kvs[i].substring(0, eq).toLowerCase();
      var v = kvs[i].substring(eq + 1);
      if (k === 'mlat') mlat = v;
      if (k === 'mlon' || k === 'mlng') mlon = v;
      var rank = PAIR_KEYS.indexOf(k);
      if (rank >= 0 && rank < bestRank) {
        var p = geoPairIn(v);
        if (p) { best = p; bestRank = rank; }
      }
    }
    if (best) return geoChecked(best.lat, best.lng);
    if (NUM_ONLY_RE.test(mlat) && NUM_ONLY_RE.test(mlon)) return geoChecked(Number(mlat), Number(mlon));

    m = AT_RE.exec(path);
    if (m) return geoChecked(Number(m[1]), Number(m[2]));
    m = SEG_RE.exec(path);
    if (m) {
      var sp = geoPairIn(m[1].replace(/\+/g, ' '));
      if (sp) return geoChecked(sp.lat, sp.lng);
    }
    m = OSM_RE.exec(restDecoded);
    if (m) return geoChecked(Number(m[1]), Number(m[2]));
    return geoFail('no_coordinates');
  }

  var DMS_SRC = '(\\d{1,3})\\s*°\\s*(\\d{1,2})\\s*[\'′’]\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*(?:"|″|\'\'|”)?)?\\s*([NSEW])';
  function geoFromDms(t) {
    var re = new RegExp(DMS_SRC, 'ig');
    var lat = null;
    var lng = null;
    var count = 0;
    var m;
    while ((m = re.exec(t)) !== null) {
      count++;
      var minutes = Number(m[2]);
      var seconds = m[3] ? Number(m[3]) : 0;
      if (minutes >= 60 || seconds >= 60) return geoFail('out_of_range');
      var v = Number(m[1]) + minutes / 60 + seconds / 3600;
      var h = m[4].toUpperCase();
      if (h === 'S' || h === 'W') v = -v;
      if (h === 'N' || h === 'S') lat = v; else lng = v;
    }
    if (count === 0) return null;
    if (count !== 2 || lat === null || lng === null) return geoFail('no_coordinates');
    return geoChecked(lat, lng);
  }

  var NUMS_RE_SRC = '([-+]?\\d+(?:\\.\\d+)?)\\s*°?\\s*([NSEW](?![A-Z]))?';
  var SHAPE_RE = /^\s*[-+]?\d+(?:\.\d+)?\s*°?\s*[NSEW]?\s*[,; ]\s*[-+]?\d+(?:\.\d+)?\s*°?\s*[NSEW]?\s*$/i;
  function geoFromNumbers(t) {
    var re = new RegExp(NUMS_RE_SRC, 'ig');
    var nums = [];
    var m;
    while ((m = re.exec(t)) !== null) nums.push({ v: Number(m[1]), h: m[2] ? m[2].toUpperCase() : '' });
    if (nums.length !== 2 || !SHAPE_RE.test(t)) return geoFail('no_coordinates');
    var a = nums[0];
    var b = nums[1];
    function isLng(h) { return h === 'E' || h === 'W'; }
    function isLat(h) { return h === 'N' || h === 'S'; }
    if (isLng(a.h) || isLat(b.h)) { var tmp = a; a = b; b = tmp; }
    if ((a.h && !isLat(a.h)) || (b.h && !isLng(b.h))) return geoFail('no_coordinates');
    if ((a.h && a.v < 0) || (b.h && b.v < 0)) return geoFail('no_coordinates');
    var lat = a.v;
    var lng = b.v;
    if (a.h === 'S') lat = -Math.abs(lat);
    if (b.h === 'W') lng = -Math.abs(lng);
    return geoChecked(lat, lng);
  }

  function geoDecodePlusCode(input) {
    var code = input.replace(/^\s+|\s+$/g, '').toUpperCase();
    var plus = code.indexOf('+');
    if (plus !== 8 || code.split('+').length - 1 !== 1) return geoFail('short_plus_code');
    var digits = code.substring(0, 8);
    var after = code.substring(9);
    var pad = digits.indexOf('0');
    if (pad >= 0) {
      var zeros = '';
      for (var z = 0; z < 8 - pad; z++) zeros += '0';
      if (pad < 2 || pad % 2 || after.length > 0 || digits.substring(pad) !== zeros) return geoFail('no_coordinates');
      digits = digits.substring(0, pad);
    } else if (after.length === 1) {
      return geoFail('no_coordinates');
    }
    digits += after;
    for (var i = 0; i < digits.length; i++) if (OLC.indexOf(digits.charAt(i)) < 0) return geoFail('no_coordinates');
    if (OLC.indexOf(digits.charAt(0)) > 8 || OLC.indexOf(digits.charAt(1)) > 17) return geoFail('out_of_range');
    var lat = -90;
    var lng = -180;
    var latRes = 400;
    var lngRes = 400;
    var pairDigits = Math.min(digits.length, 10);
    for (var p = 0; p < pairDigits; p += 2) {
      latRes /= 20;
      lngRes /= 20;
      lat += OLC.indexOf(digits.charAt(p)) * latRes;
      if (p + 1 < pairDigits) lng += OLC.indexOf(digits.charAt(p + 1)) * lngRes;
    }
    for (var g = 10; g < digits.length && g < 15; g++) {
      latRes /= 5;
      lngRes /= 4;
      var idx = OLC.indexOf(digits.charAt(g));
      lat += Math.floor(idx / 4) * latRes;
      lng += (idx % 4) * lngRes;
    }
    return geoChecked(Math.min(90, lat + latRes / 2), lng + lngRes / 2);
  }

  var LINK_LIKE_RE = /^(?:[a-z][a-z0-9+.-]*:\/\/|www\.|[a-z0-9-]+(?:\.[a-z0-9-]+)*\.[a-z]{2,}(?:\/|$))/i;
  var FULL_CODE_RE = /^([23456789CFGHJMPQRVWX]{8}\+[23456789CFGHJMPQRVWX]*|[23456789CFGHJMPQRVWX0]{8}\+)(?:\s|,|$)/i;
  var SHORT_CODE_RE = /^[23456789CFGHJMPQRVWX]{2,7}\+[23456789CFGHJMPQRVWX]*(?:\s|,|$)/i;

  /**
   * The coordinates in whatever a map app copies for a pin: two numbers (Latin or Arabic digits, hemisphere letters, degrees-minutes-seconds),
   * a geo: link, a map link that holds them, or a full plus code. { lat, lng } or { error: 'geo.empty' | 'geo.too_long' | 'geo.short_link' |
   * 'geo.short_plus_code' | 'geo.no_coordinates' | 'geo.out_of_range' }. Short links need the internet and are refused.
   */
  function parseCoordinateText(text) {
    var t = geoNormalised(String(text));
    if (t.length === 0) return geoFail('empty');
    if (t.length > GEO_MAX_CHARS) return geoFail('too_long');
    if (t.toLowerCase().indexOf('geo:') === 0) return geoFromGeoUri(t);
    if (LINK_LIKE_RE.test(t)) return geoFromLink(t);
    var m = FULL_CODE_RE.exec(t);
    if (m) return geoDecodePlusCode(m[1]);
    if (SHORT_CODE_RE.test(t)) return geoFail('short_plus_code');
    var dms = geoFromDms(t);
    if (dms) return dms;
    return geoFromNumbers(t);
  }

  /** The kind of an event as its label, or '' where the title says it already («ولادة السيدة…»): the wall's rule, eventLineText in app/wall/wall_state.cpp. */
  function eventKindLabel(kind, title) {
    title = String(title || '');
    return title.indexOf(kind) >= 0 || (kind === 'ولادة' && title.indexOf('مولد') >= 0) ? '' : kind;
  }

  var api = {
    toArabicDigits: toArabicDigits,
    dayCountText: dayCountText,
    toAsciiDigits: toAsciiDigits,
    cleanCode: cleanCode,
    sanitizeWallText: sanitizeWallText,
    codePointLength: codePointLength,
    clipCodePoints: clipCodePoints,
    utf16Length: utf16Length,
    clipUtf16: clipUtf16,
    ANNOUNCEMENT_MAX_UNITS: ANNOUNCEMENT_MAX_UNITS,
    isProposablePoint: isProposablePoint,
    pointsToSupport: pointsToSupport,
    ERROR_READ: ERROR_READ,
    wordCount: wordCount,
    errorReadingMs: errorReadingMs,
    supportLine: supportLine,
    PRAYER_UNAVAILABLE: PRAYER_UNAVAILABLE,
    PRAYER_UNSET: PRAYER_UNSET,
    prayerNotice: prayerNotice,
    clockUnknown: clockUnknown,
    timeUncertain: timeUncertain,
    TWO_TAP_MS: TWO_TAP_MS,
    TWO_TAP_MIN_GAP_MS: TWO_TAP_MIN_GAP_MS,
    TIME_CARD_TAP_GAP_MS: TIME_CARD_TAP_GAP_MS,
    NAV_TAP_GAP_MS: NAV_TAP_GAP_MS,
    insideGap: insideGap,
    tapGuard: tapGuard,
    TIME_UNCERTAIN: TIME_UNCERTAIN,
    CLOCK_DOUBT_BANNER: CLOCK_DOUBT_BANNER,
    isSupportLine: isSupportLine,
    isContactLine: isContactLine,
    HIJRI_UNSET_HELP: HIJRI_UNSET_HELP,
    phoneSegments: phoneSegments,
    messageHint: messageHint,
    HINT_PLAIN: HINT_PLAIN,
    HINT_CALL: HINT_CALL,
    contactSegments: contactSegments,
    plainNumber: plainNumber,
    plainForCopy: plainForCopy,
    supportContactText: supportContactText,
    contactText: supportContactText,
    keepPhoneNumbers: keepPhoneNumbers,
    SUPPORT_NONE_LINE: SUPPORT_NONE_LINE,
    SUPPORT_NONE_DETAIL: SUPPORT_NONE_DETAIL,
    SUPPORT_CODES: SUPPORT_CODES,
    hasLetterOrDigit: hasLetterOrDigit,
    defaultDeviceName: defaultDeviceName,
    isGeneratedDeviceName: isGeneratedDeviceName,
    typedDeviceName: typedDeviceName,
    PAIR_BUTTON_LABEL: PAIR_BUTTON_LABEL,
    PAIR_NAME_REQUIRED: PAIR_NAME_REQUIRED,
    PAIR_UNKNOWN_PHONE: PAIR_UNKNOWN_PHONE,
    CONN_LOST: CONN_LOST,
    CONN_LOST_LONG: CONN_LOST_LONG,
    timeIgnoredText: timeIgnoredText,
    CONN_BUSY: CONN_BUSY,
    strictParse: strictParse,
    checkEnvelope: checkEnvelope,
    RevTracker: RevTracker,
    formatLocal: formatLocal,
    formatCountdown: formatCountdown,
    countedUnit: countedUnit,
    formatRetry: formatRetry,
    closeAction: closeAction,
    effectiveClose: effectiveClose,
    backoffDelay: backoffDelay,
    newId: newId,
    eventKindLabel: eventKindLabel,
    parseCoordinateText: parseCoordinateText
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.MithnahCore = api;
})(typeof self !== 'undefined' ? self : this);
