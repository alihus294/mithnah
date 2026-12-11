## Status

| Check | Result |
|---|---|
| Ruling 15 / coldstart.ps1 crash: root cause found, fixed, self-test passes | **PASS** (local, pwsh only) |
| Ruling 14: GuiPrivate removed, hygiene script | **PASS** (local) |
| Ruling 11: validator checks auto-content deck ids | **PASS** (local) |
| Ruling 12: decorative lines dropped, glyph-less decks hidden, glyph gate | **PASS** (local) |
| Content CI failure: hash-pinned requirements, `--require-hashes` install | **PASS** (local install and cross-platform download) |
| ci.yml green (linux, windows, content, pack-windows), footprint.json in thresholds | **NOT RUN.** My rules forbid pushing. The main session must push and run Windows CI. |

Overall: **PARTIAL**. Everything below was checked locally. There is no CI evidence yet.

Commits on branch `rebuild`, local only, not pushed:
- `6a47c3a` ci(F2-CI): rulings 11, 12, 14, 15 and the two CI failures
- `1ee248c` ci(F2-CI): pass `--auto-content` explicitly, print the reference count, time-box the cold-start step

Another worker's commit `72e88af` (3-0) sits between them. I committed only my own paths.

## Evidence

**1. coldstart.ps1 crash.**
- Cause: PowerShell names are case-insensitive. The local `$runs = @()` in `Measure-Leg` shadowed the parameter `$Runs`, giving `1 -le @()`.
- Reproduced in pwsh 7.6.9 with the exact CI error text: `Could not compare "1" to "". ... System.Object[] ... System.Int32`.
- Re-injecting the bug into the new script makes the self-test fail with the same error, so the test has teeth.
- Self-test `tools/ci/test/coldstart.tests.ps1` ends with `coldstart self-test: all assertions passed`.
  - It ran on pwsh 7.6.9 locally, and in docker `mcr.microsoft.com/powershell:latest`, and again on the `git archive` export of the commit.
  - It covers scenarios pass, fail, purgefailed, noshrink, nullcounters, notslower, notslower-slow and unpainted.
  - It also covers `-Gate` recomputing from an edited JSON and `-Gate` with no JSON.
- Gate rule (ruling 15), per uncapped leg. The purge counts as proven only if every cold run has:
  - purge status 0;
  - standby before and after both readable (a null is never treated as "shrank");
  - after < before;
  - cold median ≥ 1.25 × warm median and ≥ +150 ms (3 warm controls).
- States:
  - **pass**: a proven leg, worst cold ≤ 5000 ms.
  - **fail**: a proven leg over the limit, or any uncapped cold run that never paints. An unpainted run fails regardless of the purge.
  - **cold_not_achieved**: no leg proven. Exit 0, prints `COLD NOT ACHIEVED` and a `::warning::`, never the word PASS.
- `-Gate` recomputes from the legs in coldstart.json, so a stale stored `pass` cannot survive.
- The platform code is split into `coldstart-win.ps1` (real) and `tools/ci/test/coldstart-stub.ps1` (test double).
- In `ci.yml` the order is now: ... uninstall, Summary, then the 5.1 self-test, the cold measurement (`timeout-minutes: 20`, `hashFiles` guard) and the gate, then the uploads.
- The linux job also runs the self-test under pwsh.

**2. Ruling 14.**
- `Qt5::GuiPrivate` is removed from `app/CMakeLists.txt`.
- Docker build (cmake, ninja -j4, ctest), run both on the shared tree and on a clean `git archive HEAD` export: `build_rc=0`, `100% tests passed, 0 tests failed out of 19`.
- The new `tools/ci/hygiene.sh` has three rules, all errors:
  - `private/`, `qpa/` and `*_p.h` includes under app/core/launcher.
  - Any `Qt…Private` module or `_PRIVATE_INCLUDE_DIRS` in CMake.
  - The clock rule, with `time(` no longer matching `.time(` or `->time(`, while `std::time(` still fails.
- I confirmed the old regex does match `dt.time();`.
- `tools/ci/test/hygiene.tests.sh` has 27 positive and negative cases and ends with `hygiene self-test: all cases passed`. `hygiene OK` on the real tree.

**3. Ruling 11.**
- `validate.py` checks `eventToDeck`, `weekdayFallback` and `rules.ramadan.deck`.
- Each entry must name an existing deck whose category equals the entry's kind. A hidden target is a WARNING only.
- Output: `auto-content: 17 deck references checked in auto-content.json (0 errors, 1 warnings)`.
- The one warning is `eventToDeck.mahdi-birth` pointing at `al-hujja`, a hidden stub.
- CI now passes `--auto-content` explicitly in the content and pack-windows jobs.

**4. Ruling 12.**
- `migrate.py` drops lines made only of decorative symbols (also the slide, if `ar` becomes empty).
  - Each drop is logged in `content/review/dropped-decorative-lines.tsv`.
  - The first slide is never touched.
  - `check_histogram` allows exactly the logged removals.
- The real corpus has 0 such lines. The TSV is header only, and the drop rule is proven by synthetic tests.
- A deck with an inline character that has no glyph gets `hidden: true`, a review note and rows in `content/review/missing-glyph-review.tsv`. The text is never edited.
  - The only case is **samat**: U+2735 ×2 at slide 107.
  - The `git diff` for `yeh-review.tsv` is empty.
