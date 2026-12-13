**Verdict: ACCEPTED at 1ccd70b.** I found no blocking defect in the diff. Two things still depend on CI run 49087838707.

**Checked on a git archive of 1ccd70b**
- tools/ci unit tests: 71 OK.
- tests/acceptance unit tests: 23 OK.
- `gen_firewall.py --check`: OK.
- `hygiene.sh`: OK.
- `bash -n wine_ten_minutes.sh`: OK.
- I did not build or run the C++ tests in dk. I read each test and its code path instead.

**Rulings 159-171**
- **159:** done. `ci.yml` sets `ACCEPTANCE_REQUIRE_ALL: '1'`, and e2e rc 3 now ends in `exit "$rc"`, so it fails the job.
- **160:** the `wine-ten-minutes` job (`needs: windows`, 60-minute timeout) runs `tools/ci/wine_ten_minutes.sh`. The script prints its own install, stage and total timing. `RESIDUAL-RISKS.md` now says "installer lifecycle only" until the job is green. The job has not run yet, so the timing is unproven.
- **161:** done. `firewall.json` `confirm_args` requires both `app\mithnah.exe` and `app.old\mithnah.exe` (`findstr /i /e /l`). The app side is `firewallProgramsCoverInstall` over COM (`firewall_step.cpp:64`). `onlyThisInstallsProgramsCount` has 14 rows, including a rule with an empty path and another user's folder. It is red without the fix.
- **162:** the declined text now points to the pairing-screen button.
- **163:** `InstdirHasPercent` refuses the install with exit code 5. `KillExeByPath` ends only a process whose exact path is one of our three files.
- **164:** `install_nsis.ps1` and `nsis-pin.json` check the SHA-256 and the version, and `ci.yml` and `release.yml` both use the pinned NSIS. `release.yml` now fails without a green `ci` run on the same SHA. It also runs the Qt provenance and PE audits, on the stage and on the installer.
- **165:** `soak.yml` takes only a successful `ci` run whose `headSha` equals the soak's SHA (`name: ci` confirmed).
- **166:** `time_confirm.cpp` opens with `applyFocused_ = false`. Arrows and Tab move the focus, and Enter or Space answers the focused button. The test is `timeConfirmEnterOrSpaceOnAFreshPanelNeverApplies`.
- **167:** `CustomEditorOverlay::requestClose` asks «تجاهل النص؟», and "no" is the default. The test is `escInEditorWithTypedTextAsksAndTheDefaultAnswerKeepsTheText`.
- **168:** F2 toggles the menu (`main_window.cpp`). `floating_menu.cpp` binds up, down and Enter. The test is `theMenuKeysAreInTheKeyTablesSoHelpListsThem`. The library edit key moved from F2 to Ctrl+E to avoid a clash, and the comment and tests follow.
- **169:** all four items are in the DOC files.
- **170:** the PBKDF2 limit is a gate with a red-control test. The bad-version case is now a real assert with a positive control (`acceptance.py`, `_bad_version_not_staged_again`).
- **171:** the Windows chooser checks `GetDriveTypeW` (2 or 3) before it asks `isReady`. Linux skips network filesystems.

**Idle close (146)**
`overlay_manager.cpp` `idleCheck` skips any overlay while `blocker_()` is true. `integration.cpp:90-92` makes that blocker `asking_ || askingFirewall_`. The pairing screen adds `idleCloseBlocked` while the firewall status is Asking. The editor with unsaved text is blocked, and so is the library screen under it. The tests are `noIdleCloseDuringTheConsentPrompt` (`test_int_remote.cpp:620`) and `noIdleCloseDuringAQuestion` (`test_int_usb.cpp:109`). Both run three idle periods, then the answer, then a normal close.

**Keyboard-only**
The pairing, firewall and quit entries are reachable through F2, the arrows and Enter. The time panel and the discard question work without a mouse.

**Non-blocking**
- `library_dialogs.cpp:28` still labels the discard question's keys «اختيار زر الحذف».
- `FOR-MOSQUE-OPERATORS.md` does not mention F2 for the menu or Ctrl+E.

**Not checked**
- The Windows-only parts: `findstr` against real netsh output, `KillExeByPath`, and the chooser's Windows branch.
- The Wine job's timing and result.
- The C++ tests were not run.
- Whether `REQUIRE_ALL=1` stays green; CI run 49087838707 will show it.
- The country table, which is pending the owner's approval.
- VIS rulings 151-158 beyond the ones above.
