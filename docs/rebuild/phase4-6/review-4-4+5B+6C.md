## Review 4-4 / 5B / 6C (reviewer 3, read-only). All commands run by me in docker into scratchpad dirs; the repo was not modified.

### Blocking defect
**B1. Windows CI is red because of 4-4's qrcodegen placement; every later Windows step (including all of 6C's) never ran.**
- Evidence: CI run 49005566150 (ecf7c0d, in progress when I read it), job `windows`, step 7 "W2 - compile floor": FAIL. Log lines:
  - `W2 FAIL: .../build/app/pairing/qrcodegen/qrcodegen_autogen/mocs_compilation.cpp is missing: -Werror -Wall -Wextra`
  - `W2 FAIL: .../app/third_party/qrcodegen/qrcodegen.c is missing: -Werror -Wall -Wextra`
  - `W2 FAIL: 2 problem(s) in 437 compile commands`
- Cause:
  - `.github/workflows/ci.yml:292` exempts only `/core/third_party/` from the warning-flag requirement.
  - 4-4 put the vendored C file in `app/third_party/qrcodegen`.
  - `app/third_party/qrcodegen/CMakeLists.txt:5` applies only `mithnah_third_party_defaults`, which sets platform flags and no warning flags (`cmake/MithnahDefaults.cmake:60`).
  - AUTOMOC also generates a `mocs_compilation.cpp` for the C target.
- Consequence: steps 8-21 and 23-28 were SKIPPED on Windows. That covers PE floor, ctest on Windows, no-libm on MinGW, PBKDF2 timing, stage, W1/W3, installer build, footprint, installer lifecycle, load trace, and the cold-start gates. The `wine-installer` job also failed, because the windows job produced no installer artifact. So none of 6C's Windows-only checks or the 4-4 Windows tests are verified.
- Fix, either one:
  - Extend the exemption at `ci.yml:292` to `/app/third_party/` and its `*_autogen` path.
  - Or set `AUTOMOC OFF` on `qrcodegen` and give it warning flags, as `core/third_party` does.
- Not a Linux problem: Linux builds are fine.

### 4-4 (settings, onboarding, pairing, help)
- CONFIRMED: `test_settings_ui`, `test_onboarding_ui`, `test_pairing_ui` and `test_help_ui` pass. Release build of HEAD, offscreen, via ctest.
- CONFIRMED: the four golden tests pass (`test_settings_golden`, `test_onboarding_golden`, `test_pairing_golden`, `test_help_golden`).
- CONFIRMED: all 8 tests pass under TZ=UTC, Asia/Baghdad and America/New_York via `tools/ci/ctest-tz.sh`, each "100% tests passed, 0 tests failed out of 8".
- CONFIRMED: `tools/ci/hygiene.sh` prints "hygiene OK".
- CONFIRMED by reading the code:
  - Settings key table: `everyDataDrivenSettingWritesExactlyItsConfigKey` and `settingsAndOtherScreensTogetherCoverEveryLeafKey` (`tests/unit/settings_ui/test_settings_ui.cpp:107,154`). The "no UI by design" keys (madhab, fiqh, marja, hideAsr, hideIsha, maghribDelayMinutes, locationAccuracyMeters) match `spec-renderer-2.md:196,350`.
  - Old PIN defects 1-4 each have a test (`:244-436`). `PinGate::probe` never calls `authorize` with a PIN, so opening settings counts no attempt (`app/settings/pin_gate.cpp:25`). `PinFlow` needs the current PIN to change or clear.
  - Help rows come only from `KeyMap` bindings (`app/help/help_content.cpp:buildHelp`). There is no hand-written key row.
