#!/usr/bin/env node
// Layer 2 golden fixtures: the OLD Electron calculator itself (src/main/prayer-times/*.js, loaded
// unmodified, with `require('adhan')` redirected to the pinned adhan 4.4.3 in tools/golden).
//
//   node gen-legacy.mjs           regenerate tests/golden/legacy-*.json + update SHA256SUMS
//   node gen-legacy.mjs --check   regenerate in memory, compare with the committed files, exit 1 on any difference
//
// The legacy code works in MACHINE-LOCAL time (a mosque PC runs in the mosque's zone). To make the
// fixtures independent of the TZ this script is started under, every case names its machine zone
// (`machineTz`, normally the city's IANA zone) and the script sets process.env.TZ to it before
// calling the old code (Node re-reads TZ on assignment). Civil dates are handed over as local noon.

import os from 'node:os';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import {
  ADHAN_VERSION, CITIES, METHOD_IDS, legacyRequire, writeOrCheck, civilAddDays,
} from './gen-prayer.mjs';

const { calculateForDate } = legacyRequire('prayer-times/calculator.js');
const { detectRegion, defaultMethodFor, REGIONS } = legacyRequire('prayer-times/defaults.js');
const { makeCache } = legacyRequire('prayer-times/cache.js');
const prayerIndex = legacyRequire('prayer-times/index.js');

const city = id => { const c = CITIES.find(x => x.id === id); if (!c) throw new Error(id); return c; };

function withTz(tz, fn) {
  const prev = process.env.TZ;
  process.env.TZ = tz;
  try {
    // Sanity: the zone really took effect (offset of a fixed instant must match Intl).
    const probe = new Date(Date.UTC(2027, 0, 15, 12));
    const intl = new Intl.DateTimeFormat('en-US', { timeZone: tz, hour: '2-digit', hourCycle: 'h23', minute: '2-digit' }).format(probe);
    const local = `${String(probe.getHours()).padStart(2, '0')}:${String(probe.getMinutes()).padStart(2, '0')}`;
    if (intl !== local) throw new Error(`process.env.TZ=${tz} did not take effect (${intl} vs ${local})`);
    return fn();
  } finally {
    if (prev === undefined) delete process.env.TZ; else process.env.TZ = prev;
  }
}

// Local noon of a civil date in the CURRENT process TZ (must be called inside withTz).
function localNoon(ymd) {
  const [y, m, d] = ymd.split('-').map(Number);
  return new Date(y, m - 1, d, 12, 0, 0, 0);
}
// Local wall-clock instant (inside withTz).
function localAt(ymd, h, mi = 0, s = 0, ms = 0) {
  const [y, m, d] = ymd.split('-').map(Number);
  return new Date(y, m - 1, d, h, mi, s, ms);
}

function errInfo(e) {
  return { name: e && e.name, code: (e && e.code) ?? null, message: String(e && e.message) };
}
function calc(args) {
  try {
    const r = calculateForDate(args);
    return { legacyDateField: r.date, method: r.method, madhab: r.madhab, timesIso: r.timesIso };
  } catch (e) {
    return { error: errInfo(e) };
  }
}
const num = v => (typeof v === 'number' && !Number.isFinite(v) ? String(v) : v); // NaN/Infinity -> string in JSON

const SUBSET_CITIES = ['najaf', 'karbala', 'qom', 'mashhad', 'tehran', 'ahsa', 'qatif', 'manama', 'kuwait',
  'beirut', 'damascus', 'london', 'helsinki', 'newyork', 'sydney', 'auckland', 'honolulu', 'kiritimati'];
const SUBSET_DATES = (() => {
  const s = new Set();
  for (let i = 0; i <= 24; i++) s.add(civilAddDays('2026-03-01', i * 30)); // ~monthly over 2 years
  for (const d of ['2026-03-29', '2026-10-25', '2026-11-01', '2027-03-14', '2027-04-02', '2027-09-26',
                   '2028-02-28', '2028-02-29', '2028-03-01', '2026-06-21', '2026-12-21']) s.add(d);
  return [...s].sort();
})();

