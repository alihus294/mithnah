# core/prayer (work order 2A)

Line-faithful C++ port of adhan-js 4.4.3 (`tools/golden/node_modules/adhan/lib/cjs`) plus the old app's calculator semantics.

| File | Ports |
|---|---|
| `astronomical.*` | `Astronomical.js` (except the two season-adjusted twilights, which return Dates), `MathUtils.js`, `SolarCoordinates.js` |
| `solar_time.*` | `SolarTime.js` |
| `adhan_port.*` | `PrayerTimes.js`, `CalculationParameters.js`, `DateUtils.js`, `TimeComponents.js`, `PolarCircleResolution.js`, `HighLatitudeRule.js`, `Madhab.js`, `Rounding.js`, `Shafaq.js`, `Prayer.js`, the season-adjusted twilights |
| `qibla.*` | `Qibla.js` |
| `methods.*` | `CalculationMethod.js` + the old `src/main/prayer-times/methods.js` factories |
| `regions.*` | old `defaults.js` detectRegion/defaultMethodFor over `content/data/regions.json` |
| `prayer_service.*` | old `calculator.js`, `cache.js` (Auto), `index.js` (next prayer), `config.js` (delay clamp) + ruling-7 guard |
| `detail/js_math.h` | JavaScript Math/Date semantics (internal) |

Not ported: `SunnahTimes.js` (the old app does not use it; shar'i midnight comes from the calculator), `Coordinates.js` (a struct).

## Exactness rules
- Every expression keeps adhan's operation order; no algebraic simplification.
- `sin cos tan asin acos atan atan2 pow` go to the vendored fdlibm (`core/third_party/fdlibm`); V8 uses fdlibm for the trig functions
  (measured bit-identical, `tests/unit/prayer/v8_math_probe`). V8's (Node 24.22.1) `Math.pow` defaults to `--use-std-math-pow` (the C library's pow; unverified on the Windows wall, and glibc itself differed
  from Node on 151 of 401,194 recorded pow calls); fdlibm's pow equals V8 for
  `pow(T, 2)` and differs by at most 1 ulp for `pow(T, 3)`, which `test_prayer_units::powDifferencesAreAbsorbed` proves cannot change
  any sum for any day 1900..2100.
- `Math.round` is JavaScript's (ties toward +infinity), `new Date(x)` truncates toward zero (TimeClip), `Date.UTC` is plain arithmetic
  (negative hours, 60 seconds), `x || 0` and `if (x)` treat 0 and NaN as false.
- An adhan Date is kept as its time value (`JsDate`, double, NaN = Invalid Date) inside the port and becomes `common::UtcMs` at the edge.
- `-msse2 -mfpmath=sse -ffp-contract=off` on every target (cmake/MithnahDefaults.cmake): no x87 extended precision, no fused multiply-add.

## The day an input date means
The API takes the civil date adhan reads with `getFullYear/getMonth/getDate` and returns UTC instants; nothing reads a clock or a zone.
For zones far from their meridian (Kiritimati, Apia, Chatham) adhan's dhuhr for civil date D falls on local date D+1
(tests/golden/NOTES.md item 6). The port reproduces adhan; which civil date the wall passes is a director decision (open).

## Service decisions (see prayer_service.h)
- Ruling 7: the method's own six times (method adjustments included; user adjustments and the maghrib delay excluded, since an
  operator may legitimately move fajr past sunrise with +-60) must be strictly increasing, else `prayer.out_of_order`, reported by
  `isUnavailableAtLocation` together with `prayer.polar_latitude` and `prayer.invalid_result`.
- In the fixtures the guard fires only at Tromso (MoonsightingCommittee, the only method allowed past the polar guard: 8 Shafi days)
  and in two `legacy-polar.json` cases (MoonsightingCommittee, 66 and 66.5 N, 2026-12-21) where the old app showed asr before dhuhr.
- "Auto" passed to the calculator was a TypeError in the old code; the service resolves it first, as the old app's cache did.
- The old cache's UTC-day key defect is not reproduced (no cache).
