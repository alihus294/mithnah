#!/usr/bin/env node
// Layer 1 golden fixtures: raw adhan 4.4.3 prayer times.
//
//   node gen-prayer.mjs           regenerate tests/golden/prayer-*.json(.gz) + update SHA256SUMS
//   node gen-prayer.mjs --check   regenerate in memory, compare with the committed files, exit 1 on any difference
//
// Input of every case is a CIVIL date (Y-M-D) + lat/lng. Output is UTC instants (ISO 8601, toISOString(),
// always with milliseconds), so the fixtures do not depend on any time zone. See tests/golden/NOTES.md for
// how the civil date is passed to adhan without depending on the process TZ.
//
// This module also exports the helpers that gen-legacy.mjs and gen-tz.mjs share (city list, adhan
// loader that redirects the legacy code to the pinned adhan, file writer/checker, SHA256SUMS updater).

import { createRequire } from 'node:module';
import { fileURLToPath, pathToFileURL } from 'node:url';
import path from 'node:path';
import fs from 'node:fs';
import zlib from 'node:zlib';
import crypto from 'node:crypto';

export const HERE = path.dirname(fileURLToPath(import.meta.url));
export const REPO = path.resolve(HERE, '..', '..');
export const OUT_DIR = path.join(REPO, 'tests', 'golden');
// The old calculator, frozen byte for byte in tests/fixtures/legacy-src (not the Electron-era src/ tree).
export const LEGACY_DIR = path.join(REPO, 'tests', 'fixtures', 'legacy-src', 'main');
export const ADHAN_VERSION = '4.4.3';

const require = createRequire(import.meta.url);

// ---------------------------------------------------------------------------------------------
// adhan loading. The legacy code under src/main does `require('adhan')`, which would resolve
// against the repo-root node_modules (absent, or possibly a different version). We redirect
// every `require('adhan')` in this process to the pinned copy in tools/golden/node_modules so
// Layer 1 (raw adhan) and Layer 2 (legacy calculator) share ONE adhan module instance.
// ---------------------------------------------------------------------------------------------
export const ADHAN_MAIN = require.resolve('adhan');
{
  const pkg = JSON.parse(fs.readFileSync(path.join(path.dirname(ADHAN_MAIN), '..', '..', 'package.json'), 'utf8'));
  if (pkg.version !== ADHAN_VERSION) {
    throw new Error(`adhan ${pkg.version} installed, expected exactly ${ADHAN_VERSION}; run npm ci in tools/golden`);
  }
}
{
  const Module = require('node:module');
  const orig = Module._resolveFilename;
  Module._resolveFilename = function (request, ...rest) {
    if (request === 'adhan') return ADHAN_MAIN;
    return orig.call(this, request, ...rest);
  };
}
export const adhan = require('adhan');
export function legacyRequire(rel) {
  return require(path.join(LEGACY_DIR, rel));
}

// The 15 concrete methods exactly as the old app builds them (src/main/prayer-times/methods.js).
export const LEGACY_METHODS = legacyRequire('prayer-times/methods.js');
export const METHOD_IDS = LEGACY_METHODS.METHODS.map(m => m.id);
if (METHOD_IDS.length !== 15) throw new Error(`expected 15 legacy methods, got ${METHOD_IDS.length}`);

