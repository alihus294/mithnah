## Status
Work order 0d is done. Everything is committed and pushed to `rebuild`: fed8965, then fa97e24 (`a0fa375..fa97e24`). No CI was needed.

| Check | Result |
|---|---|
| Layer 1 `gen-prayer.mjs`: raw adhan 4.4.3; 74 cities; all 15 legacy methods; both madhabs; Rounding.None and Nearest; 156 civil dates, every 5 days from 2026-03-01 to 2028-02-29 plus solstices, equinoxes, 02-28 and 03-01 | PASS |
| Layer 2 `gen-legacy.mjs`: old calculator for shar'i midnight, maghrib delay, adjustments, polar guard, Auto region, next-prayer `>=` rule | PASS |
| `gen-tz.mjs`: 76 zones, transitions 2026–2030 at t−1h, t−1s, t, t+1h | PASS |
| `--check` byte-identical under UTC, Asia/Baghdad, America/New_York, Pacific/Auckland (also Kiritimati and Santiago for Layer 1) | PASS |
| `sha256sum -c` | PASS |
| Size cap ~30 MB | PASS: 20,151,008 bytes total |
| File names `tests/golden/*.json` | PARTIAL: Layer 1 is `prayer-<Method>.json.gz` (see Problems) |

The 15 methods (from `methods.js`) are Jafari, JafariWide, QatifShia, Tehran, UmmAlQura, MuslimWorldLeague, Egyptian, Karachi, Dubai, Qatar, Kuwait, Singapore, Turkey, NorthAmerica and MoonsightingCommittee. The generator asserts there are exactly 15.

## Evidence
**Full CHECK** (`cd tools/golden && npm ci && for tz in …; done; sha256sum -c ../../tests/golden/SHA256SUMS`), final run:
```
OK: 16 file(s) checked, 0 problem(s), TZ=UTC        (prayer)
OK: 6 file(s) checked, 0 problem(s), TZ=UTC         (legacy)
OK: 1 file(s) checked, 0 problem(s), TZ=UTC         (tz)
... same three lines for Asia/Baghdad, America/New_York, Pacific/Auckland ...
../../tests/golden/prayer-diagnostics.json: OK
../../tests/golden/tz-offsets.json: OK
sha exit=0
```

**Red then green, on mutated fixtures:**
- `legacy-polar.json` mutated: `--check` printed "DIFF legacy-polar.json ... FAIL ... exit=1"; after restoring, "OK ... exit=0".
- One instant in `prayer-QatifShia.json.gz` changed from `…02:23:00` to `…02:23:01`: "DIFF prayer-QatifShia.json.gz at char 6359 ... FAIL exit=1"; after restoring, "OK exit=0".

**Why naive dates are wrong** (Najaf MWL fajr for 2027-06-21):
```
UTC               naiveUTC: 2027-06-21T00:17:00Z  localMidnight: 2027-06-21T00:17:00Z  localNoon: 2027-06-21T00:17:00Z
America/New_York  naiveUTC: 2027-06-20T00:16:00Z  localMidnight: 2027-06-21T00:17:00Z  localNoon: 2027-06-21T00:17:00Z
```
The generators use local noon.

**Sizes:**

| File(s) | Size |
|---|---|
| `prayer-*.json.gz` (15 files) | 0.73–0.80 MB each, ~11.4 MB total (~75 MB uncompressed) |
| `prayer-diagnostics.json` | 0.68 MB |
| `legacy-calc.json` | 5.1 MB |
| `legacy-maghrib-delay.json` | 0.92 MB |
| `legacy-next-prayer.json` | 0.93 MB |
| `legacy-adjustments.json` | 0.62 MB |
| `legacy-auto-region.json` | 0.18 MB |
| `legacy-polar.json` | 0.07 MB |
| `tz-offsets.json` | 0.25 MB |

Generation takes about 16 s (prayer), 2 s (legacy) and 9 s (tz).

## Files written
- `/home/ali/work/mithnah/tools/golden/package.json`: `"adhan": "4.4.3"`, exact.
- `/home/ali/work/mithnah/tools/golden/package-lock.json`
- `/home/ali/work/mithnah/tools/golden/gen-prayer.mjs`: also exports the shared helpers.
- `/home/ali/work/mithnah/tools/golden/gen-legacy.mjs`
- `/home/ali/work/mithnah/tools/golden/gen-tz.mjs`
- `/home/ali/work/mithnah/tools/golden/README.md`
- `/home/ali/work/mithnah/tests/golden/`:
  - `prayer-{15 methods}.json.gz`
  - `prayer-diagnostics.json`
  - `legacy-{calc,maghrib-delay,adjustments,polar,auto-region,next-prayer}.json`
  - `tz-offsets.json`
  - `SHA256SUMS`
  - `NOTES.md`

