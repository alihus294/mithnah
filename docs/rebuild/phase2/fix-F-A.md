# F-A report (builder, Sonnet 5.5)

Two commits are on local `rebuild`. I did not push (my rules forbid it), so no CI run exists. Everything below is what I ran locally, or is marked as not run.
- 54b59e5: `.gitattributes`
- 1f29b6a: the rest (28 files)

## Status
| Check | Result |
|---|---|
| Docker build + ctest, your exact command (root, `-j4`) | PASS, 6/6 tests |
| ASan+UBSan build, ctest under TZ=UTC / Asia/Baghdad / America/New_York | PASS, 6/6 under each zone |
| Release ctest under the same 3 zones | PASS |
| Modularity proof (scratch copy, zero shared-file edits) | PASS |
| `.gitattributes` | PASS (checks below) |
| Content/data checks run on the host | PASS (details below) |
| CI run of `ci.yml` green on push | NOT RUN (cannot push) |
| Cold first paint (5 runs per leg, 4 legs) | NOT RUN, no numbers |
| Fresh Windows clone reproduces pack SHA-256 | NOT RUN on Windows; Linux side and CRLF simulation done |
| Windows-only code (W2 step, PE-header check, probe step, `coldstart.ps1`) | NOT RUN; only parsed |

## Evidence
- Your docker command ended with:
  ```
  5/6 font_engine_freetype Passed
  6/6 app_smoke Passed
  100% tests passed, 0 tests failed out of 6
  ```
- ASan build, all three zones: `=== ctest under TZ=UTC / Asia/Baghdad / America/New_York ===` each ended `100% tests passed, 0 tests failed out of 6`.
- The 3-zone check is not vacuous. The docker image has no `/usr/share/zoneinfo`. Without it, `ctest-tz.sh` refuses to run (`TZ=Asia/Baghdad gives offset +0000 ... refusing to run a vacuous matrix`, rc=2). Running `test_clock` with `TZ=Asia/Baghdad MITHNAH_REQUIRE_TZ=1` and no zone database fails (`Actual 0, Expected 10800`). With the host zoneinfo mounted it passes under all three zones.
- Modularity proof, in a scratch copy: a dummy `core/prayer` (C++ module linking a `fdlibm` C library), `core/third_party/fdlibm`, `tests/unit/prayer/` and `tests/golden/CMakeLists.txt`. The cmake output was `mithnah core modules: common mithnah_prayer;fdlibm`, and ctest passed 7/7. The prayer test read `MITHNAH_GOLDEN_DIR/dummy.txt`. No shared file was edited.
- `.gitattributes`:
  - `git add --renormalize .` in a fresh clone changed nothing.
  - `git ls-files --eol content tests/golden remote/protocol` gave 684 `i/lf w/lf` and 374 `i/-text w/-text` (the TZif files). The 15 `.gz` files are binary.
  - In a clone with `core.autocrlf=true` and the new file, there are 0 CRs. `sha256sum -c tests/golden/SHA256SUMS` passes. The pack came out as sha256 `687aa003…ba4ab`, contentSha256 `59e877b0…2786`, the same as Linux and the same as the Phase 1 review.
  - Control: the same clone at 19c8bdd (no `.gitattributes`) gets CRLF files (2475 CRs in one deck). Its contentSha256 is `aedf4224…` and its pack is `fca3bc96…`. So the check does catch CRLF drift.
- Content and data on the host, all pass:
  - `validate.py --expect 560` OK
  - `migrate.py --check` 0 differ
  - `pack.py check` determinism and round trip PASS
  - `unittest tests/content` OK
  - `tests/data/run.sh` after `npm ci` in `tools/golden`: 16 Python tests OK
  - `node validate.mjs` PASS (protocol 26/26 client, 12/12 server)