// ---------------------------------------------------------------------------------------------
// Cities. Coordinates of Shia centres are copied from src/main/location/cities.js or
// timezone-table.js where present (so Layer 1 and the old app agree); the rest are
// well-known city-centre coordinates (precision is irrelevant for golden purposes, the
// value used is the value recorded in the fixture).
// ---------------------------------------------------------------------------------------------
export const CITIES = [
  // Shia centres / Gulf
  { id: 'najaf',       lat: 32.0256,  lng: 44.3269,   tz: 'Asia/Baghdad' },
  { id: 'karbala',     lat: 32.6149,  lng: 44.0240,   tz: 'Asia/Baghdad' },
  { id: 'baghdad',     lat: 33.3152,  lng: 44.3661,   tz: 'Asia/Baghdad' },
  { id: 'basra',       lat: 30.5085,  lng: 47.7804,   tz: 'Asia/Baghdad' },
  { id: 'samarra',     lat: 34.1983,  lng: 43.8742,   tz: 'Asia/Baghdad' },
  { id: 'qom',         lat: 34.6415,  lng: 50.8764,   tz: 'Asia/Tehran' },
  { id: 'mashhad',     lat: 36.2970,  lng: 59.6062,   tz: 'Asia/Tehran' },
  { id: 'tehran',      lat: 35.6892,  lng: 51.3890,   tz: 'Asia/Tehran' },
  { id: 'isfahan',     lat: 32.6546,  lng: 51.6680,   tz: 'Asia/Tehran' },
  { id: 'ahsa',        lat: 25.43,    lng: 49.59,     tz: 'Asia/Riyadh' },
  { id: 'qatif',       lat: 26.5666,  lng: 49.9771,   tz: 'Asia/Riyadh' },
  { id: 'manama',      lat: 26.0667,  lng: 50.5577,   tz: 'Asia/Bahrain' },
  { id: 'kuwait',      lat: 29.3759,  lng: 47.9774,   tz: 'Asia/Kuwait' },
  { id: 'beirut',      lat: 33.8938,  lng: 35.5018,   tz: 'Asia/Beirut' },
  { id: 'damascus',    lat: 33.5138,  lng: 36.2765,   tz: 'Asia/Damascus' },
  { id: 'riyadh',      lat: 24.7136,  lng: 46.6753,   tz: 'Asia/Riyadh' },
  { id: 'mecca',       lat: 21.3891,  lng: 39.8579,   tz: 'Asia/Riyadh' },
  { id: 'medina',      lat: 24.4672,  lng: 39.6111,   tz: 'Asia/Riyadh' },
  { id: 'doha',        lat: 25.2854,  lng: 51.5310,   tz: 'Asia/Qatar' },
  { id: 'dubai',       lat: 25.2048,  lng: 55.2708,   tz: 'Asia/Dubai' },
  { id: 'muscat',      lat: 23.5880,  lng: 58.3829,   tz: 'Asia/Muscat' },
  { id: 'baku',        lat: 40.4093,  lng: 49.8671,   tz: 'Asia/Baku' },
  { id: 'amman',       lat: 31.9454,  lng: 35.9284,   tz: 'Asia/Amman' },
  { id: 'jerusalem',   lat: 31.7683,  lng: 35.2137,   tz: 'Asia/Jerusalem' },
  { id: 'cairo',       lat: 30.0444,  lng: 31.2357,   tz: 'Africa/Cairo' },
  { id: 'istanbul',    lat: 41.0082,  lng: 28.9784,   tz: 'Europe/Istanbul' },
  // South / Central / East Asia
  { id: 'karachi',     lat: 24.8607,  lng: 67.0011,   tz: 'Asia/Karachi' },
  { id: 'lahore',      lat: 31.5204,  lng: 74.3587,   tz: 'Asia/Karachi' },
  { id: 'lucknow',     lat: 26.8467,  lng: 80.9462,   tz: 'Asia/Kolkata' },
  { id: 'hyderabad',   lat: 17.3850,  lng: 78.4867,   tz: 'Asia/Kolkata' },
  { id: 'kabul',       lat: 34.5553,  lng: 69.2075,   tz: 'Asia/Kabul' },
  { id: 'herat',       lat: 34.3529,  lng: 62.2040,   tz: 'Asia/Kabul' },
  { id: 'kathmandu',   lat: 27.7172,  lng: 85.3240,   tz: 'Asia/Kathmandu' },
  { id: 'dhaka',       lat: 23.8103,  lng: 90.4125,   tz: 'Asia/Dhaka' },
  { id: 'tashkent',    lat: 41.2995,  lng: 69.2401,   tz: 'Asia/Tashkent' },
  { id: 'singapore',   lat: 1.3521,   lng: 103.8198,  tz: 'Asia/Singapore' },
  { id: 'kualalumpur', lat: 3.1390,   lng: 101.6869,  tz: 'Asia/Kuala_Lumpur' },
  { id: 'jakarta',     lat: -6.2088,  lng: 106.8456,  tz: 'Asia/Jakarta' },
  { id: 'tokyo',       lat: 35.6762,  lng: 139.6503,  tz: 'Asia/Tokyo' },
  // Europe incl. high latitude
  { id: 'london',      lat: 51.5074,  lng: -0.1278,   tz: 'Europe/London' },
  { id: 'paris',       lat: 48.8566,  lng: 2.3522,    tz: 'Europe/Paris' },
  { id: 'berlin',      lat: 52.5200,  lng: 13.4050,   tz: 'Europe/Berlin' },
  { id: 'madrid',      lat: 40.4168,  lng: -3.7038,   tz: 'Europe/Madrid' },
  { id: 'moscow',      lat: 55.7558,  lng: 37.6173,   tz: 'Europe/Moscow' },
  { id: 'stockholm',   lat: 59.3293,  lng: 18.0686,   tz: 'Europe/Stockholm' },
  { id: 'oslo',        lat: 59.9139,  lng: 10.7522,   tz: 'Europe/Oslo' },
  { id: 'helsinki',    lat: 60.1699,  lng: 24.9384,   tz: 'Europe/Helsinki' },
  { id: 'reykjavik',   lat: 64.1466,  lng: -21.9426,  tz: 'Atlantic/Reykjavik' },
  { id: 'tromso',      lat: 69.6492,  lng: 18.9553,   tz: 'Europe/Oslo' },
  // Americas
  { id: 'newyork',     lat: 40.7128,  lng: -74.0060,  tz: 'America/New_York' },
  { id: 'dearborn',    lat: 42.3127,  lng: -83.0500,  tz: 'America/Detroit' },
  { id: 'chicago',     lat: 41.8781,  lng: -87.6298,  tz: 'America/Chicago' },
  { id: 'losangeles',  lat: 34.0522,  lng: -118.2437, tz: 'America/Los_Angeles' },
  { id: 'toronto',     lat: 43.6532,  lng: -79.3832,  tz: 'America/Toronto' },
  { id: 'vancouver',   lat: 49.2827,  lng: -123.1207, tz: 'America/Vancouver' },
  { id: 'anchorage',   lat: 61.2181,  lng: -149.9003, tz: 'America/Anchorage' },
  { id: 'mexicocity',  lat: 19.4326,  lng: -99.1332,  tz: 'America/Mexico_City' },
  { id: 'saopaulo',    lat: -23.5505, lng: -46.6333,  tz: 'America/Sao_Paulo' },
  { id: 'buenosaires', lat: -34.6037, lng: -58.3816,  tz: 'America/Argentina/Buenos_Aires' },
  { id: 'santiago',    lat: -33.4489, lng: -70.6693,  tz: 'America/Santiago' },
  { id: 'ushuaia',     lat: -54.8019, lng: -68.3030,  tz: 'America/Argentina/Ushuaia' },
  // Africa / Oceania / far from UTC
  { id: 'nairobi',     lat: -1.2921,  lng: 36.8219,   tz: 'Africa/Nairobi' },
  { id: 'daressalaam', lat: -6.7924,  lng: 39.2083,   tz: 'Africa/Dar_es_Salaam' },
  { id: 'johannesburg',lat: -26.2041, lng: 28.0473,   tz: 'Africa/Johannesburg' },
  { id: 'capetown',    lat: -33.9249, lng: 18.4241,   tz: 'Africa/Johannesburg' },
  { id: 'lagos',       lat: 6.5244,   lng: 3.3792,    tz: 'Africa/Lagos' },
  { id: 'sydney',      lat: -33.8688, lng: 151.2093,  tz: 'Australia/Sydney' },
  { id: 'perth',       lat: -31.9505, lng: 115.8605,  tz: 'Australia/Perth' },
  { id: 'auckland',    lat: -36.8485, lng: 174.7633,  tz: 'Pacific/Auckland' },
  { id: 'chatham',     lat: -43.9535, lng: -176.5597, tz: 'Pacific/Chatham' },
  { id: 'apia',        lat: -13.8333, lng: -171.7667, tz: 'Pacific/Apia' },
  { id: 'pagopago',    lat: -14.2756, lng: -170.7020, tz: 'Pacific/Pago_Pago' },
  { id: 'honolulu',    lat: 21.3069,  lng: -157.8583, tz: 'Pacific/Honolulu' },
  { id: 'kiritimati',  lat: 1.8721,   lng: -157.4278, tz: 'Pacific/Kiritimati' },
];

