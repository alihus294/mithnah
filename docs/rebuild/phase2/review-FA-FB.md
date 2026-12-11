# Independent review of F-A (1f29b6a, 54b59e5) and F-B (0730012) against PHASE2-ORDERS.md

Review was read-only. I built from `git archive` copies in /tmp/claude-1000/s/303728979244/scratchpad/{fa,fb,head}, with docker builds into /tmp inside the containers. Nothing was edited, committed or pushed.

**Summary:** every check I could run reproduces. The Windows-side items could not be run, and no CI run exists for any of these commits (origin/rebuild is still at 19c8bdd).

## Verdict per check

### F-A, re-run

| Check | Verdict | Evidence |
|---|---|---|
| Docker build + ctest, exact order command, F-A tree | CONFIRMED | `100% tests passed, 0 tests failed out of 6` (version, civil_date, result, clock, font_engine_freetype, app_smoke) |
| ASan+UBSan build, `ctest-tz.sh`, UTC / Asia/Baghdad / America/New_York | CONFIRMED | Each zone ended `100% tests passed ... out of 6`, rc=0. I mounted the host `/usr/share/zoneinfo`. |
| Release build, same 3-zone run | CONFIRMED | 3x 6/6, rc2=0 |
| Modular scheme, proved on the real tree | CONFIRMED | `git diff --stat 1f29b6a..HEAD` over `CMakeLists.txt`, `cmake/`, `core/CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/unit/CMakeLists.txt`, `.github`, `app`, `launcher` is empty. The HEAD tree, with 2A/2B/2C modules added, built with `mithnah core modules: common mithnah_prayer;mithnah_time;mithnah_hijri;mithnah_events;fdlibm`. Result: `100% tests passed, 0 tests failed out of 16`, including `test_prayer_golden` and `test_hijri_golden`. |
| `.gitattributes` | CONFIRMED | A fresh `core.autocrlf=true` clone at 0730012 has 0 CRs in the decks and `ls-files --eol` shows 744 `i/lf w/lf` plus 374 `i/-text w/-text` (TZif). The pack there is sha256 `109fcf65...c3b0` with contentSha256 `59e877b0...2786`, equal to the Linux pack. |
| CI action SHAs pinned and real | CONFIRMED | `gh api` resolves checkout, download-artifact, setup-node, setup-python and upload-artifact `v4`/`v5` tags to the pinned SHAs. `jurplel/install-qt-action` b344308 is the commit "Build v4.5.0" (tag v4.5.0). |
| `ci.yml` / `tools/ci/*.ps1` syntax | CONFIRMED, with a caveat | The 3 `.sh` blocks pass `bash -n`. All 20 pwsh blocks plus `coldstart.ps1`, `footprint.ps1` and `jobrun.ps1` parse under pwsh 7. They are all ASCII, so the PowerShell 5.1 encoding risk is nil. I parsed with pwsh 7, not 5.1. |
| W2 compile-line step has teeth | CONFIRMED | I ran the real step (`windows-5`) under pwsh on a synthetic `compile_commands.json` built from the HEAD configure. Complete flags: only the expected "no compile command for launcher/main.cpp" (Linux has no launcher). With `-mfpmath=sse` removed from an fdlibm unit, it fails with `W2 FAIL: ...fdlibm... is missing: -mfpmath=sse`. |
| `assert_pe_floor.py` discriminates | CONFIRMED on DLLs only | On the Qt5Core and libwinpthread DLLs it reports `OS version 4.0, expected 6.1` plus no DEP/ASLR. The MinGW default is 4.0, so the explicit linker flags are required. It was not run on a built exe, because none exists locally. |
| Hygiene greps | PARTIAL | Pass on HEAD. They catch `<private/..>`, `<QtGui/private/..>`, `*_p.h`, `QDateTime::current*` and `time(` (see N2). |
| Top-level catch, exit 70, no private headers in `main.cpp` and `font_policy.h` | CONFIRMED by reading | Not re-injected. |
| Cold first paint, fresh Windows clone pack SHA, CI green, Windows-only steps | NOT RUN | No push, no Windows. The builder said the same. |

### F-B, re-run

| Check | Verdict | Evidence |
|---|---|---|
| `validate.py content/decks --expect 560` | CONFIRMED | `auto-hidden, reason pending-quran-text-review: 17 decks, 264 sites`, `visible decks: 539`, `OK`, rc=0. `--sites` and `--check-reviews` also pass. |
| No visible deck matches pattern (a) or (b) | CONFIRMED | My own scan lists every character after a digit, over all 53,872 string leaves (`iter_text` misses none). The 264 sites are all Mn marks, 0 pattern (b), and no non-Mn lookalikes (Lm, So, Cf) exist after a digit. `test_autohide.py` uses an independent regex. With `Mn` removed from `autohide.py` the suite fails 10 tests, so the tests catch regressions. |
| Pack deterministic | CONFIRMED | Both runs `109fcf65...c3b0`. Index: `hidden by reason: {'incomplete': 4, 'pending-quran-text-review': 17}`, header `flags` 0. |
| `tests/content` | CONFIRMED | `Ran 57 tests ... OK (skipped=1)` (fontTools absent) |
| `tests/data/run.sh` | CONFIRMED | node 10/10 pass, python `Ran 28 tests ... OK`, `cities packed size: ... 'packed': 994506 (limit 1000000)` |
| `migrate.py --check`, `pack.py check` | CONFIRMED | 0 differ, determinism and round trip PASS |
| Glyph coverage, zero missing | REFUTED as a gate, and the builder reported it as FAIL | Independent check with `fc-query` on the font (800 code points, TTF SHA `794bac8d...`, matching the builder): U+2735 is missing in the visible deck `samat`, at `content/decks/samat.json:448`. City Arabic names and the 21 hidden decks have 0 missing. The test pins that one code point, so the suite is green while the gate is not met. |
| Ruling 1 removal | CONFIRMED | No `waqf_transform` or `--waqf-transform` in `tools/content` or `tests`. `pack.py` rejects non-zero flags. |
| Ruling 9 | CONFIRMED | `test_city_names.py` passes. The cities diff is 45 rows, `ar` only, and ids, coordinates, zones and order are untouched. |

