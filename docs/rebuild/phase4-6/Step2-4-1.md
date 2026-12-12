# Work order 4-1 "shell, theme and text": report

## Status
- Overall: PASS for everything I could run on Linux. Windows-only code is unverified until CI. Committed locally as 719281d on `rebuild`. NOT pushed (my rules forbid it).
- Build: PASS. Full tree, Release, `-Wall -Wextra -Werror`, Ninja `-j4`.
- Full ctest, Release: PASS, 67/67. Re-run after the last code change. The 3-timezone run (`tools/ci/ctest-tz.sh`: UTC, Asia/Baghdad, America/New_York) passed 67/67 each, but that was before the final inset change (see Evidence).
- ASan + UBSan (`-DMITHNAH_SANITIZE=ON`), 8 tests: PASS. These are `font_engine_freetype`, `app_smoke`, `test_app_theme`, `test_app_fonts`, `test_app_text`, `test_app_overlays`, `test_app_runtime` and `test_text_corpus`. ASan was not run on the full suite.
- `tools/ci/hygiene.sh`: PASS ("hygiene OK").
- Private headers: none. I grepped `<private/`, `_p.h`, `QtGuiPrivate`, `std::filesystem` and `throw` over my files. The only try/catch is the outer edge in `main.cpp`, as before.
- App starts offscreen and paints: PASS (`app_smoke` and `test_app_runtime`).
- Key routing: PASS.
  - Typing in a field never reaches the slideshow.
  - Esc closes exactly one layer.
  - Auto-repeat Esc is swallowed.
  - A modal swallows the F-keys.
- Close interception and PIN: PASS.
- Offscreen corpus test: PASS (numbers below).
- MinGW syntax check of `platform.cpp`: PASS with i686 MinGW GCC 10 (`-std=c++17 -Wall -Wextra -Werror`) in the `mithnah-launcher-wine` image. That is not MinGW 8.1, and it only proves the code compiles. Behaviour is unverified until Windows CI.

## Evidence (real outputs)

**Corpus test** (`tests/visual/text/test_text_corpus`, Release, offscreen):
```
corpus: decks=560 visible=538 hidden=22 slides=23911 slides_checked=23911 sizes=80,120 width=1700 blocks=44230 lines=49198 glyphs=2066986 missing_blocks=0 foreign_blocks=0 ink_outside=0 not_tiled=0 runtime_ms=2655
glyph overhang: 21713 unique lines; worst 15 px = 0.125 em (limit inset+side = 0.15 em); 5 lines start with a combining mark (content defect) in decks dua-after-ziarat-imams,dua-after-ziarat-imams-2,duas-sickness,eidfitr-khutba1,fajr-to-sunrise-amaal, worst 0.183333 em (limit inset+extra+side = 0.25 em)
negative control: 1 deck(s) hidden for a missing glyph really have one
ui strings (166 catalogue entries): blocks=1046 lines=1118 glyphs=48168 missing_blocks=0 foreign_blocks=0 ink_outside=0 not_tiled=0
```
- Corpus runtime is about 2.7 s in Release. The corpus test took 75.7 s under ASan, because `fast_unwind_on_malloc=0` is set for the leak suppression.
- Deck count: 538 visible, 22 hidden. The earlier phase report said 539. `tools/content/glyph_coverage.py` independently reports "visible decks: 538 of 560 ... missing glyphs in visible decks: 0 ... PASS". The two tools agree.
- Negative controls:
  - Deck `samat` (hidden for a missing glyph) really renders with a missing glyph.
  - A string with U+2735 is flagged.
  - A box without the tashkeel room is flagged.
- Mutation check on the router: removing the "text field has focus" rule made `typingInAFieldNeverReachesTheSlideshow` and `aPanelOnTopOwnsTheKeyboardNotTheSlideshowBelow` fail. I restored the file afterwards.

**Final test runs:**
```
Release: 100% tests passed, 0 tests failed out of 8   (app_*, text_corpus, font_engine)
ASan:    100% tests passed, 0 tests failed out of 8
Release full: 100% tests passed, 0 tests failed out of 67
```
Test counts: `test_app_overlays` 21, `test_app_runtime` 14, `test_app_text` 14. `test_app_theme` and `test_app_fonts` were not re-counted in the final run.

**Real exe, offscreen**, `--size 800x600 --exit-after-first-paint 3 --tick-log ... --screenshot ...`:
- Exit code 0.
- `.startup`: `first_paint_ms=38, shown_ms=22, hinting=none, platform=offscreen`, plus the other required keys.
- `.exit`: `paints=4, ticks=3, max_late_ms=2, screenshot=ok`.
- The 1920x1080 screenshot is about 95 KB.
- I looked at the screenshots of the wall, toast, menu, quit-confirm and PIN screens. After my layout fixes the PIN card fits a 1080 window.

