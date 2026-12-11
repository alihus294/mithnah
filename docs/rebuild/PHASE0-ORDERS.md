# Phase 0 gate — director revision (owner has no test hardware)

Verdict: GO on branch `rebuild`. Gate = proven by construction + best emulation we can run.

## Win7 / weak-PC done-criteria (all must pass)
| # | Check | Pass condition |
|---|---|---|
| W1 | Provenance | Shipped Qt DLLs are unmodified official 5.15.2 `win32_mingw81` binaries; SHA-256 of each recorded in the build log. |
| W2 | Compile floor | Own code (app, launcher) builds with `_WIN32_WINNT=0x0601`, `-march=i686 -msse2`, warnings as errors. |
| W3 | PE audit of every shipped exe/dll | i386; subsystem version <= 6.1; imported DLLs on a Win7 allowlist (no `api-ms-win-*`, `ucrtbase`, `vcruntime*`); every imported symbol whose min OS is known from Microsoft win32metadata is <= 6.1. Script exits 0. |
| W4 | Wine smoke (docker, winver=win7) | Installer runs silently, app starts, renders a screenshot, answers one WebSocket round-trip, exits cleanly. |
| W5 | Real Windows run (oldest GitHub Windows runner) | W4 scenario + silent install timing + memory/CPU numbers. |
| W6 | Throttled run on Windows runner | Job Object (1 core, 10% CPU cap, 512 MB) — clock tick < 250 ms late, no crash for 10 min. |

Footprint thresholds (W5): installer <= 20 MB, installed <= 45 MB, private working set <= 80 MB at 1080p, idle CPU <= 2% of one core, silent install <= 30 s.

Residual risk disclosed to owner: built to Win7 rules and passes every check we can run, but never run on a real Win7 or weak PC; old GPU drivers, antivirus and slow disks untested; install time/RAM there are estimates. Mitigations: release notes label Win7/8 "not hardware-tested"; first install is a pilot with diagnostics-to-USB; software rendering; Wine catches only gross failures. Phase 7 (not gate): Windows 10 Enterprise evaluation in QEMU/KVM 1 vCPU/2 GB — confirm the download with owner first.

## Arabic gate 0a (no human reader)
Glyph IDs+clusters equal HarfBuzz reference; ink bbox inside line box (clipping); Linux vs Windows FreeType renders within small pixel threshold; critical-reviewer vision review of every screenshot. Not a substitute for religious text review. Non-blocking: send owner six screenshots.

## Work orders
Throwaway under `spikes/`; kept: `tools/golden/`, `tests/golden/`. Toolchains via docker or user-space downloads only.
Order: 0b and 0d together; 0a and 0c after 0b's docker image + CMake skeleton.

- 0b env + footprint (builder): `spikes/env/Dockerfile`, `spikes/hello-wall/`, `spikes/pe-audit/audit.py`, `spikes/footprint/measure.ps1`, `packaging/nsis/spike.nsi`, `.github/workflows/spike-footprint.yml`. W1–W6, `footprint.json`.
- 0d golden fixtures (critical-builder): `tools/golden/` (adhan exactly 4.4.3 + lockfile), `gen-prayer.mjs`, `gen-legacy.mjs`, `gen-tz.mjs`, `tests/golden/*.json` + `SHA256SUMS`. >=60 cities, 15 methods, 2 madhabs, Rounding None+Nearest, every 5 days over 2 years incl. Feb 29; legacy calculator layer; TZ fixtures across DST. Byte-identical under TZ in {UTC, Asia/Baghdad, America/New_York, Pacific/Auckland}.
- 0a Arabic (builder): `spikes/arabic/` (select_strings.py, render/, reference.py, compare.py), `.github/workflows/spike-arabic.yml`. ~60 strings, 3 OFL fonts, default engine vs `fontengine=freetype`.
- 0c one-port HTTP+WS (builder): `spikes/remote/` server (QtCore only), web/index.html, test/e2e.mjs (Playwright docker, Chromium+WebKit mobile), test/raw.py (malformed/oversized/slow, ASan). 1,000 round-trips, reconnect. Failure -> two ports, not a gate failure.
- Reviews: reviewer (0a, 0b, 0c, re-runs checks); critical-reviewer (0d spot-check vs second source within 2 min; vision review of 0a screenshots).

Outcome: fallback to Electron 22 if 0a fails on Windows artifact or W1–W6/footprint fail. Results go to the director before Phase 1.
