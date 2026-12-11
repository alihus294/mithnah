## Work order 2B (core/time): report

I committed two commits locally on `rebuild` and did not push them, because my rules forbid pushing. That means there is no CI run.
- `7cf114c` feat(2B): core/time. It contains the TZif reader with the POSIX footer, the zone conversions and the time source.
- `9c20313` fix(2B). It aligns time.sync with protocol README 4.3, adds a wall acknowledgement, adds restart tests and fixes the include order.

### Status
| Check | Result |
|---|---|
| 76 zones zero diff vs `tests/golden/tz-offsets.json` | PASS: 76 zones, 1776 samples, 254 transitions, 0 diffs |
| Footer-only pass from 2026-03-10 | PASS: the only differing zone is `Africa/Casablanca`, the same result as `tests/data/test_tz_golden.py` |
| Unit tests: gap, overlap, dead CMOS, offset disagreement, correction | PASS: `test_time_source` 19/19, `test_time_zone` 10/10, `test_time_posix_tz` 34/34 |
| Green under TZ=UTC, Asia/Baghdad and America/New_York (Release) | PASS: 14/14 under each zone |
| Malformed corpus + fuzz under ASan+UBSan (`-DMITHNAH_SANITIZE=ON`, Debug), 3 zones | PASS: 14/14 under each zone |
| Red-then-green | PASS (details under Evidence) |
| Hygiene greps (clock reads, private headers) on `core/time` | PASS: rc=1, no matches |
| Line endings | PASS: all 16 files are `i/lf w/lf` |
| Your literal docker command on the live tree (root) | NOT RUN, because other workers' uncommitted files sit in the tree. I built `git archive 9c20313` with `--user` instead. |
| CI / Windows / MinGW 8.1 32-bit compile | NOT RUN |

### Evidence
- **Build of the committed tree.** `git archive 9c20313` was built in the `mithnah-qt-dev` image with the host zoneinfo mounted and `-j4`. The commit already includes 2C's modules (`core modules: common mithnah_time;mithnah_hijri;mithnah_events`).
  - Release, `tools/ci/ctest-tz.sh`:
    ```
    === ctest under TZ=UTC ===              100% tests passed, 0 tests failed out of 14
    === ctest under TZ=Asia/Baghdad ===     100% tests passed, 0 tests failed out of 14
    === ctest under TZ=America/New_York === 100% tests passed, 0 tests failed out of 14
    ```
  - ASan+UBSan Debug: each zone ended `100% tests passed, 0 tests failed out of 14`. Timings under UTC: `test_time_tzif` 0.75 s, `test_time_tz_golden` 1.11 s.
- **Test output lines.**
  - `tz golden: zones=76 samples=1776 transitions=254 diffs=0`
  - `footer-only pass: samples=1776 differing=[Africa/Casablanca]`
  - `fuzz: accepted=1106 rejected=28894` (30,000 seeded mutations)
- **Red-then-green, first case.** The sanitizer build failed first with `civil_date.h:66:72: runtime error: signed integer overflow: 10800000 + 9223372036854775807`. The cause was `proposeFromPhone(INT64_MAX)` calling `wallAt` before the range check.
  - Fixes: `Zone::wallAt` now saturates; the range check runs first; values read back from the store are bounds-checked.
  - The same build then passed, and tests for these cases were added.
- **Red-then-green, second case: three bugs injected into a scratch copy, then restored.**
  - `upper_bound` changed to `lower_bound` in `Zone::offsetSecondsAtSeconds`.
  - The OS-offset choice inside an overlap disabled.
  - Rule time `% 86400`.
  - Result: test_time_zone had 4 FAIL, test_time_source 2 FAIL (incl. `fallBackHourDoesNotRunBackwards`), test_time_posix_tz 2 FAIL (Santiago /24, Gaza /50), and tz golden 2 FAIL (`Africa/Cairo 2026-04-23T22:00:00.000Z: reader 7200 ..., golden 10800`). With the code restored, everything is green.
- **Independent references.**
  - The expected footer instants for 2040 were computed twice: once with `tests/data/tzif.py`, once with Python `zoneinfo` on the host tzdata. Both agree. Zones covered: New York, Sydney, Dublin, Nuuk, Santiago, Gaza, Chatham.
  - The table-vs-footer disagreement set for 2027–2037 is {Asia/Gaza, Asia/Hebron}, both in C++ and in an independent Python pass.

### What was built
Everything is under `/home/ali/work/mithnah/core/time/` (target `mithnah_time`, namespace `mithnah::time`).
- **`tzif_reader.h/.cpp`: strict RFC 8536 v2+ parser.**
  - All lengths are computed in uint64 and checked against the remaining bytes before any allocation. The file size cap is 256 KiB.
  - It rejects: truncated files, bad magic or version, v1-only files, typecnt of 0 or above 256, charcnt of 0, isut/isstd counts other than 0 or typecnt, oversized counts, and leap records.
  - It also rejects: transitions beyond ±1e14 s or not ascending, out-of-range type or abbreviation indices, utoff outside -89999..93599, isdst above 1, and bad indicators.
  - The footer must be `\n…\n`, printable ASCII, at most 255 bytes, and must parse. Trailing data after the footer is rejected.