- Top-level catch: in a scratch copy I injected `throw std::length_error` into `runApp`. The log showed `event=app.fatal kind=std_exception`, and the exit code was 70. The injection is not committed.
- Hygiene greps tested: they flag a planted private include and a planted `QDateTime::current` under `core/`, and they pass on the real tree.
- Parsing only (no run): `ci.yml` YAML loads with 4 jobs. Every pwsh/powershell `run:` block and every `tools/ci/*.ps1` parse. All shell blocks pass `bash -n`. `coldstart.ps1 -Gate` returns rc=1 on a failing json and rc=0 on a passing one.

## What changed
- **Build**
  - `CMakeLists.txt` now enables C (for fdlibm) and calls `add_subdirectory(tests)`.
  - `cmake/MithnahDefaults.cmake` gives every target `-msse2 -mfpmath=sse -ffp-contract=off` (x86 and Windows). It adds `mithnah_third_party_defaults`, which has the same flags but no `-Werror`.
  - New `cmake/MithnahModules.cmake` has `mithnah_add_core_module` and `mithnah_add_unit_test`. The test helper passes `MITHNAH_SOURCE_DIR`, `MITHNAH_GOLDEN_DIR` and `MITHNAH_CONTENT_DIR`.
  - `core/CMakeLists.txt` adds `common` always. It adds `prayer`, `time`, `hijri`, `events` and `third_party/fdlibm` when a `CMakeLists.txt` exists, and requires the target names `mithnah_prayer`, `mithnah_time`, `mithnah_hijri`, `mithnah_events`, `fdlibm`.
  - `tests/CMakeLists.txt` adds `unit`, every `tests/unit/*/` that has a `CMakeLists.txt`, and `tests/golden`.
- **core/common** (namespace `mithnah::common`, include root is `core/`, so `#include "common/civil_date.h"`):
  - `civil_date.h/.cpp`: `CivilDate{y,m,d}`, `CivilDateTime`, `UtcMs{ms}`, `daysFromCivil` / `civilFromDays`, weekday, `dayOfYear`, `addDays`, `daysBetween`, floor division. They are total, saturating, with no UB.
  - `result.h`: `Error{code,message}`, `Result<T>`, `Result<void>`/`Status`. Reading the value of a failure aborts the process.
  - `clock.h/.cpp`: `Clock::read()` returns `{utc, wall fields, osOffsetSeconds}` from one instant. Also `systemClock()` and a header-only `FakeClock`.
  - Tests are `test_civil_date`, `test_result` and `test_clock`. `test_civil_date` checks every day of years 1..9999 against `QDate`, plus a long instant sweep against `QDateTime`.
- **app**
  - `main.cpp` has no private headers. It has a top-level catch, `runApp()` with `main()` returning 70 on any exception.
  - New `app/font_policy.h` holds the shared argument pinning and hinting policy.
  - The app now reports `font_engine_request=freetype` instead of `engine=`.
  - `tests/unit/font_engine_probe.cpp` is the only code that uses private headers. It is a test, never shipped, and runs under ctest as `font_engine_freetype`.
  - `app_smoke.cmake` and `footprint.ps1` were adapted to the new key.
- **CI** (`.github/workflows/ci.yml`, `tools/ci/`)
  - Actions are pinned by SHA.
  - The paths filter now includes `tests/**`, `content/**`, `remote/**`, `tools/{content,golden,protocol}/**` and `.gitattributes`.
  - Linux job: hygiene greps, `ctest-tz.sh` for Release and for ASan.
  - New `content` job: validate, migrate check, pack check, unit tests, `tests/data/run.sh`, protocol check, pack report.
  - New `pack-windows` job: `needs: content`; it packs on a fresh Windows checkout and compares with `pack_report.py compare`.
  - Windows job:
    - W2 is now derived from every compile line in `compile_commands.json`, including `-mfpmath=sse` and `-ffp-contract=off`.
    - `assert_pe_floor.py` requires exact OS/subsystem 6.1, i386, DEP and ASLR in every built exe.
    - A staged-tree font probe step.
    - A cold-start step.
    - A cold-start gate as the last step (`if: always()`).
  - New or changed scripts in `tools/ci/`: `ctest-tz.sh`, `coldstart.ps1`, `jobrun.ps1` (the Job Object code extracted from `footprint.ps1`), `pack_report.py`, `assert_pe_floor.py`.