- `validate.py` now fails when a visible deck has a glyph-less character. `glyph_coverage.py` is a failing step in the content job.
  - It runs with both the fonttools and the built-in cmap engine.
  - Both output `glyph coverage: PASS` (538 of 560 decks visible, 0 missing).
- Values on the export of the committed tree:
  - `validate.py ... --check-reviews` → `OK`.
  - `migrate.py --check` → `560 decks, 0 differ ...`.
  - `pack.py check` → determinism and round trip PASS.
  - `tests/content`: `Ran 77 tests ... OK`.

**5. Requirements and hashes.**
- `tools/content/requirements.txt` pins 7 packages with 42 `--hash` lines.
  - Packages: jsonschema 4.26.0, attrs, jsonschema-specifications, referencing, rpds-py, typing_extensions and fonttools 4.69.1.
  - Hashes cover the sdist, pure wheels, cp312 and abi3 wheels for all platforms.
- `pip install --require-hashes --only-binary :all:` into a clean python3.12 venv succeeded.
- `pip download --require-hashes` for win_amd64, win32, manylinux2014_x86_64 and macosx_11_0_arm64 each fetched 7 files.
- A tampered hash gave "THESE PACKAGES DO NOT MATCH THE HASHES".
- The content and pack-windows jobs install with this file. fontTools is used for the cross-check of the two cmap engines; the gate also works without it.

## Files written (absolute paths under /home/ali/work/mithnah)
- `.github/workflows/ci.yml`
- `app/CMakeLists.txt`
- `tools/ci/coldstart.ps1`
- `tools/ci/coldstart-win.ps1`
- `tools/ci/hygiene.sh`
- `tools/ci/test/coldstart.tests.ps1`
- `tools/ci/test/coldstart-stub.ps1`
- `tools/ci/test/hygiene.tests.sh`
- `tools/content/requirements.txt`
- `tools/content/migrate.py`
- `tools/content/validate.py`
- `tools/content/glyph_coverage.py`
- `content/decks/samat.json` (written by migrate.py: `hidden: true` plus one note)
- `content/review/dropped-decorative-lines.tsv` (new, header only)
- `content/review/missing-glyph-review.tsv` (new)
- `content/review/nonarabic-letters-review.tsv` (samat state)
- `tests/content/test_autohide.py`, `tests/content/test_glyphs.py`, `tests/content/test_migrate.py`, `tests/content/test_validate.py`

## Verified vs assumed
- **Verified locally:**
  - All the results above.
  - YAML parse of ci.yml; all `tools/ci/**/*.ps1` parse under the pwsh parser.
  - The `.ps1` files are ASCII only, and the font TTF is `-text`, so autocrlf does not change it.
- **Never executed anywhere:**
  - `coldstart-win.ps1`, the real platform layer (NtSetSystemInformation purge, performance counters, Defender, job object).
  - Anything under Windows PowerShell 5.1, including the new 5.1 self-test step. I only avoided 7-only syntax by reading. A red there on the first run may be the harness.
  - The new ci.yml steps on GitHub, and the pip install on the Windows and Linux runners.
- **Not measured:**
  - The stub timings are invented inputs. There is no real cold-start number yet.
  - footprint.json was not re-measured. The last windows job showed the footprint step as success, but I did not read its numbers.
  - No ASan or 3-TZ run (`tools/ci/ctest-tz.sh` was not run).
- **First Windows run:** a proven cold start over 5 s would be a product finding, not a CI bug. Neither the 5 s limit nor the gate has been loosened.

## Open items for the director
1. **Ruling 15 choices the ruling did not fix:**
   - Threshold for "measurably slower": ratio 1.25 and +150 ms (parameters).
   - One proven uncapped leg is enough to gate.
   - Over the limit but unproven is cold_not_achieved, not a fail.
   - An unpainted cold run fails regardless of the purge.
   - A crash of the measurement step is red.
2. **Ruling 12, owner of autohide.py, pack.py and schema:**
   - samat is hidden through `hidden: true`, so pack.py ships it as reason `incomplete` (it ships as `incomplete` instead of a glyph reason; `tests/content/test_autohide.py` pins this).
   - A proper reason such as `missing-glyph`, evaluated from the text in autohide.py/pack.py, would be cleaner. Those files and the schema are not in my scope, and the schema describes `hidden` as "incomplete text" only.
   - Judgment calls I made: my definition of "decorative" (S* symbols outside the Arabic blocks, plus `* • · ‧ ∙ ⁂ ⁕ _ = ~ - – — ―`); the title slide is never touched; a slide whose `ar` empties is dropped, so its heading is lost; any glyph-less character hides the deck, not only symbols.
   - U+2735 in samat could instead be removed or replaced by a reviewer, which would un-hide the deck on the next run.
3. **Ruling 11:** `mahdi-birth` points at `al-hujja`, a hidden stub. I report it as a warning only. `content/data/auto-content.json` is not mine to edit.
4. **Stale docs out of my scope:** `tools/content/README.md` still says "pip install jsonschema". It does not mention the new review files, `--auto-content`, or the glyph rule.
5. The cold-start step has a 20-minute `timeout-minutes` and the JSON/markdown go to GITHUB_STEP_SUMMARY. Evidence upload happens after it.