// ---------------------------------------------------------------------------------------------
// Civil dates. Pure integer arithmetic on Y-M-D (via Date.UTC, which never touches the
// process TZ) -> list of 'YYYY-MM-DD' strings.
// ---------------------------------------------------------------------------------------------
export function civilAddDays(ymd, n) {
  const [y, m, d] = ymd.split('-').map(Number);
  const t = new Date(Date.UTC(y, m - 1, d + n));
  return t.toISOString().slice(0, 10);
}
export function civilDates() {
  // Every 5 days from 2026-03-01 to 2028-02-29 inclusive (730 days = 146 steps, lands on Feb 29),
  // plus solstices/equinoxes and the days around Feb 29.
  const out = new Set();
  for (let i = 0; i <= 146; i++) out.add(civilAddDays('2026-03-01', i * 5));
  for (const extra of ['2026-03-20', '2026-06-21', '2026-09-23', '2026-12-21', '2027-03-20', '2027-06-21',
                       '2027-09-23', '2027-12-22', '2028-02-28', '2028-03-01']) out.add(extra);
  return [...out].sort();
}

// THE ONLY WAY a civil date is handed to adhan: a Date at LOCAL noon of that civil date.
// adhan 4.4.3 reads date.getFullYear()/getMonth()/getDate() (local components) in SolarTime,
// PrayerTimes, dayOfYear and dateByAddingDays (which also carries local h/m/s). Local noon
// always exists (no zone has a DST jump at 12:00) and is never ambiguous, so the local
// components are exactly (y, m, d) under any process TZ.
export function adhanDate(ymd) {
  const [y, m, d] = ymd.split('-').map(Number);
  const dt = new Date(y, m - 1, d, 12, 0, 0, 0);
  if (dt.getFullYear() !== y || dt.getMonth() !== m - 1 || dt.getDate() !== d) {
    throw new Error(`civil date ${ymd} not representable at local noon in TZ=${process.env.TZ}`);
  }
  return dt;
}

