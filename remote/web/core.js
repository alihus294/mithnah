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

  /** Letter or number present (the schema needs at least one; server decides the rest). */
  function hasLetterOrDigit(s) {
    return /[A-Za-z0-9ء-يٮ-ە٠-٩۰-۹]/.test(s);
  }

  /** Default device name for fragment pairing: valid WallText, 1-40 code points. */
  function defaultDeviceName(rand) {
    var r = typeof rand === 'number' ? rand : Math.random();
    return 'هاتف ' + toArabicDigits(100 + Math.floor(r * 900));
  }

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
    if (clockFormat === '24') return toArabicDigits(m[1] + ':' + m[2]);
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

  /** "retry in" text for retryAfterSec. */
  function formatRetry(sec) {
    if (sec < 60) return toArabicDigits(sec) + ' ثانية';
    return toArabicDigits(Math.ceil(sec / 60)) + ' دقيقة';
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

  var api = {
    toArabicDigits: toArabicDigits,
    toAsciiDigits: toAsciiDigits,
    cleanCode: cleanCode,
    sanitizeWallText: sanitizeWallText,
    codePointLength: codePointLength,
    clipCodePoints: clipCodePoints,
    hasLetterOrDigit: hasLetterOrDigit,
    defaultDeviceName: defaultDeviceName,
    strictParse: strictParse,
    checkEnvelope: checkEnvelope,
    RevTracker: RevTracker,
    formatLocal: formatLocal,
    formatCountdown: formatCountdown,
    formatRetry: formatRetry,
    closeAction: closeAction,
    backoffDelay: backoffDelay,
    newId: newId
  };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.MithnahCore = api;
})(typeof self !== 'undefined' ? self : this);