function meta(kind, extra = {}) {
  return {
    schema: `mithnah-golden-legacy-${kind}/1`,
    generator: 'tools/golden/gen-legacy.mjs',
    source: 'src/main/prayer-times/{calculator,methods,defaults,cache,index}.js (unmodified), adhan ' + ADHAN_VERSION,
    conventions: 'Inputs: civil date + machineTz; the old code receives a Date at LOCAL NOON of that date with process TZ = machineTz. Outputs are the old code\'s own toISOString() values (UTC). legacyDateField = calculateForDate().date (local midnight as UTC ISO; TZ-dependent by design). Non-finite numeric inputs are written as strings ("NaN").',
    ...extra,
  };
}

function genCalc() {
  const cases = [];
  for (const id of SUBSET_CITIES) {
    const c = city(id);
    withTz(c.tz, () => {
      for (const method of METHOD_IDS) {
        for (const madhab of ['Shafi', 'Hanafi']) {
          if (madhab === 'Hanafi' && !['Jafari', 'Tehran', 'MuslimWorldLeague'].includes(method)) continue;
          for (const ymd of SUBSET_DATES) {
            const out = calc({ lat: c.lat, lng: c.lng, date: localNoon(ymd), method, madhab });
            cases.push({ city: id, lat: c.lat, lng: c.lng, machineTz: c.tz, date: ymd, method, madhab, ...out });
          }
        }
      }
    });
  }
  // Same coordinates on a machine whose zone differs from the city's: the legacy code uses the
  // MACHINE's civil date, so these document that dependency.
  for (const [id, tz] of [['najaf', 'UTC'], ['najaf', 'America/New_York'], ['kiritimati', 'UTC'], ['auckland', 'UTC']]) {
    const c = city(id);
    withTz(tz, () => {
      for (const ymd of ['2026-06-21', '2026-12-21', '2028-02-29']) {
        cases.push({ city: id, lat: c.lat, lng: c.lng, machineTz: tz, date: ymd, method: 'Jafari', madhab: 'Shafi',
          ...calc({ lat: c.lat, lng: c.lng, date: localNoon(ymd), method: 'Jafari', madhab: 'Shafi' }) });
      }
    });
  }
  return { ...meta('calc', { note: 'calculateForDate() over a representative subset: all 15 methods, Shafi (Hanafi for 3 methods), includes shar\'i midnight = (maghrib + next-day fajr)/2.' }), cases };
}

function genMaghribDelay() {
  const delays = [0, 1, 2, 5, 10, 13, 15, 17, 20, 25, 30, 45, 59, 60, -1, -5, 0.4, 2.4, 2.5, 2.6, 61, 90, NaN, Infinity];
  const cases = [];
  for (const id of ['najaf', 'qatif', 'tehran', 'london', 'auckland']) {
    const c = city(id);
    withTz(c.tz, () => {
      for (const method of ['Jafari', 'QatifShia', 'Tehran', 'MuslimWorldLeague']) {
        for (const ymd of ['2026-06-21', '2026-12-21', '2027-03-20', '2028-02-29']) {
          for (const d of delays) {
            cases.push({ city: id, lat: c.lat, lng: c.lng, machineTz: c.tz, date: ymd, method, madhab: 'Shafi', maghribDelayMinutes: num(d),
              ...calc({ lat: c.lat, lng: c.lng, date: localNoon(ymd), method, madhab: 'Shafi', maghribDelayMinutes: d }) });
          }
        }
      }
    });
  }
  // Full integer sweep 0..60 for one city/method/date.
  withTz('Asia/Baghdad', () => {
    const c = city('najaf');
    for (let d = 0; d <= 60; d++) {
      cases.push({ city: 'najaf', lat: c.lat, lng: c.lng, machineTz: c.tz, date: '2026-09-23', method: 'Jafari', madhab: 'Shafi', maghribDelayMinutes: d,
        ...calc({ lat: c.lat, lng: c.lng, date: localNoon('2026-09-23'), method: 'Jafari', madhab: 'Shafi', maghribDelayMinutes: d }) });
    }
  });
  return { ...meta('maghrib-delay', { note: 'maghribDelayMinutes is applied by calculator.js only when finite and > 0, as Math.round(n) minutes, AFTER shar\'i midnight is computed. Values outside 0..60 are NOT clamped by the calculator (config.js clamps them on load/save); they are included to pin calculator behaviour.' }), cases };
}

