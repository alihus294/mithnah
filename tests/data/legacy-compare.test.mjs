// Deep-compares content/data/*.json with the OLD modules' own exports (freshly require()d here; this file does not
// import the extractor, so the extractor is not compared with itself).
//   node --test tests/data/legacy-compare.test.mjs      (needs `npm ci` in tools/golden for adhan 4.4.3)
// Offline: nothing is downloaded. The extractor's own --check mode is run as the last test.
import test from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';
import path from 'node:path';
import fs from 'node:fs';
import zlib from 'node:zlib';

const REPO = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const require = createRequire(import.meta.url);
const goldenRequire = createRequire(path.join(REPO, 'tools', 'golden', 'package.json'));
{
  const ADHAN = goldenRequire.resolve('adhan');
  const Module = require('node:module');
  const orig = Module._resolveFilename;
  Module._resolveFilename = function (request, ...rest) { return request === 'adhan' ? ADHAN : orig.call(this, request, ...rest); };
}
// The old modules come from the frozen copy tests/fixtures/legacy-src (a missing file throws: the test fails, it never skips).
const LEGACY_MAIN = path.join(REPO, 'tests/fixtures/legacy-src/main');
const old = (rel) => require(path.join(LEGACY_MAIN, rel));
const data = (name) => JSON.parse(fs.readFileSync(path.join(REPO, 'content/data', name), 'utf8'));
const plain = (v) => JSON.parse(JSON.stringify(v));

test('events: 37, identical to hijri-events.js ALL (order and fields)', () => {
  const d = data('events.json');
  const ALL = old('shia-content/hijri-events.js').ALL;
  assert.equal(ALL.length, 37);
  assert.equal(d.count, 37);
  assert.deepStrictEqual(d.events, plain(ALL));
  assert.equal(new Set(d.events.map((e) => e.id)).size, 37, 'ids unique');
  for (const e of d.events) { assert.ok(e.month >= 1 && e.month <= 12 && e.day >= 1 && e.day <= 30, e.id); }
});

test('marjas: 13, identical to marja/index.js MARJAS', () => {
  const d = data('marjas.json');
  const { MARJAS } = old('marja/index.js');
  assert.equal(MARJAS.length, 13);
  assert.equal(d.count, 13);
  assert.deepStrictEqual(d.marjas, plain(MARJAS));
});

test('methods: 16 = Auto sentinel + 15; metadata equals listMethods(); params equal the factories and the golden fixtures', () => {
  const d = data('methods.json');
  const me = old('prayer-times/methods.js');
  assert.equal(me.METHODS.length, 15);
  assert.equal(d.count, 16);
  const listed = me.listMethods();
  assert.equal(listed.length, 16);
  assert.deepStrictEqual(d.methods.map(({ params, ...m }) => m), plain(listed));
  assert.equal(d.methods[0].id, 'Auto');
  assert.equal(d.methods[0].params, null);
  assert.deepStrictEqual(d.madhabs, plain(me.MADHABS));
  for (const m of me.METHODS) {
    const entry = d.methods.find((x) => x.id === m.id);
    const p = m.factory();
    for (const k of ['fajrAngle', 'ishaAngle', 'maghribAngle', 'ishaInterval', 'highLatitudeRule', 'polarCircleResolution', 'shafaq']) {
      assert.deepStrictEqual(entry.params[k], p[k], `${m.id}.${k}`);
    }
    assert.deepStrictEqual(entry.params.methodAdjustments, plain(p.methodAdjustments), `${m.id}.methodAdjustments`);
    // independent source: the params block of the Layer-1 golden fixture
    const g = JSON.parse(zlib.gunzipSync(fs.readFileSync(path.join(REPO, `tests/golden/prayer-${m.id}.json.gz`)))).params;
    for (const k of Object.keys(entry.params)) assert.deepStrictEqual(entry.params[k], g[k], `${m.id}.${k} vs golden`);
  }
  // the four Shia methods named in DIRECTOR-VERDICT section 3
  const P = (id) => d.methods.find((x) => x.id === id).params;
  assert.deepEqual([P('Jafari').fajrAngle, P('Jafari').ishaAngle, P('Jafari').maghribAngle], [16, 14, 4]);
  assert.deepEqual([P('JafariWide').fajrAngle, P('JafariWide').ishaAngle, P('JafariWide').maghribAngle], [18, 14, 4]);
  assert.deepEqual([P('QatifShia').fajrAngle, P('QatifShia').ishaInterval, P('QatifShia').maghribAngle], [15.5, 90, 4]);
  assert.deepEqual([P('Tehran').fajrAngle, P('Tehran').ishaAngle, P('Tehran').maghribAngle], [17.7, 14, 4.5]);
});

