## Review of Phase 1 work orders 1A, 1B, 1C

Branch `rebuild`, HEAD 397dc0e. Tree is clean and equal to origin/rebuild. I edited nothing; docker mounted the source read-only.

**Verdict:** no blocking defects in 1A, 1B or 1C. Every re-run check passes. The non-blocking findings are at the end.

### Per-check results

| # | Check | Verdict | Evidence |
|---|---|---|---|
| 1B-1 | `validate.py content/decks --expect 560` | CONFIRMED | Re-run: `560 decks (dua 542, taqib 6, ziyarah 12), 24946 slides, 4 hidden`, exit 0. |
| 1B-2 | Validator has teeth | CONFIRMED | In a scratch copy of the decks, it failed (exit 1) on: an injected U+06BE, a bogus slide kind, an id/file-name mismatch, a duplicate id, and a deleted deck under `--expect 560`. |
| 1B-3 | `migrate.py --check`, idempotent | CONFIRMED | `560 decks, 0 differ`. `git status` stayed clean. I did not run the writing form of `migrate.py`. |
| 1B-4 | Histogram differs only in ھ ہ ه | CONFIRMED, and stronger than claimed | My own script (`/tmp/claude-1000/s/303728979244/scratchpad/fid.py`) maps U+06BE and U+06C1 to U+0647 in the old data. It loads the old data directly from `src/main/shia-content/data/*.json` and, through node, the 18 decks in `ziyarat.js` and `taqibat.js`. It then compares field by field with `content/decks`. **All 560 decks match exactly** after dropping the added `category`, `hidden` and `review`. That includes 66 sampled decks (60 random plus the 6 taqibat); the full-corpus run covers the rest. |
| 1B-5 | pack/unpack byte-exact, deterministic | CONFIRMED | `pack.py check`: run 1 and run 2 both SHA-256 `687aa003…ba4ab` (856,081 bytes), unpack 0 differ. The header is 32 bytes as documented. |
| 1B-6 | `python3 -m unittest discover -s tests/content` | CONFIRMED | Passes. Part of `test_migrate` is self-referential (it compares the migrator's output with itself); my independent comparison above covers that gap. |
| 1B-7 | Review-list counts | CONFIRMED | 5846 U+06CC in 11 decks. 102 digit+waqf runs in 15 decks, counted with my own regex (106 rows including the 4 `not-moved`). All the leftover-codepoint counts match, for example U+06C3 546 in 11 decks and U+06D4 1383 in 346 decks. |
| 1C-1 | `tests/data/run.sh` | CONFIRMED | 10 node tests pass. 16 Python tests pass (TZif golden over the zones, cities schema, size budget). |
| 1C-2 | Events, marjas, methods vs old modules | CONFIRMED independently | `assert.deepStrictEqual` of `hijri-events.ALL` against `content/data/events.json` (37) passes, and `marja.MARJAS` against `marjas.json` (13) passes. Methods: 15 concrete plus `Auto` = 16. id, en, ar, region, fiqh and description are identical to `methods.js`, with 0 differences. The stored `params` equal the adhan factory output, except that the data file leaves out the run-time fields `method`, `madhab`, `rounding` and `adjustments`. That is fine, but Phase 2 must take the rounding default (`nearest`) from adhan. |
| 1C-3 | Cities spot-check (10+) | CONFIRMED against known real coordinates, NOT against raw GeoNames | The raw files are not cached locally and I downloaded none. Checked: Karachi, Cairo, London, Baghdad, Tehran, Mashhad, Mosul, Karbala, Qom, Ahvaz, Detroit, Kerman, Najaf, Karaj, Ganja, Tyre, Ha'il (27.52, 41.69), Ad Diraz (26.22, 50.47), Al Kazimiyah, Qabr as Sitt, Al Hillah, Diwaniyah. All coordinates and zones are right. The old wrong coordinates (Hail, Kerman, Diraz) are replaced. |
| 1A-1 | `mithnah-qt-dev` image, order command | CONFIRMED | Built and ran `cmake`, `cmake --build -j4` and `ctest` in `mithnah-qt-dev`. Result: `100% tests passed, 0 tests failed out of 2`. |
| 1A-2 | ASan+UBSan build + ctest | CONFIRMED | `-DMITHNAH_SANITIZE=ON` build passes 100%, 2/2. |
| 1A-3 | CI run 48840770003 | CONFIRMED from the log (`gh run view --log`) | W2 PASS on 4 units. W1 PASS: `3 archives…10 files, 8 byte-identical…2 own builds`. AUDIT PASS 10 staged files and 12 installed files. 22 footprint checks pass. Uninstall PASS. |
| 1A-4 | W1 pins | CONFIRMED | I fetched the `.sha256` and `.sha1` text files from download.qt.io, a few bytes each. All 6 equal the values in `tools/pe-audit/qt-5.15.2-win32_mingw81.pins.json`. |
| 1A-5 | Conformance to CONVENTIONS.md and the architecture | Mostly conforms; deviations listed below | Layout, `mithnah_target_defaults`, no `std::filesystem`, `launcher.exe` static and outside `app\` all match. |

### Blocking defects
None.

### Non-blocking findings, most important first

1. **Decision 6 is only half tested.** The "first paint ≤ 5 s under the cap" gate runs after earlier launches, so it measures a warm cache (444 ms). The same CI runs saw cold first paints of 6.6 s and 21.7 s in `app_smoke`, which has no timing gate. `docs/rebuild/phase0/0b-env-footprint.md` discloses this. The director should either gate a cold-start number or amend decision 6 to say "warm".
2. **No `.gitattributes`.** On a Windows checkout the decks, TSV and JSON files come out as CRLF. Phase 0 already hit this for `strings_sha256`. Any Windows run of `pack.py`, the per-deck `rawSha256` or `test_migrate`'s byte compare will differ from Linux. Add `content/** text eol=lf` or `-text`. The TZif files are not affected, because git detects them as binary.
3. **1B and 1C checks are not wired into CI.** The `ci.yml` paths filter has no `content/**`, `tools/content/**`, `tests/content` or `tests/data`. The Phase 1 gate in `DIRECTOR-VERDICT.md` (line 176) is "542 decks validate; pack round-trips byte-exact" on CI. `tests/data/run.sh` also needs `npm ci` in `tools/golden`, which no workflow does.
4. **W2 does not assert the linker flags.** `-Wl,--major-os-version,6` and the subsystem flags are not checked. The PE audit only requires OS and subsystem version ≤ 6.1, so a lower value would pass. CONVENTIONS says the PE header states 6.1 explicitly.
5. **Skeleton deviations from CONVENTIONS.**
   - §3 says `main()` catches `std::` exceptions. `app/main.cpp` has no `catch`.
   - §7 forbids `Qt::AlignLeft`. It is used on the stats line, which is explicitly left-to-right, so it is arguably justified.
   - The production exe uses Qt private headers (`qfontengine_p.h`, `qrawfont_p.h`, linked as `Qt5::GuiPrivate`). That is safe on pinned Qt 5.15.2 but is not documented in CONVENTIONS.
6. **Reproducibility.**
   - The git revision is baked in at configure time, so it goes stale without a reconfigure. The own binaries are therefore not bit-reproducible.
   - Pack bytes depend on the zlib build, as the module docstring says. Only `contentSha256` is portable, so "deterministic SHA-256" holds per host.
   - Third-party actions are pinned by tag, not by SHA.
7. **Data points for the director.**
   - 25,364 of 34,277 cities (74%) have no Arabic name, so the UI shows the English ascii name for them.
   - Non-Arabic letters remain in many decks (U+0672 ×1668 in the 11 yeh decks, U+06D2 in 107 decks, U+06BA in 115 decks, U+06D4 in 346 decks, plus the rest of the U+067E, U+0686, U+0679, U+06AF family). The order permits only ھ/ہ→ه, so this is correct. These letters are on no review list, and font coverage in Scheherazade New and Noto Naskh Arabic is untested.
   - The migrated decks keep every verse as its own slide, which matches the verdict that the old chunker is replaced by one paginator.
   - GeoNames is CC BY 4.0 and the attribution appears only in docs and `cities.json`, not in any shipped notice yet.
8. **Report discrepancies.**
   - 1B says "NOT pushed". Its commits 45407c4 and ae119ec are already on origin/rebuild.
   - Trailers: 1A and 1C commits end with "Claude Sonnet 5.5", and 1B's report says the same; the task text says "Claude Opus 5.5". Only 0a-2 commit 7d24771 carries "Opus 5.5". 1B and 1C disclosed this.

### What I did not check
- I did not re-run any Windows job or measure real-Windows behaviour. I read the 1A Windows results only from the CI log. Real Windows 7 behaviour is untested; the floor is covered only by the static PE audit.
- I did not re-run W1's negative cases (tampered or rogue DLL), because W1 needs the full archives downloaded. I did not re-run the W3 audit locally for the same reason.
- I did not rebuild `cities.json` from the GeoNames dumps, because that needs downloads. I did not rebuild `content/tz` with `zic` or verify the tzdata GPG signatures.
- I did not read all 560 decks by eye or judge any religious content. I did not review the digit+waqf and yeh lists substantively.
- I did not read the whole of `footprint.ps1` or the NSIS installer's upgrade and reinstall behaviour.
- I did not review work order 1D or 0a-2.

### Files
- `/home/ali/work/mithnah/.github/workflows/ci.yml`
- `/home/ali/work/mithnah/app/main.cpp`
- `/home/ali/work/mithnah/tools/pe-audit/qt_provenance.py`
- `/home/ali/work/mithnah/tools/pe-audit/audit.py`
- `/home/ali/work/mithnah/tools/content/pack.py`
- `/home/ali/work/mithnah/docs/rebuild/phase0/0b-env-footprint.md`