## Blocking defects

- **B1 (needs a director decision): `content/decks/samat.json:448`** has `✵✵` (U+2735 x2) in a visible deck, and Scheherazade New has no glyph for it.
  - Failing scenario: the wall renders it from a fallback font or as a box. The order's "glyph coverage, zero missing" is not met.
  - Options: replace the character in `migrate.py`, hide `samat`, or approve system-font fallback.
  - This is not a builder defect, because deck text was out of scope.

I found no blocking defect in code that I could run.

## Non-blocking

- **N1 (ruling 6 not enforced): `app/CMakeLists.txt:3`** still links `Qt5::GuiPrivate` into the production `mithnah` target.
  - The CI grep for this only warns (`ci.yml`, step "Hygiene").
  - `main.cpp` includes nothing private. I removed the link in a scratch copy and `mithnah` built fine, so it is a one-token fix.
  - The builder skipped it as "owned by the app work order".
- **N2 (hygiene grep gaps):**
  - It misses `<qpa/...>` and `<QtGui/qpa/...>` includes; I planted three variants and all passed.
  - Its `[^_a-zA-Z]time\(` pattern flags the harmless `dt.time()` accessor. I planted one and it failed. A future `core/time` file using `QDateTime::time()` will turn CI red.
  - The clock grep covers `core/` only.
- **N3 (cold-start gate can pass vacuously): `tools/ci/coldstart.ps1`.**
  - The gate reads only the max of the uncapped runs.
  - It does not check `purge_standby_status == 0`, or that the standby list actually shrank, or that cold is clearly slower than the warm control. A failed purge gives warm numbers and a green gate.
  - Separately, the 5 s limit against the Phase 1 cold measurements of 6.6 to 21.7 s means a red first run is expected. CI hardware also says little about the weak target PCs.
- **N4 (stale doc): `docs/rebuild/CONVENTIONS.md:145`** still says content transforms "such as the waqf-after-digit move happen at pack time only". This contradicts ruling 1.
- **N5 (weaker check):** `footprint.ps1` now only checks `font_engine_request=freetype` on the installed tree. The real engine is proven only by the staged probe and by ctest. This follows from ruling 6 but is a weaker in-situ check.
- **N6 (`pack-windows` fragility):**
  - `compare` fails on a differing pack SHA even when contentSha256 matches.
  - Ubuntu's setup-python Python 3.12 links the system zlib (1.2.11), while Windows bundles zlib 1.3.x. Identical level-9 output is likely but unproven, and the failure message does name the cause.
  - The `qCompress`-size test for cities (`test_packed_city_data_within_limit`) is also zlib-version dependent, and sits only 5,494 bytes (0.55%) under the limit. It could flip on a data or zlib change.
- **N7 (F-B report numbers):**
  - The builder wrote that 8 city names became null, 1 was normalised and 36 lost an LRM mark.
  - My diff of `content/data/cities.json` between 0730012^ and 0730012 shows 14 became null, 29 lost only an LRM mark, and 2 are other (a presentation-form name, and an LRM plus a comma). The total of 45 and `arabicNameSources.geonames` 8780 to 8766 (-14) agree with my numbers.
  - The data is fine; only the narrative is off.
- **N8:** the pack index changed (`foldVersion` 2, `hiddenReason`) but `format` stays 1. There is no consumer yet, so decide when the C++ reader lands.
- **N9:** `core/CMakeLists.txt` uses `EXISTS` without `CONFIGURE_DEPENDS` for module directories, so an existing build dir will not notice a newly added module until it is reconfigured. The `tests/unit` glob does use `CONFIGURE_DEPENDS`.
- **N10 (UNCERTAIN):**
  - The `main.cpp` comment "Qt itself never lets an exception out of a slot" is unverified.
  - `test_result`'s abort-in-child test on Windows could trigger a WER dialog; it checks only "not a clean exit".
- **N11 (ruling 9 reading):** the builder read it as shortcut labels used as search labels, not as the row's `ar`. That is plausible and tested, but it is an assumption for the director to confirm. Likewise the reading of "packed" as the compressed size.

## Not checked

- Anything on Windows or MinGW 8.1, including the real exe PE headers, the compile flags on MinGW 8.1, the W2 step under PowerShell 5.1, cold-start numbers, and `coldstart.ps1` execution.
- `ci.yml` as a whole on GitHub, including the new `content` and `pack-windows` jobs, the artifact hand-off, and the Linux job end to end.
- `build-cities.py` re-run: it needs the large GeoNames downloads. I verified only its output (diff plus font coverage).
- The fontTools versus built-in cmap agreement. I used `fc-query` instead, which agrees with the built-in reader's 800 code points.
- Qt's actual rendering of U+2735 via fallback.
- The 3-zone matrix on the F-B tree (no C++ changes there).