export function iso(d) {
  return (d instanceof Date && !Number.isNaN(d.getTime())) ? d.toISOString() : null;
}

// ---------------------------------------------------------------------------------------------
// Output helpers shared by all generators.
// ---------------------------------------------------------------------------------------------
export function encode(name, text) {
  const buf = Buffer.from(text, 'utf8');
  if (name.endsWith('.gz')) {
    // Deterministic gzip: no file name, mtime 0 (Node default). Compression level fixed.
    return zlib.gzipSync(buf, { level: 9 });
  }
  return buf;
}
function decode(name, buf) {
  return name.endsWith('.gz') ? zlib.gunzipSync(buf).toString('utf8') : buf.toString('utf8');
}

// files: Map<name, text>. In --check mode compares the DECODED content (so a different zlib
// build cannot cause a false failure; SHA256SUMS still pins the committed bytes).
export function writeOrCheck(files, { check, owner }) {
  let bad = 0;
  if (check) {
    for (const [name, text] of files) {
      const p = path.join(OUT_DIR, name);
      if (!fs.existsSync(p)) { console.error(`MISSING ${name}`); bad++; continue; }
      const have = decode(name, fs.readFileSync(p));
      if (have !== text) {
        bad++;
        let i = 0; while (i < have.length && have[i] === text[i]) i++;
        const line = text.slice(0, i).split('\n').length;
        console.error(`DIFF ${name} at char ${i} (line ${line}):\n  committed: ${JSON.stringify(have.slice(Math.max(0, i - 60), i + 60))}\n  generated: ${JSON.stringify(text.slice(Math.max(0, i - 60), i + 60))}`);
      }
    }
    // Stale files owned by this generator that it no longer produces.
    for (const f of fs.readdirSync(OUT_DIR)) {
      if (owner(f) && !files.has(f)) { console.error(`STALE ${f} (not produced by generator)`); bad++; }
    }
    const total = [...files.keys()].length;
    console.log(`${bad ? 'FAIL' : 'OK'}: ${total} file(s) checked, ${bad} problem(s), TZ=${process.env.TZ ?? '(unset)'}`);
    return bad ? 1 : 0;
  }
  fs.mkdirSync(OUT_DIR, { recursive: true });
  for (const f of fs.readdirSync(OUT_DIR)) if (owner(f) && !files.has(f)) fs.unlinkSync(path.join(OUT_DIR, f));
  const sums = [];
  for (const [name, text] of files) {
    const bytes = encode(name, text);
    fs.writeFileSync(path.join(OUT_DIR, name), bytes);
    sums.push([name, crypto.createHash('sha256').update(bytes).digest('hex'), bytes.length]);
  }
  updateShaSums(sums, owner);
  for (const [n, , size] of sums) console.log(`wrote tests/golden/${n} (${size} bytes)`);
  return 0;
}