function genAdjustments() {
  const sets = [
    { fajr: -2, sunrise: 1, dhuhr: 3, asr: -1, maghrib: 2, isha: 5 },
    { fajr: 1 }, { sunrise: -1 }, { dhuhr: 2 }, { asr: 4 }, { maghrib: 3 }, { isha: -3 },
    { fajr: 60, sunrise: 60, dhuhr: 60, asr: 60, maghrib: 60, isha: 60 },
    { fajr: -60, sunrise: -60, dhuhr: -60, asr: -60, maghrib: -60, isha: -60 },
    { fajr: 0, sunrise: 0, dhuhr: 0, asr: 0, maghrib: 0, isha: 0 },
  ];
  const cases = [];
  for (const id of ['najaf', 'qom', 'ahsa', 'london', 'sydney']) {
    const c = city(id);
    withTz(c.tz, () => {
      for (const method of ['Jafari', 'JafariWide', 'Tehran', 'Dubai']) {
        for (const ymd of ['2026-06-21', '2026-12-21', '2028-02-29']) {
          for (const adj of sets) {
            for (const delay of [0, 15]) {
              cases.push({ city: id, lat: c.lat, lng: c.lng, machineTz: c.tz, date: ymd, method, madhab: 'Shafi', adjustmentsMinutes: adj, maghribDelayMinutes: delay,
                ...calc({ lat: c.lat, lng: c.lng, date: localNoon(ymd), method, madhab: 'Shafi', adjustmentsMinutes: adj, maghribDelayMinutes: delay }) });
            }
          }
        }
      }
    });
  }
  return { ...meta('adjustments', { note: 'adjustmentsMinutes are adhan per-prayer adjustments (added to adhan methodAdjustments, before rounding). Shar\'i midnight uses the ADJUSTED maghrib and the ADJUSTED next-day fajr; maghribDelayMinutes is added afterwards.' }), cases };
}

function genPolar() {
  const lats = [64.9999, 65, 65.0001, 66, 66.5, 69.6492, 70, 78.2232, 89.9, 90, -64.9999, -65, -65.0001, -70, -90, 90.0001, -90.0001];
  const cases = [];
  withTz('UTC', () => {
    for (const lat of lats) {
      for (const method of ['Jafari', 'QatifShia', 'MuslimWorldLeague', 'MoonsightingCommittee']) {
        for (const ymd of ['2026-03-20', '2026-06-21', '2026-12-21']) {
          cases.push({ lat, lng: 18.9553, machineTz: 'UTC', date: ymd, method, madhab: 'Shafi',
            ...calc({ lat, lng: 18.9553, date: localNoon(ymd), method, madhab: 'Shafi' }) });
        }
      }
    }
    // Other input validation paths.
    const bad = [
      { lat: 32, lng: 180 }, { lat: 32, lng: 180.0001 }, { lat: 32, lng: -180 }, { lat: 32, lng: -180.0001 },
      { lat: NaN, lng: 44 }, { lat: 32, lng: NaN }, { lat: '32', lng: 44 }, { lat: Infinity, lng: 44 },
    ];
    for (const b of bad) {
      cases.push({ lat: num(b.lat), lng: num(b.lng), machineTz: 'UTC', date: '2026-06-21', method: 'Jafari', madhab: 'Shafi',
        ...calc({ lat: b.lat, lng: b.lng, date: localNoon('2026-06-21'), method: 'Jafari', madhab: 'Shafi' }) });
    }
    for (const method of ['Foo', 'Auto', '', 'jafari']) {
      cases.push({ lat: 32.0256, lng: 44.3269, machineTz: 'UTC', date: '2026-06-21', method, madhab: 'Shafi',
        ...calc({ lat: 32.0256, lng: 44.3269, date: localNoon('2026-06-21'), method, madhab: 'Shafi' }) });
    }
    cases.push({ lat: 32.0256, lng: 44.3269, machineTz: 'UTC', date: 'not-a-date', method: 'Jafari', madhab: 'Shafi',
      ...calc({ lat: 32.0256, lng: 44.3269, date: 'not-a-date', method: 'Jafari', madhab: 'Shafi' }) });
    cases.push({ lat: 32.0256, lng: 44.3269, machineTz: 'UTC', date: '2026-06-21', method: 'Jafari', madhab: 'hanafi (lowercase -> Shafi)',
      ...calc({ lat: 32.0256, lng: 44.3269, date: localNoon('2026-06-21'), method: 'Jafari', madhab: 'hanafi' }) });
  });
  return { ...meta('polar', { note: 'Polar guard: |lat| > 65 throws POLAR_LAT unless method is MoonsightingCommittee; lat exactly 65 passes. Error objects record name/code/message from the old code. Inside the guard the calculation may still fail with INVALID_RESULT. method "Auto" reaching calculateForDate is a TypeError in the old code (no factory) - recorded as-is.' }), cases };
}

