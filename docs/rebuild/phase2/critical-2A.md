# Critical review of 2A core/prayer

## Verdict
**The port holds up.** I ran my own differential test against live Node adhan 4.4.3 and counted the layer-1 fixtures independently. Both found 0 mismatches in 3 time zones. Only the vendored fdlibm functions and `fmod` are linked; no platform trig.

**One real defect, in the service guard, not the port.** The ruling-7 guard uses strict ordering on minute-rounded times, so it marks ordered days "unavailable" at inhabited latitudes between 62.5° and 65°. This is the "Guard design" item the 2A report left open; the evidence is below. It does not block the port, but the director should decide it before 2A closes.

## Status of my checks
| Check | Result |
|---|---|
| Line-by-line read against adhan cjs (see list below) | PASS, no divergence except the year 1..99 nit (N1) |
| Rebuild in docker, Release, then `ctest -R prayer` with TZ=UTC (+0000), Asia/Baghdad (+0300), America/New_York (-0500), plus Pacific/Kiritimati (+1400) | PASS ×4 |
| Full ctest, Release | PASS: "100% tests passed, 0 tests failed out of 16" |
| ASan+UBSan Debug, TZ=Asia/Baghdad only | PASS: golden test 51.12 s, 0 "runtime error" or ASan lines. I did not re-run UTC or New_York. |
| My own layer-1 count (fixture rows through my own dumper and comparator, params taken from the fixture) | PASS: compared 2,770,560, mismatches 0 |
| Same comparator with the M4 mutation (`>= 30` changed to `> 30`) | 23,095 mismatches, about 1,533–1,558 per method, matching the report's M4. So the comparator is not vacuous. |
| Differential fuzz: 300,000 random cases, port vs Node adhan, 7 times plus qibla bits | PASS: 2,400,000 values, 0 mismatches. Output is byte-identical under UTC, Baghdad and New_York (39,589 NaN values agree too). |
| Mutation with glibc sin/cos/tan/asin/acos/atan/atan2, run on the same fuzz | 0 time differences; qibla bits differ in 30,438 cases |
| Libm use | PASS. `nm -u libmithnah_prayer.a` lists only `mithnah_fdlibm_*`, plus `fmod` (exact). libfdlibm.a imports nothing from libc except `__stack_chk_fail`, and exports only `mithnah_fdlibm_*`. |
| No TZ/OS calls in core/prayer | PASS: the ci.yml clock grep and the private-header grep both found nothing (rc=1); no QDateTime, QTimeZone, getenv or localtime |
| My own service cases: polar guard, validity guard, maghrib delay, next-prayer `>=` (33 checks, run under UTC and New_York) | PASS: FAILS=0 |
| Guard sweep: 15 methods, both madhabs, every day of 2026, latitudes 45–65 step 0.5, both hemispheres, 5 longitudes | **FINDING F1** |
| fdlibm provenance | PARTIAL: the 20 files match the README's own SHA-256 list (20 OK). I did not fetch netlib, so "byte-identical to netlib" is UNCERTAIN on my evidence. |

**The line-by-line read** covered:
- Astronomical.js, MathUtils.js, SolarTime.js, PrayerTimes.js, DateUtils.js, TimeComponents.js, PolarCircleResolution.js, CalculationMethod.js, CalculationParameters.js, HighLatitudeRule.js
- the old calculator.js, cache.js, methods.js and index.js getTodayAndNext

**Fuzz case mix:**
- latitudes up to 89.9 (15% of cases between 55 and 90) and longitudes over ±180
- years 100–9999, mostly 1900–2100, including Feb 29 and Dec 31
- every value of madhab, highLatitudeRule, polarCircleResolution (AqrabBalad and AqrabYaum included), rounding (None, Nearest, Up) and shafaq (General, Ahmer, Abyad)
- methods MoonsightingCommittee, Other and Jafari, with random angles and intervals
- fractional user and method adjustments