// SHA256SUMS paths are relative to tools/golden (the directory the CHECK command runs
// `sha256sum -c ../../tests/golden/SHA256SUMS` from), i.e. "../../tests/golden/<name>".
const SUM_PREFIX = '../../tests/golden/';
function updateShaSums(sums, owner) {
  const p = path.join(OUT_DIR, 'SHA256SUMS');
  const nameOf = l => l.slice(66).replace(SUM_PREFIX, '');
  const keep = fs.existsSync(p)
    ? fs.readFileSync(p, 'utf8').split('\n').filter(Boolean).filter(l => !owner(nameOf(l)))
    : [];
  const lines = [...keep, ...sums.map(([n, h]) => `${h}  ${SUM_PREFIX}${n}`)];
  lines.sort((a, b) => (nameOf(a) < nameOf(b) ? -1 : nameOf(a) > nameOf(b) ? 1 : 0));
  fs.writeFileSync(p, lines.join('\n') + '\n');
}

// ---------------------------------------------------------------------------------------------
// Layer 1 generation
// ---------------------------------------------------------------------------------------------
const COLUMNS = ['fajr', 'sunrise', 'dhuhr', 'asr', 'asrHanafi', 'sunset', 'maghrib', 'isha'];
const SAME_ACROSS_MADHAB = ['fajr', 'sunrise', 'dhuhr', 'sunset', 'maghrib', 'isha'];

function paramsOf(methodId) {
  const m = LEGACY_METHODS.METHODS.find(x => x.id === methodId);
  return m.factory();
}
function describeParams(p) {
  return {
    method: p.method, fajrAngle: p.fajrAngle, ishaAngle: p.ishaAngle, ishaInterval: p.ishaInterval,
    maghribAngle: p.maghribAngle ?? 0, highLatitudeRule: p.highLatitudeRule,
    polarCircleResolution: p.polarCircleResolution, shafaq: p.shafaq,
    adjustments: p.adjustments, methodAdjustments: p.methodAdjustments,
  };
}

