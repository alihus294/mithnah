#!/usr/bin/env node
// Time-zone golden fixtures from Node's Intl (ICU + its bundled IANA tzdata).
//
//   node gen-tz.mjs           regenerate tests/golden/tz-offsets.json + update SHA256SUMS
//   node gen-tz.mjs --check   regenerate in memory, compare with the committed file, exit 1 on any difference
//
// Zones = every zone used by the prayer-fixture cities (gen-prayer.mjs CITIES) + every zone in
// src/main/location/timezone-table.js + UTC. For each zone, every UTC-offset transition in
// [2026-01-01T00:00Z, 2031-01-01T00:00Z) is found (scan every 2 h, bisect to the second) and
// sampled at t-1h, t-1s, t, t+1h. Zones without transitions get mid-January / mid-July samples
// for every year. Only explicit timeZone options are used, so the process TZ is irrelevant.
// The result depends on Node's tzdata version, which is recorded in the fixture.

import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { CITIES, legacyRequire, writeOrCheck } from './gen-prayer.mjs';

const { TIMEZONES } = legacyRequire('location/timezone-table.js');

const START = Date.UTC(2026, 0, 1);
const END = Date.UTC(2031, 0, 1);
const STEP = 2 * 3600 * 1000;

const fmtCache = new Map();
function fmt(tz) {
  let f = fmtCache.get(tz);
  if (!f) {
    f = new Intl.DateTimeFormat('en-US', {
      timeZone: tz, hourCycle: 'h23', year: 'numeric', month: '2-digit', day: '2-digit',
      hour: '2-digit', minute: '2-digit', second: '2-digit', timeZoneName: 'longOffset',
    });
    fmtCache.set(tz, f);
  }
  return f;
}
// -> { offsetSeconds, local: 'YYYY-MM-DDTHH:MM:SS', offset: '+03:00' }
function info(tz, t) {
  const parts = Object.fromEntries(fmt(tz).formatToParts(new Date(t)).map(p => [p.type, p.value]));
  const name = parts.timeZoneName; // 'GMT', 'GMT+03:00', 'GMT-09:30', 'GMT+05:45'
  let off = 0, offStr = '+00:00';
  if (name !== 'GMT') {
    const m = /^GMT([+-])(\d{2}):(\d{2})(?::(\d{2}))?$/.exec(name);
    if (!m) throw new Error(`unexpected offset name ${name} for ${tz}`);
    off = (m[1] === '-' ? -1 : 1) * (Number(m[2]) * 3600 + Number(m[3]) * 60 + Number(m[4] || 0));
    offStr = name.slice(3);
  }
  const local = `${parts.year}-${parts.month}-${parts.day}T${parts.hour}:${parts.minute}:${parts.second}`;
  // Self-consistency: local wall time == UTC + offset.
  const back = Date.parse(local + 'Z') - off * 1000;
  if (back !== Math.floor(t / 1000) * 1000) throw new Error(`inconsistent Intl result for ${tz} at ${new Date(t).toISOString()}`);
  return { offsetSeconds: off, offset: offStr, local };
}

function sample(tz, t, label) {
  return { label, utc: new Date(t).toISOString(), ...info(tz, t) };
}

function transitions(tz) {
  const out = [];
  let prevT = START, prevOff = info(tz, START).offsetSeconds;
  for (let t = START + STEP; t <= END; t += STEP) {
    const off = info(tz, t).offsetSeconds;
    if (off !== prevOff) {
      // bisect on whole seconds: lo has prevOff, hi has off
      let lo = prevT / 1000, hi = t / 1000;
      while (hi - lo > 1) {
        const mid = Math.floor((lo + hi) / 2);
        if (info(tz, mid * 1000).offsetSeconds === prevOff) lo = mid; else hi = mid;
      }
      const at = hi * 1000;
      if (at < END) {
        out.push({
          utc: new Date(at).toISOString(), offsetBeforeSeconds: prevOff, offsetAfterSeconds: off,
          samples: [sample(tz, at - 3600e3, 't-1h'), sample(tz, at - 1000, 't-1s'), sample(tz, at, 't'), sample(tz, at + 3600e3, 't+1h')],
        });
      }
    }
    prevT = t; prevOff = off;
  }
  return out;
}

export function generateTz() {
  const zones = [...new Set(['UTC', ...CITIES.map(c => c.tz), ...Object.keys(TIMEZONES)])].sort();
  const lines = [];
  for (const tz of zones) {
    const tr = transitions(tz);
    const fixed = [];
    for (let y = 2026; y <= 2030; y++) {
      fixed.push(sample(tz, Date.UTC(y, 0, 15, 12), `${y}-01-15T12Z`), sample(tz, Date.UTC(y, 6, 15, 12), `${y}-07-15T12Z`));
    }
    lines.push(JSON.stringify({ zone: tz, transitionCount: tr.length, transitions: tr, samples: fixed }));
  }
  const head = {
    schema: 'mithnah-golden-tz/1',
    generator: 'tools/golden/gen-tz.mjs',
    node: process.versions.node, icu: process.versions.icu, tzdata: process.versions.tz,
    range: [new Date(START).toISOString(), new Date(END).toISOString()],
    note: 'offsetSeconds = local - UTC. Transition utc = first whole second with the new offset (scan 2h, bisect to 1s). local = wall clock (h23) at that instant. Source of truth is Node Intl with the tzdata version above; Windows/Qt zone data may differ (see NOTES.md).',
    zoneCount: zones.length,
  };
  const text = '{\n' + Object.entries(head).map(([k, v]) => JSON.stringify(k) + ':' + JSON.stringify(v)).join(',\n') +
    ',\n"zones":[\n' + lines.join(',\n') + '\n]\n}\n';
  return new Map([['tz-offsets.json', text]]);
}

const isMain = process.argv[1] && import.meta.url === pathToFileURL(path.resolve(process.argv[1])).href;
if (isMain) {
  const check = process.argv.includes('--check');
  process.exit(writeOrCheck(generateTz(), { check, owner: f => f.startsWith('tz-') }));
}