## Files written
Everything is in commit 719281d (80 files). Edited only inside my scope:
- `/home/ali/work/mithnah/app/CMakeLists.txt`
  - Defines `mithnah_add_app_module(name SOURCES ... [LIBRARIES ...] [FEATURE])`.
  - Auto-discovers `app/<dir>/CMakeLists.txt` (lower_snake, sorted, `CONFIGURE_DEPENDS`, target must be `mithnah_app_<dir>`).
  - Generates `feature_table.cpp`.
  - Builds the `mithnah` exe from all discovered modules.
- `/home/ali/work/mithnah/app/main.cpp`: thin composition root. It keeps the CI flags (`--size`, `--screenshot`, `--tick-log`, `--exit-after`, `--exit-after-first-paint`), exit codes 2 and 70, and the `font_policy.h` use. `font_policy.h` itself is unmodified.
- `/home/ali/work/mithnah/app/shell/`
  - Interaction: `overlay`, `overlay_manager`, `key_map`, `key_router`, `quit_dialog`, `pin_pad`, `floating_menu`.
  - Window and runtime: `main_window`, `app_runtime`, `feature_host.h`, `forwarding_paginator`, `placeholder_wall`.
  - Output: `toast_host`, `error_presenter`, `idle_monitor`.
  - Misc: `strings_ar`, `cli_options`, `run_probe`, `platform`, `paint_util.h`, `CMakeLists.txt`.
- `/home/ali/work/mithnah/app/theme/`: tokens per occasion, one text-size scale, `ThemeController`.
- `/home/ali/work/mithnah/app/text/`: `layoutText`, line box, fit-to-box, Arabic-Indic digits, ink scan.
- `/home/ali/work/mithnah/app/fonts/`: the two TTFs plus OFL licences and README with upstream URLs and SHA-256, embedded as a Qt resource.
- `/home/ali/work/mithnah/tests/unit/app_shell/`: `test_app_theme`, `test_app_fonts`, `test_app_text`, `test_app_overlays`, `test_app_runtime`, `shell_fixture.h`, `lsan.supp`, `CMakeLists.txt`.
- `/home/ali/work/mithnah/tests/visual/text/`: `test_text_corpus.cpp` and `CMakeLists.txt`, which builds its own pack with `pack.py --no-validate`.
- `/home/ali/work/mithnah/docs/rebuild/CONVENTIONS.md`: section 2b now documents the app module convention, `FEATURE`, the feature table, the feature rules and the `tests/visual` hook.

## Facts verified vs assumed

**Verified by running:**
- Key routing through the real key path: `QTest::keyClick` on the window handle, then the app event filter.
- Close interception, PIN gating and quit:
  - Wrong PIN never quits, and shows attempts left.
  - Lockout blocks even the right PIN.
  - An Arabic-Indic digit PIN is accepted.
  - A corrupt `secrets.json` fails closed.
  - The launcher-style `quitNow(76)` needs no PIN.
- Toasts and idle watch: timeout, click and action; newest wins; same key refreshes; a held watch never idles.
- Runtime: first-frame order (UI font before show, reading font after the first paint), a corrupt `config.json` giving a friendly toast, a clean start writing no files, and no repaint over 1.5 s idle.
- Corpus rules: zero missing glyph, only the two bundled families, zero ink outside the line box, line boxes tile at one pitch.

**Finding: the corpus found a renderer issue and I fixed it in my module.** Qt's line-box policy (`spikes/arabic/line-box-policy.json`, side room 0.05 em) was too small sideways for real content. I did not edit the spike. Two causes:
1. Real glyph overhang of up to 0.125 em, for example U+0672 with a fatha at a line edge. Fix: `kInkInsetEm = 0.10`. Lines wrap at `width - 2*inset` and sit inside the block. This leaves 0.025 em (3 px at 120 px) of headroom, and the corpus test fails if the measured overhang ever exceeds inset + side.
2. Five unique lines in 5 visible decks start with a combining mark with no base letter. This is a content defect. Decks: `dua-after-ziarat-imams`, `dua-after-ziarat-imams-2`, `duas-sickness`, `eidfitr-khutba1`, `fajr-to-sunrise-amaal`. Their overhang is up to 0.183 em. Fix: `kOrphanMarkExtraEm = 0.10`, extra inset for such a paragraph only. The text is not altered.

I diagnosed the orphan-mark cause with code points. It is not whitespace: the worst lines had no leading or trailing space.