- Not re-run: ASan/UBSan Debug (the 161 s run). The agent's claim is unverified by me.
- Non-blocking:
  - The key-table test calls the model (`m.toggle(d.id)` and so on). It does not click the rows, so a row bound to the wrong `d.id` would pass. Mitigated by `keysMoveFocusAdjustAndSwitchTabs`.
  - Hubs are found with `findChild` and default to Null backends. Phase 7 must inject the real adapters (the agent's open item 1 stands).

### 5B (phone page and contract tests)
- CONFIRMED: node:test units, 19 of 19 pass.
- CONFIRMED: Playwright against the strict mock wall, 124 passed (4.1 min here). Run in the official `playwright:v1.66.0-jammy` image from a scratch copy of `tests/e2e` and `remote/`.
- CONFIRMED: Playwright against the real `remote-testhost`, built from HEAD, 74 passed, 50 skipped (2.2 min). Same numbers as the report. 5A is committed now, so the "snapshot of uncommitted tree" caveat no longer applies.
- CONFIRMED: size is 67,681 B total (44.1% of the 153,600 B budget), gzip 20,041 B. The report's per-file rows were stale. Actual: app.css 7,558, app.js 36,096, core.js 11,297, index.html 12,730. The total is right.
- CONFIRMED: no external requests. The `static.test.mjs` rules pass (no `http(s)` URL, no `geolocation`, no wake lock, no inline script or style, no `innerHTML`/`eval`), and `page.spec` passes on both backends.
- CONFIRMED: CSP. The mock's `CSP` string (`tests/e2e/harness/mock-wall.mjs:26`) is byte-identical to `remote/server/http_head.cpp:11-12` (S9). The page runs under it with no violations.
- CONFIRMED: the mock validates every client frame against `ClientMessage` and every server frame against `ServerMessage` (`mock-wall.mjs:31-32,257,291,356`).
- Non-blocking:
  - `connect-src 'self'` covering `ws://` is not honoured by Safari older than about 15.4. WebKit in Playwright is modern, so this is untested for old iPhones. Consider an explicit `ws:` source if old phones matter. This is from my recollection, not tested.
  - The wall-side and page-side CSP strings are duplicated by hand with no test tying them together.
  - 50 specs are skipped on the testhost (lockout UX, 4409/4503, `ifRev`, push ordering and similar). They are covered only by the mock.

### 6C (installer, workflows, CI gates)
- CONFIRMED: YAML parses for `ci.yml` and `release.yml` (PyYAML).
- CONFIRMED: actionlint (docker) reports only one SC2016 info at `ci.yml:92` for these two files. `test.yml` has an older SC2044 warning that is not 6C's.
- CONFIRMED: pwsh parser, 0 errors, on all 16 `tools/ci/*.ps1` and `tools/ci/test/*.ps1` files and on 33 inline `run:` blocks extracted from the two workflows.
- CONFIRMED: self-tests pass: `coldstart`, `loadtrace`, `pbkdf2_timing`, `tree_manifest` (pwsh), `test_mup_tool.py` (5 tests, OK), `hygiene.tests.sh`.
- CONFIRMED: `nolibm_check.sh` on Linux prints "core/prayer imports 81 symbols, none from libm", and the `std::sin` control object is refused.
- CONFIRMED: the release workflow builds a DRAFT with unsigned packages.
  - `gh release create ... --draft --verify-tag` (`release.yml`, step "Create (or refresh) the DRAFT release").
  - It refuses to touch an already published release.
  - `mkupdate.py full` and `delta` are called without `--key`.
  - The notes say to sign offline with `sign.py`.
  - It fails without `MITHNAH_UPDATE_PUBKEY_A`, unless `MITHNAH_RELEASE_WITHOUT_UPDATE_KEY=true`.
  - Tag and `CMakeLists.txt` version must agree.
  - SHA256SUMS is produced and checked.
- CONFIRMED: Wine installer lifecycle PASS, twice.
  - I rebuilt the installer from the current `packaging/nsis/mithnah.nsi` with makensis 3.08 (`-INPUTCHARSET UTF8`, no warnings). The payload is the earlier 6C scratch stage (launcher plus stand-in app and Qt DLLs) with a fresh tree manifest.
  - Run 1, no `--old`: 86 PASS, 0 FAIL.
  - Run 2, upgrade over a real older installer (`--old`): 87 PASS, 0 FAIL, `RESULT: PASS (wine installer lifecycle)`.
  - Covered: upgrade with no overlay, leftovers cleaned, upgrade while running, exactly one Run value to the launcher, tree manifest matches (sha512), firewall state `ok`/`skipped` logic, uninstall keeps `%APPDATA%\Mithnah` byte for byte, custom `/D=` folder with a space keeps a foreign file.
- Installer logic by reading `mithnah.nsi`:
  - Per-user install, `RequestExecutionLevel user`.
  - Firewall is a separate elevated `netsh` step: `remoteip=LocalSubnet profile=any`, deleted then added. A decline never fails the install and is recorded in `install-info.ini`.
  - Autostart is an HKCU Run value pointing at `launcher.exe`.
  - Upgrade removes `app\`, `app.new`, `app.old`, `app.failed` and `update\`.
  - Uninstall removes only our files, never `RMDir /r $INSTDIR`.
- UNVERIFIED (Windows only): the real firewall rule, the UAC decline, the cold-start and splash gates, PBKDF2 timing, W1/W3, footprint and the installer lifecycle on the runner. All were skipped in the red run (see B1).
- Non-blocking:
  - `/D=` with a folder that already holds the user's own `app\`, `update\`, `app.old` and similar folders: the installer and uninstaller `RMDir /r` them (`mithnah.nsi`, Install and Uninstall sections). The Wine foreign-file test does not plant such folders. Only reachable through silent `/D=`.
  - After a failed firewall add, the "unconfirmed" check matches by rule name only, so an old rule with the same name but a different program path could report `ok`. Edge case.
  - `stage.ps1` `ContentPackDest = content\content.pack` is an assumption. Nothing in `app/` reads the pack path yet; Phase 7 must agree on it.
  - `gh release view` on a draft needs a recent gh. The runner's gh should be fine. UNCERTAIN, not tested.
  - The release workflow does not run the installer lifecycle or the cold-start gates. It relies on `ci.yml` having been green for that SHA, and only warns when it was not.

### Local state
- `rebuild` is ahead of origin by 2 (dd3dab2 and c13694e, both 4-2/4-4 follow-ups). Everything else the three reports called "local only" is already on origin/rebuild.
- The CI run was still in progress when I read it, so the `linux` job result is unknown to me.

### Not checked
- ASan/UBSan runs of the 4-4 suites. Full-tree ctest (only the 4-4 suites, goldens, the remote-testhost build and the no-libm check were built and run).
- Real Windows behaviour of anything.
- Arabic text quality and the visual goldens (I only ran the pixel comparison, I did not look at the images).
- The remaining content of `remote/web/app.js` beyond the socket, auth and CSP paths.
- Old-Safari CSP behaviour and real phones.

### Scratch locations (mine)
- `/tmp/claude-1000/s/303728979244/scratchpad/rev3/`: build tree, logs `build44.log`, `pw-th.log`, `wine.log`, `wine2.log`, `winjob.log` (the red Windows job log).