function genAutoRegion() {
  const named = [];
  const pts = [];
  for (const c of CITIES) pts.push([c.id, c.lat, c.lng]);
  for (const r of REGIONS) {
    for (const [tag, lat, lng] of [
      ['minmin', r.latMin, r.lngMin], ['maxmax', r.latMax, r.lngMax], ['minmax', r.latMin, r.lngMax], ['maxmin', r.latMax, r.lngMin],
      ['below', r.latMin - 1e-9, (r.lngMin + r.lngMax) / 2], ['above', r.latMax + 1e-9, (r.lngMin + r.lngMax) / 2],
      ['west', (r.latMin + r.latMax) / 2, r.lngMin - 1e-9], ['east', (r.latMin + r.latMax) / 2, r.lngMax + 1e-9],
      ['centre', (r.latMin + r.latMax) / 2, (r.lngMin + r.lngMax) / 2],
    ]) pts.push([`${r.id}:${tag}`, lat, lng]);
  }
  for (const [id, lat, lng] of pts) {
    const reg = detectRegion(lat, lng);
    named.push({ id, lat, lng, region: reg ? reg.id : null, defaultMethodFor: defaultMethodFor(lat, lng) });
  }
  // Grid sweep over the whole Middle East box, 0.5 degree steps: [lat, lng, regionId|null, method].
  const grid = [];
  for (let lat = 10; lat <= 45.0001; lat += 0.5) {
    for (let lng = 30; lng <= 66.0001; lng += 0.5) {
      const la = Math.round(lat * 2) / 2, ln = Math.round(lng * 2) / 2;
      const reg = detectRegion(la, ln);
      grid.push([la, ln, reg ? reg.id : null, defaultMethodFor(la, ln)]);
    }
  }
  // End-to-end: config.method = 'Auto' through the old cache (fresh cache per case).
  const autoCalc = [];
  for (const id of ['najaf', 'qom', 'ahsa', 'qatif', 'manama', 'kuwait', 'doha', 'dubai', 'beirut', 'damascus', 'baku', 'london', 'karachi']) {
    const c = city(id);
    withTz(c.tz, () => {
      for (const ymd of ['2026-06-21', '2026-12-21']) {
        const cfg = { method: 'Auto', madhab: 'Shafi', location: { lat: c.lat, lng: c.lng }, maghribDelayMinutes: 0,
          adjustmentsMinutes: { fajr: 0, sunrise: 0, dhuhr: 0, asr: 0, maghrib: 0, isha: 0 } };
        const r = makeCache().get(cfg, localNoon(ymd));
        autoCalc.push({ city: id, lat: c.lat, lng: c.lng, machineTz: c.tz, date: ymd, resolvedMethod: r.method, timesIso: r.timesIso });
      }
    });
  }
  return { ...meta('auto-region', { note: 'detectRegion()/defaultMethodFor() from defaults.js (inclusive bounding boxes, REGION_PRIORITY order). grid rows: [lat, lng, regionId|null, method]. autoCalc: method "Auto" resolved by cache.js and calculated.', regions: REGIONS }), named, grid, autoCalc };
}