test('regions: boxes equal defaults.js REGIONS; priority + fallback replay tests/golden/legacy-auto-region.json', () => {
  const d = data('regions.json');
  const df = old('prayer-times/defaults.js');
  assert.deepStrictEqual(d.regions, plain(df.REGIONS));
  assert.deepStrictEqual(d.defaultLocation, plain(df.defaultConfig().location));
  assert.deepStrictEqual([...d.priority].sort(), d.regions.map((r) => r.id).sort(), 'priority is a permutation of the region ids');
  const detect = (lat, lng) => {
    for (const id of d.priority) {
      const r = d.regions.find((x) => x.id === id);
      if (lat >= r.latMin && lat <= r.latMax && lng >= r.lngMin && lng <= r.lngMax) return r;
    }
    return null;
  };
  const gold = JSON.parse(fs.readFileSync(path.join(REPO, 'tests/golden/legacy-auto-region.json'), 'utf8'));
  assert.deepStrictEqual(gold.regions, d.regions, 'golden fixture lists the same boxes');
  let n = 0;
  for (const [lat, lng, region, method] of gold.grid) {
    const r = detect(lat, lng);
    assert.equal(r ? r.id : null, region, `grid ${lat},${lng}`);
    assert.equal(r ? r.method : d.fallback.method, method, `grid method ${lat},${lng}`);
    n++;
  }
  for (const c of gold.named) {
    const r = detect(c.lat, c.lng);
    assert.equal(r ? r.id : null, c.region, c.id);
    assert.equal(r ? r.method : d.fallback.method, c.defaultMethodFor, c.id);
    n++;
  }
  assert.ok(n > 1000, `replayed ${n} points`);
});

test('tasbih: identical to tasbih.js', () => {
  assert.deepStrictEqual(data('tasbih.json').tasbih, plain(old('shia-content/tasbih.js').TASBIH_ZAHRA));
});

test('auto-content: tables equal the exports; data-driven pickAutoDeck equals the old function on every case', () => {
  const d = data('auto-content.json');
  const ac = old('auto-content.js');
  assert.deepStrictEqual(d.eventToDeck, plain(ac.EVENT_TO_DECK));
  assert.deepStrictEqual(d.weekdayFallback, plain(ac.WEEKDAY_FALLBACK));
  const events = data('events.json').events;
  const ids = new Set(events.map((e) => e.id));
  for (const k of Object.keys(d.eventToDeck)) assert.ok(ids.has(k), `eventToDeck key ${k} is an event id`);
  // deck ids exist in the old registries
  const dir = path.join(LEGACY_MAIN, 'shia-content/data');
  const ziyarat = new Set(old('shia-content/ziyarat.js').ALL.map((z) => z.id));
  const taqibat = new Set(old('shia-content/taqibat.js').ALL.map((z) => z.id));
  for (const t of [...Object.values(d.eventToDeck), ...Object.values(d.weekdayFallback), d.rules.ramadan.deck]) {
    if (t.kind === 'dua') assert.ok(fs.existsSync(path.join(dir, `${t.id}.json`)), `dua ${t.id}`);
    else if (t.kind === 'ziyarah') assert.ok(ziyarat.has(t.id), `ziyarah ${t.id}`);
    else if (t.kind === 'taqib') assert.ok(taqibat.has(t.id), `taqib ${t.id}`);
    else assert.fail(`kind ${t.kind}`);
  }
  const pick = (todays, now, hijri) => {
    if (Array.isArray(todays) && todays.length > 0) {
      const order = d.rules.kindPriority;
      const sorted = todays.slice().sort((a, b) => {
        const ai = order.indexOf(a.kind || 'significant'), bi = order.indexOf(b.kind || 'significant');
        return (ai < 0 ? 99 : ai) - (bi < 0 ? 99 : bi);
      });
      for (const ev of sorted) if (d.eventToDeck[ev.id]) return d.eventToDeck[ev.id];
    }
    if (hijri && hijri.month === d.rules.ramadan.month) return d.rules.ramadan.deck;
    return d.weekdayFallback[now.getDay()] || null;
  };
  let cases = 0;
  const groups = new Map();
  for (const e of events) { const k = `${e.month}/${e.day}`; (groups.get(k) || groups.set(k, []).get(k)).push(e); }
  const dayList = [[], ...events.map((e) => [e]), ...groups.values(), [{ id: 'x', kind: undefined }], [{ id: 'ashura', kind: 'bogus' }]];
  for (const todays of dayList) {
    for (let wd = 0; wd < 7; wd++) {
      for (const hijri of [null, { month: 9 }, { month: 1 }]) {
        const now = new Date(2026, 0, 4 + wd, 12); // 2026-01-04 is a Sunday
        assert.equal(now.getDay(), wd);
        assert.deepStrictEqual(pick(todays, now, hijri), ac.pickAutoDeck(todays, { now, hijri }), JSON.stringify([todays.map((e) => e.id), wd, hijri]));
        cases++;
      }
    }
  }
  assert.ok(cases > 800, `${cases} cases`);
});

