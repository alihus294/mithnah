# Golden fixtures: notes for the C++ port and the critical reviewer

The generators are in `tools/golden/` (see its README). All numbers below were measured from the committed fixtures with adhan 4.4.3, Node 24.22.1 and tzdata 2026e. The machine-readable lists are in `prayer-diagnostics.json`.

## Files

| File | What | Size |
|---|---|---|
| `prayer-<Method>.json.gz` ×15 | Layer 1, raw adhan. 74 cities × 156 civil dates × {Rounding.None, Rounding.Nearest}. Columns fajr, sunrise, dhuhr, asr (Shafi), asrHanafi, sunset, maghrib, isha. | ~11.4 MB gz (~75 MB raw) |
| `prayer-diagnostics.json` | counts, boundary lists, civil-date mismatches, null counts | 0.7 MB |
| `legacy-calc.json` | Layer 2, `calculateForDate` over 18 cities × 15 methods × 36 dates (Shafi; Hanafi for Jafari/Tehran/MWL), incl. shar'i midnight; plus 4 "machine TZ ≠ city TZ" cases | 5.1 MB |
| `legacy-maghrib-delay.json` | sampled delays (0,1,2,5,10,13,15,17,20,25,30,45,59,60) plus odd/out-of-range values (−1, −5, 0.4, 2.4, 2.5, 2.6, 61, 90, NaN, Infinity) for 5 cities × 4 methods × 4 dates, plus a full integer sweep 0..60 (Najaf, Jafari, 2026-09-23) | 0.9 MB |
| `legacy-adjustments.json` | per-prayer adjustments ±, with delay 0/15 | 0.6 MB |
| `legacy-polar.json` | polar guard, bad inputs, error codes | 0.07 MB |
| `legacy-auto-region.json` | `detectRegion`/`defaultMethodFor`: named points, box corners ±1e-9, 0.5° grid; `Auto` through `cache.js` | 0.18 MB |
| `legacy-next-prayer.json` | `getTodayAndNext`: `now` at t−1 ms, t, t+1 ms for every prayer, and at local 00:00 / 00:30 / 03:00 / 12:00 / 23:59:59.999 | 0.9 MB |
| `tz-offsets.json` | 76 zones, every offset transition 2026–2030, sampled at t−1h, t−1s, t, t+1h; Jan/Jul samples per year | 0.25 MB |

Total is about 20 MB. Size was reduced in two ways, with no thinning of dates or cities:

- **gzip:** Layer 1 is gzip-compressed.
- **One asr column per madhab:** Madhab only changes asr, so Hanafi is stored as one extra `asrHanafi` column. The generator computes both madhabs in full and throws if any other column differs; there were 0 violations over 692,640 day computations.

Dates are every 5 days from 2026-03-01 to 2028-02-29. The step lands exactly on 29 Feb 2028. Solstices, equinoxes, 2028-02-28 and 2028-03-01 are added.

## How the civil date reaches adhan without depending on the process TZ

adhan 4.4.3 reads the civil date through the Date's local getters: `getFullYear`, `getMonth` and `getDate`. It does this in `SolarTime`, `PrayerTimes`, `dayOfYear` and `dateByAddingDays`, and `dateByAddingDays` also copies local h/m/s. It then builds the results with `Date.UTC(y, m, d, h, mi, s)` from those local components.

The generators therefore pass `new Date(y, m-1, d, 12, 0, 0)`, which is **local noon**. Noon is never inside a DST gap or overlap, so the local components equal the intended civil date in every zone. The generator asserts this. The UTC results are then independent of the TZ.

This was verified by running `--check` under UTC, Asia/Baghdad, America/New_York and Pacific/Auckland (plus Pacific/Kiritimati and America/Santiago, whose DST change is at midnight). The output was byte-identical each time.

A UTC-midnight Date (`new Date(Date.UTC(2027,5,21))`) under `TZ=America/New_York` gives Najaf's fajr for 20 June instead of 21 June (`2027-06-20T00:16Z` vs `2027-06-21T00:17Z`). That is why naive construction is wrong.

**For C++:** the API takes (y, m, d) and returns UTC instants. It must compute `julianDay(y, m, d)` and `Date.UTC(y, m-1, d, h, mi, s)` from that triple, never from a local clock.

## adhan behaviours found (reproduce them; flag them to a scholar where noted)

