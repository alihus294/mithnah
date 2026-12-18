#!/usr/bin/env node
// Mechanical extraction of the old Electron app's static data into content/data/*.json.
//
//   node tools/content/extract-legacy.mjs           write content/data/*.json and tools/content/legacy-places.json
//   node tools/content/extract-legacy.mjs --check  re-extract in memory, compare with the committed files, exit 1 on any difference
//
// Nothing is corrected here: values, order and wording (including known-wrong descriptions) are copied as they are.
// Exported values are read by require()-ing the unmodified old modules, which are read from the frozen copy
// tests/fixtures/legacy-src (byte for byte what the tag legacy-electron has under src/; the Electron-era src/ tree itself is never read).
// The `path` strings recorded in the output ("src/main/...") are provenance names, not paths this script opens. Values the old
// modules keep private (REGION_PRIORITY, LEGACY_ORDER, DUA_ID_ALIASES, the 16 settings presets) are read from the
// source text by locating the `const NAME = <literal>` and evaluating only that literal in an empty vm context.
//
// adhan: the old methods.js does require('adhan'); it is redirected to the pinned copy in tools/golden/node_modules
// (same trick as tools/golden/gen-prayer.mjs). Run `npm ci` in tools/golden first.

import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import path from 'node:path';
import fs from 'node:fs';
import vm from 'node:vm';
import crypto from 'node:crypto';

const HERE = path.dirname(fileURLToPath(import.meta.url));
export const REPO = path.resolve(HERE, '..', '..');
const LEGACY = path.join(REPO, 'tests', 'fixtures', 'legacy-src');
const OLD = path.join(LEGACY, 'main');
const OUT = path.join(REPO, 'content', 'data');
const PLACES_OUT = path.join(HERE, 'legacy-places.json');
const require = createRequire(import.meta.url);

// ---- adhan redirect ---------------------------------------------------------------------------
const goldenRequire = createRequire(path.join(REPO, 'tools', 'golden', 'package.json'));
const ADHAN_MAIN = goldenRequire.resolve('adhan');
const adhanPkg = JSON.parse(fs.readFileSync(path.join(path.dirname(ADHAN_MAIN), '..', '..', 'package.json'), 'utf8'));
if (adhanPkg.version !== '4.4.3') throw new Error(`adhan ${adhanPkg.version} found, expected 4.4.3 (run npm ci in tools/golden)`);
{
  const Module = require('node:module');
  const orig = Module._resolveFilename;
  Module._resolveFilename = function (request, ...rest) {
    if (request === 'adhan') return ADHAN_MAIN;
    return orig.call(this, request, ...rest);
  };
}

