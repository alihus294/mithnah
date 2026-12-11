# 2A core/prayer: report

## Status
| Check | Result |
|---|---|
| Layer 1: every value of tests/golden/prayer-*.json.gz, both roundings | **PASS**: 15 methods × 184,704 = 2,770,560 values, 0 mismatches |
| Layer 2: legacy-*.json | **PASS**: 132,118 compared, 0 mismatches (2 ruling-7 deviations by design, below) |
| Tromso guarded cases return unavailable | **PASS**: polar_latitude=2184, out_of_order=8, invalid_result=51, computed=97 |
| `TZ=UTC / Asia/Baghdad / America/New_York ctest -R prayer` in docker (zoneinfo mounted), Release | **PASS** ×3 |
| The same 3-TZ run, ASan+UBSan Debug | **PASS** ×3 (golden test ~50 s) |
| Full ctest, Release docker | **PASS**: 16/16 |
| ci.yml hygiene greps (private headers, clock reads) | **PASS** for my code. The existing warning-only hit `app/CMakeLists.txt: Qt5::GuiPrivate` is not mine. |
| Red-then-green (mutations) | **PASS**: every task-named behaviour goes red under its mutation (table below) |
| Windows MinGW i686 build / CI | **NOT RUN** (no push allowed, so no CI URLs) |

## Git
- Branch is `rebuild`. The commits are local only and **not pushed**; the working tree is clean:
  - `6e3cb7a` feat(2A): core/prayer, the line-faithful adhan 4.4.3 port on fdlibm, plus the prayer service with the ruling-7 guard
  - `fbb56b8` docs(2A): README wording on V8 pow
  - `4e1e5a5` docs(2A): README names the Node version
- I staged only my own paths with explicit `git add <paths>`. Every commit carries the trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
- **The main session must push and run Windows CI.**
- **`tests/golden/CMakeLists.txt` nearly lost the 2B and 2C blocks.** My working copy had dropped them while those orders committed in parallel. I restored the file from HEAD and appended only my block, so the committed diff is +5 lines. My block is between `# >>> 2A core/prayer` and `# <<< 2A core/prayer`: `mithnah_add_unit_test(test_prayer_golden SOURCES prayer_test.cpp gzip_reader.cpp TIMEOUT 600)`.
- The eol check `git ls-files --eol` on my trees finds no crlf or mixed files.

## Evidence (real output tails)
Full ctest (Release, docker):
```
16/16 Test #16: test_prayer_golden ...............   Passed    9.42 sec
100% tests passed, 0 tests failed out of 16
```
test_prayer_golden from HEAD:
```
layer1(<each of 15 methods>) compared=184704 mismatches=0
tromso: polar_latitude=2184 out_of_order=8 invalid_result=51 computed=97
guardSilentElsewhere: computed=170820
legacy-calc.json: cases=11676 compared=81732 mismatches=0
legacy-maghrib-delay.json: cases=1981 compared=13867 mismatches=0
legacy-adjustments.json: cases=1200 compared=8400 mismatches=0
ruling-7 guard (expected) legacy-polar.json#47 MoonsightingCommittee 2026-12-21: old asr=10:46:00Z dhuhr=10:47:00Z
ruling-7 guard (expected) legacy-polar.json#59 MoonsightingCommittee 2026-12-21: old asr=10:28:00Z dhuhr=10:47:00Z
legacy-polar.json: cases=218 compared=595 mismatches=0
legacy-auto-region.json: grid=5183 compared=10884 mismatches=0
legacy-next-prayer.json: cases=1664 rolledOverToTomorrow=88 compared=16640 mismatches=0
layer2 total: compared=132118 mismatches=0 | not compared: legacyDateField=14922 (machine-zone text), string-latitude cases=1 | deviations by design: Auto TypeError -> resolved=1, ruling-7 guard on a legacy success=2
Totals: 25 passed, 0 failed, 0 skipped, 0 blacklisted, 9331ms
test_prayer_units: Totals: 18 passed, 0 failed
```
3-TZ runs (`TZ=$tz date +%z` printed +0000 / +0300 / -0500):
```
Release   UTC|Baghdad|New_York: test_prayer_units Passed 0.29 s, test_prayer_golden Passed ~9.4 s, 100% tests passed
ASan+UBSan UTC|Baghdad|New_York: test_prayer_units Passed ~1.4 s, test_prayer_golden Passed ~50 s, 100% tests passed (no runtime error lines)
```

**Red-then-green.** Before this change the prayer tests did not exist. Each mutation below was applied to a scratch copy of the tree (never committed), rebuilt and run.

| # | Mutation | Golden result | Unit result |
|---|---|---|---|
| M1 | C `round` replaces JS Math.round | 25/25 pass (not caught) | FAIL mathRoundIsJavaScriptRound |
| M2 | seconds as `floor((num-h)*3600 - m*60)` | 25/25 pass (not caught) | FAIL timeComponentsFloorChain (after I pinned 2 boundary inputs found with Node) |
| M3 | `sin` from libm | 25/25 pass | 17/17 pass at that time; now caught by fdlibmMatchesV8 (see M9) |
| M4 | Nearest rounding `>=30` changed to `>30` | layer1 ~1,500–1,560 mismatches per method on every method shown | – |
| M5 | `new Date` rounds instead of truncating | layer1 MC 640, legacy-calc 21, legacy-polar 11; tromso and guard slots fail | FAIL dateSemantics |
| M6 | ruling-7 guard disabled | FAIL tromsoGuard, legacyPolar | – |
| M7 | isha interval counted from maghrib | QatifShia/UmmAlQura/Qatar 22,986 each; legacy-calc 1944; maghrib-delay 480 | – |
| M9 | all trig and pow from glibc | 25/25 pass (not caught) | FAIL fdlibmMatchesV8 and qibla (1-ulp bit compare) |
| M10 | midnight computed after the maghrib delay | maghrib-delay 1500, adjustments 600, next-prayer 1054 | – |
| M11 | next prayer `>=` changed to `>` | next-prayer 580 | FAIL nextPrayerRule |