- `docs/rebuild/CONVENTIONS.md`:
  - Rewrote §2 (layout and include spelling).
  - New §2b (module plug-in rules, golden path definitions, TZ matrix).
  - Updated §1, §7, §8, §9 and §10.
  - New §11 (line endings) and §12 (cold start).

## Facts verified vs assumed
- **Verified locally:** all the evidence above.
- **Assumed, not run:**
  - On Windows, `test_result`'s abort-misuse child tests (msvcrt `abort()` exits with code 3 and shows no dialog).
  - `Add-MpPreference` works on the runner.
  - The standby-list purge (`NtSetSystemInformation`) succeeds. The script records the status codes, standby MB before and after, and a warm control run, so a failed purge shows up as cold ≈ warm.
  - Defender real-time protection is active. If it is off, the JSON says the two legs are not distinguishable.
  - The Windows `python` stdout encoding. I set `PYTHONUTF8=1` for the job.
- **Cold start gate prediction:** Phase 1 saw cold first paints of 6.6 s and 21.7 s. The uncapped ≤ 5 s gate will probably be red on the first CI run. I did not soften it. It runs last, so the other evidence is still produced. If it is red, the fix belongs in Phase 4 or 6 (bundled fonts, or the splash).
- **"Cold" definition:** a fresh copy of the app folder plus a purged standby list. `C:\Windows\Fonts` is cold only through the purge. The Defender exclusion covers the copy folder only.

## Open items for the director
1. **Push and CI:** the main session must push and run Windows CI. The first run may need small fixes in the Windows-only steps.
2. **`app/CMakeLists.txt`** is outside my file list and still links `Qt5::GuiPrivate`. This is harmless without a private include, but it is the real ruling-6 enforcement point. The CI grep only warns about it (`::warning::`). Please make `app/CMakeLists.txt` drop it, then turn that warning into a failure.
3. **Include spelling:** `core/` is the include root, so modules use `"common/civil_date.h"`, `"prayer/..."`. §2 of CONVENTIONS no longer says `core/include/mithnah/<module>/`. Only `mithnah/version.h` keeps the old place.
4. **New CI rule:** it fails the build if code under `core/` (outside `common/` and `third_party/`) reads the OS clock directly. 2B must take an injected `Clock`.
5. **`tools/env/Dockerfile`** (not mine) lacks tzdata and node. Locally, mount `-v /usr/share/zoneinfo:/usr/share/zoneinfo:ro` for the TZ matrix. `tests/data/run.sh` needs host node.
6. **Protocol check wired in:** the `content` job now runs `tools/protocol/validate.mjs`. F-D breaking it will show red there.
7. **F-B / pack.py:** `pack_report.py` calls only `pack ... -o` and `list`, so F-B removing `--waqf-transform` will not break it. `tests/content/test_waqf.py` still runs in the `content` job until F-B deletes it.
8. **Pack SHA across platforms:** the `pack-windows` job fails if the pack bytes differ even when contentSha256 matches (a different zlib). It prints both zlib versions. Decide whether that should stay a hard fail.

Files: /home/ali/work/mithnah/{.gitattributes, CMakeLists.txt, cmake/MithnahDefaults.cmake, cmake/MithnahModules.cmake, core/CMakeLists.txt, core/common/*, tests/CMakeLists.txt, tests/unit/{CMakeLists.txt, app_smoke.cmake, font_engine_probe.cpp, test_civil_date.cpp, test_result.cpp, test_clock.cpp}, app/{main.cpp, font_policy.h}, tools/ci/*, .github/workflows/ci.yml, docs/rebuild/CONVENTIONS.md}. `app/font_policy.h` is a new file in `app/`; that is one step beyond the listed `app/main.cpp`.