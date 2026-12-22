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
| `prayer_names.h` | the Arabic names of the prayer times, the one table every screen of the wall reads (ruling 854 D9); header-only, no Qt |
| `detail/js_math.h` | JavaScript Math/Date semantics (internal) |

Not ported: `SunnahTimes.js` (the old app does not use it; shar'i midnight comes from the calculator), `Coordinates.js` (a struct).

## Exactness rules
- Every expression keeps adhan's operation order; no algebraic simplification.
- `sin cos tan asin acos atan atan2 pow` go to the vendored fdlibm (`core/third_party/fdlibm`); V8 uses fdlibm for the trig functions
  (measured bit-identical, `tests/unit/prayer/v8_math_probe`). V8's (Node 24.22.1) `Math.pow` defaults to `--use-std-math-pow` (the C library's pow; unverified on the Windows wall, and glibc itself differed
  from Node on 151 of 401,194 recorded pow calls); fdlibm's pow equals V8 for
  `pow(T, 2)` and differs by at most 1 ulp for `pow(T, 3)`, which `test_prayer_units::powDifferencesAreAbsorbed` proves cannot change
  any sum for any day 1900..2200 (the dates the service accepts, Phase 3 ruling 3).
- `Math.round` is JavaScript's (ties toward +infinity), `new Date(x)` truncates toward zero (TimeClip), `Date.UTC` is plain arithmetic
  (negative hours, 60 seconds), `x || 0` and `if (x)` treat 0 and NaN as false.
- An adhan Date is kept as its time value (`JsDate`, double, NaN = Invalid Date) inside the port and becomes `common::UtcMs` at the edge.
- `-msse2 -mfpmath=sse -ffp-contract=off` on every target (cmake/MithnahDefaults.cmake): no x87 extended precision, no fused multiply-add.

## The day an input date means
The API takes the civil date adhan reads with `getFullYear/getMonth/getDate` and returns UTC instants; nothing reads a clock or a zone.
For zones far from their meridian (Kiritimati, Apia, Chatham) adhan's dhuhr for civil date D falls on local date D+1
(tests/golden/NOTES.md item 6). The port reproduces adhan; which civil date the wall passes is a director decision (open).

## Service decisions (see prayer_service.h)
- Validity guard (Phase 1 ruling 7, amended by Phase 3 ruling 1): computed on the method's own times UNROUNDED (method
  adjustments included; user adjustments, rounding and the maghrib delay excluded, since an operator may legitimately move fajr past
  sunrise with +-60). Only real garbage is flagged: a missing value (Invalid Date, `prayer.invalid_result`), asr before dhuhr or asr
  after sunset (`prayer.out_of_order`); comparisons are non-strict. adhan's high-latitude fallback fajr and isha are valid even when
  they cross sunrise or maghrib (Fairbanks 2028-09-01, MuslimWorldLeague: isha before maghrib, shown as adhan computes it). The
  earlier strict order on minute-rounded times called ordered days "unavailable" (Phase 2 review F1; reproduced before the fix on
  30 results (place, method, day, madhab) in 2026..2028 at the places of `noUnavailableDayAtOrBelow65`, including Oslo, 59.9 N,
  Egyptian and Kuwait on 2027-08-20). `isUnavailableAtLocation` reports both codes together with `prayer.polar_latitude`.
- Where the guard fires in the fixtures: Tromso (MoonsightingCommittee, the only method allowed past the polar guard: 8 out of
  order, 51 invalid, 97 computed of 156 dates) and two `legacy-polar.json` cases (MoonsightingCommittee, 66 and 66.5 N,
  2026-12-21) where the old app showed asr before dhuhr. No fixture city at or below 65 deg has an unavailable day on any date of
  2026..2028 (golden `noUnavailableDayAtOrBelow65`).
- Dates (Phase 3 ruling 3): only 1900-01-01 .. 2200-12-31 (`prayer.bad_date` otherwise). adhan's years 0..99 quirk (`Date.UTC`
  maps them to 1900..1999, Phase 2 review N1) is therefore never reached and not ported.
- Next prayer (Phase 3 ruling 2): today's remaining prayers first; when today has nothing left, tomorrow's fajr. A today or tomorrow
  that is unavailable at the location (or a tomorrow past 2200-12-31) gives the "unavailable" state of `NextPrayerState`, never an
  error.
- No platform libm (Phase 3 ruling 4): trigonometry, pow, sqrt, floor, ceil, trunc and fabs go to the vendored fdlibm; JavaScript's
  `%` (used only by `isLeapYear`) is `js::jsRemainder`, an exact long division equal to C `fmod` (checked bit for bit against the C
  library on 200,000 random pairs). fdlibm's own `e_fmod.c` is not vendored (fetching it from netlib was not done in this work order).
  The ctest `prayer_no_platform_libm` runs `nm` on `libmithnah_prayer` and `libfdlibm` and fails on any C math import.
- "Auto" passed to the calculator was a TypeError in the old code; the service resolves it first, as the old app's cache did.
- The old cache's UTC-day key defect is not reproduced (no cache).
