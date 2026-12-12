# Review of 4-0 and 4-1 against PHASE4-6-ORDERS.md and the specs (reviewer 1)

I found no blocking defects. All the reported pass/fail claims reproduced when I re-ran them. Seven non-blocking findings follow; two of them are real defects in 4-0/4-1 code.

I did this read-only: I edited, committed and pushed nothing. All builds went into the scratchpad directory (`/tmp/claude-1000/s/303728979244/scratchpad`, builds under `build/` and `asan2/`), with the source mounted `:ro`. Repo HEAD was `dd3dab2`; the code under review is `aad05a5`/`2f96979` (4-0) and `719281d` (4-1). Later phases have not changed the shell files except one test line.

## Re-run results (run by me)

| Check | Result |
|---|---|
| Whole tree, Release, Ninja, warnings as errors | **PASS**, 693/693 targets, 0 FAILED |
| Full ctest on that build (includes later phases' tests) | **PASS**, 95/95 in 128 s |
| 4-0 + 4-1 targets (23 tests with the later slideshow/tracker UI tests) | **PASS**, 23/23 |
| 3-TZ (`tools/ci/ctest-tz.sh`: UTC, Asia/Baghdad, America/New_York), 10 four-0 tests + theme/fonts/text/overlays/runtime/corpus | **PASS**, 16/16 under each zone |
| ASan+UBSan (`-DMITHNAH_SANITIZE=ON`), 17 targets: all 4-0 tests, `test_app_*`, `test_text_corpus`, `font_engine_probe` | **PASS**, 17/17. The corpus test took 83 s under ASan. |
| `tools/ci/hygiene.sh` | **PASS**, prints "hygiene OK". A grep of `core/{appstate,slideshow,tracker,content}` found no system-clock calls. |
| MinGW syntax check of `app/shell/platform.cpp` (`mithnah-launcher-wine`, i686 GCC 10, `-std=c++17 -Wall -Wextra -Werror -D_WIN32_WINNT=0x0601`) | **PASS** (`SYNTAX_OK`). It is not MinGW 8.1, so behaviour is unverified until Windows CI. |
| Real exe offscreen: `--size 800x600 --exit-after-first-paint 3 --tick-log … --screenshot …` | exit 0, `first_paint_ms=44`, `hinting=none`, `screenshot=ok`. The screenshot shows the onboarding screen from later phases. |

Corpus output matches the report exactly:
- `decks=560 visible=538 hidden=22 slides=23911 blocks=44230 lines=49198 glyphs=2066986 missing_blocks=0 foreign_blocks=0 ink_outside=0 not_tiled=0`
- Glyph overhang: worst 15 px = 0.125 em against a limit of 0.15 em. 5 lines in 5 decks start with a combining mark; worst 0.183 em against 0.25 em.
- Negative control: 1 deck hidden for a missing glyph really has one.
- UI strings: 166 catalogue entries, no missing glyph and no ink outside.

## Claim by claim

**4-0**

| Claim | Verdict | Evidence |
|---|---|---|
| Build, tests, TZ and ASan pass | CONFIRMED | Results above. |
| Fold vectors shared with `tools/content/fold.py` | CONFIRMED | `test_content_fold.cpp:18` reads `tests/content/fold_vectors.json` (41 vectors), which `tests/content/test_fold.py:14` also reads. The mapping table in `core/content/search.cpp` equals `FOLD_MAP` in `fold.py`. I also ran a differential check over 3,336,192 inputs (every code point 0..0x10FFFF alone, between Arabic letters and between spaces). There were 1,224 diffs, none in current content, all in three groups (see finding 7). |
| AppState: one counter per epoch, per-topic rev, `ifRev` stale iff `topicRev > ifRev`, `currentRev` = the topic's last rev | CONFIRMED | `core/appstate/app_state.cpp:60-80` against protocol README 2 (lines 39-45), 4.1 (line 213), and schema `$defs/Epoch`/`Rev` (16-hex epoch, one counter). Check order matches README 3.3 steps 10-13: no_deck/tracker_closed, then conflict, then rejection, then no-change/applied. The 5A server reads `deps_.state.topicRev(topic)` (`remote/server/remote_server.cpp:382`), so a re-entrant command from an observer cannot mislabel a push. |
| No broadcast on no-op | CONFIRMED | `Slideshow` and `Tracker` return a changed flag and `AppState::commit` does nothing when it is false. The `*NoOpsDoNotBroadcast` tests pass. |
| `tracker.setRakahs` while closed bumps the tracker rev | CONFIRMED, and correct | Protocol line 205 says "Change rakahs without opening". |
| Real-pack test (round trip, C++ fold equals Python `titleFolded`, counts) | CONFIRMED | Passes on Release and ASan. |

**4-1**

| Claim | Verdict | Evidence |
|---|---|---|
| Key routing: typing in a field never reaches the slideshow; one Esc closes one layer; auto-repeat Esc is swallowed; a modal swallows the F-keys | CONFIRMED | Rules 1-6 in `app/shell/key_router.cpp:68-98`. The tests drive real key events through the application event filter. |
| Close interception and PIN | CONFIRMED | `main_window.cpp:111-118` always ignores the close event and opens the quit dialog. `quit_dialog.cpp` re-checks the PIN state before quitting and fails closed when the store is unavailable. |
| Corpus test "every slide checked" | CONFIRMED with a caveat | See finding 6. |
| No private headers, our code does not throw | CONFIRMED | `hygiene.sh` passes. |
| Windows-only code | UNCERTAIN | I only syntax-checked it. Alt+F4 delivery, `isSavingSession` and `SetThreadExecutionState` need Windows CI. |

## Non-blocking findings, most important first

1. **A feature toggle with no effect (settings `kioskLock`).**
   - The "قفل التطبيق" toggle is in the settings UI (`app/settings/settings_model.cpp:211`) and the config. Nothing in the shell reads `features.kioskLock`. `MainWindow::closeEvent` (`app/shell/main_window.cpp:111`) intercepts every close.
   - With the toggle off and no PIN, Alt+F4 still shows the confirm dialog. With a PIN set, the PIN is demanded even when the toggle is off.
   - This is the old defect C7 ("kioskLock is a dead feature", spec-main-core lines 286-287) in a new form. The director should either wire the flag or remove the toggle.
2. **`PackReader` does not bound inflation, contrary to its documented guarantee.**
   - `core/content/pack_reader.cpp:36-39` and the claim in `pack_reader.h:10` say the 4-byte length prefix is checked before anything is inflated, so a "huge allocation" cannot happen.
   - Qt 5.15's `qUncompress` ignores the prefix when the zlib stream is longer. It doubles its buffer up to about 2 GB.
   - I measured the same call: prefix 1000, 512 MB output, 520 MB peak RSS.
   - A crafted deck blob whose prefix equals the index `rawSize` but whose stream expands to gigabytes passes the prefix check and allocates before the size check rejects it. On the 32-bit app the request would more likely fail than crash, but it is not bounded.
   - Packs are signed and integrity-checked, so this needs a local attacker. A fix would use miniz's `tinfl` with a fixed output buffer of `rawSize` (miniz is already in `core/third_party`).
3. **`QuitDialog::refreshMode` can count a PIN failure the operator never typed.**
   - In Unavailable mode it calls `secrets_->authorize(QString())` (`app/shell/quit_dialog.cpp:35`) only to read the message.
   - `ensureLoaded()` retries `load()` on every call while the store is `Retryable` (`core/security/secrets_store.cpp:248-252`). If the lock is released between the dialog's `pinState()` call and that `authorize()`, the empty PIN goes to `attempt()`, which records a failure and saves.
   - The window is microseconds wide, but a counted attempt against the 5-failure lockout is wrong. It should use `unavailable()`-style access that never reaches `attempt()`.
4. **A toast posted before an overlay opens is hidden behind it.**
   - `ToastHost::post()` raises itself (`toast_host.cpp:34`), but `OverlayManager::sortAndRaise()` (`overlay_manager.cpp:128`) raises only overlays. A startup load-problem toast stays covered if the operator presses F3 within its 6 s.
   - This is cosmetic.
5. **Stale references to test names in docs and comments.** `app/fonts/README.md:15` names `test_fonts.cpp`; `app/text/line_box.h:9` and `app/text/text_layout.h:13` name `test_text.cpp`. The files are `test_app_fonts.cpp` and `test_app_text.cpp`.
6. **The corpus `slides_checked` counter is cosmetic.**
   - `tests/visual/text/test_text_corpus.cpp:127,171,179` increments the counter once per slide whatever was checked, so `QCOMPARE(slidesChecked, slides)` is a tautology.
   - The test does check unique text blocks and lines at two sizes, 80 px and 120 px, with one block width of 1700 px. It does not cover the 4-3 font-scale range at other widths. The policy is in em, so risk is low.
   - The real coverage figure is 44,230 unique blocks.
7. **Fold differences from Python are outside the shipped content.**
   - The 1,224 diffs fall into three groups: the NUL character U+0000, Python's full case folding (ß, İ, ǰ, polytonic Greek) against Qt's simple folding, and characters added after Qt 5.15's Unicode tables. The Arabic ones are U+0890-0891, U+0898-089F and U+08CA-08D2.
   - The real-pack title check passes. This only matters for a search query typed with those characters.
8. **Possible stacking defect in the F5 tracker overlay (spec-renderer-1 defect 3).**
   - The spec calls it a defect that F5 opens the tracker on top of Settings, Help and the library. The tracker is not in the "panel" exclusive group (only settings, library and pairing are, per `grep exclusiveGroup`), so F5 over Settings still stacks the tracker above it (level 96 over 95).
   - The auto-repeat part of the defect is fixed. Whether stacking is acceptable is a decision for the director.
9. **No crash trace on Windows.** `quietCrash` (`app/shell/platform.cpp:13,21`) returns `EXECUTE_HANDLER` with no log line and no minidump. That matches "no crash dialogs", but a crash leaves nothing to diagnose except the launcher's heartbeat and exit code.
10. **The 5 combining-mark-first lines are a content defect.** The marks start paragraphs in decks `dua-after-ziarat-imams`, `dua-after-ziarat-imams-2`, `duas-sickness`, `eidfitr-khutba1` and `fajr-to-sunrise-amaal`. The renderer works around them with `kOrphanMarkExtraEm`; the text itself is untouched. A content decision on moving each mark to the previous line is still open for the director.

## What I did not check

- Any Windows or MinGW 8.1 behaviour: the Alt+F4 path, session end, display-on, and the 32-bit build.
- The reported ASan run of the whole suite. I ran ASan only on the 17 targets listed.
- 4-1 mutation checks (removing the "text field has focus" rule in the router). I read the router and tests instead.
- Visual review of the toast, menu, quit and PIN screens. I looked at one screenshot only.
- The 4-1 theme palette values against `mithnah-design.css`, the exact paginator contract against the real 4-3 `Paginator`, and the `custom_store` code beyond what 4-0 calls.
- The 5A server's mapping of `Outcome` to protocol replies.
- Line-by-line coverage of every row in spec-content-slideshow-remote.md. I checked it by test names and by reading the state-machine and tracker code.
- Phase 3-era `fold.py` behaviour beyond the code points above.

Scratch artefacts (not in the repo): differential fold harness in `scratchpad/fold/`, the qUncompress bomb test in `scratchpad/bomb/`, the ASan build in `scratchpad/asan2/`.