// --- instrumentation for boundary detection (does not change any value) -------------------
const cjsDir = path.dirname(ADHAN_MAIN);
const TCmod = require(path.join(cjsDir, 'TimeComponents.js'));
const DUmod = require(path.join(cjsDir, 'DateUtils.js'));
const OrigTC = TCmod.default;
const origAddSec = DUmod.dateByAddingSeconds;
let probe = null; // array collecting events during one PrayerTimes construction, or null
// PrayerTimes.js looks up `_TimeComponents4["default"]` and `_DateUtils.dateByAddingSeconds`
// on the module export objects at call time, so replacing the export properties is enough.
TCmod.default = function TimeComponentsProbe(num) {
  const tc = new OrigTC(num);
  if (probe) {
    // Same expression chain as adhan: floor(hours), floor(min), floor(sec).
    const s = (num - (tc.hours + tc.minutes / 60)) * 60 * 60;
    const frac = s - Math.floor(s);
    if (Number.isFinite(s) && (frac < 0.001 || frac > 0.999)) {
      probe.push({ kind: 'timeComponentsFloor', hours: num, secondsFloat: s,
                   distanceMs: Math.min(frac, 1 - frac) * 1000,
                   secOfDay: tc.hours * 3600 + tc.minutes * 60 + tc.seconds });
    }
  }
  return tc;
};
TCmod.default.prototype = OrigTC.prototype;
DUmod.dateByAddingSeconds = function (date, seconds) {
  const r = origAddSec(date, seconds);
  if (probe) {
    const exact = date.getTime() + seconds * 1000;
    const frac = exact - Math.floor(exact);
    if (frac !== 0 && Number.isFinite(exact) && (frac < 1e-3 || frac > 1 - 1e-3)) {
      probe.push({ kind: 'msTruncation', exactMs: exact });
    }
    // Fractional instant within 1 ms of the hh:mm:30 mark: Rounding.Nearest decides on
    // getUTCSeconds() >= 30, so a tiny difference here flips the result by one minute.
    const inMinute = exact - Math.floor(exact / 60000) * 60000;
    if (frac !== 0 && Number.isFinite(exact) && Math.abs(inMinute - 30000) < 1) {
      probe.push({ kind: 'fractionalNearThirty', exactMs: exact, msFromThirty: inMinute - 30000 });
    }
  }
  return r;
};

export function computeDay(c, ymd, methodId, madhab, rounding, adjustments) {
  const p = paramsOf(methodId);
  p.madhab = madhab;
  p.rounding = rounding;
  if (adjustments) p.adjustments = { ...p.adjustments, ...adjustments };
  return new adhan.PrayerTimes(new adhan.Coordinates(c.lat, c.lng), adhanDate(ymd), p);
}

function localDateIn(tz, d) {
  const f = new Intl.DateTimeFormat('en-CA', { timeZone: tz, year: 'numeric', month: '2-digit', day: '2-digit' });
  return f.format(d);
}