**Plainly: the golden fixtures do not tell fdlibm from glibc** (M3 and M9 pass golden), and they do not catch C round (M1) or a reordered seconds formula (M2). Those four are guarded only by the unit tests: bit-exact Node expectations for `fdlibmMatchesV8` (14 recorded adhan arguments where glibc ≠ V8), `qibla`, `mathRoundIsJavaScriptRound` and `timeComponentsFloorChain`.

## Changes made in this last stretch
- **`js::round` fix.** It now returns -0 for [-0.5, 0), per ECMA Math.round. A bit-exact unit assertion found this, not the fixtures.
- **Bit-exact double comparisons.** All double comparisons in both test files now go through `QCOMPARE_EXACT`, which compares bit patterns, because plain QCOMPARE on doubles is fuzzy.
- **New unit tests.** Added `fdlibmMatchesV8` and the two TimeComponents boundary cases.
- **fdlibm target flags.**
  - Added `-fwrapv` in all builds. fdlibm assumes wrap-around, and UBSan found a signed overflow in e_atan2.c:74. After adding the flag I re-ran the V8 probe on host gcc x86-64: still 0 diffs on all 7 trig functions.
  - Added `-fno-sanitize=shift-base`, under MITHNAH_SANITIZE only, because of the left shift of a negative value at e_pow.c:305. All other ASan/UBSan checks stay on.
  - The upstream .c files are unchanged.
- **Golden test timeout.** Lowered from 1800 to 600 after measuring the ASan run at ~50 s.
- **core/prayer/README.md written.** It covers port notes, exactness rules, the API date contract and the service decisions.

## Files written (all new except the +5 lines appended to tests/golden/CMakeLists.txt)
- /home/ali/work/mithnah/core/prayer/{CMakeLists.txt, README.md, astronomical.*, solar_time.*, adhan_port.*, methods.*, regions.*, qibla.*, prayer_service.*, detail/js_math.h}
- /home/ali/work/mithnah/core/third_party/fdlibm/
  - 18 netlib .c files, fdlibm.h and readme: byte-identical to https://www.netlib.org/fdlibm/, SHA-256 list in README.md
  - CMakeLists.txt, README.md, fdlibm_api.h, mithnah_fdlibm_prefix.h
- /home/ali/work/mithnah/tests/golden/{prayer_test.cpp, gzip_reader.cpp, gzip_reader.h, CMakeLists.txt (block appended)}
- /home/ali/work/mithnah/tests/unit/prayer/{CMakeLists.txt, test_prayer_units.cpp, v8_math_probe/{record.mjs, compare.c, pow_variants.c, README.md}} (the probe is not built by ctest)

## Verified vs assumed
**Verified (measured):**
- Zero mismatches on all layer-1 and layer-2 values in Linux x86-64 docker: Release and ASan+UBSan, in 3 time zones.
- V8 (Node 24.22.1) trig is bit-identical to fdlibm 5.3 on 2,316,793 recorded arguments.
- fdlibm pow(T,2) equals V8. pow(T,3) differs by ≤1 ulp in 21,469 cases, and a unit test proves this never changes any dependent sum for any day 1900–2100.
- The fdlibm sources match netlib byte for byte.

**Assumed / unverified:**
1. **Windows build and results.** MinGW 8.1 i686 has not been built, including whether fdlibm compiles warning-free if -Werror reaches the third-party target. Bit equality of results on 32-bit SSE2 is also unverified.
2. **V8 Math.pow source.** "V8 Math.pow = the C library's pow" rests on V8's `--use-std-math-pow` default. glibc itself differed from Node on 151 of 401,194 pow calls, so the exact pow V8 uses is not pinned down. This is harmless here per the 1-ulp proof.
3. **`-fwrapv` probe coverage.** The probe with `-fwrapv` was re-run only on host gcc x86-64.

## Open items for the director
1. **Ruling-7 deviation:** legacy-polar #47 and #59 (MoonsightingCommittee at 66 and 66.5 N, 2026-12-21). The old app showed asr before dhuhr; we return `prayer.out_of_order`. The test accepts only these cases, pinned at exactly 2.
2. **Guard design:** the guard is evaluated on the method's own times (method adjustments included), excluding user adjustments (±60) and the maghrib delay. It uses strict ordering.
3. **Auto passed to the calculator** was a TypeError in the old code. The service resolves it to the region's method (1 case).
4. **Not compared in layer 2:**
   - the string-latitude legacy case (not expressible in the typed API);
   - legacyDateField, 14,922 values (machine-zone text).
5. **API date contract (NOTES item 6):** the input is adhan's civil date. In zones far from their meridian, dhuhr for civil date D falls on local date D+1. Which date the wall passes needs a decision.
6. **Next-prayer gap kept as legacy:** the after-local-midnight behaviour reproduces the old code. QatifShia keeps isha computed from sunset, as adhan does.
7. **Changes to the vendored fdlibm target:** `-fwrapv` in all builds, and `-fno-sanitize=shift-base` under the sanitizer build only. Needs approval.
8. **Test coverage:** golden fixtures alone cannot detect a libm or rounding substitution (M1, M2, M3, M9). Keep the unit tests mandatory in CI.
9. **Main session:** push `6e3cb7a..4e1e5a5` and run Windows CI.