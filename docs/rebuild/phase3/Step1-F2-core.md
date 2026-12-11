## F2-core report (rulings 1–10 and 13)

**Status: PARTIAL.** Every named check passes. Ruling 4 is only partly met: I did not vendor fdlibm's own `e_fmod.c`, because downloading a file needs the user's explicit permission and none was given (details under open item 1).

Commit `deff229` on `rebuild` is local only and **not pushed**; the main session pushes and runs Windows CI. It contains only my paths (76 files), committed with `git commit -- <paths>`.

### Status per check
| Check | Result |
|---|---|
| Prayer golden, 0 mismatches | PASS. All 15 methods log `layer1 <M>: compared=184704 mismatches=0`. Layer 2: `compared=132118 mismatches=0`. `test_prayer_golden` 26/26. |
| New test: no unavailable day at or below 65°; Tromso still flagged | PASS. `noUnavailableDayAtOrBelow65 … computed=980640 unavailable=0`. Tromso: `polar_latitude=2184 out_of_order=8 invalid_result=51 computed=97`. |
| nm: no libm symbol in the prayer objects (new ctest `prayer_no_platform_libm`) | PASS. Release: "imports 81 symbols, none from libm; fdlibm exports 18, all mithnah_fdlibm_*". ASan Debug: 150 symbols, none from libm. |
| Suppression test per README 4.3 | PASS (`test_time_source`) |
| Suppressed outcome mapped | PASS. `test_time_sync_reply` reads the outcome and error-code enums from the schema. |
| `node tools/protocol/validate.mjs` | PASS under Node 24.22.1 (Unicode 17) and Node 18.19.1 (Unicode 15.1). `valid 60/60 passed, invalid 121/121 rejected`. 1,114,112 code points swept through the schema pattern with 0 disagreements. |
| C++ wall-text test reads the same example files | PASS. `files=181 accepted=16 refused=56 other-invalid=11`. The full sweep of all 0x110000 code points against the table agrees. |
| Full ctest, Release, 3 time zones, built from `git archive HEAD` (deff229) | PASS. "100% tests passed, 0 tests failed out of 22" under UTC, Asia/Baghdad and America/New_York. |
| Full ctest, ASan+UBSan Debug, 3 time zones | PASS for every test of mine. No sanitizer reports; `test_prayer_golden` took 146–150 s and `test_hijri_golden` 141–144 s (timeout 600 s). The one failure, `test_storage_durable`, belongs to the 3-0 order and came from a stale shared-tree state; it passes at deff229 in the Release run above. ASan was not re-run from the archive. |

### Red-then-green evidence (all logs in `/tmp/claude-1000/s/303728979244/scratchpad/f2/`)
- **nm check, on true HEAD archives (`red-nm.log`).**
  - Release fails with "imports from the platform libm: fmod".
  - ASan Debug fails with floor, fmod, trunc and ceil.
  - So the unoptimised build imported more than the Phase 2 review measured.
- **validate.mjs, HEAD schema plus the new examples (`red-validate.log`).** "RESULT: FAIL (40 problem(s))": the two hijri-year examples and 38 wall-text ones are accepted by the old schema.
- **C++ reds come from a reconstructed tree (`red-ctest.log`, `red-hijri.log`)**: HEAD's time_source and hijri_calendar sources, plus the old guard semantics reverted by hand in `prayer_service.cpp`.
  - `test_prayer_units`: 4 fails (guardUsesUnrounded, fallbackIsha, dateRange, nextPrayerUnavailable).
  - `test_prayer_golden`: `unavailable=30`.
  - `test_time_source`: 4 fails.
  - `test_events`: 2 fails.
  - The hijri tests **abort** (`value()` on an `out_of_range` error) instead of failing an assertion.
- **wall_text has no red**: it is a new module.

### Files written
- **Core:** `core/prayer/{prayer_service.h,prayer_service.cpp,astronomical.cpp,regions.cpp,detail/js_math.h,README.md}`, `core/time/time_source.{h,cpp}`, `core/hijri/hijri_calendar.{h,cpp}`, `core/events/events.h`, `core/common/wall_text.{h,cpp}` (new) plus `core/common/CMakeLists.txt`.
- **Protocol:** `remote/protocol/{README.md, remote-protocol.schema.json, wall-text-ranges.json (new), time_sync_reply.h (new)}`; 41 new invalid and 3 new valid examples.
- **Tools:** `tools/protocol/gen-walltext.mjs` (new), `tools/protocol/validate.mjs` (new check 9).
- **Tests:**
  - `tests/unit/prayer/{test_prayer_units.cpp, CMakeLists.txt, check_no_libm.cmake}`
  - `tests/unit/time/{test_time_source.cpp, test_time_sync_reply.cpp, CMakeLists.txt}`
  - `tests/unit/hijri/test_hijri_calendar.cpp`, `tests/unit/events/test_events.cpp`
  - `tests/unit/common/*` (new)
  - `tests/golden/{prayer_test.cpp, hijri_test.cpp}`