1. **QatifShia isha is counted from sunset, not from the 4° maghrib.**
   - When `ishaInterval > 0`, adhan sets `isha = sunset + interval`.
   - Measured: in all 11,493 QatifShia rows (none rounding), isha − sunset = 90 min exactly.
   - isha − maghrib = 90 only in the 32 rows where maghrib fell back to sunset.
   - The old `methods.js` comment says "after maghrib", which is wrong. A scholar should confirm which is intended.
   - UmmAlQura and Qatar behave the same way, also from sunset.
2. **The angle-based maghrib is used only when sunset < angleMaghrib < isha.** Otherwise maghrib = sunset.
   - Measured fallbacks with maghrib == sunset: Jafari/JafariWide/QatifShia/Tehran at Reykjavik (18–22 days) and Tromsø (8–12 days), 118 rows in total.
   - In those rows the angle time is NaN, or it is later than isha (the night-portion isha).
3. **UmmAlQura has no Ramadan rule in adhan 4.4.3.** The string "Ramadan" does not occur in `lib/cjs`. The old `methods.js` description says "120 min in Ramadan", but the app never applied it.
4. **Rounding.Nearest does not always produce whole minutes.**
   - `roundedMinute` only adds whole seconds based on `getUTCSeconds()` and keeps milliseconds.
   - Values built with `dateByAddingSeconds(x, fractional)` keep a fractional millisecond. These are the night-portion "safe" fajr/isha (MiddleOfTheNight) and the Moonsighting lat ≥ 55 night/7 values.
   - Measured: 5,910 Nearest values have non-zero ms, e.g. Helsinki fajr `…T22:22:00.500Z`.
   - The C++ port must keep the millisecond the same way. For Rounding.None, ms is the JS Date truncation of `t_ms + seconds*1000` (TimeClip, toward zero); compute it with that exact double expression.
5. **Seconds are floored, not rounded,** before any rounding: `TimeComponents` does `h = floor(x)`, `m = floor((x-h)*60)`, `s = floor((x-(h+m/60))*3600)`. Port this chain literally, including the `h + m/60` form, in IEEE double.
6. **Civil date ≠ local date far from the zone's meridian.**
   - adhan treats the input date as the solar day at the given longitude, anchored at UTC.
   - For Kiritimati (UTC+14, lng −157), Apia (UTC+13, lng −171) and Chatham (UTC+12:45, lng −176), dhuhr for civil date D falls on local date D+1 in all 156 dates (148 for Chatham).
   - The old app shows these times for "today", so those mosques see the next local day's schedule.
   - Layer 1 pins adhan's behaviour. **The port's API contract (which day the input date means) must be decided by the director.**
7. **Polar: `PolarCircleResolution.Unresolved` is the default.** Tromsø (69.6°N) yields `null` for sunrise, sunset and maghrib on 1,530 of its method×date×rounding rows (and fewer for fajr and isha). Dhuhr and asr are never null.
8. **Elevation is not an adhan 4.4.3 input,** so none is recorded.

## Boundary cases (unrounded value within 1 ms of a boundary)

- **Nearest-rounding boundary (the :30 s mark).** Rounding.Nearest decides on `getUTCSeconds() >= 30`. A value within 1 ms of hh:mm:30 is therefore fragile: a 1 s disagreement there becomes a 1 min disagreement. Two paths were measured (`roundingBoundary` in `prayer-diagnostics.json`).
  - **Floor path:** a `TimeComponents` floor that lands in an output column with the pre-floor seconds within 1 ms of 30. Found: **1**.

    | method | city | date | column | seconds before floor | distance (ms) |
    |---|---|---|---|---|---|
    | QatifShia | jerusalem | 2027-09-02 | fajr | 29.999809675 | 0.1903 |

    adhan floors this to :29, so Nearest rounds down. A port that computes ≥ 30.0 here would round up and be 1 min later.
  - **Fractional path:** a fractional instant from `dateByAddingSeconds` (night-portion values) within 1 ms of :30. Found: **0**.
- **Millisecond truncation in `dateByAddingSeconds`.** These are exact values within 1 µs of an integer millisecond. Found: **0**.
- **Second floor in `TimeComponents`.** The fractional second is within 1 ms of an integer.
  - Found: **2,646**, of which 2,333 land in an output column. The rest are intermediates: an unused angle time, or tomorrow's sunrise feeding the night length.
  - This rate is what chance predicts (about 0.2 % of floors).
  - The closest is 0.0029 ms. 6 are within 0.01 ms, 260 within 0.1 ms, and **none within 1 µs**.
  - A correct double-precision port should agree on all of them. If one disagrees by exactly 1 s, look it up in `prayer-diagnostics.json` → `floorBoundary`. Each entry has method, city, date, columns, the raw `hours` value and `secondsFloat`. The critical reviewer judges such cases; do not add a silent tolerance.
  - The 12 closest:

