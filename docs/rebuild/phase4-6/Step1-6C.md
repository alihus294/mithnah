# 6C report: installer, release workflow, CI gates

**Nothing is pushed.** Four commits are on local `rebuild`, touching only my paths. The main session needs to push and run Windows CI. The last three SHAs below are from my own `git log` output; the first, `3e4de00`, I did not re-read after committing.
- `3e4de00` first increment, resuming the cut-off worker's files
- `b6692e5` release.yml, ci.yml, tree manifest
- `1632903` installer stop event, W1 treats the content pack as own build
- `df32c56` advisor fixes

## Status

| Check | Result |
|---|---|
| YAML parse of `ci.yml` and `release.yml` | PASS. PyYAML, plus actionlint via docker: no findings in either file except one pre-existing shellcheck info (SC2016, `ci.yml` line 92). |
| pwsh parse of every `tools/ci/*.ps1` and `tools/ci/test/*.ps1` | PASS |
| `coldstart.tests.ps1` | PASS. It was FAILING 8 assertions when I picked it up (stale 5 s gate and old strings); I rewrote it for the new gates. |
| `loadtrace`, `pbkdf2_timing`, `tree_manifest` self-tests | PASS |
| `python3 -m unittest discover -s tools/ci/test -p 'test_*.py'` (`mup_tool`, 5 tests) | PASS |
| `hygiene.tests.sh` and `hygiene.sh` | PASS |
| `nolibm_check.sh` on Linux (docker, built `mithnah_prayer` and `fdlibm`) | PASS. Prints "core/prayer imports 81 symbols, none from libm" and refuses the `std::sin` control object. |
| makensis 3.08 compile of `mithnah.nsi` (`/INPUTCHARSET UTF8`) | PASS, no warnings |
| Wine install, upgrade and uninstall, `wine_installer_test.sh --expect-tree` | PASS, `RESULT: PASS (wine installer lifecycle)` |
| Windows-runner items | UNVERIFIED until CI (list below) |