**Assumed or not measured:**
- The raster cross-check against analytic ink covers only the spike strings (73 + 40, at 102 px, both fonts). On the real-pack corpus the ink check is analytic glyph bounds, not pixels.
- Scale factors 1.0 / 1.25 / 1.5 for `textSize` are my choice.
- Per-occasion colours are converted from the old oklch values.
- `paint_total_ms` in `.exit` is always `-1` (not measured; nothing gates on it).
- The `paints` count is the number of Paint events of the window's widgets.
- Windows behaviour is unverified until CI:
  - `SetErrorMode` / `SetUnhandledExceptionFilter` / `SetThreadExecutionState` behaviour.
  - Whether a CRT `abort()` or `qFatal` message box is suppressed (`SetErrorMode` may not cover it).
  - The FreeType engine request in `.startup`.
  - Cold start with the new store and font loads.
  - Fullscreen on a real display.
- `M_PI` is replaced with a local constant. Only `platform.cpp` was MinGW-compiled; the rest is unverified on Windows.
- Linux/Docker has no system fonts (`fc-list` is missing), so font fallback to a system font cannot occur here. `QFont::NoFontMerging` plus the family assertion makes fallback visible on Windows too.
- Close interception against the CI harness: I grepped `tools/ci`, `launcher`, `tests/integration` and `.github`. The harnesses stop the app with `--exit-after*` (`QCoreApplication::quit`, no `closeEvent`) or `Process.Kill`. The launcher's stop path uses its stop event (Phase 7). Nothing found uses WM_CLOSE or `CloseMainWindow`.
- The Release full-suite and 3-timezone runs used a private snapshot without `remote/server`, `tests/e2e` and `.github`. Those are another agent's mid-flight work and broke configure.
- The 3-timezone run was not repeated after the final inset change. A plain full ctest (67/67) was repeated.

## Open items for the director

1. **Deviation from the spike line-box policy.** The horizontal inset (`kInkInsetEm=0.10`, `kOrphanMarkExtraEm=0.10`) is mine and is not in `line-box-policy.json`. Decide whether to fold it into the policy file. Every text block is about 0.2 em narrower than its nominal width.
2. **Content defect.** 5 unique lines in the 5 decks above start with a combining mark. They are rendered faithfully, with extra inset. The marks probably belong to the previous line. This needs a content fix by the content owner.
3. **LeakSanitizer suppression.** Qt's offscreen plugin leaks 656 bytes in 9 allocations in every widget test, including `test_app_fonts`, which runs none of our code in that path. I added `tests/unit/app_shell/lsan.supp`, covering `libqoffscreen.so` and `libfontconfig.so`, plus `LSAN_OPTIONS` with `fast_unwind_on_malloc=0`, for those widget tests only. This differs from CONVENTIONS section 8, which turns leak detection off for `app_smoke` only. Nothing of ours is suppressed.
4. **Close policy.**
   - The window always intercepts a close. A PIN prompt appears if a PIN is set, otherwise a confirmation. `features.kioskLock` is unused.
   - Unavailable secrets fail closed, with a retry button.
   - A logoff or shutdown (`isSavingSession`) is not blocked.
   - The Phase 7 launcher must call `MainWindow::quitNow(exitCode)`: exit 0 for `MITHNAH_QUIT_EVENT` with no PIN, 75 to apply an update, 76 to restart.
5. **PIN input.** The dialog accepts Arabic-Indic and Persian digits and normalizes them to ASCII, since `security::isValidPinFormat` accepts ASCII only. `core/security/pin.h` was not touched.
6. **`tests/CMakeLists.txt`** (not mine) only auto-discovers `tests/unit/*`. `tests/visual/text` is pulled in from `tests/unit/app_shell/CMakeLists.txt`. The owner of `tests/CMakeLists.txt` may replace this with a glob for `tests/visual/*`.
7. **Feature seam for 4-2/4-3/4-4.**
   - A module is created by `app/<dir>/CMakeLists.txt` with `mithnah_add_app_module(<dir> ... FEATURE)`.
   - It defines `void mithnah::app::registerFeature_<dir>(mithnah::shell::FeatureHost&)`.
   - It registers overlay factories (ids in `shell/overlay.h`), keys through `host.keys()`, and the wall through `host.setWallFactory(...)`.
   - The real paginator is installed with `host.paginator().setImplementation(...)`. The default is one page per slide.
8. **Data dir.** The order is `--data-dir`, then `MITHNAH_DATA_DIR`, then `%APPDATA%\Mithnah`. `app_smoke` (not mine) passes no `--data-dir`, so on a CI machine it uses the real data folder. A clean start writes nothing.
9. **Not done / not decided:**
   - The library pack path is undecided (Phase 7).
   - Fonts were not re-downloaded from upstream. The recorded SHA-256 hashes from the 0a spike match the bundled files.
   - I did not add a raster ink pass on the corpus.
   - The wall in this commit is a placeholder (star lattice, name, clock). 4-2 replaces it.
