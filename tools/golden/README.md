# tools/golden: golden fixture generators

These scripts produce the committed fixtures in `tests/golden/` that the C++ core is tested against. They are Node scripts (Node 24 was used, but any Node with full ICU should work) with one dependency: `adhan`, pinned to exactly 4.4.3 (no caret) in `package.json` and `package-lock.json`.

```sh
cd tools/golden && npm ci
node gen-prayer.mjs     # Layer 1: raw adhan 4.4.3          -> tests/golden/prayer-*.json.gz, prayer-diagnostics.json
node gen-legacy.mjs     # Layer 2: the old calculator.js    -> tests/golden/legacy-*.json
node gen-tz.mjs         # Intl offsets around transitions  -> tests/golden/tz-offsets.json
```

Each generator rewrites only the files it owns, plus its own lines in `tests/golden/SHA256SUMS`. With `--check`, a generator regenerates its files in memory and compares them with the committed files. It exits 1 on any difference, on a missing file, or on a stale file it no longer produces. For `.gz` files the check compares the decompressed text. `SHA256SUMS` pins the committed bytes.

The full check (it must pass under every `TZ`):

```sh
cd tools/golden && npm ci && for tz in UTC Asia/Baghdad America/New_York Pacific/Auckland; do
  TZ=$tz node gen-prayer.mjs --check || exit 1; TZ=$tz node gen-legacy.mjs --check || exit 1; TZ=$tz node gen-tz.mjs --check || exit 1; done
sha256sum -c ../../tests/golden/SHA256SUMS
```

The paths in `SHA256SUMS` are relative to `tools/golden` (`../../tests/golden/<file>`), because the check runs from there.

## How each generator works

- **gen-prayer.mjs**
  - It also exports the shared helpers: the city list, civil-date helpers, the adhan loader, and the writer/checker.
  - The legacy code (the frozen copy `tests/fixtures/legacy-src/main`, see its README.md; the Electron-era `src/` is never read) calls `require('adhan')`. The script redirects every such call to `tools/golden/node_modules/adhan` and asserts version 4.4.3, so both layers use one adhan instance.
  - The 15 methods come from the old `prayer-times/methods.js` factories (`tests/fixtures/legacy-src/main/`), loaded unmodified. The generator asserts that there are exactly 15.
- **gen-legacy.mjs**
  - It loads `tests/fixtures/legacy-src/main/prayer-times/{calculator,defaults,cache,index}.js` unmodified.
  - Each case runs with `process.env.TZ` set to the case's `machineTz`. Node applies a runtime TZ change, and the script asserts it took effect.
  - `getTodayAndNext` runs against a fresh module state in a temporary directory under the OS temp dir, which is deleted afterwards.
- **gen-tz.mjs**
  - It uses only explicit `timeZone` options, so the result depends on Node's tzdata. The fixture records `process.versions.tz`; it was 2026e when generated.
  - **The `--check` of `gen-tz.mjs` fails on a Node whose tzdata differs. That is intended: regenerate and review the diff.**

## Layer 1 file format (`prayer-<Method>.json.gz`, gzip of UTF-8 JSON)

- `params` holds the resolved adhan parameters (angles, interval, high-latitude rule, method adjustments).
- `columns` is `[fajr, sunrise, dhuhr, asr, asrHanafi, sunset, maghrib, isha]`.
- `dates` holds the civil dates.
- `cities[]` has `{id, lat, lng, tz, none: [row per date], nearest: [row per date]}`.
- A row holds UTC instants as `toISOString()` strings, always with milliseconds, or `null` where adhan returned an Invalid Date.
- `tz` is informational only; the inputs are the civil date plus lat/lng.
- The files are gzip-compressed because the uncompressed set is about 75 MB.