## What the Wine run proved
- **Payload:** the old CI installer artifact (run 48840770003) was extracted and its Qt tree repacked with my new script. A second stage used the real 6A `launcher.exe` plus 6A's `fake_app.exe` as `mithnah.exe`. So the Qt payload is real, but the launcher/app pairing is a stand-in.
- **Upgrade:** old to new, same-version reinstall, and upgrade while launcher and app run all pass. Leftovers (`app.old`, `app.new`, `app.failed`, `update\` with a stale journal) and stale files in `app\` are removed, so there is no overlay.
- **Registry and shortcut:** exactly one Run value, the old Squirrel value removed, uninstall key and shortcut correct.
- **Uninstall:** keeps `%APPDATA%\Mithnah` byte for byte.
- **Custom `/D=` folder:** works with a space in the path, and a foreign file in it survives.
- **Tree manifest:** `app\.mithnah-tree` matches every file and names the version.
- **Graceful stop:** with the `taskkill` lines disabled the processes still stop, so the 6A stop-event path works under Wine.
- **Firewall state:** a plain `/S` keeps an earlier `firewall=ok` and turns any other earlier value into `skipped`.

## Files (all committed locally)
**Installer**
- `packaging/nsis/mithnah.nsi`
  - Per-user install to `%LOCALAPPDATA%\Programs\Mithnah` (`launcher.exe` at the root, `app\` below it).
  - Elevated `netsh` firewall step via `ExecShellWait runas`, remote address `LocalSubnet`, all profiles. A decline never fails the install; the outcome is written to `install-info.ini`.
  - HKCU Run value points at the launcher; an upgrade removes the whole `app\` before copying.
  - Stops the launcher through `Local\MithnahLauncher.Stop` first, then `taskkill`.
  - Uninstall removes only our files and keeps data.

**Workflows**
- `.github/workflows/ci.yml`
  - Windows job: MinGW no-libm step, PBKDF2 timing, content pack, `stage.ps1`, `build_installer.ps1`, installer lifecycle with `-RequireFirewall`. Late steps: load trace, then splash/warm/cold gates with `-RequireSplash`.
  - New Linux step: no-libm check.
  - New `wine-installer` job: Wine 6, upgrade over the previous successful CI installer when one exists.
  - W1 now treats `app/content/*` as own build.
- `.github/workflows/release.yml` fully replaces the Electron one. Details under "Release workflow".

**CI tooling** (all under `tools/ci/`)
- `stage.ps1`, `build_installer.ps1`, `tree_manifest.ps1`, `loadtrace.ps1`, `loadtrace-lib.ps1`, `loadtrace-allow.txt`, `pbkdf2_timing.ps1`, `installer_lifecycle.ps1`, `nolibm_check.sh`, `wine_installer_test.sh`, `mup_tool.py`
- `coldstart.ps1`, `coldstart-win.ps1`
- Self-tests: `test/coldstart.tests.ps1`, `coldstart-stub.ps1`, `loadtrace.tests.ps1`, `pbkdf2_timing.tests.ps1`, `tree_manifest.tests.ps1`, `test_mup_tool.py`

## Gates (ruling 1)
- **Splash:** uses 6A's `--launcher-splash-only --launcher-splash-timing=<file>` hook. Falls back to polling for a visible window if the hook file is empty.
  - Over 1.5 s cold is a FAIL even if the file-cache purge is not proven.
  - A PASS needs the purge proven.
  - `-RequireSplash` makes "not measured" a fail.
- **App warm first paint:** median of the warm runs per leg, at most 1 s, gated.
- **App cold first paint:** median at most 10 s, gated only when the purge is proven (ruling 15, unchanged). The cold max is reported, never gated.
- **PBKDF2:** reports and warns above 500 ms, never fails. It runs the existing `timing120k` test on the windows-2022 runner, which is an x64 host running the 32-bit binary under WOW64, not a native i686 machine.
- **No-libm:** MinGW's `nm` runs on the COFF archives, with a negative control. It also already runs inside ctest as `prayer_no_platform_libm`.

## Release workflow
- **Trigger and version check:** tag `v*`. It must be `vX.Y.Z` and equal `CMakeLists.txt` VERSION.
- **Build steps:** content validate and pack, build, PE floor, full ctest, `stage.ps1`, installer, full `.mup`, then `mup_tool.py check` proving each package rebuilds exactly the staged tree.
- **Delta:** against the highest earlier published release that has a `Mithnah-<ver>-full.mup` asset. The Electron-era releases have none, so they are skipped and the first release gets no delta.
- **Outputs:** `SHA256SUMS`, then a DRAFT release only. It refuses to touch an already-published tag. Packages are unsigned and the release notes say how the owner signs.
- **Update public key:** wired from repository variable `MITHNAH_UPDATE_PUBKEY_A` (and `_B`) as a configure flag. Unset fails the release, unless `MITHNAH_RELEASE_WITHOUT_UPDATE_KEY=true` is set, which downgrades it to a warning.
- **Not exercised:** the workflow has never run; it can only run on a tag push, which I did not do.

## Verified vs assumed
- **Assumed, Windows-only, unrun:** `installer_lifecycle.ps1` (firewall rule contents via `netsh show rule`, assumes a hosted runner elevates without UAC), `loadtrace.ps1` (re-launches itself under the 32-bit Windows PowerShell because a 64-bit PowerShell cannot read modules of a 32-bit process), the Invoke-SplashLaunch hook path, `stage.ps1` / `build_installer.ps1` under real windeployqt and the runner's NSIS, `nolibm_check.sh` under Git Bash with MinGW.
- **Load trace:** may flag a shipped DLL as never loaded, for example `styles\qwindowsvistastyle.dll`. If so, either prune it or add a reasoned line to `loadtrace-allow.txt`.
- **Content pack path:** `stage.ps1` puts the pack at `app\content\content.pack`. That path is my assumption; 4-0 or Phase 7 decides the real one.
- **App command-line flags:** `loadtrace` and `coldstart` use `--exit-after`, `--tick-log`, `--size`. If 4-1 renames them in `app/main.cpp`, these steps break.

## Open items for the director
1. **Release version collides with the Electron releases.** `CMakeLists.txt` says 0.1.0, but GitHub already has published releases v0.1.0 through v0.6.0 (Electron). The first rebuild release needs a version above 0.6.0, for example 1.0.0, and a CMake bump. Otherwise `release.yml` stops at "tag already published".
2. **Windows CI on HEAD is red before any of my steps.** The run on the 6A commit (48991851124) failed at "Configure + build": `launcher/CMakeLists.txt:16 add_executable` could not find sources. The 6A commit left `launcher/win/` and `launcher/client/` untracked. Later commits (6A's `29e448d` among them) may already have fixed it; I did not re-check.
3. **Splash purge criterion:** the cold-over-warm 150 ms test may never hold for a ~1 MB launcher. A fast splash would then always end as `cold_not_achieved` (a warning) and never PASS. Decide whether to drop that criterion for the splash.
4. **App cold gate has no "over the limit fails" rule.** I applied it to the splash only; the cold app gate keeps ruling 15. Decide whether to extend it.
5. **Upgrade wipes `update\bad-versions.txt` and `launcher.log`.** Intended, so a stale journal cannot act on the new tree, but it forgets bad versions.
6. **`taskkill /IM launcher.exe` fallback** kills any process with that generic name, after the graceful stop-event attempt.
7. **Tree manifest in the installer.** The installer writes `app\.mithnah-tree`, which makes the first rollback source verifiable but strict: any extra file in `app\` would break verification. The `.mup` packages are built from the tree without it.
8. **The firewall decline path** (UAC refused) cannot be exercised on CI or Wine. It is covered only by reading the code: the `ExecShellWait` error flag sets `declined` and the install continues.
9. **`out/` in the repo root** belongs to someone else (non-empty). I left it alone.