export function generatePrayer() {
  const dates = civilDates();
  const files = new Map();
  const diag = {
    nearestWithNonZeroMs: [], madhabInvarianceViolations: 0, roundingBoundary: [],
    floorBoundary: [], msTruncationBoundary: [], civilDateMismatch: {}, nullCounts: {},
    qatifIshaFromSunset: { checked: 0, ishaMinusSunsetNot90: 0, ishaMinusMaghribIs90: 0 },
    angleMaghribNotUsed: [],
  };
  const roundings = { none: adhan.Rounding.None, nearest: adhan.Rounding.Nearest };

  for (const methodId of METHOD_IDS) {
    const lines = [];
    const head = {
      schema: 'mithnah-golden-prayer/1',
      generator: 'tools/golden/gen-prayer.mjs',
      adhan: ADHAN_VERSION,
      methodId,
      params: describeParams(paramsOf(methodId)),
      note: 'params = legacy methods.js factory output; madhab/rounding set per column group. Instants are UTC (toISOString). null = adhan returned Invalid Date.',
      columns: COLUMNS,
      columnNotes: { asr: 'madhab Shafi', asrHanafi: 'madhab Hanafi (all other columns are identical for both madhabs; asserted by the generator)', sunset: 'adhan PrayerTimes.sunset (rounded with the same rounding)' },
      dates,
    };
    for (const c of CITIES) {
      const rows = { none: [], nearest: [] };
      for (const ymd of dates) {
        for (const [rk, rv] of Object.entries(roundings)) {
          probe = [];
          const shafi = computeDay(c, ymd, methodId, adhan.Madhab.Shafi, rv);
          const evShafi = probe;
          probe = [];
          const hanafi = computeDay(c, ymd, methodId, adhan.Madhab.Hanafi, rv);
          const evHanafi = probe;
          probe = null;
          for (const k of SAME_ACROSS_MADHAB) {
            if (iso(shafi[k]) !== iso(hanafi[k])) {
              diag.madhabInvarianceViolations++;
              throw new Error(`madhab changed ${k} for ${methodId}/${c.id}/${ymd}`);
            }
          }
          const row = [iso(shafi.fajr), iso(shafi.sunrise), iso(shafi.dhuhr), iso(shafi.asr), iso(hanafi.asr),
                       iso(shafi.sunset), iso(shafi.maghrib), iso(shafi.isha)];
          rows[rk].push(row);
          const where = { method: methodId, city: c.id, date: ymd, rounding: rk };
          row.forEach((v, i) => {
            if (v === null) {
              const key = `${methodId}/${c.id}/${COLUMNS[i]}`;
              diag.nullCounts[key] = (diag.nullCounts[key] || 0) + 1;
            }
          });
          if (rk === 'nearest') {
            row.forEach((v, i) => { if (v && !v.endsWith(':00.000Z')) diag.nearestWithNonZeroMs.push({ ...where, column: COLUMNS[i], value: v }); });
          } else {
            // Attribute each near-boundary floor to the output column(s) it lands in: an adhan
            // instant is Date.UTC(civil date) + secOfDay seconds + adjustment minutes.
            const base = Date.UTC(...ymd.split('-').map((v, i) => Number(v) - (i === 1 ? 1 : 0)));
            const prm = paramsOf(methodId);
            const colOffset = (col, v) => {
              const k = col === 'asrHanafi' ? 'asr' : col;
              const adj = col === 'sunset' ? 0 : (prm.adjustments[k] || 0) + (prm.methodAdjustments[k] || 0);
              return (Date.parse(v) - base) / 1000 - adj * 60;
            };
            const seen = new Set();
            for (const [ev, madhab] of [[evShafi, 'Shafi'], [evHanafi, 'Hanafi']]) {
              for (const e of ev) {
                if (e.kind === 'msTruncation') { diag.msTruncationBoundary.push({ ...where, madhab, ...e }); continue; }
                if (e.kind === 'fractionalNearThirty') { diag.roundingBoundary.push({ ...where, madhab, path: 'fractional', ...e }); continue; }
                const cols = COLUMNS.filter((col, i) => row[i] && (madhab === 'Hanafi' ? col !== 'asr' : col !== 'asrHanafi')
                  && colOffset(col, row[i]) === e.secOfDay);
                const key = `${e.hours}|${cols.join(',')}`;
                if (seen.has(key)) continue;
                seen.add(key);
                diag.floorBoundary.push({ ...where, columns: cols.length ? cols : ['(intermediate: unused angle time or tomorrow sunrise / night length)'],
                  hours: e.hours, secondsFloat: e.secondsFloat, distanceMs: e.distanceMs });
                // Floor landing within 1 ms of :30 in an output column: a 1 s floor disagreement
                // there becomes a 1 min disagreement under Rounding.Nearest.
                if (cols.length && Math.abs(e.secondsFloat - 30) < 0.001) {
                  diag.roundingBoundary.push({ ...where, path: 'floor', columns: cols, hours: e.hours, secondsFloat: e.secondsFloat, distanceMs: e.distanceMs });
                }
              }
            }
            // civil-date sanity: dhuhr instant seen in the city's zone
            if (methodId === 'Jafari' && row[2]) {
              const ld = localDateIn(c.tz, new Date(row[2]));
              if (ld !== ymd) (diag.civilDateMismatch[c.id] ||= { tz: c.tz, count: 0, example: null }).count++,
                diag.civilDateMismatch[c.id].example ||= { input: ymd, dhuhrUtc: row[2], dhuhrLocalDate: ld };
            }
            if (methodId === 'QatifShia' && row[5] && row[7] && row[6]) {
              diag.qatifIshaFromSunset.checked++;
              const fromSunset = (Date.parse(row[7]) - Date.parse(row[5])) / 60000;
              const fromMaghrib = (Date.parse(row[7]) - Date.parse(row[6])) / 60000;
              if (fromSunset !== 90) diag.qatifIshaFromSunset.ishaMinusSunsetNot90++;
              if (fromMaghrib === 90) diag.qatifIshaFromSunset.ishaMinusMaghribIs90++;
            }
            const params = paramsOf(methodId);
            if (params.maghribAngle && row[6] && row[5] && row[6] === row[5]) {
              diag.angleMaghribNotUsed.push({ ...where });
            }
          }
        }
      }
      lines.push(JSON.stringify({ id: c.id, lat: c.lat, lng: c.lng, tz: c.tz }).slice(0, -1) +
        ',"none":[\n' + rows.none.map(r => JSON.stringify(r)).join(',\n') +
        '\n],"nearest":[\n' + rows.nearest.map(r => JSON.stringify(r)).join(',\n') + '\n]}');
    }
    const text = JSON.stringify(head, null, 1).slice(0, -2) + ',\n"cities":[\n' + lines.join(',\n') + '\n]}\n';
    files.set(`prayer-${methodId}.json.gz`, text);
  }

  // Summarise diagnostics (lists can be long; keep them complete but compact).
  const angleByMethod = {};
  for (const a of diag.angleMaghribNotUsed) {
    const k = `${a.method}/${a.city}`; angleByMethod[k] = (angleByMethod[k] || 0) + 1;
  }
  const nonZeroMsByMethod = {};
  for (const a of diag.nearestWithNonZeroMs) {
    const k = `${a.method}/${a.column}`; nonZeroMsByMethod[k] = (nonZeroMsByMethod[k] || 0) + 1;
  }
  const diagOut = {
    schema: 'mithnah-golden-prayer-diagnostics/1',
    generator: 'tools/golden/gen-prayer.mjs',
    adhan: ADHAN_VERSION,
    counts: {
      methods: METHOD_IDS.length, cities: CITIES.length, dates: dates.length,
      dayComputations: METHOD_IDS.length * CITIES.length * dates.length * 4,
      madhabInvarianceViolations: diag.madhabInvarianceViolations,
      nearestWithNonZeroMs: diag.nearestWithNonZeroMs.length,
      roundingBoundary: diag.roundingBoundary.length,
      floorBoundary: diag.floorBoundary.length,
      floorBoundaryVisibleInOutput: diag.floorBoundary.filter(e => !e.columns[0].startsWith('(')).length,
      floorBoundaryWithin1us: diag.floorBoundary.filter(e => e.distanceMs < 1e-3).length,
      msTruncationBoundary: diag.msTruncationBoundary.length,
      angleMaghribNotUsed: diag.angleMaghribNotUsed.length,
    },
    methodIds: METHOD_IDS,
    qatifIshaFromSunset: diag.qatifIshaFromSunset,
    civilDateMismatch: diag.civilDateMismatch,
    nullCounts: diag.nullCounts,
    angleMaghribNotUsedByMethodCity: angleByMethod,
    nearestWithNonZeroMsByMethodColumn: nonZeroMsByMethod,
    roundingBoundary: diag.roundingBoundary,
    floorBoundary: diag.floorBoundary,
    msTruncationBoundary: diag.msTruncationBoundary,
  };
  files.set('prayer-diagnostics.json', JSON.stringify(diagOut, null, 1) + '\n');
  return files;
}

const isMain = process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href;
if (isMain) {
  const check = process.argv.includes('--check');
  const files = generatePrayer();
  process.exit(writeOrCheck(files, { check, owner: f => f.startsWith('prayer-') }));
}