### What changed, and facts I measured
- **New fact:** the old guard made **Oslo (59.9° N, a fixture city) unavailable on 2027-08-20** with Egyptian and Kuwait, a date outside the fixtures. 30 results across 2026–2028 were wrongly unavailable in total.
- **Guard (ruling 1).** It now flags only a missing value, asr before dhuhr, or asr after sunset, on unrounded times with non-strict comparisons.
  - Consequence: at Fairbanks on 2028-09-01 (MuslimWorldLeague) isha comes before maghrib and is now shown; a test pins this.
  - The Phase 2 review's Tórshavn isha-before-maghrib case did **not** reproduce: in Node, adhan gives isha 21:10Z, after maghrib 20:19Z.
- **Hijri (ruling 8).** The table and the civil arithmetic start 1 Muharram 1356 and 1 Muharram 1501 on the same day (measured), so there is no seam. The calendar now runs 1300–1700 AH (1882-11-12 to 2271-12-03), and a correction cascade is absorbed inside that margin.
- **Qt version.** Qt 5.15.2 reports `QChar::currentUnicodeVersion()=23` (presumably Unicode 13). The wall-text table is Unicode 17.0 and does not depend on QChar.
- **Lone surrogates.** `QJsonDocument` keeps them; I measured this, so the C++ example test sees lone surrogates as they are.

### Assumed, not verified
- `check_no_libm.cmake` on MinGW i686 COFF archives: the symbol prefixes and any extra global symbols are unmeasured.
- `jsMathMatchesIeee` uses the C library's fmod and floor as its oracle. If Windows CI fails there, suspect msvcrt before the code.
- Nothing was built or run on Windows; that needs the main session's CI.

### Open items for the director
1. **Ruling 4 is partial.** fdlibm's own `e_fmod.c` is not vendored, because fetching it from netlib needs the user's explicit permission. The prayer code instead uses `js::jsRemainder`, my exact long-division fmod, which matches the C library's fmod bit for bit on 200,000 random pairs plus special values. The libm-free goal is met and nm-checked. If the user approves the download, add `e_fmod.c` with its hash to `core/third_party/fdlibm/README.md`, the prefix header and `fdlibm_api.h`, and make `jsRemainder` call it.
2. **Decide: what "plain spaces" means (ruling 13).** I took it as general category Zs, so NBSP, U+3000 and U+2000–U+200A are allowed inside text but never count as visible. An existing valid example already used NBSP. To narrow it to U+0020 only, change one line in `gen-walltext.mjs` (add `\p{Zs}` back out) and regenerate.
3. **Wall-text consequences.** These are now refused: U+06DD (end of ayah, so pasted Quranic text carrying it is rejected), U+200B and U+00AD anywhere (both were allowed inside text before), and text that is only an emoji or symbols.
4. **My readings of the rulings.**
   - Ruling 6: I kept the existing wire value `time.synced {outcome:"suppressed"}`; there is no `applied` on the wire (README 4.2).
   - `RejectedOutOfRange` maps to `invalid_payload`; the schema cap on `phoneUtcMs` makes it unreachable.
   - `nextPrayer` on 2200-12-31, once nothing remains that day, gives "unavailable" with the code `prayer.bad_date`.
   - An unanswered proposal now times out on its own at receipt + 60 s. That is my extension of ruling 7, so the app does not have to report the timeout.
5. **API changes that affect others.**
   - `HijriCalendar::firstDay()` and `lastDay()` now return 1882 and 2271, not 1937 and 2077. Use `kFirstSupportedYear`/`kLastSupportedYear` for the data years.
   - `prayer::nextPrayer` now returns `Result<NextPrayerState>`.
   - `remote/protocol/time_sync_reply.h` is header-only until Phase 5.
6. **validate.mjs check 9** needs `core/common/wall_text.cpp` under `--root`. The partial-root mutation runs described in the phase 1/2 docs would now fail there; no CI job passes `--root`.
7. **Runtime:** the new sweeps make the prayer and hijri golden tests take about 150 s each under ASan, against a 600 s timeout.