| method | city | date | column(s) | seconds before floor | distance (ms) |
|---|---|---|---|---|---|
| MuslimWorldLeague | singapore | 2027-02-09 | isha | 47.000002854 | 0.0029 |
| Turkey | singapore | 2027-02-09 | isha | 47.000002854 | 0.0029 |
| Karachi | kiritimati | 2027-11-21 | isha | 41.999996751 | 0.0032 |
| Singapore | kiritimati | 2027-11-21 | isha | 41.999996751 | 0.0032 |
| MoonsightingCommittee | kiritimati | 2027-11-21 | isha | 41.999996751 | 0.0032 |
| Egyptian | ahsa | 2028-02-09 | fajr | 23.999993910 | 0.0061 |
| Jafari | istanbul | 2026-11-16 | isha | 28.999988754 | 0.0112 |
| JafariWide | istanbul | 2026-11-16 | isha | 28.999988754 | 0.0112 |
| Tehran | istanbul | 2026-11-16 | isha | 28.999988754 | 0.0112 |
| Jafari | pagopago | 2027-12-16 | (intermediate) | 52.000012747 | 0.0127 |
| JafariWide | pagopago | 2027-12-16 | (intermediate) | 52.000012747 | 0.0127 |
| QatifShia | pagopago | 2027-12-16 | (intermediate) | 52.000012747 | 0.0127 |

Not instrumented: Moonsighting's `seasonAdjusted*Twilight` uses `Math.round(adjustment*60)` internally, and the .5 boundary of that round is not observable without patching adhan.

## Legacy (Layer 2) behaviours worth knowing

- **Machine zone.** The old code works in machine-local time. Every case therefore names `machineTz` and is run with `process.env.TZ` set to it. `legacyDateField` (the `date` field of `calculateForDate`, local midnight as UTC ISO) is TZ-dependent by design.
- **Shar'i midnight** is `(adjusted maghrib + adjusted next-day fajr) / 2`, computed before `maghribDelayMinutes`, so it can carry 0.25/0.5/0.75 s fractions such as `…:00.250Z`.
  - `maghribDelayMinutes` is added only when finite and > 0, as `Math.round(n)` minutes.
  - Examples: −5 and NaN are ignored, 2.5 becomes 3, and 90 is applied unclamped. Clamping to 0..60 happens only in `config.js`.
- **Polar guard.** `|lat| > 65` gives `POLAR_LAT` unless the method is MoonsightingCommittee; exactly 65 passes. MoonsightingCommittee at 70°N in June and December gives `INVALID_RESULT`.
- **Bad method values.** A method of `"Auto"` passed directly to `calculateForDate` is a `TypeError` (`method.factory is not a function`), not a `PrayerCalculationError`.
- **Damascus resolves to region `lebanon`.** Damascus (33.51, 36.28) falls inside Lebanon's bounding box, so it resolves to `lebanon` → Jafari. Karachi is in no region and falls back to Jafari.
- **Cache defect (not reproduced in the fixtures).** `cache.js` keys by the UTC day but computes by the local day, so a shared cache returns results that depend on call order near local midnight. The fixtures use a fresh cache per case. The port should not copy this defect.
- **Next-prayer gap after local midnight.** The next-prayer "today" is the local civil date of `now`. Where shar'i midnight falls after local 00:00, the old app shows the next day's fajr between local 00:00 and shar'i midnight, and never counts down to yesterday's midnight. Example: Helsinki in June, shar'i midnight ≈ 00:33 local. This is recorded as-is in `legacy-next-prayer.json`; the director decides whether the port keeps it.

## Time zones

- `tz-offsets.json` comes from Node Intl with ICU 78.3 and tzdata 2026e.
- In this data `America/Vancouver` has a single transition in 2026–2030 (2026-03-08, −08:00 → −07:00, never back). `Asia/Tehran` and `Asia/Damascus` have none.
- `Africa/Casablanca` has 3 transitions (2026-02-15 +01→+00, 2026-03-22 +00→+01, 2026-09-20 +01→+00) and then stays +00:00 through 2030. Independent weekly sampling through Intl agrees, so this is the tzdata 2026e content, not a scan artefact. Whether it matches Morocco's real legal time was not checked against the tzdata source.
- **Risk for the port:** official Qt 5.15.2 on Windows uses the Windows time-zone backend, which reads the registry. Windows 7 machines without updates carry stale rules. The C++ tests should run these fixtures on Windows and on Linux, and the design should decide whether to ship its own tz rules. This is an assumption about the Qt backend, not verified here.