`node_modules` is already ignored by the root `.gitignore`. The legacy `src/` was not modified. I did not stage `spikes/` or `docs/rebuild/PHASE0-ORDERS.md`.

## Facts verified vs assumed
**Verified by reading `tools/golden/node_modules/adhan/lib/cjs` or by measurement:**
- **Local date components:** adhan reads local Y/M/D (`SolarTime.js:26`, `PrayerTimes.js`, `DateUtils.dateByAddingDays`), and `TimeComponents` floors h/m/s.
- **Interval isha starts at sunset:** with `ishaInterval > 0`, isha = **sunset** + interval. All 11,493 QatifShia rows have isha − sunset = 90 min.
- **Angle-based maghrib:** it is used only when sunset < angle maghrib < isha. 118 rows fall back to sunset (Reykjavik, Tromsø).
- **Rounding.Nearest keeps milliseconds:** 5,910 Nearest values are not whole minutes (e.g. `…:00.500Z`).
- **UmmAlQura has no Ramadan rule:** "ramadan" appears in 0 files of adhan's `lib/cjs`.
- **Madhab invariance:** madhab changes only asr; 0 violations in 692,640 computations.
- **Seconds-floor boundary** (raw value within 1 ms of a whole second): 2,646 cases, 2,333 of them in output columns. The closest is 0.0029 ms; none are within 1 µs.
- **Nearest :30 boundary:** 1 case, QatifShia / Jerusalem / 2027-09-02 fajr, raw 29.999809675 s. adhan rounds it down to 02:03.
- **Fractional and millisecond-truncation boundaries:** 0 cases.
- **Civil date vs local date:** for Kiritimati, Apia and Chatham, the input civil date D gives dhuhr on local day D+1 (156, 156 and 148 dates).
- **Old cache defect:** it keys on the UTC day but calculates on the local day (`cache.js` dayKey), so results depend on call order. The fixtures use a fresh cache for each case.
- **Next prayer in the late-night window:** Helsinki in June, between local 00:00 and shar'i midnight (≈00:33), the next prayer is the following fajr; the shar'i-midnight countdown is never shown.
- **Damascus** falls inside the `lebanon` box and resolves to Jafari.
- **"Auto" passed straight to the calculator** throws a TypeError, not a `PrayerCalculationError`.
- **Runtime TZ change:** assigning `process.env.TZ` at runtime takes effect on Node 24.22.1; the generator asserts it.
- **tzdata 2026e via Node Intl:**
  - Vancouver has a single transition in the range (2026-03-08, −8 → −7).
  - Casablanca switches to +00 permanently from 2026-09-20; independent weekly sampling agrees.
  - Tehran and Damascus have no DST.

**Assumed, not verified:**
- Qt 5.15.2 mingw on Windows uses the registry time-zone backend, so data could be stale on Win7.
- Casablanca's and Vancouver's real-world legal rules match tzdata (not checked against the tzdata source).
- The `Math.round` .5 boundary inside MoonsightingCommittee `seasonAdjusted*Twilight` was not instrumented.
- adhan 4.4.3 has no elevation input, so no elevation is recorded.

No external URLs were used; all sources are local package and repo files.

## Problems & recommendations
1. **Gzip deviation.** Layer 1 is `*.json.gz`, not `*.json`: uncompressed it is about 75 MB, against the ~30 MB cap. Dates and cities were not thinned. The C++ test harness needs an inflate step; Qt ships zlib but `qUncompress` cannot read gzip. `--check` compares the decompressed text; `SHA256SUMS` pins the committed bytes.
2. **SHA256SUMS paths** are `../../tests/golden/<f>`, so `sha256sum -c` only works from `tools/golden`, as the CHECK command does.
3. **`gen-tz --check` depends on Node's bundled tzdata** and will fail on a Node with different tzdata. That is intended; the version is recorded in the fixture.
4. **Decisions for the director:**
   - Which day the input civil date means for zones far from their meridian (Kiritimati and others): the port must either keep adhan's behaviour or define it differently.
   - Whether to keep the legacy next-prayer behaviour after local midnight.
   - QatifShia isha from sunset vs from maghrib (needs a scholar).
   - Whether to ship our own tz rules on Windows.
5. **Rounding fix during the run.** The first commit's Nearest-boundary check could never fire, so its "0" result was meaningless. It was replaced in fa97e24 with real detection on the floor and fractional paths.
6. **Coverage is sampled in places.** Maghrib delay uses sampled values plus one full integer sweep 0..60 (Najaf, Jafari, 2026-09-23). Layer 2 uses a representative subset of 18 cities and 36 dates.