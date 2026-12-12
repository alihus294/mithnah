## Work order 4-4 (settings, onboarding, pairing, help): PARTIAL (all 4-4 checks green on Linux; Windows unverified; two failures elsewhere in the tree)

Branch `rebuild`, 5 local commits, NOT pushed (I never ran push). `git status -sb` shows "ahead 1" of origin/rebuild, so someone else pushed the earlier ones, not me. Commits: 9dd15d0 (settings + qrcodegen), 6462650 (onboarding), 09a2734 (pairing; its message also says "help", but help only landed in fe755d9), fe755d9 (help + 19 goldens + layout fixes), 2dc66a1 (Enter-twice fix), c13694e (final tests). `git status --short` on all my paths is empty. All 19 PNGs are tracked.

### Status per check
- Every setting writes its expected config key (table-driven, `config::allLeafKeys` coverage): PASS (test_settings_ui, 44 tests).
- PIN gate fails closed; PIN change needs the current PIN; import is PIN-gated; old defects 1-4 each have a test: PASS (settings, 44 tests).
- Undo list + toast, device list + revoke, diagnostics export, update panel (via interface), time-confirm panel: PASS (settings tests).
- Onboarding (offline city search, confirm, manual coordinates, skip, Esc rules, one config write): PASS (test_onboarding_ui, 18).
- Pairing (QR with `#p=<token>`, fallback 6-digit code, hotspot guidance, PIN gate, nothing secret on disk): PASS (test_pairing_ui, 17).
- Help generated from the key map: PASS (test_help_ui, 12). There is no hand-written key row. A key bound later appears. The settings section is built from the overlay's own `keyMap()`. A real F3 then F1 shows help over settings with a settings section.
- Goldens (19 PNGs at 1280x720: settings 7, onboarding 6, pairing 4, help 2): PASS on Linux. They also match under the ASan Debug build, so they are deterministic. I looked at the images and fixed layout problems they exposed.
- Vendored Nayuki qrcodegen v1.8.0 (MIT): URL, tag, commit and SHA-256 are in `/home/ali/work/mithnah/app/third_party/qrcodegen/README.md`. The sources are unmodified.

### Evidence (real output)
- Release, full tree: `ctest` gave 95 tests, 93 passed. This ran before the last small fixes, so it covers the earlier state of my files. The 2 failures are not mine:
  - `test_remote_flood` (5A) failed.
  - `test_library_ui` (4-3, in flight) does not compile: `MITHNAH_LIBRARY_PACK` is undefined.
- My 8 test binaries, final state:
  - Release, 3 time zones with `tools/ci/ctest-tz.sh`: UTC, Asia/Baghdad and America/New_York each "100% tests passed, 0 tests failed out of 8".
  - ASan+UBSan (Debug, `-DMITHNAH_SANITIZE=ON`): all 8 passed (test_onboarding_ui took 161 s).
  - Only my 8 tests ran under ASan. The 3-zone matrix was Release only. The full tree was not run under ASan or the 3 zones.
- `tools/ci/hygiene.sh`: "hygiene OK". Greps over my files for private Qt headers, `throw`/`try`/`catch`, `<filesystem>` and system-clock calls found nothing.
- ASan found a real bug in my code, now fixed. `QLineEdit` ignores Enter, so `MainWindow` routed the same Enter a second time after the stage had changed. In onboarding, the Enter that picked a city also saved. I added `settings::kit::LineEdit`, which accepts Enter after handling it, and used it in onboarding and `TextDialog`. Tests: an onboarding assertion that nothing is saved yet after the first Enter, and a settings test that the top overlay is the settings screen after Enter in a text dialog.

### Files written (all under /home/ali/work/mithnah)
- `app/settings/**`, `app/onboarding/**`, `app/pairing/**`, `app/help/**`: new modules `mithnah_app_settings`, `_onboarding`, `_pairing`, `_help`, each with a `feature.{h,cpp}` that has `registerFeature_<dir>`.
- `app/third_party/qrcodegen/**`.
- `tests/unit/{settings_ui,onboarding_ui,pairing_ui,help_ui}/**`, including `settings_fixture.h`.
- `tests/visual/{settings,onboarding,pairing,help}/**`: CMake, golden tests and PNGs. `tests/visual/settings/golden_compare.h` is shared by all four. Tolerance is 2 per channel and 0.1% of pixels. `MITHNAH_UPDATE_GOLDENS=1` regenerates them.
- No shared file was edited. `tests/unit/app_shell/shell_fixture.h` is included by include path only.

### Verified vs assumed
- Verified: everything under Evidence. The Release, ASan and 3-zone runs all used the Linux docker image.
- Assumed or unverified:
  - Windows: nothing was built or run there. Goldens were produced on Linux and the golden tests skip on Windows (`Q_OS_WIN`).
  - Slow ASan: the first-run screen loads the 36,000-city file in every fixture, so I raised `test_onboarding_ui` to TIMEOUT 600.

### Open items for the director
1. **Injection point.** The hubs (`SettingsHub`, `OnboardingHub`, `PairingHub`, `HelpHub`) are children of the window, found with `window.findChild<>()`. Phase 7 must inject the real adapters: update, time proposal, pairing backend, connected devices. `FeatureHost` has no post-start hook, so onboarding opens itself with `QTimer::singleShot(0)`.
2. **Pairing PIN gate.** Pairing is gated by the settings PIN when one is set. That follows protocol README open question 8. The old spec said pairing needs no PIN. The owner must confirm.
3. **Content path.** The runtime path for cities.json, regions.json and methods is undefined. I read `$MITHNAH_CONTENT_DIR`, then `<exe>/content`.
4. **Duplicate city search.** This overlaps `JsonCityDirectory` in remote/server.
5. **Help and closed screens.** Help lists only open overlays, the global F-keys and maps registered via `HelpHub::addSource`. The slideshow, tracker and library must register their key maps there. The shell cannot read the key map of a closed overlay.
6. **Enter handled twice (shell level).** Any other module with a `QLineEdit` (library search, for example) may act on Enter twice. Fix it in `MainWindow` or use `kit::LineEdit`.
7. **`ltrIsolate` and Arabic-Indic digits.** Digit groups separated by a space come out swapped (UAX 9 N1). I fixed the pairing code locally by drawing the two groups separately. The shared helper still misleads: the coordinates line "lat, lng" is rendered through it and I did not re-check its order.
8. **QLineEdit for typing.** I used `QLineEdit` for text input, a documented deviation from "all painted text via layoutText". Typing needs a real editor.
9. **No OS effects.** autoLaunch and kioskLock only write config; nothing else is wired. The logo is saved as `<dataDir>/logo.png` (the spec may name it `mosque-logo.png`), and I did not check that the wall reads it.
10. **First-run modal.** The first-run overlay is modal, so F-keys do nothing there. Esc goes back one stage and never closes it without an answer. It opens only when the store is writable.
11. **Goldens and Windows.** The goldens are Linux-only. A Windows run must produce and review its own before the skip is removed.
12. **Timer.** The settings stepper uses a 400 ms debounce, flushed on close. It is the only timer in settings.