async function genNextPrayer() {
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'mithnah-golden-'));
  const cases = [];
  try {
    for (const id of ['najaf', 'qatif', 'tehran', 'london', 'helsinki', 'auckland', 'kiritimati', 'newyork']) {
      const c = city(id);
      for (const ymd of ['2026-06-21', '2026-12-21', '2027-03-14', '2028-02-29']) {
        for (const delay of [0, 15]) {
          // Build the "now" list first from today's times (same TZ, same config).
          const nows = withTz(c.tz, () => {
            const today = calculateForDate({ lat: c.lat, lng: c.lng, date: localNoon(ymd), method: 'Jafari', madhab: 'Shafi', maghribDelayMinutes: delay });
            const list = [];
            for (const k of ['fajr', 'sunrise', 'dhuhr', 'asr', 'maghrib', 'isha', 'midnight']) {
              const t = today.times[k].getTime();
              list.push([`${k}-1ms`, t - 1], [k, t], [`${k}+1ms`, t + 1]);
            }
            list.push(['local00:00:00.000', localAt(ymd, 0).getTime()], ['local00:30', localAt(ymd, 0, 30).getTime()],
                      ['local03:00', localAt(ymd, 3).getTime()], ['local12:00', localAt(ymd, 12).getTime()],
                      ['local23:59:59.999', localAt(ymd, 23, 59, 59, 999).getTime()]);
            return list;
          });
          for (const [label, t] of nows) {
            // Fresh module state + fresh cache per case: the old cache is keyed by UTC day but
            // computes by local day, so a shared cache would make results depend on call order.
            prayerIndex._reset();
            const dir = path.join(tmp, `${cases.length}`);
            fs.mkdirSync(dir);
            process.env.TZ = c.tz;
            await prayerIndex.init(dir);
            await prayerIndex.setConfig({ location: { lat: c.lat, lng: c.lng, name: id }, method: 'Jafari', madhab: 'Shafi',
              maghribDelayMinutes: delay });
            const r = withTz(c.tz, () => prayerIndex.getTodayAndNext(new Date(t)));
            cases.push({ city: id, lat: c.lat, lng: c.lng, machineTz: c.tz, date: ymd, method: 'Jafari', maghribDelayMinutes: delay,
              nowLabel: label, now: new Date(t).toISOString(), todayDate: r.today.date, todayTimesIso: r.today.timesIso, next: r.next });
          }
        }
      }
    }
  } finally {
    prayerIndex._reset();
    delete process.env.TZ;
    fs.rmSync(tmp, { recursive: true, force: true });
  }
  return { ...meta('next-prayer', { note: 'prayer-times/index.js getTodayAndNext(now) with a fresh cache per case. Sequence fajr,sunrise,dhuhr,maghrib,midnight; first time >= now wins; none left -> tomorrow fajr with nextDay:true. "today" is the machine-local civil date of now. Labels like "maghrib" are taken from calculateForDate on the input date (maghrib includes the delay).' }), cases };
}

export async function generateLegacy() {
  const origTz = process.env.TZ;
  const files = new Map();
  // Top-level keys one per line; arrays one element per line (diff-friendly, compact).
  const put = (name, obj) => files.set(name, '{\n' + Object.entries(obj).map(([k, v]) => JSON.stringify(k) + ':' +
    (Array.isArray(v) ? '[\n' + v.map(x => JSON.stringify(x)).join(',\n') + '\n]' : JSON.stringify(v))).join(',\n') + '\n}\n');
  put('legacy-calc.json', genCalc());
  put('legacy-maghrib-delay.json', genMaghribDelay());
  put('legacy-adjustments.json', genAdjustments());
  put('legacy-polar.json', genPolar());
  put('legacy-auto-region.json', genAutoRegion());
  put('legacy-next-prayer.json', await genNextPrayer());
  if (origTz === undefined) delete process.env.TZ; else process.env.TZ = origTz;
  return files;
}

const isMain = process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href;
if (isMain) {
  const check = process.argv.includes('--check');
  const files = await generateLegacy();
  process.exit(writeOrCheck(files, { check, owner: f => f.startsWith('legacy-') }));
}