// ---- helpers ----------------------------------------------------------------------------------
// rel is a provenance name ("src/main/x.js"); the bytes come from the frozen copy ("main/x.js" under LEGACY). A missing file throws (hard requirement).
const rd = (rel) => fs.readFileSync(path.join(LEGACY, rel.replace(/^src\//, '')), 'utf8');
const sha256 = (s) => crypto.createHash('sha256').update(s).digest('hex');
const clone = (v) => JSON.parse(JSON.stringify(v));

// Returns the evaluated literal that follows `const <name> =` in `src` (object/array literal, optionally wrapped in
// Object.freeze( ... )). A small scanner that respects string literals and comments finds the matching bracket.
export function readConstLiteral(src, name) {
  const m = new RegExp(`\\bconst\\s+${name}\\s*=\\s*`).exec(src);
  if (!m) throw new Error(`const ${name} not found`);
  let i = m.index + m[0].length;
  if (src.startsWith('Object.freeze(', i)) i += 'Object.freeze('.length;
  const open = src[i];
  if (open !== '[' && open !== '{') throw new Error(`const ${name}: expected a literal at offset ${i}`);
  const close = open === '[' ? ']' : '}';
  let depth = 0, j = i, quote = null;
  for (; j < src.length; j++) {
    const c = src[j];
    if (quote) {
      if (c === '\\') j++;
      else if (c === quote) quote = null;
      continue;
    }
    if (c === '/' && src[j + 1] === '/') { j = src.indexOf('\n', j); if (j < 0) break; continue; }
    if (c === '/' && src[j + 1] === '*') { j = src.indexOf('*/', j) + 1; continue; }
    if (c === "'" || c === '"' || c === '`') { quote = c; continue; }
    if (c === open) depth++;
    else if (c === close && --depth === 0) break;
  }
  if (depth !== 0) throw new Error(`const ${name}: unbalanced literal`);
  const text = src.slice(i, j + 1);
  return vm.runInNewContext(`(${text})`, Object.create(null), { timeout: 1000 });
}

const SRC = {
  events: 'src/main/shia-content/hijri-events.js',
  marjas: 'src/main/marja/index.js',
  methods: 'src/main/prayer-times/methods.js',
  defaults: 'src/main/prayer-times/defaults.js',
  tasbih: 'src/main/shia-content/tasbih.js',
  auto: 'src/main/auto-content.js',
  duas: 'src/main/shia-content/duas.js',
  shiaIndex: 'src/main/shia-content/index.js',
  cities: 'src/main/location/cities.js',
  tzTable: 'src/main/location/timezone-table.js',
  settings: 'src/renderer/components/SettingsOverlay.jsx',
};
const fileHashes = () => Object.fromEntries(Object.entries(SRC).map(([k, rel]) => [k, { path: rel, sha256: sha256(rd(rel)) }]));

function header(kind, sources, extra = {}) {
  return {
    schema: `mithnah-data-${kind}/1`,
    generator: 'tools/content/extract-legacy.mjs',
    note: 'Mechanical copy of the legacy Electron module(s) named in "sources". No value corrected; doubts are listed in content/review/.',
    sources: sources.map((k) => fileHashes()[k]),
    ...extra,
  };
}

// ---- extraction -------------------------------------------------------------------------------
export function extractAll() {
  const out = {};

  // events (37) ---------------------------------------------------------------------------------
  const ev = require(path.join(OLD, 'shia-content/hijri-events.js'));
  out['events.json'] = { ...header('events', ['events']), count: ev.ALL.length, events: clone(ev.ALL) };

  // marjas (13) ---------------------------------------------------------------------------------
  const mj = require(path.join(OLD, 'marja/index.js'));
  out['marjas.json'] = { ...header('marjas', ['marjas']), count: mj.MARJAS.length, marjas: clone(mj.MARJAS) };

  // methods (Auto + 15) -------------------------------------------------------------------------
  const me = require(path.join(OLD, 'prayer-times/methods.js'));
  const list = me.listMethods(); // [Auto, ...15]
  const methods = list.map((m) => {
    const entry = clone(m);
    const real = me.METHODS.find((x) => x.id === m.id);
    if (real) {
      const p = real.factory();
      entry.params = clone({
        fajrAngle: p.fajrAngle, ishaAngle: p.ishaAngle, maghribAngle: p.maghribAngle, ishaInterval: p.ishaInterval,
        highLatitudeRule: p.highLatitudeRule, polarCircleResolution: p.polarCircleResolution, shafaq: p.shafaq,
        methodAdjustments: p.methodAdjustments,
      });
    } else {
      entry.params = null; // 'Auto' is a sentinel: resolved per location through regions.json
    }
    return entry;
  });
  out['methods.json'] = {
    ...header('methods', ['methods'], {
      note2: '"count" is 16 = the Auto sentinel + 15 concrete methods. "params" = the resolved adhan 4.4.3 CalculationParameters of each factory (compare tests/golden/prayer-<id>.json.gz). Descriptions are copied verbatim, including known-wrong ones (UmmAlQura "120 min in Ramadan"; QatifShia "after maghrib").',
    }),
    count: methods.length,
    methods,
    madhabs: clone(me.MADHABS),
  };

  // regions ------------------------------------------------------------------------------------
  const df = require(path.join(OLD, 'prayer-times/defaults.js'));
  const defSrc = rd(SRC.defaults);
  const priority = readConstLiteral(defSrc, 'REGION_PRIORITY');
  const fallbackCfg = df.defaultConfig();
  out['regions.json'] = {
    ...header('regions', ['defaults'], {
      note2: 'Inclusive lat/lng boxes. detectRegion(lat,lng): walk "priority" in order, return the first region whose box contains the point (lat >= latMin && lat <= latMax && lng >= lngMin && lng <= lngMax); none -> "fallback". Order matters (small states before large neighbours). Replayed against tests/golden/legacy-auto-region.json by tests/data.',
    }),
    regions: clone(df.REGIONS),
    priority,
    fallback: { method: df.defaultMethodFor(0, 0), fiqh: df.defaultFiqhFor(0, 0) },
    defaultLocation: clone(fallbackCfg.location),
  };

  // tasbih -------------------------------------------------------------------------------------
  const tb = require(path.join(OLD, 'shia-content/tasbih.js'));
  out['tasbih.json'] = { ...header('tasbih', ['tasbih']), tasbih: clone(tb.TASBIH_ZAHRA) };

  // auto-content -------------------------------------------------------------------------------
  const ac = require(path.join(OLD, 'auto-content.js'));
  const acSrc = rd(SRC.auto);
  // Inline rules of pickAutoDeck() that have no named constant. Transcribed by hand from auto-content.js
  // (kind order array, Ramadan month); tests/data replays pickAutoDeck over every event x weekday x Ramadan case.
  const kindOrderMatch = /const order = (\[[^\]]*\]);/.exec(acSrc);
  const ramadanMatch = /hijri\.month === (\d+)/.exec(acSrc);
  const ramadanDeckMatch = /hijri\.month === \d+\) \{\s*return (\{[^}]*\});/.exec(acSrc);
  if (!kindOrderMatch || !ramadanMatch || !ramadanDeckMatch) throw new Error('pickAutoDeck inline rules not found in auto-content.js');
  out['auto-content.json'] = {
    ...header('auto-content', ['auto'], {
      note2: 'eventToDeck and weekdayFallback are the exported tables (weekday keys 0=Sunday .. 6=Saturday, JS getDay()). "rules" are the inline constants of pickAutoDeck(): (1) among today\'s events sorted by kindPriority (unknown kind sorts last, a missing kind counts as "significant") the first one present in eventToDeck wins; (2) else Hijri month ramadan.month -> ramadan.deck; (3) else weekdayFallback[getDay()].',
    }),
    eventToDeck: clone(ac.EVENT_TO_DECK),
    weekdayFallback: clone(ac.WEEKDAY_FALLBACK),
    rules: {
      kindPriority: vm.runInNewContext(kindOrderMatch[1], Object.create(null)),
      ramadan: { month: Number(ramadanMatch[1]), deck: vm.runInNewContext(`(${ramadanDeckMatch[1]})`, Object.create(null)) },
    },
  };

  // aliases ------------------------------------------------------------------------------------
  const aliases = readConstLiteral(rd(SRC.shiaIndex), 'DUA_ID_ALIASES');
  out['aliases.json'] = { ...header('aliases', ['shiaIndex']), count: Object.keys(aliases).length, duaIdAliases: clone(aliases) };

  // display order ------------------------------------------------------------------------------
  const legacyOrder = readConstLiteral(rd(SRC.duas), 'LEGACY_ORDER');
  out['display-order.json'] = {
    ...header('display-order', ['duas'], {
      note2: 'duas.js builds the picker order as: LEGACY_ORDER entries that exist as decks (in this order), then every remaining deck id sorted with the default JS sort (UTF-16 code-unit order). "legacyOrder" is the explicit list, unfiltered.',
    }),
    count: legacyOrder.length,
    legacyOrder,
    remainingRule: 'sorted-by-id-code-unit',
  };

  return out;
}

// legacy places: raw input of tools/content/build-cities.py (kept out of content/ because it ships nothing) --------
export function extractLegacyPlaces() {
  const ci = require(path.join(OLD, 'location/cities.js'));
  const tz = require(path.join(OLD, 'location/timezone-table.js'));
  const presets = readConstLiteral(rd(SRC.settings), 'CITIES');
  return {
    schema: 'mithnah-legacy-places/1',
    generator: 'tools/content/extract-legacy.mjs',
    note: 'Raw copy of the OLD place data, input of tools/content/build-cities.py. The old coordinates are known-wrong for Karaj, Tyre, Hail, Kerman, Ahvaz and are NOT used for the new cities.json; only names and Arabic spellings are used (see legacy-geoname-map.json).',
    sources: ['cities', 'tzTable', 'settings'].map((k) => fileHashes()[k]),
    cities: clone(ci.CITIES),
    presets: clone(presets),
    timezoneTable: clone(tz.TIMEZONES),
    globalFallback: clone(tz.GLOBAL_FALLBACK),
  };
}

const fmt = (o) => JSON.stringify(o, null, 2) + '\n';

function main() {
  const check = process.argv.includes('--check');
  const files = extractAll();
  files['__places__'] = extractLegacyPlaces();
  let bad = 0;
  for (const [name, obj] of Object.entries(files)) {
    const dest = name === '__places__' ? PLACES_OUT : path.join(OUT, name);
    const text = fmt(obj);
    if (check) {
      const have = fs.existsSync(dest) ? fs.readFileSync(dest, 'utf8') : null;
      if (have !== text) { console.error(`DIFF  ${path.relative(REPO, dest)}`); bad++; } else console.log(`ok    ${path.relative(REPO, dest)}`);
    } else {
      fs.mkdirSync(path.dirname(dest), { recursive: true });
      fs.writeFileSync(dest, text);
      console.log(`wrote ${path.relative(REPO, dest)} (${Buffer.byteLength(text)} bytes)`);
    }
  }
  if (bad) process.exit(1);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) main();