## Claims in the 2A report
| Claim | Result | Evidence |
|---|---|---|
| Layer 1: 15 × 184,704 = 2,770,560 values, 0 mismatches | **CONFIRMED** | Independent comparator above, plus the builder's binary in my run |
| Layer 2: 132,118 compared, 0 mismatches, 2 ruling-7 deviations | CONFIRMED from the builder's binary in my run, not an independent count | I read the comparison code (Tally, legacyCase, autoRegion, nextPrayer) and found no silent skip paths besides the declared counters. #47 and #59 print asr 10:46/10:28 before dhuhr 10:47, so they are real disorder. |
| Tromso: polar 2184, out_of_order 8, invalid 51, computed 97 | **CONFIRMED** | Same output in my run. 2184 = 14 × 156, and 8 + 51 + 97 = 156 MoonsightingCommittee days. |
| Green under 3 time zones, Release | **CONFIRMED** | Plus Kiritimati |
| Green under 3 time zones, ASan+UBSan | Baghdad CONFIRMED; UTC and New_York not re-run | |
| Full ctest 16/16 | **CONFIRMED** | |
| Golden fixtures cannot tell fdlibm from glibc (M3/M9) | **CONFIRMED and extended** | Even 300k random cases show 0 time differences with glibc trig on Linux. Only qibla bits and the 14 unit vectors tell them apart. All 14 `fdlibmMatchesV8` vectors equal this Node's Math.* bit for bit (14/14). fdlibm still matters as protection against msvcrt on Windows, which is unmeasured. |
| M4 mutation count | **CONFIRMED** | Via my harness |
| M1, M2, M5–M8, M10, M11 | UNCERTAIN, not re-run | My service cases do pin the `>=` rule (now == fajr gives fajr; now == midnight gives midnight; midnight + 1 ms gives tomorrow's fajr). |
| pow(T,3) differences are absorbed | Supported, beyond 1900–2100 | The fuzz over years 100–9999 shows 0 differences. I did not re-run the 21,469 count. |
| V8 probe on 2,316,793 arguments; `-fwrapv` probe | UNCERTAIN, not re-run | |
| Commits touch only 2A paths, carry the trailer, change `tests/golden/CMakeLists.txt` by +5 lines only | **CONFIRMED** | `git show --name-only` on 6e3cb7a, fbb56b8, 4e1e5a5; branch is ahead 12 and unpushed; no CRLF |
| Windows MinGW i686 build | NOT RUN, by the builder or by me | |

## F1: the strict-order guard drops valid days (important; director decision)
**Where:** `core/prayer/prayer_service.cpp:59`, `if (!(t[i].t < t[i + 1].t))`, applied to minute-rounded (Nearest) times.

**What happens.** adhan uses the angle-based maghrib only when it falls strictly before the unrounded isha. When the two are seconds apart, Nearest rounding makes them equal. The strict check then returns `prayer.out_of_order` ("unavailable") for a day that is in order, and that the old app showed.

**Cases where the unrounded times are in order** (Node adhan, Rounding None):

| Method | Place | Date | Maghrib | Isha | Rounded |
|---|---|---|---|---|---|
| QatifShia | 62.5N 25E | 2026-06-13 | 21:47:01 | 21:47:09 | both 21:47 |
| QatifShia | Kuopio 62.89N | 2028-07-03 | 21:39:39 | 21:40:06 | both 21:40 |
| Jafari | -64.5, 100 | 2026-11-29 | 17:07:33 | 17:08:05 | equal |
| Tehran | -64.0, 100 | 2026-11-29 | 17:07:34 | 17:08:05 | equal |

**Real cities, 2026–2028, all methods, both madhabs.** The tie appears for QatifShia at:
- Kuopio 2028-07-03
- Trondheim 2028-07-08
- Umeå 2026-05-30
- Arkhangelsk 2026-07-16 and 2028-05-25

The 45–65 sweep found 22 days for QatifShia and 2 each for Jafari, JafariWide and Tehran; all of them are the maghrib-not-before-isha message. Every other method had 0.

**Not ties, the guard is right here.** At Fairbanks (MuslimWorldLeague, Turkey) 2028-09-01, isha 2028-09-01T22:33:53Z comes before sunset 2028-09-02T05:05:50Z. At Tórshavn (NorthAmerica) 2028-08-18, isha 18:52:37Z comes before maghrib 20:19:19Z.

**Why the tests miss it.** `guardSilentElsewhere` only covers the 73 fixture cities on 156 dates. `tromsoGuard` uses the same strict string `<`, so it agrees with the design instead of testing it.

**Possible fixes:**
- allow `<=` between maghrib and isha; or
- check the order on times computed with Rounding None.

Ruling 7's text ("times in order, asr between dhuhr and maghrib") does not require strict ordering.

## Non-blocking notes
- **N1.** `core/prayer/detail/js_math.h:101` `dateUtc` leaves out ECMA `Date.UTC`'s rule that years 0..99 mean 1900..1999. For CivilDate {50,6,15}, the C++ fajr is -60575038620000 (year 50); Node gives 1950-06-15T00:23:00Z. `isValid` accepts year 1 and up (`civil_date.h:17`), so the port is not line-faithful for years 1..99. Such dates are unreachable in practice; document it or reject years below 100.
- **N2.** `std::fmod` at `core/prayer/astronomical.cpp:257,260` is the one libm import. fmod is exact, so it is harmless, but the README says nothing goes through `<cmath>`.
- **N3.** `nextPrayer` (`prayer_service.cpp:185`) fails outright when tomorrow is guarded, even though today computed fine. The old app also threw there (INVALID_RESULT), so semantics are kept, but the guard adds a new way into this failure (F1 days).
- **N4.** With `-fno-builtin` and the prefix header, fdlibm stays clean. AUTOMOC adds an empty `mocs_compilation.cpp.o` to the C target; harmless.
- **N5.** The legacy Auto/TypeError branch compares only fajr and maghrib.

## Not checked
- Windows i686 MinGW build and results; msvcrt floor/fmod; the x87 return path
- The netlib hashes themselves
- ASan under UTC and New_York
- Mutations M1, M2, M5–M8, M10, M11
- The V8 probe and pow counts, and the `-fwrapv` probe
- `regions.cpp` against `defaults.js` (relied on the 10,884-value golden only)
- `SolarCoordinates.js` (covered by fuzz, not read line by line)
- The old `config.js` clamp source (only the behaviour of `clampMaghribDelayMinutes` was tested)

## Files (scratch, not committed)
Everything is in /tmp/claude-1000/s/303728979244/scratchpad/fz/:
- `gen.py`, `node_run.cjs`, `dump.cpp`: the fuzz harness
- `l1gen.py`, `l1cmp.py`: the independent layer-1 count
- `svc.cpp`: the 33 service checks
- `sweep.cpp`, `ooo.cpp`, `cities.cpp`: the guard sweeps

Build and run log of the 4-zone run: /tmp/rv2a/run.log