- **`posix_tz.h/.cpp`: footer rules.**
  - Supports quoted names, the M/J/n rule forms, and rule times from -167 h to 167 h.
  - Negative DST works (Dublin).
  - Evaluation is total for any int64 instant.
- **`zone.h/.cpp`: one zone.**
  - The table applies before the last transition; from the last transition on, the footer applies (the same boundary as `tzif.py`).
  - `fromWall` returns Unique, Gap or Overlap. A gap is shifted forward; an overlap returns the first occurrence, and the second one is also reported.
  - `transitionsBetween` lists the offset changes.
  - `loadZone` checks the zone name (no `..`, absolute paths or odd characters), reads through `QFile`, and refuses a zone that has transitions but no footer.
- **`time_source.h/.cpp`: the app's notion of now.**
  - The OS wall clock is the truth, and UTC comes from it through the bundled zone.
  - Warnings: OS offset disagrees with the rules, time is before the build, time is before the last-seen stamp.
  - The last-seen stamp is written at most every 10 minutes, and never while the clock is suspect.
  - `TimeStore` is an injected interface (`MemoryTimeStore` for tests). The core does no file I/O.
- **Correction path (ruling 12 and protocol 4.3).**
  - A difference under 2 minutes is ignored. A phone time before the build is rejected (this maps to `time_too_early`). A phone time after year 9999, or a correction over 400 years, is also rejected.
  - Anything else becomes one pending proposal that changes nothing until `confirmProposal(id)` is called.
  - The proposal lasts 60 s. After a decline or timeout, a proposal for nearly the same time is ignored for 10 minutes.
  - On confirm, the correction is persisted as an app-level offset and the last-seen stamp is reset.
  - `acknowledgeClock()` is a wall-only reset of the last-seen stamp.

### Tests
- `tests/unit/time/{CMakeLists.txt, test_time_posix_tz.cpp, test_time_tzif.cpp, test_time_zone.cpp, test_time_source.cpp}`.
- `tests/golden/tz_test.cpp`, the C++ counterpart of `test_tz_golden.py`. It also checks wall-to-UTC at the edges of the gap and overlap of every golden transition.
- My delimited block in `tests/golden/CMakeLists.txt`.

### Facts verified vs assumed
- **Verified:**
  - All 359 bundled zones load and have a footer.
  - Every strict prefix of New_York, Baghdad, UTC and Sydney is rejected.
  - The fall-back hour gives increasing UTC with no warnings.
  - A dead-CMOS reboot after a correction is detected through the last-seen stamp.
- **Assumed / not run:**
  - The code has never been compiled with MinGW 8.1 32-bit or on Windows.
  - CI has not run.

### Open items for the director
1. **Deviation from "overlap first".** At the zone level `fromWall` returns the first occurrence, as specified. In `TimeSource`, though, inside a fall-back overlap the OS offset is used only to choose between the two instants the bundled rules allow. Without this, every autumn the repeated hour runs UTC backwards and raises false "before last seen" and offset warnings. An OS wall time that falls in a gap is reported as an offset disagreement. Please approve or reject both.
2. **Clearing a latched last-seen warning.** If the PC clock ran ahead and was then fixed by hand, a phone sync is ignored as "under 2 minutes", so only the new wall-only `acknowledgeClock()` clears the warning. The app/settings work order must wire it to a key press at the wall.
3. **App-level offset goes stale on a dead battery.** The offset (build-1D open item 5) is assumed, not ruled. On a dead CMOS battery every power cut makes the stored offset stale. The last-seen stamp detects this, as the tests show, but the operator must sync again.
4. **Numbers I chose myself:**
   - last-seen tolerance 10 min, write interval 10 min
   - correction bound 400 years
   - file cap 256 KiB
   - transition limit ±1e14 s (RFC's -2^59 "big bang" values are rejected)
   - leap-second records and v1-only files are rejected

   The 60 s proposal lifetime and the 10-minute no-nag window come from protocol README 4.3, where they are marked [P].
5. **Build time.** The build time is a constructor parameter. Nothing in the version unit supplies it yet; someone has to own it.
6. **Gaza and Hebron after 2037.** Their tzdata has year-by-year Ramadan rules that no footer can express. The table is exact through 2037; after that the footer is an approximation. Casablanca's footer differs from the golden data only in 2026, where the table is used.
7. **Shared file `tests/golden/CMakeLists.txt`.** I created it with the 2B block. 2C later committed its own block (84089f5). The 2A block is still uncommitted in the working tree, and I left it untouched. I committed through a private index, so another worker's staged deletions and the 2A block stayed out of my commits.
8. **To do before merge:** push both commits and run Windows CI. Check in particular the MinGW `-Werror` build and the 32-bit run of the fuzz test.

### Files
- `/home/ali/work/mithnah/core/time/` (CMakeLists.txt, posix_tz.h/.cpp, tzif_reader.h/.cpp, zone.h/.cpp, time_source.h/.cpp)
- `/home/ali/work/mithnah/tests/unit/time/` (CMakeLists.txt + 4 test files)
- `/home/ali/work/mithnah/tests/golden/tz_test.cpp`
- `/home/ali/work/mithnah/tests/golden/CMakeLists.txt` (2B block only)