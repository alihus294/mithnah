## Wave 1b, P: packaging and CI

All seven parts are written and committed on `rebuild`. Nothing Windows-specific has run, and I started no container (your load limit), so the MinGW compile and the Wine run are NOT RUN.

| # | Part | Status |
|---|---|---|
| 1 | Control program | DONE as written, not compiled |
| 2 | Timing-file contract | DONE |
| 3 | Paired measurement and new gates | DONE |
| 4 | Self-tests | DONE |
| 5 | Second firewall rule | DONE, unverified on Windows |
| 6 | `mup_tool.py check` on the real staged tree | DONE, unverified on CI |
| 7 | Installed size in the CI summary | DONE |

**Commits**
- `cb4f735` parts 1–4
- `c537825` part 5
- `21a08c8` control timing-argument fix
- `9e01c4d` NSIS string-length fix
- `bb2a163` part 6
- `a0c32b4` part 7

An advisor review found two blocking defects in my own work, and both are fixed.
1. The control would never have written its timing file. `timing_arg` checked for the quote after the flag. The measurement puts the quote before it (`"--launcher-splash-timing=C:\a b\f"`).
2. The firewall command with four spelled-out netsh calls expanded to about 1085 characters. Stock NSIS cuts strings at 1024 without an error, so the `app.old` rule would have been cut mid-line.

**Evidence**
- `coldstart.tests.ps1`: all assertions passed under pwsh 7.6.
- 50 Python tests pass.
- The `loadtrace` self-test and `hygiene.sh` pass.
- Every `tools/ci/*.ps1` parses, `ci.yml` parses as YAML, and `bash -n` is clean.
- `test_nsis_firewall.py` fails 3 of 4 tests on the old installer and on the four-command version, so it can fail.
- The mup flow (keygen, full package, check, verify, tamper) ran on a fake tree. The check exited 0, and a one-byte change gave exit 1.
- The timing-argument parser was compiled with host gcc against the exact command-line shapes and passes (`tools/ci/test/control_timing_arg.tests.sh`, now in the linux job).
- No caller of the removed `-SplashGateMs` is left.
- `QT_PLUGIN_PATH` is not in `ci.yml`, so it comes from the Qt install action's environment. I did not touch it.

**1. Control program** (`tools/ci/control/splash_control.c`)
- It is plain C and uses `wWinMain`. It opens one full-screen popup, fills it solid, writes the timing file and exits.
- `tools/ci/build_control.ps1` builds it with the launcher's flags, outside `build/` and `stage/`.
- The CI step that builds it also runs `assert_pe_floor.py`, the PE import audit, and a check that it is not in stage or the installed tree.
- `coldstart.ps1` refuses a control exe inside the staged tree.

**2. Timing-file contract** (documented at the top of `coldstart.ps1`)
- Invocation: `<exe> --launcher-splash-only "--launcher-splash-timing=<file>"`. The env var `MITHNAH_SPLASH_TIMING` does the same.
- The file has one `key=value` per line, in whole ms from process creation (`GetProcessTimes`):
  - `main_entry_ms=` is the first statement of `wWinMain`.
  - `window_created_ms=` is when `CreateWindowExW` returned.
  - `splash_painted_ms=` is the first paint finished and GDI flushed. The launcher writes it today.
- A key may be missing, but never write a placeholder such as 0. The last occurrence wins. The program exits 0 after the first paint, or 2 if it never painted.
- Without the first two keys, the phase gate reports "not measured" with a warning. `-RequireLauncherPhases` turns that into a failure. `ci.yml` leaves it off, with a comment that the launcher commit turns it on.

**3. Gates**
- Every splash run is a pair of one cold launcher run and one cold control run, each in a fresh directory with its own purge. The order alternates (launcher first in odd pairs). A test checks the real launch sequence.
- `gate_splash`: launcher ≤ control + 300 ms, judged per pair. `gate_phase`: the slowest cold run's `main_entry_ms` to `splash_painted_ms` ≤ 200 ms. Absolute cold figures are printed and not gated.
- Fails: a missing control, a control that never painted, a pair over the limit, partial phases. A control that never painted never passes.
- When the purge is not proven, the log says `COLD NOT ACHIEVED`, names each run, and emits a warning. An over-limit result still fails.
- **Noisy pair:** I implemented the ruling as written. One bad pair fails the gate, and nothing is dropped, re-run or averaged. The log shows the order, the slowest pair and the median delta so a bad pair is visible. I have no runner evidence on how flaky this is. Five pairs means five chances for a noise failure.

**5. Firewall**
- One loop, `for %p in (<app> <app.old>) do (netsh delete & netsh add)`, handles both rules. That is about 540 characters with the default folder and about 920 with a 243-character one.
- The install reports `ok` only if `find /c` counts at least 2 rules of that name. The uninstaller deletes both.
- `installer_lifecycle.ps1` now requires exactly two rules, the right programs and properties for each, and both gone after uninstall.
- The Wine script cannot see the firewall. I updated its comment and it still exercises the longer command line.

**6.** The step runs first in the LAST block with `if: !cancelled()`, so a failure cannot skip the installer, footprint or lifecycle steps.

**7.** `footprint.ps1` writes the installed size, its margin to 45 MB and the installer size to the summary as soon as they are measured. The Summary step shows them on their own line. No limit was raised.

**Not verified until CI**
- Windows PowerShell 5.1 behaviour. Only pwsh 7 ran locally.
- The MinGW 8.1 build of the control (`-Werror`, imports).
- The `cmd` handling of `for %p` inside `/c "..."`, and whether `find /c` confirms two rules. The lifecycle step is what tests this.
- The mup step and the summary lines on a real stage.
- The NSIS compile of the new strings.
- Whether Defender and the purge behave as the ruling expects.

**Containers:** no MinGW in `mithnah-wine` or `mithnah-qt-dev` (probed earlier). `mithnah-launcher-wine` was not checked. Still to do when you allow docker: the compile check of `splash_control.c`, a `makensis` compile, and the Wine run.

**Open items for the director**
1. **Purge proof for the splash gates.** I dropped criterion 3 (cold measurably slower than warm), because the control is the cold reference and a small exe may never be much slower cold. The check is now criteria 1 and 2 on every launcher and control run. The old splash gate required criterion 3. Please approve or reverse this.
2. **Gate (b) is judged on the slowest cold run, not the median.** This mirrors the old splash gate.
3. **The phase gate stays off** until the launcher commit writes `main_entry_ms` and `window_created_ms`. Then add `-RequireLauncherPhases` to the coldstart step in `ci.yml`.
4. **Attribution.** The commits carry the Opus 5.5 co-author line from the task, while the harness named Sonnet. I did not rewrite history.
5. **Footprint figure.** Nothing is known yet. Bring it back if it exceeds 45 MB.