test('aliases: every alias resolves through the old getDua(); display order equals the old listDuas() order', () => {
  const al = data('aliases.json');
  const idx = old('shia-content/index.js');
  assert.equal(al.count, 10);
  for (const [from, to] of Object.entries(al.duaIdAliases)) {
    const dk = idx.getDua(from);
    assert.ok(dk, `${from} resolves to a deck`);
    assert.equal(dk.id, to, from);
    assert.equal(idx.getDua(to).id, to);
  }
  assert.equal(idx.getDua('definitely-not-an-id'), null);
  const o = data('display-order.json');
  const all = idx.listDuas().map((x) => x.id);
  assert.equal(o.count, 51);
  const existing = new Set(all);
  const expectLegacy = o.legacyOrder.filter((id) => existing.has(id));
  assert.deepStrictEqual(all.slice(0, expectLegacy.length), expectLegacy, 'legacy ids come first, in LEGACY_ORDER order');
  const rest = all.slice(expectLegacy.length);
  assert.deepStrictEqual(rest, [...rest].sort(), 'the remaining ids are sorted by code unit');
  assert.equal(new Set(all).size, all.length);
});

test('places: presets and zone defaults in cities.json agree with the old SettingsOverlay / timezone-table', () => {
  const c = JSON.parse(fs.readFileSync(path.join(REPO, 'content/data/cities.json'), 'utf8'));
  const tz = old('location/timezone-table.js');
  assert.deepStrictEqual(Object.keys(c.zoneDefaults.zones).sort(), Object.keys(tz.TIMEZONES).sort());
  const places = JSON.parse(fs.readFileSync(path.join(REPO, 'tools/content/legacy-places.json'), 'utf8'));
  assert.equal(c.shortcuts.length, 16);
  assert.deepStrictEqual(c.shortcuts.map((s) => [s.id, s.ar]), places.presets.filter((p) => p.id !== 'custom').map((p) => [p.id, p.nameAr]));
  const byId = new Map(c.cities.map((r) => [r[0], r]));
  for (const [zone, id] of Object.entries(c.zoneDefaults.zones)) {
    assert.ok(byId.has(id), `${zone} -> ${id}`);
    // the old city list's spelling wins over the timezone table's when both name the same place (النجف الأشرف vs النجف)
    const listed = places.cities.find((x) => x.name === tz.TIMEZONES[zone].name);
    assert.equal(byId.get(id)[2], (listed || tz.TIMEZONES[zone]).nameAr, `${zone} Arabic name`);
  }
});

test('events-review.tsv covers every event with matching month/day', () => {
  const rows = fs.readFileSync(path.join(REPO, 'content/review/events-review.tsv'), 'utf8').trimEnd().split('\n').map((l) => l.split('\t'));
  const [head, ...body] = rows;
  const col = (n) => head.indexOf(n);
  const events = data('events.json').events;
  const byId = new Map(body.map((r) => [r[col('id')], r]));
  for (const e of events) {
    const r = byId.get(e.id);
    assert.ok(r, e.id);
    assert.equal(Number(r[col('month')]), e.month, e.id);
    assert.equal(Number(r[col('day')]), e.day, e.id);
  }
  const flagged = body.filter((r) => r[col('status')] === 'FLAG').map((r) => r[col('id')]).sort();
  assert.deepStrictEqual(flagged, ['imam-hadi-shahadah', 'imam-sajjad-birth', 'masumah-shahadah', 'prophet-hijra']);
  assert.ok(body.some((r) => r[col('id')] === 'imam-askari-shahadah' && r[col('status')] === 'MISSING'));
});

test('extract-legacy.mjs --check: committed files equal a fresh extraction', () => {
  const r = spawnSync(process.execPath, [path.join(REPO, 'tools/content/extract-legacy.mjs'), '--check'], { encoding: 'utf8' });
  assert.equal(r.status, 0, r.stdout + r.stderr);
});
