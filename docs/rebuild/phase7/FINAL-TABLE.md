# Phase 7 final evidence table

Scope: rulings 213–214 and 226–227 (`docs/rebuild/PHASE7-RULINGS-2.md`). This file quotes and lists; it makes no verdict. Every quoted line is copied from a job log saved under `<scratchpad>/final/` (fetched with `gh api repos/alihus294/mithnah/actions/jobs/<id>/logs`), or from the `gh` API output named in the section.

History (one line): X = d26c7a4 is superseded (rulings 219, 226).

Evidence SHAs:
- Z = `959b489`, ci run `49204062773` (all jobs success, first attempt).
- Y = `219b21d`, ci run `49179349352` (soaks run here); soak run `49179349406`.

---

## Step 1: Ruling 226 proof, diff stat Y..Z

Command: `git diff --stat 219b21d 959b489`, exit 0.

```
 docs/rebuild/PHASE7-RULINGS-2.md        | 22 ++++++++++
 tests/acceptance/acceptance.py          | 72 ++++++++++++++++++++++++++++++++-
 tests/acceptance/lib/simtime.py         | 66 ++++++++++++++++++++++++++++++
 tests/acceptance/test_acceptance_lib.py | 59 ++++++++++++++++++++++++++-
 tools/ci/contention_plan.ps1            | 26 ++++++++++++
 tools/ci/footprint.ps1                  | 14 +++++--
 tools/ci/test/contention_plan.tests.ps1 | 41 +++++++++++++++++++
 7 files changed, 294 insertions(+), 6 deletions(-)
```

Confirmation in words: every path in the diff is under `docs/`, `tests/acceptance/` or `tools/ci/`. The top-level directories are `docs/rebuild`, `tests/acceptance` and `tools/ci`. No product source, CMake file or content file appears.

---

## Step 2: Ruling 213 table, one row per check

Job URLs are from `gh run view <id> --json jobs`. Conclusions are the job conclusions from that call.

### 2.1 Linux: full ctest, ASan/UBSan, three time zones, goldens in the container, najaf profile build

| Run | Job (name, id) | Conclusion | URL | Quoted lines |
|---|---|---|---|---|
| 49204062773 (Z) | `linux` 151368065921 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065921 | `=== ctest under TZ=UTC ===` (03:22:01Z); `100% tests passed, 0 tests failed out of 132` (03:28:09Z); `=== ctest under TZ=Asia/Baghdad ===` (03:28:09Z); `100% tests passed, 0 tests failed out of 132` (03:34:17Z); `=== ctest under TZ=America/New_York ===` (03:34:17Z); `100% tests passed, 0 tests failed out of 132` (03:40:25Z) |
| 49204062773 (Z) | `linux-asan (Asia/Baghdad)` 151368065938 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065938 | `100% tests passed, 0 tests failed out of 130` (03:53:36Z) |
| 49204062773 (Z) | `linux-asan (UTC)` 151368066027 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066027 | `100% tests passed, 0 tests failed out of 132` (04:08:18Z) |
| 49204062773 (Z) | `linux-asan (America/New_York)` 151368066068 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066068 | `100% tests passed, 0 tests failed out of 130` (03:53:42Z) |
| 49204062773 (Z) | `goldens` 151368065981 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065981 | `GOLDENS ok:   test_wall_golden: Totals: 20 passed, 0 failed, 0 skipped, 0 blacklisted, 340ms` (03:17:42Z); `100% tests passed, 0 tests failed out of 9` (03:17:42Z) |
| 49204062773 (Z) | `linux-najaf` 151368065905 | success | https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065905 | `PASS  the build cache says MITHNAH_REGION_PROFILE=najaf` (03:21:18Z); `100% tests passed, 0 tests failed out of 129` (03:27:26Z) |

Note: the `linux` job's ctest line is printed once per time zone (three lines of 132). The `linux-asan` jobs run under ASan/UBSan in their own jobs; the job names carry the time zone.

### 2.2 Windows i686: full ctest, W1–W6, no-libm, PBKDF2 ≤ 500 ms, footprint, size and import gates, warm limits, load trace

Run 49204062773 (Z), job `windows` 151368066186, conclusion success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066186

Quoted lines (from `Z-windows.log`):
- `100% tests passed, 0 tests failed out of 133` (03:31:50Z)
- `RESULT: PASS (no-libm check on i686-w64-mingw32 objects)` (03:31:51Z)
- `PBKDF2-HMAC-SHA256 120000 iterations: 253 ms uncapped (mean of 3), target <= 500 ms; 2271.3 ms in the weak-PC cap` (03:32:04Z)
- `W1 PASS: 4 archives match the hashes published on download.qt.io; 412 files, 10 byte-identical to archive contents, 402 own builds` (03:34:28Z)
- `W2 PASS: all 547 compile commands carry [-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -DNTDDI_VERSION=0x06010000 -march=i686 -msse2 -mfpmath=sse -ffp-contract=off] ...` (03:20:55Z)
- `W2-PE PASS: 129 executables carry OS/subsystem 6.1, i386, DEP, ASLR` (03:20:56Z area)
- `PASS  contention_minute_rollover_late_ms = 825 (rollovers seen: 1) (limit 2000)` (03:50:01Z, footprint)
- `Installed size: 42.536 MB of 45 MB allowed (2.464 MB margin), 416 files; installer 12.171 MB of 20 MB.` (03:34:55Z)
- `WARM APP GATE: PASS - warm first paint median = 269 ms (limit 1000 ms)` (04:05:25Z)
- `PASS: every shipped DLL is loaded, nothing loads from outside the tree.` (load trace, 03:56:49Z; preceded by `shipped DLLs: 10, loaded from the staged tree: 11, snapshots: 14, first paint at 0.6612173 s`)

W3–W6 values from release S (`479fb40`), mapped per `docs/rebuild/PHASE0-ORDERS.md:10-13`. Sources: windows job 151869679017 and wine job 151905633745 (run 49350366376). Z's own logs carry no W3–W6 PASS/FAIL line; these values are from S.
- W3 (PE audit, windows job 151869679017): `AUDIT PASS: 12 file(s), 0 failed` (staged); `AUDIT PASS: 14 file(s), 0 failed` (installed plus installer); `AUDIT PASS: 1 file(s)` (control).
- W4 (Wine smoke, wine job 151905633745): `PASS  installed under Wine (win7): 13 entries in app\, install took 4 s`; `PASS  the app was started once (starts: 1)`; `PASS  0 kills and 0 restarts in launcher.log over 10 minutes`; `INFO  tick log: ... 'ticks': '606', 'max_late_ms': '9'`; `PASS  the app wrote its .startup file (first paint reached)`; `PASS  the app wrote its .exit file (a clean quit)`. WebSocket round trip: not shown. Screenshot: not shown.
- W5 (real Windows run, windows job 151869679017): installer 12.173 MB (limit 20); `PASS  silent_install_s = 4.1 (limit 30)`; `PASS  installed_size_mb = 42.536 (limit 45)`; `PASS  private_working_set_mb_max = 27.62 (limit 80)`; `PASS  idle_cpu_percent_of_one_core = 0 (limit 2)` with `cycles=56986934`; `PASS  screenshot_written = 101882 (limit >10000 bytes)`; `PASS  silent_install_exit_code = 0 (limit 0)`. WebSocket round trip: not shown (the acceptance phone stage on real Windows shows one).
- W6 (throttled run, windows job 151869679017): `PASS  throttle_calibration_busyloop_cpu_percent_of_one_core = 10.15 (limit <= 20 (cap is 10))`; `PASS  throttled_ticks_logged = 598 (limit 582)`; `PASS  throttled_tick_max_late_ms = 1 (limit 250)`; `PASS  throttled_first_paint_ms = 1305 (limit 5000)`; `PASS  contention_minute_rollover_late_ms = 267 (rollovers seen: 1) (limit 2000)`; `PASS  contention_recovery_tick_max_late_ms = 1 (ticks after hog+grace: 15) (limit 250)`; `RESULT: PASS  (22 checks, failed: )`.

### 2.3 Cold gate, one conclusive pass (ruling 72)

Run 49204062773 (Z), job `windows` 151368066186 (coldstart step `.\tools\ci\coldstart.ps1 -Gate -OutDir out-ci\coldstart`, started 04:05:28Z). Conclusion success. URL as 2.2.

Quoted lines:
- `COLD APP GATE: PASS - uncapped cold first paint median = 6940 ms (limit 10000 ms)` (04:05:25Z)
- `  cold max 11686 ms reported (not gated); purge proven on: noexcl-uncapped, excl-uncapped` (04:05:25Z)
- `PHASE GATE: INCONCLUSIVE - NOISY runner (the control takes a median 2079 ms entry to first paint,` (04:05:25Z)
- `    over 1000 ms): the cold median of (launcher - control) is 136 ms, above 100 ms, but the launcher is` (04:05:25Z)
- `    slower in only 6 of 10 pairs (at least 8 needed to fail), so the cold phase gate proves nothing` (04:05:25Z)
- `##[warning]inconclusive on a noisy runner (not a failure, not a conclusive pass)` (04:05:25Z)

Ruling 72 text (for the reader, quoted from PHASE7-RULINGS-2 ruling 214(a)): "If it says "inconclusive", rerun that job, up to three times." The run contains one coldstart pass; no rerun is recorded in these logs.

Reruns under ruling 214(a), run 49204062773, same SHA Z = 959b489 (filled by the main session):
- Attempt 2 (windows job rerun): `COLD APP GATE: PASS - uncapped cold first paint median = 4819 ms (limit 10000 ms)`; `PHASE GATE: INCONCLUSIVE - NOISY runner (the control takes a median 1347 ms entry to first paint,`
- Attempt 3 (windows job 151427317634, run attempt 3; the line at 06:42:14Z): `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -97 ms over 10 pairs`; `WARM APP GATE: PASS - warm first paint median = 318 ms (limit 1000 ms)`; `WARM SPLASH GATE: PASS - slowest warm launcher splash 44 ms (limit 100 ms)`; `LAUNCHER STATIC GATE: PASS`; `RESULT: PASS  (22 checks, failed: )`.
- Dependent jobs acceptance, wine-ten-minutes, wine-installer reran green on each attempt; run conclusion: success.
Ruling 72 is satisfied by attempt 3 (conclusive PASS within three reruns).

### 2.4 Shipped installer: install, 10 minutes under the launcher, kill and hang, phone pair and command, no-rule run without server or prompt

Run 49204062773 (Z), job `acceptance` 151386683973, conclusion success. URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151386683973

Quoted lines (from `Z-acceptance.log`):
- `=== install -> PASS (4.1 s)` (04:06:04Z)
- `=== ten-minutes -> PASS (600.1 s)` (04:16:08Z), with `PASS  0 kills and 0 restarts in launcher.log over 10 minutes` (04:16:08Z)
- `=== kill-hang -> PASS (39.3 s)` (04:17:09Z), with `PASS  killed: restarted (starts 2, reason=crash logged)` (04:16:39Z)
- `=== phone -> PASS (600.1 s)` (04:16:08Z), with `PASS  paired by the code read from the pairing file` (04:07:20Z)
- `=== no-firewall -> PASS (31.3 s)` (04:30:10Z), with `PASS  no phone server: the app has no listening socket (listeners of the app: [])` (04:30:10Z)

### 2.5 Acceptance build: USB package, feed delta, unhealthy version rolls back and is not staged again, three mid-apply kills, unarmed update not applied

Same job as 2.4: run 49204062773 (Z), job `acceptance` 151386683973, success. URL as 2.4.

Quoted lines:
- `=== usb-full -> PASS (187.3 s)` (04:26:33Z); the job also prints `=== usb-full: Full package from a USB-style folder, applied with the real app` (04:23:26Z)
- `=== feed-delta -> PASS (185.2 s)` (04:29:39Z)
- `=== bad-version -> PASS (108.6 s)` (04:23:25Z), with `PASS  the version that never reported healthy rolled back by itself: 'mithnah-update-result 1\nresult rolled-back\nversion 2.0.0\nreason trial.no_healthy\n'` (04:22:09Z)
- `=== mid-apply -> PASS (259.8 s)` (04:21:30Z), with `| Launcher killed at three points mid-apply | pass | 9 checks |` (04:23:25Z)
- `=== unarmed -> PASS (6.8 s)` (04:21:37Z), with `PASS  restart 1: still 1.0.0, no arming marker (a launcher restart does not apply an update nobody armed)` (04:21:33Z)

### 2.6 Proof that the two builds differ only in mithnah.exe, and the release exe has no test switch or key

Run 49204062773 (Z). Two sources:

- Job `windows` 151368066186: `PASS  412 files in both trees, differing: app/mithnah.exe` (03:34:05Z). The same job prints `check_stage PASS: 28 required files, 10 data files and 360 tz files identical to the source, 27 licence texts` (03:34:31Z).
- Job `acceptance` 151386683973 (test-switch report per build, `Z-acceptance.log`). The shipped `install` build: `build for install: shipped; test switches in its exe: {"test-hooks": false, "test-clock-speed": false, "test-usb-dir": false, "test-update-feed": false, "test-update-pub": false}` (04:06:00Z).

**Fact to read, not judged here:** the same job prints `shipped` for other stages with `"test-hooks": true`:
- `build for mup-check: shipped; test switches in its exe: {"test-hooks": true, "test-clock-speed": false, "test-usb-dir": false, "test-update-feed": false, "test-update-pub": false}` (04:06:04Z)
- `build for ten-minutes: shipped; test switches in its exe: {"test-hooks": true, ...}` (04:06:08Z and 04:06:57Z in the wine job)
- `build for city-weak: shipped; ... "test-hooks": true ...` (04:16:09Z)
- `build for kill-hang: shipped; ... "test-hooks": true ...` (04:16:30Z)
- `build for no-firewall: shipped; ... "test-hooks": true ...` (04:29:39Z)
- `build for screens: shipped; ... "test-hooks": true ...` (04:30:10Z)

Ruling 213 row text: "the release exe has no test switch or key". The lines above are quoted as they appear.

### 2.7 Installed pair under Wine win7 for 10 minutes; Wine installer lifecycle

Run 49204062773 (Z).

- Job `wine-installer` 151386683987, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151386683987. Quoted: `RESULT: PASS (wine installer lifecycle)` (04:08:04Z).
- Row wording (ruling 251, release S): launcher and app for 10 minutes, phone not exercised; splash and healthy not observed under Wine. Source: S wine job 151905633745 (run 49350366376): `=== phone -> SKIP (602.3 s)`; `PASS  0 kills and 0 restarts in launcher.log over 10 minutes`; `=== ten-minutes -> PASS (602.3 s)`; `INFO  splash and healthy are only observable on real Windows`.
- Job `wine-ten-minutes` 151386684059 (Z), success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151386684059. Quoted: `=== ten-minutes -> PASS (602.2 s)` (04:16:59Z); `| Installer + launcher + real app, 10 minutes, 0 kills, 0 restarts, splash hidden, healthy | pass | 5 checks |` (04:16:59Z) (the label of the log's table; under Wine the same log says splash and healthy are only observable on real Windows, see row 2.7 and the S row); and `=== phone -> SKIP (602.2 s)` (04:16:59Z), with `SKIP  NOT RUN HERE: not driven here (--skip-phone: under Wine nobody clicks the pairing screen open; the Windows job runs it)` (04:16:59Z).

### 2.8 Playwright against mock, testhost and the real app

- Run 49204062773 (Z), job `e2e-mock` 151368065598, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065598. Quoted: `126 passed (3.1m)` (03:19:53Z).
- Run 49204062773 (Z), job `e2e-app` 151368066048, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066048. Quoted: `1 passed (1.3s)` (03:18:35Z).
- Run 49204062773 (Z), job `e2e-testhost` 151368066104, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066104. Quoted: `74 passed (2.1m)` (03:19:57Z); `52 skipped` (03:19:57Z, the same Playwright summary).
- S (release, run 49350366376), job `e2e-testhost` 151869679064: `52 skipped` / `74 passed (2.2m)` (18:22:44Z), that is 26 specs × 2 projects. Counts per skip reason, from the spec sources:
  - 40 "needs mock-only controls" (`requireMock`, `tests/e2e/harness/fixtures.mjs:7-9`);
  - 4 "reads the mock command log" (`specs/library.spec.mjs:66`, `:79`);
  - 4 "reads the mock frame log" (`specs/pairing.spec.mjs:25`, `:48`);
  - 2 "needs the mock to push hostile text" (`specs/page.spec.mjs:108`);
  - 2 "covers the mock stand-in of the HTTP rules the page relies on" (`specs/page.spec.mjs:119`); the real server's HTTP rules have their own C++/raw tests, not matched case by case.
  - All pass on e2e-mock job 151869679564 (S): `126 passed (3.3m)` (17:43:44Z).

### 2.9 Soak A and soak B

- Soak A: see section 4.
~~- Soak B: **running, filled later.** Run 49179349406, job `soak-b` 151368007915, status `in_progress`, URL https://github.com/alihus294/mithnah/actions/runs/49179349406/job/151368007915. Its log fetch returned `BlobNotFound` (log not yet available while the job runs).~~ **Superseded** (no numbers were ever recorded for this row): the soak B row of record is in the S addendum, section S-4.

### 2.10 Reviews

See section 5.

---

## Step 3: Ruling 214 proofs, from Z (run 49204062773)

### 3a. Ruling 72 (cold gate): windows job, coldstart output

Job `windows` 151368066186. Quoted lines are in 2.3 above. Words "quiet", "noisy", "inconclusive" that appear in the coldstart output:
- `PHASE GATE: INCONCLUSIVE - NOISY runner (...)` (04:05:25Z, and again 04:05:31Z in the second coldstart block)
- `inconclusive on a noisy runner (not a failure, not a conclusive pass)` (04:05:25Z)
- The coldstart self-test lines (03:56:52–03:57:08Z) also print `noisy` and `quiet` words, for example `noisy runner (ruling 72): the control takes 1500 ms entry to paint cold; 7 of 10 pairs slower -> inconclusive, 8 -> fail` (03:56:57Z).

### 3b. Ruling 87 (ten-minute stage): launcher lines

Job `acceptance` 151386683973, stage `=== ten-minutes`. Quoted from `Z-acceptance.log`:
- `=== ten-minutes: Installer + launcher + real app, 10 minutes, 0 kills, 0 restarts, splash hidden, healthy` (04:06:08Z)
- `PASS  0 kills and 0 restarts in launcher.log over 10 minutes` (04:16:08Z)
- `PASS  the splash was hidden by the healthy signal: gone 1.0 s after the app started (the 15 s fallback comes later)` (04:16:08Z)
- `PASS  the splash was seen` (04:16:08Z)
- `=== ten-minutes -> PASS (600.1 s)` (04:16:08Z)

First heartbeat: **not found.** A case-insensitive search for `heartbeat` over the job log and over the downloaded `acceptance` artifact (`gh run download 49204062773 -R alihus294/mithnah -n acceptance`, 17 files) returns no line. The only launcher event lines in the artifact are in the kill-hang stage: `launcher.log tail: 2026-12-14T04:16:30.580 event=launcher.start splash_painted_ms=21 | ...` (04:17:09Z). The "healthy" word appears in the ten-minute lines above (the splash is hidden "by the healthy signal").

### 3c. Ruling 140: ACCEPTANCE_REQUIRE_ALL and skip/wait search

`ACCEPTANCE_REQUIRE_ALL: 1` is set in the acceptance env. Quoted from `Z-acceptance.log`:
- `  ACCEPTANCE_REQUIRE_ALL: 1` (04:06:08Z, in the env block of the `python tests/acceptance/acceptance.py ... --only ten-minutes` step)
- The same line appears in every acceptance step env block (10 hits, first 04:05:45Z, last 04:16:30Z).

Every hit of `WAITS?\b|not_measured|cold_not_achieved|Not Run|[Ss]kipped|\bskip\b|not run here` in every Z job log. Listed without interpretation; the full list is in section 7 (108 lines, one per hit, job name and log line). Summary lines and the `0 waiting for commit 3` lines are in that list. The acceptance step-summary totals quoted verbatim:
- `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here` (acceptance, 04:06:04Z, and later stages)
- `2 passed, 0 failed, 0 waiting for commit 3, 0 not run here` (04:31:45Z area)
- `1 passed, 0 failed, 0 waiting for commit 3, 1 not run here` (`wine-ten-minutes`, 04:16:59Z)

---

## Step 4: Soak A row (run 49179349406, job soak-a)

Job `soak-a` 151368010357, conclusion success, URL https://github.com/alihus294/mithnah/actions/runs/49179349406/job/151368010357

PASS/FAIL lines verbatim from the job log (`soakA-soak-a.log`). No FAIL line exists in the log; the grep for `FAIL` returns none.
- `PASS  build/app/mithnah holds all 4 acceptance switches` (2026-12-13T23:35:32Z)
- `PASS  the app ran through the whole simulated span (no problem)` (23:56:43Z)
- `PASS  the app's own clock moved by 730.4 simulated days (wanted 730.0)` (23:56:43Z)
- `PASS  the paired phone's connection was re-opened 0 time(s) over the span (limit 3)` (23:56:43Z)
- `PASS  resident memory grew by 2.3 MB (first 10% median 91.7, last 10% median 94.0; limit 10.0)` (23:56:43Z)

The log's grep for `PASS` returns 5 lines in total.

Run 49179349406 job `request` 151368009845: completed, success (not a ruling 213 row; listed for completeness).

---

## Step 5: Reviews row (files in docs/rebuild/phase7/)

Files whose names start with `CR-`, `R-3` or `VIS`, with the first verdict line (`grep -i "ACCEPTED\|RETURNED\|verdict"`, first match shown):

| File | Verdict line (verbatim) |
|---|---|
| `CR-1.md` | `3:**Verdict**` then `4:- **F7-A and F7-B are accepted as a base for wave 2.** Neither introduced a blocking defect.` |
| `CR-1b.md` | `3:**ACCEPTED. No blocking defects.** B1 no longer blocks wave 3. ...` |
| `CR-1c.md` | `1:**CR-1b on wave 2b (0806ea2, d066d88, b7fd984): ACCEPTED, no blocking defects.** ...` |
| `CR-1d.md` | `1:**CR-1c on 8c3fb5e and 69f25c4 (ruling 103): ACCEPTED, no blocking defects.** ...` |
| `CR-2.md` | `1:**Verdict: RETURNED at aa839a7.** The phone cannot reach the PIN, ...` |
| `CR-2b.md` | `1:**Re-check at c1084ee: ACCEPTED.** ...` |
| `CR-2c.md` | `1:**CR-2 continued, core/config and core/geo, ccd4d15: ACCEPTED, no blockers.** ...` |
| `CR-2d.md` | `1:**CR-2 continued, rulings 193 and 200-202, at 95063d0: ACCEPTED, no blockers.** ...` |
| `R-3.md` | `1:VERDICT: RETURNED at 1aa36d1 (2 blocking, both cheap). ...` |
| `R-3b.md` | `1:**Verdict: ACCEPTED at 1ccd70b.** ...` |
| `R-3c.md` | `1:**Verdict: ACCEPTED at af3681a.** I found no blocker.` |
| `VIS.md` | `1:## Visual verdict at 1aa36d1: RETURNED` |
| `VIS-2.md` | `1:Verdict: ACCEPTED. No blocker. ...` |

The lines are read from the working tree of branch `rebuild` (the session started with a clean `git status`); no file was edited. The `RETURNED` lines in `CR-2.md`, `R-3.md` and `VIS.md` are listed as found.

---

## Step 6: Y acceptance history (ruling 227), run 49179349352

Job ids from `gh api repos/alihus294/mithnah/actions/runs/49179349352/attempts/<n>/jobs`.

| Attempt | Job | Job id | Conclusion | Start to completion (API, UTC) | Notes |
|---|---|---|---|---|---|
| 1 | acceptance | 151305656505 | success | 00:24:06Z to 00:48:28Z | URL https://github.com/alihus294/mithnah/actions/runs/49179349352/job/151305656505 |
| 2 | acceptance | 151333147306 | failure | 01:40:24Z to 02:18:39Z | URL https://github.com/alihus294/mithnah/actions/runs/49179349352/job/151333147306 |
| 3 | acceptance | 151358804081 | success | 02:50:33Z to 03:14:50Z | URL https://github.com/alihus294/mithnah/actions/runs/49179349352/job/151358804081 |

Windows job (the rerun history, same API call with `.name=="windows"`):

| Attempt | Job | Job id | Conclusion | Start to completion (API, UTC) |
|---|---|---|---|---|
| 1 | windows | 151288257841 | failure | 23:32:40Z to 00:24:03Z |
| 2 | windows | 151314841384 | success | 00:49:47Z to 01:40:22Z |
| 3 | windows | 151358845178 | success | 00:49:47Z to 01:40:22Z (raw API values, identical to attempt 2) |

Quoted failure lines:
- Attempt 1, windows job 151288257841, `Y-windows-attempt1.log`: `FAIL  contention_minute_rollover_late_ms =  (rollovers seen: 0) (limit 2000)` (00:11:16Z); `RESULT: FAIL  (22 checks, failed: contention_minute_rollover_late_ms)` (00:11:16Z).
- Attempt 2, acceptance job 151333147306, `Y-acceptance-attempt2.log`: `=== usb-full: Full package from a USB-style folder, applied with the real app` (01:58:15Z); `FAIL  USB full package: the update was applied and confirmed by the real app (last-result: '')` (02:13:18Z); `FAIL  USB full package: the installed tree says 0.1.1 (got 0.1.0)` (02:13:18Z); `=== usb-full -> FAIL (903.3 s)` (02:13:18Z).

Attempt 1 acceptance (job 151305656505) log was not fetched; its conclusion is the API value. Attempt 3 acceptance (job 151358804081) log is `Y-acceptance.log` in the scratchpad; its conclusion is the API value.

Cause proof: the Fajr reproduction by P (Fajr 01:57Z for the Qatif seed, window 01:47–02:27Z, decideQuiet said Wait near_prayer) is **not in these logs**; the grep of `Y-acceptance-attempt2.log` for `Wait|near_prayer|quiet|prayer` finds no such line. The cause is taken from the ruling text, not from these logs.

Time note: the prompt states attempt 1 completed "about 00:40Z"; the API value is 00:48:28Z. The API value is recorded here.

---

## Step 7: Ruling 140 list, every hit in every Z job log

Search pattern (case as written): `WAITS?\b`, `not_measured`, `cold_not_achieved`, `Not Run`, `[Ss]kipped`, `\bskip\b`, `not run here`. Each hit: job, log line number, quote. Generated from the 15 Z job logs (`<scratchpad>/final/Z-*.log`). Hit count per job is in the list.


- job `acceptance`, log line 294: `  PASS  install-info.ini firewall=skipped: this install has no firewall rule (got 'skipped')
`
- job `acceptance`, log line 301: `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 326: `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 365: `2 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 390: `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 415: `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 463: `3 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 503: `2 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 515: `  PASS  this run has the installer's own record: firewall=skipped (not ok)
`
- job `acceptance`, log line 544: `2 passed, 0 failed, 0 waiting for commit 3, 0 not run here
`
- job `acceptance`, log line 545: `##[group]Run $waits = 0; $fail = 0; $skip = 0
`
- job `acceptance`, log line 546: `$waits = 0; $fail = 0; $skip = 0
`
- job `acceptance`, log line 549: `  $waits += [int]$j.counts.waits; $fail += [int]$j.counts.fail; $skip += [int]$j.counts.skip
`
- job `acceptance`, log line 551: `"### Acceptance: $fail failed, $waits waiting for commit 3, $skip not run (details: each stage's table above, evidence in the artifact acceptance)" | Out-File -Append -Encoding utf8 $env:GITHUB_STEP_S`
- job `acceptance`, log line 552: `if ($waits -gt 0) { Write-Host "::warning title=acceptance::$waits stage(s) WAIT FOR COMMIT 3 and proved nothing yet" }
`
- job `acceptance`, log line 553: `if ($skip -gt 0) { Write-Host "::warning title=acceptance::$skip stage(s) were NOT RUN on this runner" }
`
- job `acceptance`, log line 554: `if ($env:ACCEPTANCE_REQUIRE_ALL -eq '1' -and ($waits -gt 0 -or $skip -gt 0)) { throw "$waits acceptance stage(s) still wait for commit 3, $skip not run" }
`
- job `content`, log line 366: `# skipped 0`
- job `e2e-app`, log line 452: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `e2e-app`, log line 798: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `e2e-app`, log line 803: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `e2e-mock`, log line 1491: `# skipped 0`
- job `e2e-testhost`, log line 446: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `e2e-testhost`, log line 796: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `e2e-testhost`, log line 801: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `e2e-testhost`, log line 2304: `  52 skipped`
- job `goldens`, log line 1218: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzma.1.gz because associated file /usr/share/man/man1/xz.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1219: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/unlzma.1.gz because associated file /usr/share/man/man1/unxz.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1220: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzcat.1.gz because associated file /usr/share/man/man1/xzcat.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1221: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzmore.1.gz because associated file /usr/share/man/man1/xzmore.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1222: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzless.1.gz because associated file /usr/share/man/man1/xzless.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1223: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzdiff.1.gz because associated file /usr/share/man/man1/xzdiff.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1224: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzcmp.1.gz because associated file /usr/share/man/man1/xzcmp.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1225: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzgrep.1.gz because associated file /usr/share/man/man1/xzgrep.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1226: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzegrep.1.gz because associated file /usr/share/man/man1/xzegrep.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1227: `#6 17.73 update-alternatives: warning: skip creation of /usr/share/man/man1/lzfgrep.1.gz because associated file /usr/share/man/man1/xzfgrep.1.gz (of link group lzma) doesn't exist`
- job `goldens`, log line 1358: `#6 19.86 update-alternatives: warning: skip creation of /usr/share/man/man1/c++.1.gz because associated file /usr/share/man/man1/g++.1.gz (of link group c++) doesn't exist`
- job `goldens`, log line 1839: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `goldens`, log line 1844: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `goldens`, log line 2221: `GOLDENS ok:   test_help_golden: Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 404ms`
- job `goldens`, log line 2222: `GOLDENS ok:   test_library_golden: Totals: 9 passed, 0 failed, 0 skipped, 0 blacklisted, 285ms`
- job `goldens`, log line 2223: `GOLDENS ok:   test_onboarding_golden: Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 223ms`
- job `goldens`, log line 2224: `GOLDENS ok:   test_pairing_golden: Totals: 4 passed, 0 failed, 0 skipped, 0 blacklisted, 202ms`
- job `goldens`, log line 2225: `GOLDENS ok:   test_place_confirm_golden: Totals: 3 passed, 0 failed, 0 skipped, 0 blacklisted, 50ms`
- job `goldens`, log line 2226: `GOLDENS ok:   test_settings_golden: Totals: 6 passed, 0 failed, 0 skipped, 0 blacklisted, 449ms`
- job `goldens`, log line 2227: `GOLDENS ok:   test_slideshow_golden: Totals: 12 passed, 0 failed, 0 skipped, 0 blacklisted, 166ms`
- job `goldens`, log line 2228: `GOLDENS ok:   test_tracker_golden: Totals: 7 passed, 0 failed, 0 skipped, 0 blacklisted, 220ms`
- job `goldens`, log line 2229: `GOLDENS ok:   test_wall_golden: Totals: 20 passed, 0 failed, 0 skipped, 0 blacklisted, 340ms`
- job `linux-asan-Baghdad`, log line 447: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `linux-asan-Baghdad`, log line 795: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `linux-asan-Baghdad`, log line 800: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `linux-asan-NewYork`, log line 447: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `linux-asan-NewYork`, log line 797: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `linux-asan-NewYork`, log line 802: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `linux-asan-UTC`, log line 447: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `linux-asan-UTC`, log line 796: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `linux-asan-UTC`, log line 801: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `linux`, log line 447: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `linux`, log line 1007: `  ok   phase gate.state = not_measured`
- job `linux`, log line 1065: `  ok   unreadable launcher.exe: not_measured, warning`
- job `linux`, log line 1075: `  ok   the alarm, the warm splash gate and the phase gate are all not_measured`
- job `linux`, log line 1080: `  ok   splash alarm and launcher static gate = not_measured`
- job `linux`, log line 1083: `  ok   purgefailed : splash gate cold_not_achieved`
- job `linux`, log line 1084: `  ok   purgefailed : phase gate cold_not_achieved`
- job `linux`, log line 1088: `  ok   noshrink : splash gate cold_not_achieved`
- job `linux`, log line 1089: `  ok   noshrink : phase gate cold_not_achieved`
- job `linux`, log line 1093: `  ok   nullcounters : splash gate cold_not_achieved`
- job `linux`, log line 1094: `  ok   nullcounters : phase gate cold_not_achieved`
- job `linux`, log line 1104: `  ok   cold gate.state = cold_not_achieved`
- job `linux`, log line 1111: `  ok   cold gate.state = cold_not_achieved`
- job `linux`, log line 1118: `  ok   cold gate.state = cold_not_achieved`
- job `linux`, log line 1125: `  ok   cold gate.state = cold_not_achieved`
- job `linux`, log line 1132: `  ok   cold gate.state = cold_not_achieved`
- job `linux`, log line 1149: `  ok   app cold_not_achieved, splash pass (the control is the cold reference)`
- job `linux`, log line 1264: `  ok   a skipped suite fails (ctest would call it a pass)`
- job `linux`, log line 1285: `PASS  the skip is announced`
- job `linux`, log line 1389: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `linux`, log line 1394: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `linux-najaf`, log line 444: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]`
- job `linux-najaf`, log line 792: `-- Check for working C compiler: /usr/bin/cc - skipped`
- job `linux-najaf`, log line 797: `-- Check for working CXX compiler: /usr/bin/c++ - skipped`
- job `windows`, log line 191: `##[end-action id=__jurplel_install-qt-action.__actions_setup-python;outcome=skipped;conclusion=skipped;duration_ms=0]
`
- job `windows`, log line 681: `-- Check for working C compiler: D:/a/mithnah/Qt/Tools/mingw810_32/bin/gcc.exe - skipped
`
- job `windows`, log line 686: `-- Check for working CXX compiler: D:/a/mithnah/Qt/Tools/mingw810_32/bin/g++.exe - skipped
`
- job `windows`, log line 4230: `-- Check for working C compiler: D:/a/mithnah/Qt/Tools/mingw810_32/bin/gcc.exe - skipped
`
- job `windows`, log line 4235: `-- Check for working CXX compiler: D:/a/mithnah/Qt/Tools/mingw810_32/bin/g++.exe - skipped
`
- job `windows`, log line 5959: `PASS  silent install without /FIREWALL and without rules: install-info.ini firewall=skipped (got 'skipped', rules counted 0)
`
- job `windows`, log line 6429: `  ok   phase gate.state = not_measured
`
- job `windows`, log line 6487: `  ok   unreadable launcher.exe: not_measured, warning
`
- job `windows`, log line 6497: `  ok   the alarm, the warm splash gate and the phase gate are all not_measured
`
- job `windows`, log line 6502: `  ok   splash alarm and launcher static gate = not_measured
`
- job `windows`, log line 6505: `  ok   purgefailed : splash gate cold_not_achieved
`
- job `windows`, log line 6506: `  ok   purgefailed : phase gate cold_not_achieved
`
- job `windows`, log line 6510: `  ok   noshrink : splash gate cold_not_achieved
`
- job `windows`, log line 6511: `  ok   noshrink : phase gate cold_not_achieved
`
- job `windows`, log line 6515: `  ok   nullcounters : splash gate cold_not_achieved
`
- job `windows`, log line 6516: `  ok   nullcounters : phase gate cold_not_achieved
`
- job `windows`, log line 6526: `  ok   cold gate.state = cold_not_achieved
`
- job `windows`, log line 6533: `  ok   cold gate.state = cold_not_achieved
`
- job `windows`, log line 6540: `  ok   cold gate.state = cold_not_achieved
`
- job `windows`, log line 6547: `  ok   cold gate.state = cold_not_achieved
`
- job `windows`, log line 6554: `  ok   cold gate.state = cold_not_achieved
`
- job `windows`, log line 6571: `  ok   app cold_not_achieved, splash pass (the control is the cold reference)
`
- job `wine-installer`, log line 2139: `PASS  upgrade: install-info.ini firewall is ok or skipped (silent without /FIREWALL; decided by looking at the rules)`
- job `wine-installer`, log line 2262: `PASS  plain /S over firewall=ok: the value is ok or skipped (got 'ok')`
- job `wine-ten-minutes`, log line 2125: `  SKIP  NOT RUN HERE: not driven here (--skip-phone: under Wine nobody clicks the pairing screen open; the Windows job runs it)`
- job `wine-ten-minutes`, log line 2139: `| Phone: pairing by code, method Auto, five cells, events, city search, one command | **NOT RUN HERE** | not driven here (--skip-phone: under Wine nobody clicks the pairing screen open; the Windows jo`
- job `wine-ten-minutes`, log line 2141: `1 passed, 0 failed, 0 waiting for commit 3, 1 not run here`

---

## S addendum: release SHA S = 479fb40

Release SHA S = `479fb40` (HEAD at the start of this pass). Names commit N = `a960827`. Z = `959b489` (cold pass, sections 2.3 and 3a above).

### S-1. N..S diff stat and the ci.yml hunk (ruling 249)

Command `git diff --stat a960827 479fb40`, exit 0:

```
 .github/workflows/ci.yml                    |   8 ++
 tests/acceptance/lib/phone.py               |  14 +-
 tests/acceptance/test_phone_idle.py         |  75 ++++++++++
 tests/acceptance/test_soak_b_phone.py       | 215 ++++++++++++++++++++++++++++
 tests/soak/{request-z.txt => request-s.txt} |   0
 tests/soak/soak_b.py                        | 119 ++++++++++++++-
 6 files changed, 421 insertions(+), 10 deletions(-)
```

Command `git diff a960827 479fb40 -- .github/workflows/ci.yml`, verbatim (one hunk):

```
@@ -1052,6 +1052,14 @@ jobs:
         run: |
           cmake -S . -B build-th -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR"
           cmake --build build-th --target remote-testhost -j 4
+      - name: An idle phone against the real remote-testhost (a draining phone stays, a silent one is dropped; must run, never skip; ruling 249)
+        timeout-minutes: 5
+        run: |
+          bin="$(find "$PWD/build-th" -name remote-testhost -type f -perm -u+x | head -1)"
+          [ -n "$bin" ] || { echo "::error::remote-testhost was not built"; exit 1; }
+          MITHNAH_TESTHOST="$bin" python3 -m unittest -v tests/acceptance/test_phone_idle.py 2>&1 | tee phone-idle.log
+          [ "${PIPESTATUS[0]}" = 0 ] || exit 1
+          if grep -q "skipped" phone-idle.log; then echo "::error::the idle-phone test skipped"; exit 1; fi
       - uses: actions/setup-node@49933ea5288caeca8642d1e84afbd3f7d6820020  # v4
         with:
           node-version: '20'
```

The added step sits in the job that builds `remote-testhost`; in the S run that job's log is `e2e-testhost` (section S-5).

### S-1b. Cold pass on S (ruling 214(a) on S)

Windows job 151869679017 (S, run 49350366376), noisy runner (`control cold median 1663 ms`):
- `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -477 ms over 10 pairs` (18:27:10Z)
- `COLD APP GATE: PASS - uncapped cold first paint median = 6852 ms (limit 10000 ms)` (18:27:09Z)
- `WARM APP GATE: PASS - warm first paint median = 242 ms (limit 1000 ms)` (18:27:09Z)
- `WARM SPLASH GATE: PASS - slowest warm launcher splash 49 ms (limit 100 ms)` (18:27:10Z)
- `LAUNCHER STATIC GATE: PASS - size within baseline + 25%, load-time imports only` (18:27:09Z)

### S-2. Old soak B numbers

The earlier soak B line (section 2.9, run 49179349406, `running, filled later`) is struck and marked superseded above. That row never carried numbers. It is kept visible for the record.

### S-3. Supplementary evidence: soak B attempt 2 (run 49243716228, c5801fd), supplementary per ruling 247

Coordinator's wording, as required: "real wall under launcher 5 h with a paired phone but no phone traffic after minute 2".

From `soak-b/soak-b.json` in the run's artifact (`gh run download 49243716228 -R alihus294/mithnah`, read with `python3 -I`):
- Job `soak-b` 151588462378, conclusion `failure`; run head `c5801fd58b2793beaefba38bc26be12fbc5516f4`; URL https://github.com/alihus294/mithnah/actions/runs/49243716228/job/151588462378
- `hours` 5.0, `samples` 301, `app_starts` 1, `ws_mb_growth` 1.49, `gdi_growth` 0.0, `user_growth` 0.5.
- `phone` `failed`; `phone_cycles` `None`; `phone_commands` 16; `resumes` `None`.
- `problems`: `a phone cycle broke at minute 2: [WinError 10053] An established connection was aborted by the software in your host machine`.
- Checks: `False` "the launcher and the app ran for the whole time" (carries the WinError text); `True` "0 kills and 0 restarts in launcher.log (starts: 1)"; `True` "ws_mb grew by 1.49MB after the first 30 minutes"; `True` "gdi grew by 0.0 after the first 30 minutes"; `True` "user grew by 0.5 after the first 30 minutes".

The numbers 0 kills, 0 restarts, ws +1.49 MB, gdi +0, user +0.5, 301 samples match the json. The phone part is recorded as the json states it: the phone cycle broke at minute 2, with 16 commands sent.

### S-4. Soak B row of record, release S, run 49366003357

Run 49366003357: conclusion `success`, head `479fb403a80917631bc6a051863fc3b8b457a51f`, name `soak`, URL https://github.com/alihus294/mithnah/actions/runs/49366003357.
- Job `soak-b` 151925864623, success, URL https://github.com/alihus294/mithnah/actions/runs/49366003357/job/151925864623
- Job `request` 151925759025, success. Job `soak-a` 151925868822, `skipped` (soak A is not part of this row).

From `soak-b/soak-b.json` in the artifact (downloaded into `<scratchpad>/soakB-S`, read with `python3 -I`):
- Result: `problems` is `[]`, `notes` is `[]`, and every entry of `checks` has `ok: true`. Verdict PASS.
- `samples` 301; `hours` 5.0; `app_starts` 1; `launcher_alive_at_end` true; `phone` `running`.
- `ws_mb_growth` 0.47; `gdi_growth` 0.0; `user_growth` 0.5.
- `phone_cycles` 299; `phone_commands` 4784; `phone_errors` `[]`; `resumes` `[]`.
- Checks, verbatim: "0 kills and 0 restarts in launcher.log (starts: 1)"; "phone_commands rose by 16 in every cycle: 299 cycle(s) done, 4784 command(s) sent (4784 expected)"; "the cycles ran through the whole run: the longest hole between two cycle starts, or between the last one and the end, was 60 s (limit 180 s)"; "no scripted phone command went unanswered except the 0 lost in 0 resume(s) (0 error(s): none)"; "the connection was resumed 0 time(s) (limit 3)".

### S-5. S ci run 49350366376, all jobs

Run 49350366376: conclusion `success`, head `479fb40`, URL https://github.com/alihus294/mithnah/actions/runs/49350366376. Jobs, all `success`: linux-najaf 151869678568; linux-asan (America/New_York) 151869678863; goldens 151869678942; windows 151869679017; linux-asan (Asia/Baghdad) 151869679027; e2e-testhost 151869679064; linux-asan (UTC) 151869679137; e2e-app 151869679165; linux 151869679183; e2e-mock 151869679564; content 151869687364; pack-windows 151870662960; wine-ten-minutes 151905633745; acceptance 151905633820; wine-installer 151905633924.

Idle-phone tests, from the `e2e-testhost` job log (job 151869679064):
- `MITHNAH_TESTHOST="$bin" python3 -m unittest -v tests/acceptance/test_phone_idle.py 2>&1 | tee phone-idle.log` (17:40:57Z)
- `test_a_phone_that_reads_while_idle_stays_connected (tests.acceptance.test_phone_idle.IdlePhone) ... ok` (17:41:02Z)
- `test_a_phone_that_sleeps_while_idle_is_dropped_and_a_resume_brings_it_back (tests.acceptance.test_phone_idle.IdlePhone) ... ok` (17:41:06Z)
- `Ran 2 tests in 8.685s` (17:41:06Z)
- `OK` (17:41:06Z)
- No `skipped` on those lines. The step's own guard did not fire, since the step passed.

### S-6. Rulings 87 and 140, S acceptance job 151905633820 (run 49350366376)

Ruling 87, ten-minute stage (from the acceptance job log):
- `=== ten-minutes: Installer + launcher + real app, 10 minutes, 0 kills, 0 restarts, splash hidden, healthy` (18:28:10Z)
- `PASS  0 kills and 0 restarts in launcher.log over 10 minutes` (18:38:10Z)
- `PASS  the splash was hidden by the healthy signal: gone 0.8 s after the app started (the 15 s fallback comes later)` (18:38:10Z)
- `=== ten-minutes -> PASS (600.2 s)` (18:38:10Z)
- First heartbeat: not found (case-insensitive `heartbeat` returns 0 lines).

Ruling 140:
- `ACCEPTANCE_REQUIRE_ALL: 1` in the acceptance env (first at 18:27:39Z; repeated in each stage env block).
- Hits of `WAITS?|not_measured|cold_not_achieved|Not Run|skipped|skip|not run here`, verbatim:
  - `OK (skipped=2)` (18:27:59Z, an earlier unittest step in the acceptance job)
  - `PASS  install-info.ini firewall=skipped: this install has no firewall rule (got 'skipped')` (18:28:05Z)
  - `PASS  this run has the installer's own record: firewall=skipped (not ok)` (18:51:48Z)
  - `"### Acceptance: $fail failed, $waits waiting for commit 3, $skip not run ..."` (the summary template, 18:53:55Z)
  - Stage totals: `1 passed, 0 failed, 0 waiting for commit 3, 0 not run here` (18:28:05Z) and the same form at each stage; the last is `2 passed, 0 failed, 0 waiting for commit 3, 0 not run here` (18:53:55Z).
- Searched: all 15 S job logs (acceptance, asan ×3, content, e2e-app, e2e-mock, e2e-testhost, goldens, linux, najaf, pack-windows, windows, wine-ten-minutes, wine-installer).
- `ACCEPTANCE_REQUIRE_ALL: 1` is in every acceptance env block (17 lines in the acceptance log).
- Every stage total in the acceptance log reads `0 waiting for commit 3, 0 not run here` (8 of 8). The wine job reads `0 waiting for commit 3, 1 not run here`, the Wine phone stage (see 2.7).
- No ctest skip or Not Run: windows 133/133; linux 132 in each of the three time zones; asan 132 (UTC), 130 (Baghdad), 130 (New York); najaf 129; goldens 9/9.
- Remaining skip-type hits: the e2e-testhost `52 skipped` (see 2.8); the Wine phone `NOT RUN HERE` (see 2.7); `OK (skipped=2)` in acceptance (18:27:59Z) and in linux (17:40:36Z). Attributed to the two `test_phone_idle` tests, skipped without `MITHNAH_TESTHOST` (`tests/acceptance/test_phone_idle.py:21-22`); the log lines carry no test names, so this attribution is the coordinator's. Both ran OK in e2e-testhost.
- `not_measured` and `cold_not_achieved` hits in the S linux and windows logs are the coldstart self-test lines (`ok` lines), not gate results.

### S-7. Names evidence (ruling 244)

Names evidence (ruling 244), as reported by the coordinator, who checked it on 479fb40 (not re-run in this pass):
- The place list is generated, not a unit test. Re-running the generator into a scratch copy reproduces the committed profile byte for byte: `python3 -I tools/content/build-region-places.py --profile <copy of content/profiles/ahsa.json> --box 24.9 25.8 49.3 50.0 --names tools/content/region-places-names.json`. It printed "37 own places (0 proposed names, 4 marked distinct), 10 kept after them", and `cmp` against content/profiles/ahsa.json found them IDENTICAL.
- The names file has _confirmed 17, _omit 3 and _alt 5 entries. The old spellings stay searchable as alternative spellings: 37 own places carry "alt".
- The release gate is `python3 -I tools/ci/check_region_profile.py proposed ahsa`, which printed "PASS  no place of profile ahsa is marked proposed" with rc 0. release.yml:62 runs this gate.
- No golden image changed: the onboarding golden shows only the first 10 tiles.

### S-8. test_remote_flood failures in this phase (ruling 250)

test_remote_flood failed three times after the event-loop fix 0769883, all on Linux, with one signature: the two non-reading clients did not get in (`pings: 0`, "did not get in"), while the honest phone was answered (`phone answers` 288–290), the longest stall was ≤ 61 ms and the sanitizer printed nothing. Runs and jobs: linux 49118078366/151092858147 (ccd4d15); linux-najaf 49168510916 attempt 1/151253690514 (d26c7a4); linux-asan (UTC) 49332704891/151805944069 (7bc1cf4). The Windows failures in this phase were the event-loop defect before 0769883 and 'the page is not served' at 56c917b, fixed by 51313c7. Neither has this signature. FINAL accepts 'test cliff under load' as consistent with these logs, not proven, and puts hardening of the test on the first-update list (ruling 251).

Note on the earlier scan: it missed attempt-1 and cancelled runs (the scan read only the latest attempt of each job and did not list cancelled runs). Checked in this pass: `fin2/flood2/j151092858147.log` (ccd4d15: `phone answers 290`, `pings: 0`, `longestStallMs 31`, `flood: 2 runs, 1 failed, ... 0 sanitizer lines`); `fin2/flood2/j151253690514.log` (najaf attempt 1: `phone answers 289`, `pings: 0`, `longestStallMs 61`, same flood summary); `flood/asan.log` (asan UTC run 13: `phone answers 288`, `pings: 0`, `longestStallMs 19`, `flood: 20 runs, 1 failed, ... 0 sanitizer lines`).

e2e-testhost reconnect.spec.mjs:4, R attempt 1: a lost close frame (server reset after the close), same symptom; the mechanism was proven on one captured case in the diagnostic (run 49490450578, index 13); product fix in 1.0.2. Update: 1.0.2 does it (the server completes the close handshake, Lane R; `remote/protocol/README.md` section 7.3, rulings 301, 305, 412, 452).

### Z..N diff stat (ruling 251 item 8)

Command `git diff --stat 959b489 a960827`, exit 0:

```
 content/profiles/ahsa.json                  |  39 ++-
 docs/FOR-MOSQUE-OPERATORS.md                |   3 +
 docs/rebuild/OWNER-HANDOVER.md              |  11 +
 docs/rebuild/PHASE7-RULINGS-2.md            |  68 +++++
 docs/rebuild/RESIDUAL-RISKS.md              |   9 +
 docs/rebuild/phase7/FINAL-TABLE.md          | 404 ++++++++++++++++++++++++++++
 tests/soak/{request-y.txt => request-z.txt} |   2 +-
 tests/soak/soak_b.py                        |  10 +-
 tools/ci/contention_plan.ps1                |  20 ++
 tools/ci/footprint.ps1                      |   5 +-
 tools/ci/test/contention_plan.tests.ps1     |  21 ++
 tools/content/build-region-places.py        |   7 +-
 tools/content/region-places-names.json      |  50 +++-
 13 files changed, 614 insertions(+), 35 deletions(-)
```

The only path outside `docs/`, `tests/` and `tools/` is `content/profiles/ahsa.json` (`git diff --name-only 959b489 a960827 | grep -v "^docs/\|^tests/\|^tools/"` prints that one line).

## R = be723fe (release 1.0.0), ci run 49478375145 (rulings 289-315)

- CI run 49478375145: all jobs green, except e2e-testhost attempt 1 (job 152315466264), FAIL: `[chromium-mobile] tests/e2e/specs/reconnect.spec.mjs:4 "revoked on the wall"`. `#pair-status` showed «انتهت صلاحية الربط. اربط الهاتف من جديد.» instead of «أُلغي ربط هذا الهاتف»; `1 failed, 52 skipped, 73 passed`.
- e2e-testhost attempt 2 (job 152353056374): PASS. acceptance: PASS. wine-ten-minutes: PASS.
- Diagnostic: run 49490450578 at c9d6fca (workflow `diag-revoke.yml`, rulings 297/307-310). 500 instrumented chromium-mobile runs against the real remote-testhost (`--fast`): 499 passed, 1 failed (index 13).
- Proven cause (critical-reviewer, verdict B PROVEN, ruling 311): the server sent `session.closing{revoked}` and the close frame `88 02 11 33` (code 4403) on an authenticated, open socket (the server's view: connected, 1 connection). 56 µs later it reset the TCP connection (`[R.]`) instead of sending FIN, because Qt 5.15.2 `QWebSocket::close()` closes the socket at once (`qwebsocket_p.cpp:368`) while a 97-byte client frame (a debounced `library.browse`) that arrived 1.35 ms earlier was still unread, so Linux sent RST. The page saw close code 1006, `wasClean=false`, resumed, and got `auth_failed`, so it showed "expired". The other 498 captured closes ended with FIN (the capture ended before the last passing run's close, so 499 runs have a captured close). No unrequested close; not the linger abort.
- Verdict: R = be723fe counts (rulings 299, 303, 312). Fix: 1.0.2 item five (rulings 301, 305, 314).

## R2 = 4312785 (release 1.0.0 after the keyed-build test fix, rulings 316-330)

- Release run 49562409310 for tag v1.0.0 at be723fe FAILED: ctest #112 test_update_package. `productionKeysEmptyByDefault` asserted an empty trusted-key list, but the release build compiles in the owner's public keys. The product was right (ruling 14); the test was wrong for a keyed build. No draft release and no assets were created.
- Fix: tests/CI only (rulings 317, 318, 323, 327):
  - the test branches at compile time; a keyed build must trust exactly slots A then B and refuse a test-key package with kBadSignature;
  - a new ci job `keyed-release-config` builds the release configuration with a fresh throwaway key pair and the feed on `feed.invalid`;
  - release.yml checks the keyed marker and requires the generated key header to equal the repository variables.
- ci run 49570224242 at cbdcd02: all green. The keyed job printed `MITHNAH-KEYED-BRANCH: keyed`.
- ci run 49587536374 at 4312785 (R2): all green, including acceptance, wine-ten-minutes, wine-installer, e2e-testhost and keyed-release-config.
- be723fe..R2 diff stat: 16 files, +963 / -102. All are in docs/, tests/, tools/ci and .github; no shipped file changed:
  - .github/workflows: ci.yml, diag-revoke.yml, rehearsal.yml, release.yml;
  - docs/rebuild: PHASE7-RULINGS-2.md, RESIDUAL-RISKS.md, phase7/FINAL-TABLE.md;
  - tests: diag/request-revoke.txt, e2e/diag/*, unit/update/CMakeLists.txt, unit/update/test_update_package.cpp;
  - tools/ci: rehearsal.py, test/test_check_release_feed.py, test/test_rehearsal.py.
- Tag v1.0.0 moved from be723fe to 4312785 with the owner's yes (ruling 321).
- 1.0.2 plan 3, the weak-PC cap measured (ci run 50292183779 on f814995, acceptance `city-weak`; rulings 498-511): the cap is a Job Object with a hard CPU cap, so the
  whole process stops when its budget for the interval is spent.
  - E2, a process of ours burning 109 ms of CPU inside the same job while the wall idled: the wall went silent twice, for 490 ms and 469 ms.
  - Cold city search, capped: the probe's longest silence 798 ms (search 2004 ms, one Busy with retryAfterSec 2). The same search with the cap removed (one core and 512 MB kept):
    every probe answered within 0-1 ms, longest gap 1 ms. The normal pass under the cap: 4 ms and 3 ms.
  - Rule: under this cap no latency under about 1 s can be measured, by any step.
  - Inference, not measured on 1.0.0: the 1078 ms of 1.0.0 was measured under the same cap, so part or most of it may have been the cap's standstill; the cap acts like a CPU
    about 10x slower, so a real weak PC may show a similar time. What a real weak PC shows is unknown from CI.

## 1.0.2 gate: SHA of record

SHA of record: `4a4cff93fcad9bec6468c1acd9a4fc5d30553bb0`, the commit the tag `v1.0.2` points at. It is bd8f063 plus 8ed9984 (version line), 34b9fbc (this section), 79df845 (the strings of ruling 520) and 4a4cff9 (docs only: the G14/G20 note, rulings 512-526; ruling 526). `git diff --name-only 79df845 v1.0.2` prints three files: `docs/rebuild/GLOSSARY.md`, `docs/rebuild/PHASE8-RULINGS.md`, `docs/rebuild/phase7/FINAL-TABLE.md`. No compiled file changed after 79df845 (ruling 526).

Every number below is quoted from the job logs of the ci runs named (`gh api .../actions/jobs/<job>/logs`, timestamp prefix stripped), not from memory. Where a start gate failed and the windows job was rerun, both attempts are listed as they happened (rulings 467, 514); no gate was loosened and no limit changed.

### Start gates that failed on a first or second attempt (rulings 467, 514)

Gate lines are the `windows` job's `coldstart.ps1 -Gate` output. "Control" is the run's own splash control program; "NOISY" and "quiet" are the gate's own words for the phase control's cold median (noisy above 1000 ms).

**1. COH-M2/COH-D1, branch l102-gate, b368fb8, ci run 50185215031 (ruling 467).** Every other job was green in both attempts (acceptance, wine-installer, wine-ten-minutes, linux, goldens, e2e).
- Attempt 1, windows job 154768139757, FAILED:
  - `COLD APP GATE: FAIL - uncapped cold first paint median = 11981 ms (limit 10000 ms)`, cold max 23540 ms reported, purge proven on noexcl-uncapped and excl-uncapped;
  - `WARM APP GATE: PASS` 416 ms; `WARM SPLASH GATE: PASS` 42 ms; `PHASE GATE: PASS` -473 ms (runner NOISY, control cold median 1752 ms); `LAUNCHER STATIC GATE: PASS`;
  - the splash control's cold median 3470 ms, max 12225 ms.
- Attempt 2 (rerun), windows job 154937645353, FAILED on a different gate:
  - `WARM SPLASH GATE: FAIL - slowest warm launcher splash 226 ms, limit 100 ms (runs: 29, 169, 226)`;
  - `COLD APP GATE: PASS` 6963 ms (cold max 10435 ms); `WARM APP GATE: PASS` 345 ms; `LAUNCHER STATIC GATE: PASS`;
  - `SPLASH ALARM: COLD NOT ACHIEVED` and `PHASE GATE: COLD NOT ACHIEVED`: the purge was not proven (`control ctl-cold5: standby did not shrink (123.7 -> 181.2 MB)`), so neither is a pass or a fail;
  - runner NOISY, control cold median 2364 ms, the control itself at 8476 ms in pair 10.
- Accepted by ruling 467, option (b), on the proof that no compiled code changed between 47d329b and b368fb8: `git diff --stat 47d329b..b368fb8 -- app core launcher remote packaging content ':(glob)**/CMakeLists.txt'` prints nothing (re-run for this table; the whole diff is 12 files under docs, .github/workflows, tools/ci and tools/update). No third attempt was made.
- The start-gate check of record is therefore the merged runs in items 3 and 5, not this branch run.

**2. Lane L, branch l102-launcher, 39346a9, ci run 50183592667 (ruling 467).** The `windows` job's PHASE gate:
- Attempt 1, windows job 154762682374, FAILED: `PHASE GATE: FAIL - the cold median of (launcher - control) from wWinMain entry to the first paint is 112 ms over 10 pairs, above 100 ms`; per-phase split launcher entry to window 124 ms, window to paint 452 ms, control 125 / 391 ms. The run's own control was quiet by the gate's rule (phase control cold median 502 ms). The same attempt: `COLD APP GATE: PASS` 2639 ms, `WARM APP GATE: PASS` 280 ms, `WARM SPLASH GATE: PASS` 38 ms, `LAUNCHER STATIC GATE: PASS`.
- Attempt 2 (rerun), windows job 154937633265, PASSED: `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -216 ms over 10 pairs` (runner NOISY, control cold median 1503 ms); `COLD APP GATE: PASS` 6009 ms, `WARM APP GATE: PASS` 212 ms, `WARM SPLASH GATE: PASS` 33 ms, `LAUNCHER STATIC GATE: PASS`. All other jobs of the run passed, acceptance included.
- Ruling 467 accepted attempt 2 with the purge proven and recorded attempt 1's 112 ms as runner noise (given before ruling 514). Corrected by ruling 575: attempt 1 was on a quiet runner and attempt 2 on a noisy one, so attempt 1 is closed as "undecided, leaning sampling variance"; the acceptance stands on five later quiet runs of `rebuild` with unchanged launcher source (-112 to -51 ms; two quiet branch runs gave -17 and -20 ms).

**3. Merged `rebuild` after the lanes, 07caba6, ci run 50248112502 (ruling 467's record).** Windows job 154976580449 passed every start gate on its first attempt:
- `COLD APP GATE: PASS` 2612 ms; `WARM APP GATE: PASS` 277 ms; `SPLASH ALARM: PASS` 27 ms; `WARM SPLASH GATE: PASS` 47 ms; `PHASE GATE: PASS` -51 ms (runner quiet, control cold median 532 ms); `LAUNCHER STATIC GATE: PASS`.
- The run's own conclusion was `failure`, from the `goldens` job (154976580214), not from a start gate: `test_usb_prompt_golden` failed in four cases (for example `usb-prompt-1280x720: 238976 pixels differ (allowed 921)`). The goldens were regenerated by 0dc9d86 (update_goldens run 50261912396 on 5fd8bf2), and ci run 50266057488 on 0dc9d86 is green.

**4. Plan 3, branch l102-city, final branch run 50323216633 on 8730b01.**
- Attempt 1, windows job 155231490308, FAILED two gates:
  - `COLD APP GATE: FAIL - uncapped cold first paint median = 11522 ms (limit 10000 ms)`, cold max 19246 ms reported;
  - `WARM SPLASH GATE: FAIL - slowest warm launcher splash 112 ms, limit 100 ms (runs: 112, 28, 25)`;
  - `WARM APP GATE: PASS` 386 ms; `PHASE GATE: PASS` -42 ms (runner NOISY, control cold median 1560 ms, control max 4207 ms); `SPLASH ALARM: PASS` 15 ms; `LAUNCHER STATIC GATE: PASS`.
  - The spread 112/28/25 and a cold start several times the control's are the runner's signature, so ruling 514 allowed one rerun without a call.
- Attempt 2 (rerun), windows job 155290649848, PASSED: `COLD APP GATE: PASS` 2917 ms; `WARM APP GATE: PASS` 303 ms; `WARM SPLASH GATE: PASS - slowest warm launcher splash 41 ms (limit 100 ms)`; `PHASE GATE: PASS` -20 ms (runner quiet, control cold median 641 ms); `LAUNCHER STATIC GATE: PASS`.
- Every other job of both attempts passed (attempt 1 acceptance 155272316281, attempt 2 acceptance 155326195395). The two attempts are the same run on the same SHA.

**Omitted at the 1.0.2 gate (ruling 575, found by the start-gate plan).** `rebuild` at 4bc44e6, push run 50265938221, windows job 155035852187, FAILED: `WARM SPLASH GATE: FAIL - slowest warm launcher splash 189 ms, limit 100 ms (runs: 189, 56, 26)`, on a noisy runner (control cold median 2009 ms); `COLD APP GATE: PASS` 8029 ms; `SPLASH ALARM: PASS` -837 ms; `PHASE GATE: PASS` -933 ms. The release does not depend on it.

**The tagged SHAs were measured (ruling 578).** `coldstart.ps1 -Gate` exits 0 on `inconclusive` and on `cold_not_achieved`, so a green run alone does not prove a measurement. All three tagged SHAs were measured on quiet runners with every start gate passing: v1.0.0 (4312785, control cold median 480 ms), v1.0.1 (b31998e, 532 ms), v1.0.2 (4a4cff9, 611 ms). Phase A of the start-gate plan (1.0.3) makes the release check read it. None of the three went through either hole that the review of the new start-gate script found (rulings 647, 648, 650, 656: a warm app run without a first paint dropped in silence; a cold app leg over its limit set aside because its purge was unproven): in the logs of windows jobs 152695515848 (v1.0.0), 154678186164 (v1.0.1) and 155836903445 (v1.0.2) both uncapped legs have three warm readings and a proven purge.

### Plan 3 numbers: the city list read off the UI thread (rulings 504-512)

The E2 numbers (the cap's standstill) and the rule of ruling 507 are in the plan-3 list under R2 above; they are not repeated here.

**Box run: ci run 50308333522 on 9197262 (branch l102-city), acceptance job 155212207094, `city-weak` PASS (26.1 s):**
- normal pass (pairing, then the search a second later): `the first city search ... took at most 3000 ms (4 ms)`, `0 busy answer(s)`, the second search at once;
- cold pass, capped (Job Object CPU cap): `the wall's log says the city list read took 541 ms wall clock, 140 ms CPU`; `the longest silence of the wall's UI thread was about 477 ms (11 answered probes in a 2005 ms window; limit 250 ms)`, recorded as a note (the cap's standstill, not a gate, ruling 505); `cold pass: 1 Busy answer(s), retryAfterSec [2], city search 2005 ms`;
- uncapped cold pass (one core, 512 MB kept): `city list read took 146 ms wall clock, 140 ms CPU`; `2 probe(s) sent inside the read of 146 ms, 34 answers in 2006 ms`; `every probe sent inside the read (2, the slowest answered in 1.1 ms) was answered within 20 ms`; `the longest silence of the wall's UI thread was about 1 ms in a 2006 ms window (limit 250 ms)`.
- That run's overall conclusion was `failure`: job linux-asan (UTC), 155179825088, failed `test_int_remote` `noMessageReachesThePinAnUpdateAResetOrTheExit` (a `logs/` file the data-folder check did not expect). Test fixes followed (commits 73d105a and 8730b01); the acceptance job above passed.

**Merged `rebuild`: ci run 50355456323 on bd8f063, all 16 jobs green on attempt 1.**
- windows job 155343525336 (start gates, first attempt):
  - `COLD APP GATE: PASS - uncapped cold first paint median = 4726 ms (limit 10000 ms)`
  - `WARM APP GATE: PASS - warm first paint median = 199 ms (limit 1000 ms)`
  - `WARM SPLASH GATE: PASS - slowest warm launcher splash 52 ms (limit 100 ms)`
  - `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -555 ms over 10 pairs` (runner NOISY, control cold median 2227 ms; limit 100 ms, slowest pair 1435 ms; warm launcher slowest run 15 ms)
  - `LAUNCHER STATIC GATE: PASS - size within baseline + 25%, load-time imports only`
  - `SPLASH ALARM: PASS` -635 ms.
- acceptance job 155374949304, `city-weak` PASS (25.9 s):
  - normal pass: `took at most 3000 ms (3 ms)`, `0 busy answer(s)`;
  - cold pass, capped: `city list read took 616 ms wall clock, 109 ms CPU`; `the longest silence of the wall's UI thread was about 450 ms (14 answered probes in a 2004 ms window; limit 250 ms)` (note, not a gate); `1 Busy answer(s), retryAfterSec [2], city search 2004 ms`;
  - uncapped cold pass: `city list read took 116 ms wall clock, 109 ms CPU`; `1 probe(s) sent inside the read of 116 ms, 34 answers in 2004 ms`; `the slowest answered in 0.9 ms`; `the longest silence of the wall's UI thread was about 5 ms in a 2004 ms window (limit 250 ms)`.

### Finding for the 1.0.3 list (ruling 514)

Three lanes failed a start gate on a first attempt in one day (items 1, 2 and 4; item 2 on a quiet control, items 1 and 4 on a noisy one). Items 2 and 4 passed on the rerun; item 1 failed a different gate on its rerun and was accepted by ruling 467 on the proof that no compiled code changed, not by a passing rerun. The failing gates differed each time (cold app, warm splash, phase, cold app with warm splash). This is a finding about the measurement, not about the product. Candidates (not decided here): more runs with a median, or a warm-up before the timed runs. The plan goes to the director; nothing is changed inside the 1.0.2 gate.

### Pre-tag greps (ruling 513)

Run first at 8ed9984, then re-run on the SHA of record `4a4cff9` from a `git archive` export of exactly that commit (not from the working tree).

- (a) the version line: `grep -n VERSION CMakeLists.txt` on 4a4cff9 prints `3:project(Mithnah VERSION 1.0.2 LANGUAGES C CXX)` (the first line is `cmake_minimum_required(VERSION 3.16)`). Holds.
- (b) ruling 460's strings. At 8ed9984 NOT satisfied: `app/settings/strings_ar.cpp:215` (TimeWarnZone) and `:224` (TimeStillZone) said «منطقة الوقت», which the glossary's row G14 retires in favour of «المنطقة الزمنية»; `python3 tools/ci/glossary_lint.py` flagged `:215` and `:224` (G14), and `:223` (TimeStillOld: G09 «البرنامج», and R-TAN, a tanwin on «صحيحًا»). It blocked the tag under ruling 513. Satisfied at 79df845 (rulings 519-521). **Re-run on 4a4cff9:** `grep -rn 'منطقة الوقت' app core remote launcher packaging docs/FOR-MOSQUE-OPERATORS.md docs/card` prints nothing; `strings_ar.cpp:215` reads «المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد، وقد يظهر الوقت بفارق ساعات» and `:224` «المنطقة الزمنية في ويندوز ما زالت تختلف عن منطقة المسجد»; `python3 tools/ci/glossary_lint.py | tail -1` prints `glossary-lint: 291 hits in 67 of 78 rules, 25 exempt, 42 files with Arabic text (report-only)` (296 before; the five hits removed are G14 twice, G09 and R-TAN in the three strings, and the guide's quote at OPS:354). «منطقة المسجد» in these two lines is the short second mention allowed by the rule written into G14 (rulings 523-524).
- (c) `docs/card/card-ar.html` is in `DOCS` of `tools/ci/glossary_lint.py` (line 32 on 4a4cff9: `DOCS = ("docs/FOR-MOSQUE-OPERATORS.md", "docs/CARD-AR.md", "docs/card/card-ar.html")`). The lint reports three lines in the card (40, 42, 49), each a quotation of a shipped on-screen string that changes in 1.0.4 (ruling 461). The release attached `Mithnah-1.0.2-card-ar.html`, 5054 bytes, sha256 d66a4402eeabe4cf4f6424bdeed63780caaddb1b4fd8265962cb616eb8b8191c.
- (d) the "done" claims: every commit named in a "fixed in 1.0.2" row of `UX-AUDIT-TABLE.md` (983b388, 1000234, 423c2b6, e9f0911, 4f7eab1, and for UX-D3 3adcd3d, 9be8523, 2b7d261, and for UX-D4's false "confirmed" 79c8884) is an ancestor of 4a4cff9 (`git merge-base --is-ancestor <sha> 4a4cff9` succeeds for each). The 1.0.3 items (launcher rules, splash pictures UX-B7/D25, the event table, the r103 link cycle) are not described as done in the four documents. The post-release docs commit (rulings 527-530) states which rows shipped and which did not.
- (e) the path check of ruling 269: a count of the added lines of `git diff 0dc9d86..4a4cff9` that hold a home-directory path, a scratch-directory path or a personal mail address prints `0`. (The command is not written out here, because its own pattern would match the line that quotes it.)
- (f) ruling 526: `git diff --stat 79df845..v1.0.2` shows 3 files changed, 52 insertions, 12 deletions, all under `docs/`.

### Item 5. The SHA of record: ci run 50505131447 on 4a4cff9 (ruling 513, 515)

All 16 jobs green on attempt 1 (no rerun; the start gates passed the first time): e2e-app, keyed-release-config, content, e2e-testhost, goldens, e2e-mock, linux-asan (Asia/Baghdad), linux-asan (America/New_York), linux-asan (UTC), windows (job 155836903445), linux-najaf, linux, pack-windows, wine-ten-minutes (155854634617), acceptance (155854634648), wine-installer (155854634667).

- Start gates, `windows` job 155836903445, first attempt:
  - `COLD APP GATE: PASS - uncapped cold first paint median = 2652 ms (limit 10000 ms)`
  - `WARM APP GATE: PASS - warm first paint median = 283 ms (limit 1000 ms)`
  - `WARM SPLASH GATE: PASS - slowest warm launcher splash 37 ms (limit 100 ms)`
  - `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -58 ms over 10 pairs` (runner quiet: control cold median 611 ms; slowest pair 97 ms, limit 100 ms; warm launcher slowest run 24 ms)
  - `SPLASH ALARM: PASS - median difference launcher - control = -82 ms over 10 pairs` (slowest pair 164 ms)
  - `LAUNCHER STATIC GATE: PASS - size within baseline + 25%, load-time imports only` (launcher.exe 530944 bytes, baseline 460800, cap 576000).
- Acceptance job 155854634648, the acceptance run of record: 13 stages, each `PASS`: install (5.2 s), mup-check (3.6 s), phone (600.3 s), ten-minutes (600.3 s), city-weak (25.2 s), kill-hang (39.3 s), mid-apply (259.9 s), unarmed (6.8 s), bad-version (108.6 s), usb-full (187.2 s), feed-delta (185.1 s), no-firewall (31.5 s), screens (94.2 s). Every stage line of the log reads `0 failed, 0 waiting for commit 3, 0 not run here`, and the run had `ACCEPTANCE_REQUIRE_ALL: 1`, so the final step (which throws on any waiting or not-run stage) did not throw: acceptance of record is 0 failed / 0 waiting / 0 not run. (The totals line itself goes to the step summary, which the job log does not hold.)
- `city-weak` on the SHA of record (plan 3, rulings 504-512): normal pass `took at most 3000 ms (3 ms)`, `0 busy answer(s)`; capped cold pass `city list read took 587 ms wall clock, 93 ms CPU`, `the longest silence of the wall's UI thread was about 476 ms (11 answered probes in a 2004 ms window; limit 250 ms)` (recorded as the cap's standstill, not a gate, ruling 505), `1 Busy answer(s), retryAfterSec [2], city search 2004 ms`; uncapped cold pass `city list read took 114 ms wall clock, 109 ms CPU` and `the longest silence of the wall's UI thread was about 4 ms in a 2004 ms window (limit 250 ms)` (PASS, the UI-thread gate).

### Soak B on the SHA of record: run 50513636323, job 155863265875 (ruling 515.2)

Started 2026-12-19 16:52:35 UTC, finished 21:53:50 UTC; installer of ci run 50505131447 (commit 4a4cff9); `SOAK_HOURS: 5`; job `soak-a` skipped, as intended. Run conclusion `success`, attempt 1. All lines `PASS`:
- the launcher and the app ran for the whole time; 0 kills and 0 restarts in launcher.log (starts: 1);
- ws_mb grew by 0.41 MB after the first 30 minutes (baseline median 20.41, last 10 samples median 20.82; limit 5.0); gdi grew by 0.0 (limit 5); user grew by 0.5 (limit 5);
- phone_commands rose by 16 in every cycle: 299 cycles done, 4784 commands sent (4784 expected); the longest hole between cycle starts 60 s (limit 180 s);
- no scripted phone command went unanswered (0 lost in 0 resumes, 0 errors); the connection was resumed 0 times (limit 3).

### Signing and publication (ruling 515.3)

- Release run 50544586306: event `push` of the tag `v1.0.2` on 4a4cff9, one job `release` (155959796354), conclusion `success`, attempt 1. From its log: `KEY_MODE: two` (both production keys compiled in), the feed URL variable set, "update public key(s) are not known test keys (7 known test keys checked)"; ctest `100% tests passed, 0 tests failed out of 138`; `test_update_package reported 'MITHNAH-KEYED-BRANCH: keyed'`; `PASS  stage/app/mithnah.exe holds none of the 4 acceptance switches and none of the 7 test public keys`.
- Signed locally by the owner's procedure (no key in GitHub), then published: `publishedAt` 2026-12-19T22:16:21Z, `isDraft` false, `isPrerelease` false. Assets (name, bytes, sha256), as listed by `gh release view v1.0.2` after the release notes were edited:
  - `latest.json` 625, ed06b9e6d6686dcd980292be916ed605542ad3e97c33aaea3becf54f3e787504
  - `latest.json.sig` 64, 27a46fb5cab6756639ffa2728212e11399242c2aef1b148cbb957a0925c57eb1
  - `Mithnah-1.0.1-to-1.0.2-delta.mup` 1978211, 732a680ded7d3a585c8658bb346ea2281601831a7f79ed20aaef5656e27942a2
  - `Mithnah-1.0.2-card-ar.html` 5054, d66a4402eeabe4cf4f6424bdeed63780caaddb1b4fd8265962cb616eb8b8191c
  - `Mithnah-1.0.2-full.mup` 16926211, 96b2575223b9fff5a413e8a9090a9d23434ddeb3e9c9ef7f2762969b3bf0910c
  - `Mithnah-1.0.2-setup.exe` 12778520, ae47952c8c183453be8a6a67400a8da2e097f86dadaa9505559cfd6fe20a6cbb
  - `SHA256SUMS` 371, f697f5f3fd704b326ea6c53a2c3843fdb5ea875838354eb77c43d1ab850bceb0

### The two confirmations of ruling 527

Re-run for this table, on the coordinator's saved copies of the signed files (the saved copies of the four `Mithnah-*` assets and of `SHA256SUMS` carry the digests listed above; nothing was downloaded for this table).

1. The public assets' digests, listed again after the notes were edited, equal `SHA256SUMS`: the digests of the four `Mithnah-*` assets from `gh release view v1.0.2` match, line by line, the four lines of the saved `SHA256SUMS`, and `sha256sum` of that saved `SHA256SUMS` is f697f5f3fd70...0bceb0 (equal to the published asset's digest). `sha256sum -c SHA256SUMS` prints `OK` for `Mithnah-1.0.1-to-1.0.2-delta.mup`, `Mithnah-1.0.2-card-ar.html`, `Mithnah-1.0.2-full.mup`, `Mithnah-1.0.2-setup.exe`.
2. Both releases were signed with key A alone. With the public keys read from the repository variables `MITHNAH_UPDATE_PUBKEY_A` and `MITHNAH_UPDATE_PUBKEY_B`, `python3 -I tools/update/sign.py --verify --pub <key> ...` exits 0 with key A and 1 with key B for each of: 1.0.1's `latest.json` and `Mithnah-1.0.0-to-1.0.1-delta.mup`, and 1.0.2's `latest.json` and `Mithnah-1.0.1-to-1.0.2-delta.mup`. The release notes say slot A; ruling 515 said "exactly as for 1.0.1", and this shows it. (The saved files of 1.0.1 are the coordinator's copy; they were not downloaded again. Only public keys were read.)

### Published-release review (ruling 515.4, 516)

By the critical-reviewer (opus/medium, read-only), before the rehearsal. The verdict, verbatim: "VERDICT: ACCEPTED. Nothing found that should stop the v1.0.2 link being given to the owner. The notes have minor wording points only." The wording points were corrected in the release notes afterwards; no asset changed (the digests above are those listed after the edit). Not checked by it: a real Windows installation or update, a USB stick, a phone. (The verdict text is copied from the coordinator's report; it is not among the saved files, ruling 527.)

### Rehearsal of 1.0.2 on the real feed (rulings 242, 515.5, 517, 527)

Run 50546805389, `workflow_dispatch`, created 2026-12-19 22:17:09 UTC = 01:17 Riyadh on 2026-12-20, inside the start window of ruling 389 (22:30-02:15 Riyadh; correction to ruling 515.5 in ruling 527), no force. Conclusion `success`, attempt 1; both jobs passed. The signed feed is `https://github.com/alihus294/mithnah/releases/latest/download/latest.json`, verified with production key A. Both walls armed by the window rule (02:00-03:30 Riyadh), not by the 48 h grace, and the clock was not touched (ruling 259). Read from the two saved `evidence.md` files, the points of ruling 261:

| | `rehearse (two-back)`, job 155966718120 | `rehearse (previous)`, job 155966718384 |
|---|---|---|
| wall | 1.0.0 (installer sha256 be910796ad70...c323f, equal to the release asset digest), full package | 1.0.1 (installer sha256 6eeb2c302a8c...ff83, equal to the release asset digest), delta package |
| staged line | `update.check by=auto installed=1.0.0 offered=1.0.2 result=staged package=full` (22:17:43Z) | `update.check by=auto installed=1.0.1 offered=1.0.2 result=staged package=delta` (22:17:42Z) |
| package | `1.0.2-full.mup`, 16926211 bytes; sha512 7ded16852d3c5cde... equal to the feed's | `1.0.2-delta.mup`, base 1.0.1, 1978211 bytes; sha512 20a0cefd80e8e3a2... equal to the feed's |
| armed | `update armed 1.0.2 (window): exit 75   [local 02:00, UTC+3]` | the same line, at 23:00:40Z |
| launcher order | `launcher.start` 01:17:38, `app.started trial=0`, `app.apply_update` 02:00:39, `update.staged version=1.0.2 armed=1`, `app.started trial=1` 02:00:43, `update.confirmed version=1.0.2`, `trial.confirmed` | the same seven events, 01:17:39 to 02:00:44 |
| rollback, rejection, failed step | none | none |
| version after | 1.0.2 (`app\.mithnah-tree`) | 1.0.2 |
| `config.json` sha256 before and after | equal (cd92e583fd05...ace25a) | equal |
| `.part` file | first size seen 8463105 (the placed prefix), never smaller, largest 16926211, completed by rename | first size seen 989105 (the placed prefix), never smaller, largest 1978211, completed by rename |

- Resume is worded as the evidence words it: a true prefix was placed by the rehearsal, a range request to the real asset URL answered 206 with the Content-Range headers (`bytes 0-8463104/16926211` and the wall's own form `bytes=8463105-` answered 206 `8463105-16926210/16926211` for the full package; `bytes 0-989104/1978211` and `989105-1978210/1978211` for the delta), and the `.part` never shrank: "consistent with a resume from the offset" (the exe logs no resume line, so this is the evidence there is).
- The rehearsal installs the previous release's launcher, so it never runs the new launcher code (ruling 451); the acceptance job above, which installs the current build, is where the 1.0.2 launcher is proven.
- By ruling 528 these two walls, with the 1.0.0 to 1.0.1 delta wall (run 50178688125, ruling 419), are what "online update is proven by rehearsal" rests on: the delta package (1.0.0 to 1.0.1 and 1.0.1 to 1.0.2) and the full package (1.0.0 to 1.0.2).

### Verdict of the 1.0.2 gate (ruling 527)

Ruling 527 closes the gate of ruling 396: ci on the SHA of record green on the first attempt (start gates included), acceptance of record 0/0/0, soak B clean, the published-release check accepted, both walls read from their saved evidence. Nothing of rulings 513-517 is open. This table quotes and lists; the verdict is the ruling.

### What is not shown

- A real Windows installation or update on a physical PC, a USB stick, and a phone were not exercised by any check above (the walls are GitHub Windows runners; the published-release check did not cover them either).
- On the real feed: a download cut in the middle, and the operator's «تثبيت التحديث الآن» button (rulings 262, 263). They stay in `RESIDUAL-RISKS.md`.
- Online update on Windows 7.
- The launcher fix of 1.0.2 (the data-folder rule) reaches an already installed wall only by a reinstall from a stick (ruling 451); the rehearsals do not run it.
- The two start-gate findings of ruling 514 (the gate fails first and passes on rerun) are not fixed here; they go to 1.0.3 (ruling 532).

### Reconciliation of 1.0.2 as shipped (ruling 541)

Ids carry their family (ruling 538): `UX-` is a row of `UX-AUDIT-TABLE.md`, `COH-` a coherence finding. Every row of the table and every item or finding that the table or a ruling assigned to 1.0.2 is listed with the commit that closes it in `v1.0.1..v1.0.2`, or "none". Each commit was checked with `git merge-base --is-ancestor <sha> v1.0.2` (all succeed) and with `git merge-base --is-ancestor <sha> v1.0.1` (all fail, so each is new in 1.0.2), and its changed files and message were read. Made by the docs builder after the tag; this is the first run of the step, over the whole table and the coherence list.

| item | assigned by | closing commit(s) in v1.0.1..v1.0.2, and what they changed |
|---|---|---|
| UX-B2 | table, rulings 372-374, 435 | 983b388 (`app/integration` usb prompt: «لا» after 5 minutes, on-screen buttons); 1000234 (rulings 432-435: Enter guard, wait-log fixes); 62b489a (the card stays on screen at every text size); 1f5640e (a closing place confirmation no longer restarts the question's time); goldens 0dc9d86 |
| UX-B11 | table, ruling 354 | 423c2b6 (`app/wall`: five cells at every width); goldens 0dc9d86 |
| UX-D2 | table, ruling 354 | e9f0911 (`app/shell` error toasts stay long enough, or until tapped); 4f7eab1 (settings' local toasts use the same time) |
| UX-D3 | table, ruling 414 | 3adcd3d (toasts say who to call); 9be8523 (the contact is a parameter of every toast call); 8570cd4 (tab name spelled «متقدّم»); 2b7d261 (no arrow glyph, tests). No toast golden exists in v1.0.2 |
| UX-D4, the false "confirmed" part | table, ruling 349, 380 | 79c8884 (M-G5 Phase 0, `settings_overlay.cpp`, test red before); strings reworded by 79df845 |
| UX-D13 | table (moved from 1.0.3) | 983b388 (as UX-B2) |
| UX-C1, UX-C3, UX-C4, UX-C8, UX-C11, UX-C12, UX-C20 | table, rulings 349, 355, 371, 393 | none (ruling 537; moved to 1.0.3 by ruling 539) |
| the relative data folder (first-update list, ruling 230, plan 1, Lane L) | rulings 257, 393, 411, 436 | c5d01a9 (`launcher/core/data_dir.*`: a folder that is not plain drive-absolute and a forwarded `--data-dir` are refused, exit 2); f17cd95 (the environment's APPDATA keeps its folder unless empty or relative; one reserved-name rule); 39346a9 (the device's path rule equals the launcher's for COM0, LPT0 and CLOCK$, ruling 447, accepted in ruling 453; this part of ruling 447's package rules is thus in 1.0.2, the rest is 1.0.3) |
| the USB wording near prayer time (ruling 231b) | ruling 393 | 0ba4378 |
| the wait log (ruling 231c) | rulings 393, 432, 433 | a20af90; 1000234 |
| the city list off the UI thread (ruling 126, plan 3) | rulings 393, 413, 465-511 | 368d34f, 59ff50a, c27eec0, 5e62757, 40ac2bb, 9197262 (code); 7859fc8, 4859a41 (acceptance measurement); bd8f063 (merge) |
| the close handshake (item five, rulings 301, 305, 314, 412, 443, 452) | ruling 393 | bb30d9d (`remote/server` and the page's `effectiveClose`); f3898a1 (linear scan, per-IP eviction of Closing connections, README 7.3); c39719e (the ruling-452 test) |
| the flood test's failing bound on tries (ruling 376: "set in 1.0.2 from the numbers of 1.0.1's ci runs") | rulings 376, 393 ("last, tests only") | **none.** `tests/integration/remote/flood_suite.py` still prints `FLOOD-PINGS-TRIES` and has no failing bound; nothing in the range touches it. Not one of the seven. Comes back to the director. Added for 1.0.3 after this gate (ruling 556) |
| the time-persistence hole named in RESIDUAL-RISKS (ruling 380: "RESIDUAL-RISKS for 1.0.2 names the hole") | ruling 380 | **none.** `docs/rebuild/RESIDUAL-RISKS.md` has the CMOS-battery row (clock moved) but no row for the hole (a dead battery, a phone correction, and a power cut within about an hour). Not one of the seven. Comes back to the director. Added for 1.0.3 after this gate (ruling 555) |
| COH-M2 (the rehearsal's failed-step check) | rulings 438, 439 | c727447 (`tools/ci/rehearsal.py` reads the launcher's real events, test added); b368fb8 (full 1.0.1 launcher.log fixture, guard); 07caba6 (launcher.refused and launcher.data_dir classified) |
| COH-N2 (the health gate's file list) | rulings 438, 440 | f2ae17d (`app/integration/content_check.cpp` checks `countries-ar.json`, test added) |
| COH-D1 (the key policy) | rulings 438, 440, 445 | 76310c2 (`release.yml` requires both keys A and B; KEYS-PROCEDURE, `check_release_keys.py`, tests). Slot B was already compiled in 1.0.0 and 1.0.1 (ruling 445), so no value was set |
| COH-Q1 and the first half of COH-N1 | ruling 441 | 3a5e15c (glyph gate reads the shipped font; deck ids as strict as the reader) |
| COH-P3 (every taggable SHA gets a ci run) | ruling 422 | 0b62deb; 6133b4c (runs on `rebuild` are never replaced, ruling 436) |
| COH-P2 and COH-C17 (no dependence on `src/`) | ruling 422 | 7d33baf; 6133b4c |
| M-G5 Phase 0 and ruling 460's strings | rulings 380, 460, 519-521 | 79c8884; 79df845 |
| the rehearsal's two walls, markers per tag and base | rulings 395, 415 | 3ea3fdb; 47d329b |
| `update_goldens` CI mode | ruling 384 | ee1e769 (its first use: 0dc9d86) |
| the glossary and its report-only lint | rulings 455-461 | 459ee6a, fc34073, b1551dc; 5a0b46f (merge) |
| the guide, handover, risks and the printable card | rulings 396, 486-497 | 72e71c6, 73ea2cf, 7356f40, db79118, 3508c9b; 1166974 (merge) |
| `docs/ARCHITECTURE.md` marked old; `.claude/worktrees/` ignored | ruling 409 | d48ab3b |
| the version line | ruling 513 | 8ed9984 |

Result: every row and item has a closing commit except the seven known (UX-C1, UX-C3, UX-C4, UX-C8, UX-C11, UX-C12, UX-C20) and two more, found by this step: the flood test's failing bound (ruling 376) and the time-persistence hole's line in RESIDUAL-RISKS (ruling 380).


## 1.0.3 gate: SHA of record

`47892d8b7de03afd7b03300248a87be20eceb9e7`

This section was first written at `f3d2023` (the tip of the branch `l103-int`) and completed at the SHA of record `47892d8` after both rehearsal walls (ruling 852). That commit holds every lane of 1.0.3 including the splash words (merge 312a1d9), the pictures of ruling 838 and of the x-large undo toast (13bf5fa) and the version line (b5ae34b). It is not the SHA of record: the tag `v1.0.3` may point at a later commit (a ci run in its `update_goldens` mode that writes pictures, and this section), and the line `SHA_OF_RECORD` above is replaced by that full SHA when it is known. Every `TO_FILL` below marks a number or a result that only a run on that commit can give. Nothing in this section says that ci is green on a 1.0.3 commit: ruling 842 names run 50610854092 as the full run on `f3d2023`, and its result is not read here.

Method, as for 1.0.2 (RELEASE.md step 2a, ruling 541): every commit named in the reconciliation was checked with `git merge-base --is-ancestor <sha> f3d2023` (succeeds) and `git merge-base --is-ancestor <sha> v1.0.2` (fails, so the commit is new in 1.0.3), and its message and changed files were read. The tests named in the "how verified" columns were read in the diffs of the commits; **none of them was run for this table.** Where only a run of ci can show a result, the cell says "to be read in the run of record". Numbers of start gates are quoted from the `windows` job logs of the ci runs named (`gh api .../actions/jobs/<job>/logs`), not from memory.

### What is not closed at f3d2023 (as first read; each line's result at the SHA of record is in the verdict)

These are the places where something assigned to 1.0.3 has no commit that closes it, or a commit exists and its proof does not. They are not smoothed over in the tables below.

- **UX-B7 and UX-D25 (the splash words) are built and merged (312a1d9: 1a101c9, a1f5f77, acc99b3, b8fd0dc, 68d3ca9, 41939ee); the screens are approved (ruling 839) and the launcher commits are accepted by their reviewer (ruling 842). Their conditions are still to be read in the run of record (rulings 832, 839):** the real size of `launcher.exe` from ci under 576,000 (the estimate of 549,000 is not the record), START GATES: MEASURED, PASS on the run, and the acceptance job's screenshot of the fourth wait, which now passes only on the whole second text, looked at once by a person. Ruling 842: if the gate drops any of the four things ruling 536 rests its sentence on (the time hole closed, the installer's path rules, its event table, the splash that stays up and its words), the sentence "the first release advised for a mosque" comes back to the director before the notes are published.
- **UX-D5's proof is open.** The Windows ci step that shows `control.exe timedate.cpl` opening in front of the full-screen wall exists (590c65b, b5e4b2f) and has not finished a run on the Windows runner (the earlier runs of its branch were stopped or superseded). Rulings 379 and 801 make this the proof of UX-D5.
- **Closed since `4398edc` was first read:** UX-D22's x-large 1280x720 picture was looked at and the second line of the toast is whole, so the row stays in 1.0.3 (ruling 818; picture committed in 13bf5fa); ruling 838's pictures (`settings-gate-unavailable` and `quit-unavailable`, shots of `tests/visual/settings/test_settings_golden.cpp`) were seen and committed in 13bf5fa.
- **Ruling 663's test has a new first result.** 6bd30cf corrected the text dialog's fit test to measure the dialog at the text size its row names; its x-large cells were not measured at that size before. Result: to be read in the run of record.
- **Ruling 815's clean-quit test** (`aCleanQuitSavesTheShownMinutesOfTheNote`, `tests/unit/integration/test_int_app.cpp:754`) is in 2d695ed and 31876e2 (the signal is private and is raised through the meta object); its result is read in the run of record.
- **The verdicts of record of the launcher lanes are "accepted on condition", and every condition is a result of the run of record:** the exit codes and the event table (`launcher_integration` and `test_launcher_events` green, START GATES: MEASURED, PASS with the size and import gates); the package rules (the linux job and the three ASan jobs for `test_update_rules`, `test_launcher_rules`, `test_update_package`, `test_update_roundtrip`, `test_launcher_data_dir`; the Windows job with `launcher_integration` and the size and import gates; the step "Package rules" green for the published 1.0.0 to 1.0.2); the splash fix of ruling 829 (`test_launcher_supervisor` under Qt on Linux, ASan and Windows; START GATES: MEASURED, PASS; the acceptance stage `kill-hang` green, with the `in_front` line of every wait read and `splash-windows-key.png` and `splash-task-manager.png` looked at by a person); signing (the `sign.py` and `mup_tool` changes). Each is listed in the gate-line table below as "to be read in the run of record".
- **The release notes are not in `docs/`.** The director read the draft and approved it with corrections (ruling 840); the sentences of rulings 733 and 659 are given in this section so that they can be checked against it. The draft itself was not available under `docs/` and is not re-read here.
- **Ruling 812's second condition has no record in `docs/`:** that each of the fifty-odd catalogue entries which take the shared hint «ملف من ملفات التطبيق تالف…» really is a damaged or missing file of the app, read entry by entry by the reviewer. Its first condition (an installer run over an installed wall keeps the settings) is shown by `tools/ci/installer_lifecycle.ps1:121` (`Check "${label}: user data untouched"` after the upgrade, in the `windows` job) and `tools/ci/wine_installer_test.sh:88` (`data_intact`, in `wine-installer`), both older than 1.0.3 and unchanged.
- **Rulings 536 and 719's steps that are acts and not commits** (the full run on `rebuild` and the nightly rehearsal before this list is read, signing and publication, the published-release check, both rehearsal walls) are filled in below from their runs; no `TO_FILL` remains.

### Start gates of the lanes (rulings 574-580, 783, 784)

Gate lines are the `windows` job's `coldstart.ps1 -Gate` output. "Control" is the run's own splash control program; the run counts as quiet when the control's cold median is at most 1000 ms. None of these runs is the SHA of record; they are the runs on which each lane landed on `rebuild`, with the start gates measured (ruling 781). All four were quiet and `START GATES: MEASURED, PASS`.

| ci run, commit | windows job | ctest | cold app | warm app | warm splash | phase gate (launcher - control) | splash alarm (median, 20 pairs) | control cold median |
|---|---|---|---|---|---|---|---|---|
| 50582057891, `4d2b48e` (`prep-t`: lanes keys and time) | 156077180684 | 140 of 140 | 2584 ms | 278 ms | 36 ms | +24 ms | 70 ms | 532 ms |
| 50587881332, `d75f859` (`prep-5`: phase 2, c, u, tm) | 156095097419 | 144 of 144 | 2917 ms | 262 ms | 40 ms | -47 ms | 23 ms | 535 ms |
| 50594965639, `331450f` (`l103-p3m`: phase 3, the phone page) | the windows job of that run | 148 of 148 | 2713 ms | 281 ms | 31 ms | +1 ms | 41 ms | 360 ms |
| 50598046470, `f94e6ae` (`l103-last`: D9, D10) | the windows job of that run | 149 of 149 | 2829 ms | 275 ms | 39 ms | +28 ms | 78 ms | 454 ms |

The verdict line of the first two, verbatim: `START GATES: MEASURED, PASS (runner quiet, control cold median 532 ms, line 1000 ms, 20 pairs)` and `START GATES: MEASURED, PASS (runner quiet, control cold median 535 ms, line 1000 ms, 20 pairs)`. In both, `COLD APP GATE: PASS` (limit 10000 ms), `WARM APP GATE: PASS` (limit 1000 ms), `WARM SPLASH GATE: PASS` (limit 100 ms), `LAUNCHER STATIC GATE: PASS`, and `SPLASH ALARM: PASS`. `LAUNCHER SIZE: launcher.exe is 530944 bytes (baseline 460800, cap 576000)` in all four runs. All four runs measured a launcher whose source is byte for byte 1.0.2's (`git diff v1.0.2 <commit> -- launcher` is empty at each of the four commits). No launcher change of 1.0.3 (exit codes and event table, package rules, splash fix, splash words) has a completed measured run; their lane runs were cancelled or unfinished when they were merged on `l103-int` (the coordinator's report; the logs of those runs were not read for this table). The run of record is the first to measure them, all together. The splash words make the launcher larger (the estimate is 549,000 and is not the record).

**Ruling 843, one sentence for the record:** the per-lane measurement that rulings 803, 832, 833 and 839 asked for is replaced by one combined measured run on the commit that lands on `rebuild`. That run must be complete; show `START GATES: MEASURED, PASS` with the new launcher, which the acceptance job installs; print the real size of `launcher.exe`, under 576,000; and print the two write timings of ruling 784. If it fails on a start gate, the three launcher lanes are measured apart to find which one moved it, before anything is changed. The combined run is 50627815657 on `47892d8`, and it meets all four: it is complete (16 of 16 jobs), the start gates are MEASURED, PASS, `launcher.exe` is 567808 bytes, and both write timings are below.

**Ruling 839's sentence for the gate record:** the start gates time the first paint at the runner's screen size, so the first paint with the picture doubled (on screens from 1920x1440; below 1440 lines or 1920 columns the words are 40 px and the picture is not doubled) is not measured by them.

**Time zone change on the runner (ruling 600), run 50587881332:** `TZ-CHANGE: PASS (UTC steady against the monotonic clock across every tzutil /s, and the new offset seen inside the running process each time; largest delay 96 ms after tzutil returned)`; the largest deviation of UTC against the monotonic clock over the whole run was +1 ms (limit +-500 ms). The other runs of the table: largest delay 94 ms (50594965639) and 71 ms (50598046470). This is the runner's Windows, not Windows 7, and the step covers Windows while it runs, not its restart (RESIDUAL-RISKS, section ح).

**The first start after an update and a start that finds another zone difference (rulings 783, 784), run 50587881332, `d75f859`, labelled the runner's disk and not a mosque's.** Three starts of each kind, information only, in a zone the step sets for them (bf956f7); the write's own duration is read from the log line `event=time_store.write result=ok ms=<n>` (0c6e54c):

| start | the write, three starts | median of the write | whole start, median of three | against the ordinary start |
|---|---|---|---|---|
| ordinary (no write is logged: 69ea10a) | none | none | 2508 ms (1986, 2508, 2976) | |
| the time file as 1.0.2 writes it | 4, 9, 11 ms | 9 ms | 2732 ms (2597, 2732, 3702) | +224 ms |
| a changed zone difference | 4, 6, 31 ms | 6 ms | 3005 ms (2948, 3005, 3273) | +497 ms |

Ruling 784's line for going back to the director is a median of the three writes above 200 ms, or any single write above 500 ms, on a quiet runner: neither happened (the largest write is 31 ms). The whole-start differences are information only (ruling 784). Ruling 783 asked for no `RESIDUAL-RISKS` line: a slower single start is not a risk to the time.

**The same numbers on the SHA of record:**

- ci run of record, attempt, and its 16 jobs: 50627815657, attempt 1, 16 of 16 success. Two more full runs of the same SHA: 50620529846 (16 of 16, attempt 1), whose `windows` job was `START GATES: NOT MEASURED` (runner NOISY, control cold median 2189 ms) and whose installer soak B uses; and 50630744361 (the push to `rebuild`), whose first attempt lost the job `e2e-app` in the step "System packages" (403 from packages.microsoft.com, before any test) and whose attempt 2, with that job run again, is 16 of 16. No run of this SHA was MEASURED, FAIL
- `START GATES` verdict line, control cold median, and the five gate lines (cold app, warm app, warm splash, phase, static; splash alarm): `START GATES: MEASURED, PASS (runner quiet, control cold median 613 ms, line 1000 ms, 20 pairs)`; cold app 3178 ms (limit 10000), warm app 284 ms (limit 1000), warm splash 39 ms (limit 100), phase +13 ms (limit 100), static PASS, splash alarm 51 ms (alarm 1000). `check_start_gates.py find` accepts the SHA on this run. Run 50630744361 was measured too: `START GATES: MEASURED, PASS (runner quiet, control cold median 485 ms, line 1000 ms, 20 pairs)`. On the noisy runner of 50620529846 the cold app median was 9278 ms against the limit of 10000: a pass, with little margin on a slow machine, and a watch item of 1.0.4 (ruling 851)
- launcher size and imports with the splash words (cap 576000): 567808 bytes in all three runs, `LAUNCHER STATIC GATE: PASS`; load-time imports gdi32.dll, kernel32.dll, msvcrt.dll, user32.dll
- `TZ-CHANGE` line: `TZ-CHANGE: PASS (UTC steady against the monotonic clock across every tzutil /s, and the new offset seen inside the running process each time; largest delay 56 ms after tzutil returned)`
- special starts (rulings 783, 784): the three writes of each kind, their medians, the whole-start medians, labelled the runner's disk: ordinary start, no write, whole start 2972 ms; the 1.0.2 time file, writes 5, 8, 22 ms, median 8 ms, whole start 2743 ms (-229 ms); a changed zone difference, writes 5, 6, 7 ms, median 6 ms, whole start 2811 ms (-161 ms). Far below ruling 784's line
- acceptance of record: the stages and the totals (`failed`, `waiting`, `not run`): install, mup-check, phone, ten-minutes, city-weak, kill-hang, mid-apply, unarmed, bad-version, usb-full, feed-delta, no-firewall and screens PASS; 0 failed, 0 waiting, 0 not run; `wine-installer` and `wine-ten-minutes` green. In kill-hang the middle of the screen showed `launcher.exe` at every look of waits 1 to 4 (20, 40, 99 and 191 looks), the fourth wait showed the second text, and a click on the splash beside the Task Manager left the Task Manager in front
- the full run on `rebuild` after the last merge and the nightly rehearsal (ruling 719): ci `50620529846` and `50627815657` on `47892d8` (16 of 16 jobs, attempt 1) and `50630744361` (16 of 16 on attempt 2; attempt 1 lost the job `e2e-app` to a 403 from packages.microsoft.com in "System packages"). The nightly rehearsal is the scheduled run `50683294585` of 2026-12-21 on 1.0.3 itself (ruling 851 corrects 719's wording: it rehearses only a published release)
- soak B on the SHA of record: run `50630753741` on `47892d8`, 5.0 hours, 301 samples: 9 of 9 checks PASS. One app start, 0 kills, 0 restarts; memory grew by 0.5 MB after the first 30 minutes (limit 5.0), GDI by 0.0 and USER by 0.5 (limit 5 each); 4784 of 4784 phone commands sent, 0 errors, 0 resumes
- the release run (ruling 536): run `50662931256` on the tag `v1.0.3` = `47892d8`, success; the full and the delta package and `latest.json` signed locally with key A, the signatures verified, key B refused `latest.json`; the draft was compared with the signed folder byte for byte (7 files) and published 2026-12-20 18:54:26 UTC. SHA-256: `Mithnah-1.0.2-to-1.0.3-delta.mup` 35b5276a8904f82da58e787120ba883f5263be80abc809d2af32ea05bddc637c; `Mithnah-1.0.3-card-ar.html` 6c58aa2ddc0936c1e488dd57307d5a86eb56180fe80b9fe9df54b78a6e1402fe; `Mithnah-1.0.3-full.mup` 70a1ba62d976ed8a41fc878615de97c4f2b1da3244a0df61b5faee46334edfc7; `Mithnah-1.0.3-setup.exe` 7ba30962067df9e12d047a2bbe85a624b395d847c56ede3948ecc2b318b98495; `latest.json` 6f3360de519fabeddac801c0be5bdce339bd9775f3b45235a79c32ef18e9b1af; `latest.json.sig` a44feef7077a44302cd184c57b9ee042b03b91ab9396c71275e8f8620e1c38dc
- the published-release check (ruling 536): PASS. The 7 files downloaded from their public addresses (the feed from `releases/latest/download`) equal the signed ones byte for byte, `SHA256SUMS` and the feed's signature verify, GitHub's digests are the same, and `v1.0.3` is the latest release
- both rehearsal walls: 1.0.2 to 1.0.3 by the delta package, and 1.0.1 to 1.0.3 by the full package (ruling 536): the scheduled run `50683294585` (event `schedule`, `rebuild` at `47892d8`), job `rehearse (previous)` `156393547482` and job `rehearse (two-back)` `156393547665`, both success, markers `rehearsal-v1.0.3-from-v1.0.2-ok` and `rehearsal-v1.0.3-from-v1.0.1-ok`. Each wall: the signed feed and package accepted (`result=staged package=delta`, resp. `package=full`), the package's sha512 equal to the feed's, armed by the window rule at 02:00 local (not by the 48 h grace), the launcher's start, apply, trial and healthy in that order (`update.confirmed version=1.0.3`, `trial.confirmed`), no rollback or rejection, the installed version 1.0.3, `config.json` unchanged, and the download resumed from the placed half (206 from byte 1055347, resp. 8529348)
- the path check: the published packages 1.0.0 to 1.0.2 against the package rules, in the step "Package rules" (job `linux`) on the SHA of record: OK for 1.0.0, 1.0.1 and 1.0.2
- the guide, the card, the handover page and the release notes read against the final screens (rulings 536, 806, 846): read by a reviewer (sonnet/high). At `f3d2023` it read the guide, the card and the notes against the strings, by a script over every quote (449 + 23 + 23 quotes, no wrong label). It also read them against the final pictures: at 1280x720 pin-help, quit-unavailable, settings-gate-unavailable, usb-prompt, usb-prompt-pin-usable, usb-prompt-clock-hold, usb-message-not-newer, usb-message-untrusted, splash-wait and splash-retry; at 1366x768 settings-time-unset and settings-time-two. The notes were clean. The guide's and the card's eleven misses are mended in the same commit as this line (each checked in the code before it was written; the card still prints on one A4 page). Ruling 846 asked who read them after the last word changes (rulings 799, 830, 838): this reviewer, not the critic. The same reviewer read the mends again by diff: ten were closed, and the splash line (OPS:660) with the closing times (OPS:509) was mended once more, in the words of ruling 848.
- ruling 806's pass (the unchecked "1.0.3" mentions, each with its closing commit or "none"; every "none" and a tenth of the rest checked), closed by the critic's reading on two conditions (ruling 846): the first, the mends committed and confirmed by the critic's diff, is met (the critic confirmed all of them by the diff `e21ab1c..9ae7663`, and his last one is closed by ruling 847); the second, who read the guide and the card against the final pictures, is named in the line above
- the splash words (UX-B7, UX-D25), merged in 312a1d9: the run of record shows `launcher.exe` under 576,000 (the size), `START GATES: MEASURED, PASS`, and the fourth wait's screenshot looked at once by a person (rulings 832, 839): 567808 bytes; MEASURED, PASS; `splash-wait-4.png`, `splash-task-manager.png` and `splash-windows-key.png` of run 50620529846 were looked at by the coordinating session: both lines of the fourth wait are whole and nothing covers them

### Reconciliation of 1.0.3 (ruling 541)

Ids carry their family (ruling 538): `UX-` is a row of `phase8/UX-AUDIT-TABLE.md`, `COH-` a coherence finding. The first table lists every row of the audit table assigned to 1.0.3: the 33 rows counted there and UX-B19, which was found after the audit (ruling 829). The second lists every coherence finding and ruled item that the rulings assigned to 1.0.3, grouped where one commit or one rule closes several. "ci job" names the job of `ci.yml` that runs the test: the C++ tests (`ctest`) run in `linux`, `linux-najaf`, `linux-asan` and `windows`; the phone page's Playwright specs in `e2e-mock` (Chromium and WebKit) and `e2e-testhost`; the pictures in `goldens`; the launcher and update scripts in `windows` and `acceptance`. A picture that ci writes (`update_goldens`) is not a verification until the director has approved it; the approvals are cited by ruling.

Count at `f3d2023`: of the 34 rows, 32 are built for 1.0.3 (UX-D4 counted with its rest, its false "confirmed" part being in 1.0.2; UX-B7 and UX-D25 with the splash words, whose conditions of rulings 832 and 839 are read in the run of record), and UX-D6 and UX-D9 are built in part with the rest moved to 1.0.4 by rulings.

#### The audit rows

| row | closing commit(s) in `v1.0.2..f3d2023` | how verified |
|---|---|---|
| UX-B3 | 26e893e, 997f2fa, 0fcd908, 11b1db2 | ctest `deadCmosPowerCutBeforeFlushIsNotSilent`, `largeCorrectionReloadIsDoubtNeverSilent`, `confirmationWritesStampAndCorrectionTogether` (26e893e); `ackBeforeBuildIsRefusedAndKeepsTheStamp` (0fcd908); `anUnsetWallIsHealthyFromTheFirstTick` (11b1db2, `tests/unit/integration/test_int_app.cpp:1226`) |
| UX-B4 | a3e9d37, 15527ff, a08af5d (rulings 819, 822); pictures e799ed1 (ruling 837) | ctest `aResumedDeckWithNoKeyGivesTheWallBackAfterThreeMinutesAndKeepsItsPlace`, `aResumedDeckNeverOpensWhenTheWallHasATimeWarningOrNoTimeSource`, `theThreeMinutesAreCountedOnTheMonotonicClock`, `aSlideshowCommandEndsTheResumedDecksWaitAndAConnectOrAStatusDoesNot`, `aPhoneCommandEndsTheThreeMinutesAndAReLayoutDoesNot`; goldens `resumed-1280x720`, `resumed-1280x720-x-large`, `resumed-1366x768`, `resumed-1920x1080` (job `goldens`; approved in ruling 837) |
| UX-B6 | 3722838, 336b4f7 (rulings 803, 817); pictures 6972907 (ruling 834) | ctest `aSecurityFileThatCannotBeReadIsSaidOnTheWallAndGoesWhenItReads`, `aBusySecurityFileShowsTheRowOnlyAfterTheFourRereads`, `theSecurityFileRowIsDrawnWithATimeWarning`, `theSecurityFileTrianglesMarkIsFarDarkerThanItsFillInEveryLook`; goldens `security-file` and `security-file-crowded` at three sizes (approved in ruling 834) |
| UX-B7 | 1a101c9, a1f5f77, acc99b3, b8fd0dc, 68d3ca9, 41939ee (merge 312a1d9) | ctest `whichWordsInTheWaits` (`tests/unit/launcher/test_launcher_supervisor.cpp:1068`); python `test_which_text` (`tests/acceptance/test_acceptance_lib.py:1113`), `test_only_the_whole_second_text_passes`; the eight whole screens approved in ruling 839. Conditions of rulings 832 and 839 (size under 576,000, START GATES: MEASURED, PASS, the fourth wait's screenshot): to be read in the run of record |
| UX-B19 | 99dab14, ce7949c (row added by 0f57b56) | python `test_up_all_the_time`, `test_the_old_launcher_put_it_up_only_after_the_wait`, `test_a_point_beside_the_window_in_front`; the acceptance stage `kill-hang` (ci step "Acceptance - kill and hang the app: restarted, the splash up in every wait, the Task Manager opens over it"): to be read in the run of record |
| UX-C1 | 512e7bf | Playwright `UX-C1: a saved announcement shows on the wall without ticking anything` (job `e2e-mock`) |
| UX-C2 | 79c5b86, 52748b1; eb4a894 (ruling 737) | Playwright `UX-C2: a city result needs a second tap and the first one names the city`; `two-tap buttons: a second tap inside the shortest gap is ignored, after it the button acts` |
| UX-C3 | 0eac5b9 | Playwright `UX-C3: a code typed after the pairing screen closed says how to open it, not to scan what is not there`; `UX-C3: a QR scanned after the pairing screen closed says the same`; ctest `pairingRefusalsSayWhatIsTrue` |
| UX-C4 | 0eac5b9 | Playwright `UX-C4: a wrong code says the code changes and to type the one now shown`; ctest `pairingRefusalsSayWhatIsTrue` |
| UX-C7 | 2648980 | Playwright `UX-C7: the tab bar keeps its four tabs inside the screen with room around each label` at 360 px, 130 % and 200 % font |
| UX-C8 | f5d7b9a | Playwright `UX-C8: a login that timed out says what to do, with or without a wait` |
| UX-C9 | d49c5ed, 9246136 (ruling 742) | Playwright `UX-C9: a lost connection says what to check, at a readable size, inside the screen`; `connection banners: the commonest cause first, no Wi-Fi advice for a busy wall` |
| UX-C10 | 1db1282 | Playwright `UX-C10: the refresh button says its word and stays on the screen`; the server's messages are in `tests/integration/remote/test_remote_protocol.cpp` (changed by the same commit) |
| UX-C11 | c2dcc33 | ctest `theMessagesThatPointToSupportAreTheVectorsList`, `theDashboardCarriesTheSupportContact`; python `test_codes_are_catalogue_messages_that_say_support`; Playwright `support contact: the page names the same codes and builds the same lines as remote/protocol/vectors.json` |
| UX-C12 | 1ce6499, ccfbabe (ruling 596) | Playwright `UX-C12: an error is still there after 5 s and a tap hides it; a plain confirmation still goes at 3 s`; ctest `thePhoneFollowsTheSameRuleByTheSharedVectors` |
| UX-C15 | 0aa5665; 4d3cf6c (ruling 738) | Playwright `UX-C15: the QR route shows the name field, waits for the tap and sends the typed name`; `ruling 738: an empty name is refused on the QR route and sends nothing` |
| UX-C16 | 51e2af8, a8aad79, 13029eb (rulings 697, 801) | Playwright `only the banner over a doubtful clock brings the time card into view with its button focused, and proposes nothing`; `a double tap on the banner over a doubtful clock proposes nothing`; `the banner guard (the time card button): ignores a double tap, never goes silent when the clock steps` |
| UX-C20 | 58e5469 | Playwright `UX-C20: previous and next arrows point away from each other, in the slideshow and in the prayer tracker` |
| UX-C21 | 35befd1, 869cf4c | Playwright `UX-C21: cut off, then removed on the wall: the pairing screen says the screen no longer knows the phone`; `UX-C21: cut off, and another tab has already cleared the pairing: the pairing screen still says why` |
| UX-D1 | fa4741e, 943ca7c, 7764eaa, d1cb946, 5d54ad0, 9b7ce31, 21a2c8b, 3ae1fb7; reviewers' follow-ups 7b0df42, a241c1b, 0ee2674, 2a463af; pictures e799ed1 (ruling 837) | ctest `aPanelSaysTheTitleThenTheHintAndTheFooterOnlyWhereHelpIsCalled`, `everyErrorOfTheSettingsToastsItsHintAndTheOnesNobodyAtTheScreenCanMendWhomToCall`, `everyPlaceThatShowsAnErrorHasItsClass` (the table of rulings 535 and 810), `theQuitDialogReadsTheContactWhenItOpensNotWhenTheAppStarted` (ruling 811), `theLongestMessagesFitTheWindowAtEveryWindowAndTextSize`, `noHintSendsToTheSupportItself` (ruling 838); goldens approved in ruling 837. The text dialog at x-large: to be read in the run of record |
| UX-D4 | 79c8884 (1.0.2, the false "confirmed"); 60c0c04, d264408 (the rest) | ctest `timeTabYesNeverSaysConfirmedWhileTheWarningStays` (79c8884); `aZoneWarningAloneShowsTheZoneStepAndTheLauncherAndNothingToCorrectTheTime` (60c0c04); `aZoneWarningAloneIsNotAQuestionAndOffersNoYes` (d264408) |
| UX-D5 | 60c0c04 (the button); 590c65b, b5e4b2f (the ci step) | ctest `timeTabHasTheWayToFixTheWindowsClockAsAButtonAndTheTypedStepsBeneathIt`, `theTypedWindowsSearchStepsSurviveOnlyAsTheFallbackUnderTheLauncher`; ci step (job `windows`) "Date and time window in front of the wall (UX-D5, rulings 379, 533, 801)" and its self-test of `timedate_front.ps1` under Windows PowerShell 5.1: to be read in the run of record (not closed, see above) |
| UX-D6 | 26e893e, 997f2fa, 0fcd908, 11b1db2 for Phases 1 and 2; the rest (jump detection) is 1.0.4 by rulings 377, 601, 802 | as UX-B3; the open rest is in RESIDUAL-RISKS (the rows citing rulings 594 and 601) |
| UX-D7 | 14fb255, b1582ef, 57a59a1, 3f0cb76 | ctest `aBadStickSaysWhy`, `aBadStickLeftInSpeaksOnce`, `anUnrelatedStickIsSilent`, `anotherVersionThanExpectedIsNotStaged`, `aStickPulledDuringTheLookIsSilent` |
| UX-D8 | 31bd9fe, 626bbfa, 56cb4dc (the ledger; 56cb4dc: after a rollback the old version finds its own ledger, ctest `theOldVersionFindsItsOwnLedgerAfterARollback`, `tests/unit/launcher/test_launcher_supervisor.cpp:743`, its check at 754-763); 2095cbb, acae78c, 864ffdc, 62843a9, cdec941 (the wall's row); 7ac5f0d, 51b3a6b (ruling 815); pictures 6972907 (ruling 834) | ctest `anUpdateIsAnnouncedOnce`, `aRollbackIsNeverUpToDate`, `anUpdateReachesTheWallAndEndsAfterADay`, `aRollbackReachesTheWallBelowTheRestoreWarnings`, `theLastUpdateRowAloneIsDrawnAtLeast20pxInTheCalmColour` (plan B's test 15, 20 px at 720p), `aDayUnderATimeWarningLeavesTheNoteDueInFull`, `onlyTheDrawnMinutesCount`, `aCleanQuitSavesTheShownTime`; goldens `updated` and `rolled-back` (approved in ruling 834) |
| UX-D9 | part one: b60e82a, 7fb162e, a4a7fcd, bc07ac2, dd00d1e, b275fac, 702c244, 0f15e56; part two is 1.0.4 by rulings 646, 802 | ctest `latinLettersWithNoArabicLetterChooseTheLatinLine`, `aRefusedTextKeepsTheDialogTheTextAndSaysWhy`, `theLimitIsSaidAtTheLimitAndNotBefore`, `theTextDialogFitsTheWindowAtEveryWindowAndTextSize` (ruling 663, `tests/unit/settings_ui/test_settings_fit.cpp:176`), `aClickOnAToastOverAButtonHidesTheToastAndDoesNotPressTheButton` (ruling 795) |
| UX-D10 | f8212fc, 8b01e4b, 656f2c7, 0b51d88, 496eacc, 7453e60, a249784, 32c6701, f94e6ae (pictures, rulings 797-799); guards 31ed64f | ctest `theQuitDialogOffersTheForgottenPinCard`, `theGateOffersTheForgottenPinCard`, `enterWithDigitsNeverOpensTheForgottenPinCard`, `everyFormOfTheNameAsks`, `aBusySecurityFileIsWaitedFor`, `theSentenceAboutTheStickStandsOnOneLine`; goldens approved in ruling 797 |
| UX-D11 | f9278ad, f799a1e, 6ec9912, 738a747 (ruling 820, code 4107) | ctest `theDamagedAppFileHintsSayHowToReinstallAndWhatIsKept` (`tests/unit/errors/test_errors_catalogue.cpp`, which lists every entry that takes the shared hint) |
| UX-D12 | 5f0551e | ctest `installNowSaysWhatItWaitsFor`, `theSettingsSayWhatTheUpdateWaitsFor`, `theWaitFollowsThePrayer` |
| UX-D14 | 6c0932f | ctest `noInternetWhileTheWallLooksByItselfIsNotShownAsAFault` |
| UX-D15 | cacda7e (the countdown); dc42a72, 7b0df42 (the word when the time lapses) | ctest `aProposalThatLapsesWhileThePanelIsOpenSaysSo` |
| UX-D22 | effe77e, 370ee2b (ruling 818); pictures e799ed1, 13bf5fa | ctest `theUndoToastNamesTheUndoRowAndTheKeysReachItAndUndoTheSameChange`, `theUndoToastWithItsSecondLineFitsEveryWindowAndTextSize`; the x-large 1280x720 picture was looked at and the second line of the toast is whole (13bf5fa), so the row stays in 1.0.3 |
| UX-D25 | 1a101c9, 41939ee (with UX-B7; the words are drawn into the splash image at build time) | as UX-B7 |
| UX-D26 | 11b1db2 | ctest `aDamagedTimeFileAsksForTheTimeAndDoesNotBlameTheDate` |

Two rows outside the 34 are mentioned only because their pictures or parts fall in 1.0.3: UX-D3 shipped in 1.0.2, and its toast pictures with a three-group number and with no contact written (`error-toast-contact-*`, `error-toast-none-*`, at three sizes) were made in 1.0.3 (04d526d, d6fef72, ruling 782; the sentence of the none-case 3169179, ruling 559); UX-D13 shipped in 1.0.2 (983b388).

#### Coherence findings and ruled items

Each row names the rulings, the closing commits (all in `v1.0.2..f3d2023`) and how the result is shown. "Tests read in the diff" means the test names were read in the commits' diffs and checked to exist in the tree at `f3d2023`; they were not run for this table, and a green run of them is what the run of record shows.

| item (rulings) | what | closing commit(s) | how verified |
|---|---|---|---|
| COH-W1 (553) | one definition of the request for a day's prayer times; the place card's copy is gone | 5e07f22 | ctest `everyPrayerSettingReachesTheRequest`; the extra test is waived by ruling 553 |
| COH-W2 (605, 621-623) | what asks for "now" gets the time the wall shows; the raw PC clock is `osClock` wherever it is handed round; what measures a length of time uses the monotonic clock | c5f69bc, 07a9552, bca1dcd | ctest `theHostsClockIsTheTimeSourcesAndItsRawClockIsThePcs`, `thePlaceCardShowsTheTimesOfTheWallsDay`, `theTrackerTakesFridayAndThePrayerFromTheConfirmedTime`, `theTimeSourceReadsThePcsClockAndAddsACorrectionOnce`, `settingThePcsClockDoesNotMoveARetry`, `settingThePcsClockDoesNotMoveTheWindow`, `settingThePcsClockDoesNotMoveTheThrottle`; the hygiene rule on the raw clock (see ruling 809 below) |
| COH-R3 | one function for the Hijri month a correction belongs to | e73cd2d | ctest `theHijriMonthTurnsAtMaghrib`, `theMonthIsTheOneWithoutTheCorrection`, `theSettingsCorrectTheHijriMonthThePhoneSees` |
| COH-R4 (621) | a phone's time question and the quiet windows run on the monotonic clock; the 60 s question is valid through 60 s inclusive | 5539666, aadcd79, 73ad4b1, abbecfb, 4a058e5 | ctest `theQuietWindowEndsOnTimeWhateverHappensToWindowsClock`, `theSixtySecondsEndOnTimeWhateverHappensToWindowsClock`, `settingTheOsClockNeitherEndsNorProlongsATimeProposal`, `aProposalIsValidAtExactlySixtySeconds`, `theProposalTimerAsksTheAgeBeforeItExpires` |
| COH-X1 (540) | the announcement is counted in UTF-16 units on every side | fc8d367 | Playwright `announcement: a text of exactly 240 units with emoji is saved by the wall` and two more in `e2e-mock`; the shared vectors |
| COH-X2 (540) | a phone may not propose the point (0, 0); the schema refuses it | cc4b40b | Playwright `manual coordinates: the point (0, 0) is not sent, a point on the equator is`, `location.setCoords: the point (0, 0) is refused with the field ...` |
| link cycle (`r103`; rulings 530-531) | `mithnah_update` and `mithnah_core` no longer link each other; the graph is gated | c24cf37, bc4716b, 6d5b7c1, 149999e | ci step "The target graph has no link cycle and no module links mithnah_core" (job `linux`), with its self-test `test_labels_and_comments` |
| exit codes and the event table (423, 446, 448) | the codes between the app and its launcher in one header; an event outside the table cannot be written | 05549f5, 52f09fc, d02c364, ec6ad0a, e341101, 2a19ea3, 3bb9b07, db07e99, f2eee74 | ctest `armedLineMatchesTheRehearsal`; python `test_the_values_released_launchers_act_on`, `test_the_launcher_sources_write_the_events_the_table_lists`; `launcher_integration` in the `windows` job: to be read in the run of record |
| package rules (447) | the launcher's package path and size rules equal the app's, one written rule set with one vector file; the builder and the signing gate apply all of it | ef481f3, c5f1ba6, 0de786b, 0e96fb0, d522d1c, 70610bf, 77721f5, 632e7ac | python `test_shared_vectors`; ctest `dotlessIRefusesOnlyAReservedName`; ci step "Package rules - the published packages 1.0.0 to 1.0.2 (pinned by SHA-256) still pass them ..." (job `linux`): to be read in the run of record |
| signing (the signing gate) | a signing that cannot finish leaves nothing and says so; the gate reads the manifest header as the device does | a3f2023, 83ae5cc, 066099c | python `test_signing_that_cannot_finish`, `test_manifest_header`, `test_unreadable_packages`, `test_a_sentence_under_the_block_says_to_stop_at_an_invalid_line` |
| start gates say whether they measured (574-580, 648) | the verdict names whether the runner was quiet and measured the product; an unproven cold leg is not set aside | 7267007, 5ec4548, 292bbc6, 5d3dbb6, 9c6cba2 | python `test_the_verdict_coldstart_wrote_is_accepted`, `test_ruling_648_an_unproven_leg_over_the_limit_is_not_set_aside`; the verdict line of each run (table above) |
| the first start after an update and a changed zone (783, 784) | the write is measured and logged where it happens | bd504f5, 0c6e54c, 69ea10a, bf956f7, 5f9637b | ctest `aWriteThatFailsAtTheFirstReadingDoesNotHoldTheFirstFrameBack`, `theWriteAtOnceSaysHowLongItTook`, `anOrdinaryStartAndANewerAppsFileLogNoWrite`; numbers of run 50587881332 above |
| R9 (567, 568, 624-628, 641, 684) | while the clock is unset neither an update nor the weekly restart goes by it; the operator sees why; one word for the device's time | d464d6f, 97e348e, 71de7ba, 5dc2b6e, ce7a280, 52d34ef, b8d4698, 8435f9b, 11b1db2, 12f074a | ctest `anUnsetClockNeverRestartsTheWallByItself`, `theStatusNamesTheClock`, `aConfirmedPhoneTimeOverADeadBatteryNeverArmsByItself`, `anEnterForCheckNowNeverInstalls`, `anUnsetWallIsHealthyFromTheFirstTick` (`tests/unit/integration/test_int_app.cpp:1226`), `aDeadClockIsNotTwoDaysOfWaiting` |
| the 48-hour grace on the wall's time (642, 655, 659) | a version staged again keeps its stamp; the grace counts on the wall's time and only from a stamp that can be true; not while the time is untrusted | c9e4346, 12f074a, 69fd3f7, 55bab2d, 8c6f807 | ctest `aVersionStagedAgainKeepsItsStamp`, `aStampThatCannotBeTrueGivesNoGrace`, `aLostCorrectionDoesNotEndTheGraceEarly`, `theGraceNeedsATimeThatIsNotInDoubt`, `theCheckSkippedByStagingAgainFollowsOnce` |
| the package is kept (669, 673, 688) | a finished download is not fetched again at every start; a full disk does not cost the download | 13fe870, 060b96f | ctest `aFinishedDownloadIsUsed`, `aFullDiskDoesNotCostTheDownload` |
| the update's own record (611, 617-619, 700-703, 716) | the wall says how the confirmed package ended and stages only what was confirmed; "install now" ends when the clock is lost and counts only for what the screen showed; the line follows the automatic-updates switch | 5a609d8, 57a59a1, fd22d3e, 61bd9d7, b5e1001, b1d1499, e922dae, f871e67, 7c6ad87 | ctest `aRequestEndsWhenTheClockIsLost`, `aPressCountsForWhatTheScreenShowed`, `aHeldEnterOrSpaceActsOnce`, `theUpdateLineFollowsTheSwitch`, `theStatusSaysThatAutomaticUpdatesAreOff` |
| update waits and requests (727-731, 735, 747, 750, 751) | a question answered in the settings ends at the key press; a later proposal keeps the first one's deadline; switching automatic updates on checks once; one rule for looking online unasked; a card that closes leaves nothing to a second press; "install now" is valid for the hold that was on the screen | 38bf766, 9b8956c, 6f5f374, aff50e0, d03e282, 0e8468c (732), 0fe872e, 2121589, 6aa7ead, 823fc81, b9141d2 | ctest `aQuestionAnsweredInTheSettingsEndsAtTheKeyPress`, `aLaterTimeProposalKeepsTheFirstOnesDeadline`, `switchingAutomaticUpdatesOnChecksOnce`, `aFailedCheckIsNotTriedEveryMinute`, `aCardThatClosesOnTheFirstPressLeavesNothingToTheSecondOnTheTab`, `answeringTheTimeInTheSettingsTakesThePhonesPanelAway`, `theLineFollowsTheWallsTime`, `aRequestIsValidForTheHoldItWasMadeUnder` |
| the QR token for one more period (726) | the previous token is accepted for one timer rotation, with the limits of the ruling | 107f703 (README text 16883f2, a322125) | Playwright `a name typed past one rotation of the QR still pairs, and the wall gets the typed name`, `a name typed past two rotations of the QR is refused, and nothing is paired` (`tests/e2e/specs/pairing.spec.mjs`, run by the Playwright jobs) |
| time and zone (597, 598, 600, 613, 614, 633, 657, 675, 676, 680, 732) | a phone's time is tied to Windows' UTC so a change of zone does not move the wall; the questions after a change of zone; a per-run correction ends when somebody sets Windows; the mark outlives a confirmation; both zones read at Windows' own instant; nothing is written before this PC has saved something | f4c913d, 5301385, 4f18ecd, a4dd9d5, b06fea1, df43c2d, 892bfaf, 6243081, ee7ff5d, d38d656, 0e8468c | ctest `theFileHoldsTheTieAndWhatAnOlderAppAdds`, `theQuestionOfAChangedZoneIsOnTheDiskAtOnce`, `aPerRunCorrectionEndsWhenSomebodySetsWindows`, `windowsRepairedUnderAPerRunCorrectionIsAskedAboutAtWindowsTime`, `theMarkOutlivesAConfirmationInTheSameRun`, `everyConfirmationAfterAChangeOfTheZoneIsAskedAboutOnceAtALaterStart`, `anOlderAppShowsTheSameTimeAfterARollback`, `aZoneChangeDuringAFirstRunWaitsForTheFlush`; ci step "Time zone change on the runner (ruling 600)" and its self-test `test_a_run_that_does_what_it_should_passes_and_prints_every_number`: runner result in run 50587881332 above |
| the time tab and the phone page's time words (637-640, 681-684, 696, 697, 739-742, 766, 768, 710, 769, 775, 737, 738) | the time tab's rows by state with the Windows dialog behind a button; the page says "doubt", "unavailable" and the number as a link in the glossary's words | 60c0c04, 71d0adc, d755f95, 7acd796, b8d4698, 61249cb, c115339, dc3159b, be2c41c, c0f6ed9, 41d97d4, 39a45be, b71a08b, 9246136, 806ddfe, 7cb4d9e, aff808c, f81d704, c70c327, eb4a894, 4d3cf6c, 4483bb9, 862dfb0, 7304815 | goldens `timeScenes`, `timeTabUnset` (job `goldens`); Playwright `clock in doubt: no ticking countdown, no highlight, the sentence and the banner of the shared rows`, `ruling 739: the number is a tel: link with plain digits ...`, `ruling 766: a single group of 7 to 15 digits in the contact is a link ...`, `the page has no «مواقيت» and no «شبكة المسجد» left, in html, css and both scripts`; python `test_the_old_promise_is_gone_everywhere_it_was_quoted`; ctest `aTimeInDoubtAsksEvenWhenThePhoneAgrees` |
| hints and the support line (545, 558, 559, 629-631, 651, 753, 754, 759-763) | every error's hint in the glossary's words; the support line's two forms; a number written with spaces is drawn in the order typed | a0a1542, 7c7a987, 391a9b8, 84c64da, 6943403, d50f7b7, 43a2963, 7dcd101, 008bb5a, db2b0d5, 86151ae, be71909, 4483bb9, cacda7e, 862dfb0, 3169179, 7304815, 04d526d | ctest `theMessagesThatPointToSupportAreTheVectorsList`, `noHintSendsToTheSupportItself`; the telephone rule's shared file `remote/protocol/vectors.json` (read by the wall's and the page's tests); goldens `error-toast-contact-*`, `error-toast-none-*` (ruling 782) |
| ruling 807 | the overlay asks `trustOf` whether a reading is Unset | 122f1a6 | ctest `theTimeStillWrongSentenceFollowsTheLevelAndTheZoneBit` |
| ruling 809 | each file on the raw-clock list may read it only as often as the list says, per file | 512a7c9, e4a2ec8 | `bash tools/ci/hygiene.sh` and its self-test `tools/ci/test/hygiene.tests.sh` (job `linux`, step "Hygiene"); the check by line or by call site is not built (1.0.5, ruling 809) |
| ruling 811 | the quit dialog reads the contact when it opens, not kept from the start | 21a2c8b | ctest `theQuitDialogReadsTheContactWhenItOpensNotWhenTheAppStarted`; the parameter form is on the 1.0.5 list |
| ruling 812 | a reinstall over an installed wall keeps the settings; the catalogue's shared hint for a damaged app file | f9278ad, f799a1e, 6ec9912 | ctest `theDamagedAppFileHintsSayHowToReinstallAndWhatIsKept` (`tests/unit/errors/test_errors_catalogue.cpp:594`); the settings kept by `tools/ci/installer_lifecycle.ps1:121` ("user data untouched", job `windows`) and `tools/ci/wine_installer_test.sh:88` (`data_intact`, job `wine-installer`), both older than 1.0.3. These commits do not name that test themselves; the reviewer's entry-by-entry reading is not in `docs/` (see "What is not closed") |
| ruling 815 | the 24 hours of the note count only the time the row is drawn; saved on a clean quit | 7ac5f0d, 51b3a6b, 2d695ed, 31876e2 | ctest `aDayUnderATimeWarningLeavesTheNoteDueInFull`, `onlyTheDrawnMinutesCount`, `aCleanQuitSavesTheShownTime`, `aCleanQuitSavesTheShownMinutesOfTheNote` (the `aboutToQuit` hookup, 2d695ed, 31876e2); the limit left is in RESIDUAL-RISKS (a screen switched off by hand) |
| rulings 816, 834 | the update row says «تم تحديث التطبيق بنجاح», which needs no vowel marks (62eff05 first wrote it with them, 5fe4e85 changed it), and the notes' pictures | 62eff05, 5fe4e85, 6972907 | goldens `security-file`, `updated`, `rolled-back` (approved in ruling 834) |
| ruling 817 | the security-file row: its sentence, shown only after the quiet re-read has failed, in the warning colour, in the order restore incomplete, security file, restore warning, rolled back, updated, and never pushing out a time warning | 3722838, 336b4f7 | as UX-B6 |
| rulings 818, 819, 822 | the undo toast names its row; the resumed deck's line | effe77e, a3e9d37, 15527ff | as UX-D22 and UX-B4 |
| ruling 820 | `regions.read_failed` gets its entry, code 4107, with the shared hint | 738a747 | ctest of the catalogue (`tests/unit/errors/test_errors_catalogue.cpp`) |
| ruling 821 | the save error's hint reads as ruled (the part for 1.0.3) | 32b50d1 | ctest of the catalogue; the part for 1.0.4 is in the list below |
| ruling 838 | the unavailable prompts lose the tail of the hint; the gate says «حاول مرة أخرى» | 3ae1fb7, 13bf5fa | ctest `noHintSendsToTheSupportItself`; the two pictures `settings-gate-unavailable` and `quit-unavailable` (shots of `tests/visual/settings/test_settings_golden.cpp`): seen and committed in 13bf5fa |
| rulings 555, 556 | the flood run fails above 48 tries of one non-reader; three known clock risks named | bf6ee28 | python-driven flood suite (`tests/integration/remote/flood_suite.py`, `PINGS_TRIES_MAX = 48`) |

#### Moved to 1.0.4 and 1.0.5, each with the ruling that moved it

To 1.0.4 (ruling 424's "reading" release; the same items are in the open list at the end of `phase8/PHASE8-RULINGS.md`). Ruling 844 gives each of the slid items its release and none holds 1.0.3; ruling 845 puts the guide's lines 113 and 337 in 1.0.4.

- UX-D6's jump detection, deferred by ruling 377 and put in 1.0.4 by 601 and 802, and whether the last-seen stamp follows a corrected place (732 point 6).
- UX-D9 part two, the Arabic keys the app draws (646, 802).
- The layout list (708, 772, 773, 785, 788, 834, and 795's sentence of a failed write in the dialog's message slot): the message over the clock, the order of rows (the security-file band above the time warning, 834), the architecture lines, the callout gap, the place card's centring.
- The notice's warning colour not following the occasion's accent (835).
- The stick question opening on «لا» and appearing without pulling the stick, and its buttons centred by their ink (797, 799).
- Larger PIN keys at x-large on 720p (814, 837).
- The "restart the app" hint on a panel whose first button is "try again" (838).
- The terms work (775, 795, 821, 824): `hijri.correction_invalid`, `security.device_limit`, `security.auth_failed`, `slideshow.*`, `update.no_trusted_key`; the two forms of the verb «تغيّرت» and «يتغير» decided in one place (775); `remote/web/app.js:1008`, «لم يُعتمد الموقع على الشاشة. لم يتغير شيء.», which becomes «رُفض الموقع على الشاشة. لم يتغير شيء.» (791); the guide's lines 113 and 337, which tell the reader to write the support number joined and are rewritten when the guide can say that spaces are allowed (845).
- 45 hints reworded with shipped strings (631, 651); «الهاتف» at `index.html:208-210` (535) and the G01 page sweep («الهاتف» to «الجوال» in `remote/web`, `remote/server/protocol.cpp` and the e2e specs, in one commit with the wall's `TimeStepPhone` that quotes the page's button); the plural footer and the pairing steps in the plural (778, 780); the no-network line (794); numbers with a no-break space and an en dash (755).
- The golden tolerance bound, measured per region or by a smaller share (748); "not staging again" (668); the ledger's stamp naming the version (672, 689); the phone-set time under a zone warning (709); the auto-repeat rule (714); a request that survives a restart (717); the K1 measurement (718, 723); a process that cannot install (725); a stick overtaken by the feed (752).
- A field of its own for the `clock_behind` overlap, with the 1.0.4 protocol items (695); the body of the guide's time section cut by what was asked and what was never needed (790); the sentence of the Unset wall reached from a saved correction alone, and whether «تاريخ الجهاز» should read «التاريخ المعروض» (792); a middle size of the splash words for 1080 lines, which needs a third strip under the cap, noted for the next installer that changes the launcher and not promised (839).
- Ruling 844: `storage.corrupt` (1005) and `config.migration_failed` (6008) losing their instruction when their lines give way under a keypad (the «نسيت الرقم السري؟» button on the same panel is what there is until then); `core/errors/messages_ar.cpp:297` and `:329` gaining the five seconds of ruling 799; on the phone page F9, F11, F13c, F13d, F15, F16 and F17 of the page review, the L1 and L2 pairs of its later rounds (the standing selection, the text-size change, the box assertion), `l103-pair`'s L2 (the test of `busy` with the previous token, with lane P's next C++ change) and the `showArmed` scroll on old iOS and Chrome; in the settings A1 and A2 of 84b5d47 taken together; in the tooling the verdict counts (cold and warm runs) and the FAIL and Loc lines of a failed step.
- From the lanes' own notes (ruling 847): the "file damaged" hint of the `*.read_failed` entries is false on a sharing violation; a phone whose browser keeps no storage is told «الشاشة لا تعرف» after a drop, and an in-memory copy of the token would cure it; the limit line hidden while text is changing; an extra warning when the phone goes back to the opened text; `addImam` over 40 names is silent.

To 1.0.5 (ruling 425's "coherence" release): the city table, COH-R2, COH-S6, COH-S2 and the one source for the card (425, 488); the quit dialog's contact as a stored function with ruling 414's parameter (811); the raw-clock check by line or call site (809); one shared click guard for the three cards that ask, and the monotonic clock for the phone's two-tap gap, both 1.0.5 and not 1.0.4 (844; review of 13029eb).

### The sentences that rulings 733 and 748 ask to be written

**Ruling 733 (for the record of this gate).** The 60,000 random histories with no wrong time shown are evidence from a shim, not from Qt or Windows. **For the release notes of 1.0.3, in the second paragraph of «أسئلة الوقت الجديدة» (ruling 840, which corrects the draft's "or" to both conditions together, as ruling 732 point 1 has it):** «وقد تسأل دون حاجة قرب موعد تغيير التوقيت الصيفي، إذا كانت المنطقة الزمنية في ويندوز غير منطقة المسجد. في الأحساء لا يحدث ذلك إذا كانت المنطقة الزمنية في ويندوز صحيحة.» That is the sentence of ruling 733: Al-Ahsa with the right Windows zone meets none of points 1, 2 and 5 of ruling 732, so the first mosque is not told about cases it cannot have. The needless question needs both conditions together (Windows' zone not the mosque's, and summer time in both); it is not asked on either one alone. The notes are written at release, and the sentence is copied into them as ruling 840 words it.

**Ruling 748 (a known weakness of the pictures).** The golden comparison allows one pixel in a thousand of the whole picture to differ; at one size that let a reversed telephone number pass. Ruling 748 gives the cure to 1.0.4: it measures the noise first and then sets a bound that a short wrong text cannot hide under (per region, or a smaller share). Until then two things carry what the pictures cannot: a unit test for the order of every text that holds a number (the telephone rule's shared file already does this for the contact and the announcement), and the director's own look at each new or changed picture.

### The gate lines of the rulings (592, 635(a), 641, 659, 663, 716, 726, 783, 784, 781(b), 545, 568 with 624, 580, 581, 801, 806)

| ruling | the line | evidence at `f3d2023`, or to be read in the run of record |
|---|---|---|
| 592 | the way out exists on screen (`useWindowsTime` has a caller); every row of ruling 591's table is green or named by a ruling; the two OPEN tests of ruling 561 are rewritten, not deleted | caller `app/settings/settings_overlay.cpp:908`; ctest `aCorrectionInForceOffersWindowsTimeWithNoQuestionUp` (`tests/unit/settings_ui/test_settings_ui.cpp:4021`); the two rewritten tests, `aPhoneTimeConfirmedUnderAZoneWarningStaysRightOnceTheZoneIsFixed` (`tests/unit/time/test_time_source.cpp:1401`) and `aStampConfirmedUnderAZoneWarningAsksTheOneQuestionOnceTheZoneIsFixed` (`:842`); 5983d57 marked both OPEN (ruling 550) and 5301385 renamed the second. Ruling 591's table is read row by row in the run of record: to be read in the run of record |
| 635(a) | F1: the question's two bodies, the one for an unusable store no longer promises the phones; the guide's two lines; the line for 1.0.0-1.0.2 | the strings and the choice of body: d926288 (ctest `theResetQuestionSaysWhatGoes`); the line for 1.0.0-1.0.2 is in RESIDUAL-RISKS (the row citing ruling 635); the guide's two lines are at `docs/FOR-MOSQUE-OPERATORS.md:605` (the security-file row) and `:632` (the question says «نعم» also removes every pairing when the security file cannot be read); the tests in the run of record: to be read in the run of record |
| 641 | while the wall is Unset, no update and no weekly restart starts by itself; «install now» and the stick's «نعم» go ahead | d464d6f; ctest `anUnsetClockNeverRestartsTheWallByItself`; the case of a confirmed phone time over a dead battery is `aConfirmedPhoneTimeOverADeadBatteryNeverArmsByItself`; the whole set of tests of ruling 641 in the run of record: to be read in the run of record |
| 659 | staging a version already staged does not move a valid stamp; a stamp is never replaced by a worse one | c9e4346; ctest `aVersionStagedAgainKeepsItsStamp`; the sentence for walls on 1.0.0-1.0.2 is in RESIDUAL-RISKS and in the handover; the guide's line is at `docs/FOR-MOSQUE-OPERATORS.md:505` (a wall switched off every night may not install by itself, in 1.0.0 to 1.0.2: use «تثبيت التحديث الآن», the stick, or leave it on one night); the release notes are written at release and were not available |
| 663 | the text dialog measures itself; buttons and field are never cut; a message stays and hint lines go | bc07ac2; ctest `theTextDialogFitsTheWindowAtEveryWindowAndTextSize` (`tests/unit/settings_ui/test_settings_fit.cpp:176`), corrected by 6bd30cf to measure at the size its row names: its x-large cells are to be read in the run of record (first real result) |
| 716 | the settings do not say an update "will install" when automatic updates are off | 7c6ad87; ctest `theUpdateLineFollowsTheSwitch`; the fit test and the picture at three sizes: to be read in the run of record (the director's look at the picture) |
| 726 | the previous QR token for one more period | 107f703; the two page tests named above, in the Playwright suites; to be read in the run of record |
| 783 | the write after an update or a changed zone is measured and does not hold the first frame back; numbers in this record | bd504f5, 0c6e54c, 69ea10a, bf956f7; numbers of run 50587881332 above; the numbers of the SHA of record (47892d8) are above: medians 8 ms and 6 ms |
| 784 | the write is timed where it happens; back to the director if the median of three exceeds 200 ms or any one 500 ms on a quiet runner | 0c6e54c; the largest write measured so far is 31 ms (run 50587881332); on the SHA of record the largest write is 22 ms |
| 781(b) | one pass over the owed risk lines against RESIDUAL-RISKS on `rebuild`, each found or named as dropped by a ruling | read at `f3d2023`: found in RESIDUAL-RISKS, section ح or the rows of section ج: 588, 598 (narrowed by 732 points 2 and 6), 600, 601, 613, 614 with 550, 565, 657 and 675, 677 with 732 point 3, 732 points 1, 2, 5 and 6, 634 (the forgotten-PIN card), 725. Waiting items: 732 point 4 (676) and 725's clause are present. Not present and not named as dropped, because no ruling asked for them in the owed list: 717, 668, 709, 689 (they are on the 1.0.4 list instead) |
| 545 | R-b is complete (schema, README, server carrier and log event, panel, toast, page text) or 1.0.3 is not tagged | the carrier keeps `ackOnly` (`remote/server/commands.cpp:507`); the event `time.acknowledged` apart from `time.confirmed` (`remote/server/remote_server.cpp:818-819`); the panel's title and sentence (`app/settings/strings_ar.cpp:233-234`, `app/settings/time_confirm.cpp:145-146`); the toast (`app/settings/feature.cpp:109`, `Str::TimeAckApplied`); ctest `anAckOnlyQuestionWhoseShownTimeMovedIsExpiredNotConfirmed` (`tests/integration/remote/test_remote_server.cpp:1422`) and `aReplacedAckOnlyQuestionLeavesNoStaleAckOnly` (`:1446`); the page text on a small offset is closed by ruling 808 (ruling 791: the sentence is true at any offset). Commits 4483bb9, cacda7e. The schema and the README were not re-read for this row |
| 568 with 624 | the health guard: an Unset wall is healthy, and a wall with no prayer data is not (both halves, tests) | ctest `anUnsetWallIsHealthyFromTheFirstTick` (`tests/unit/integration/test_int_app.cpp:1226`) and `aBrokenInstallIsNotHealthyWhileTheClockIsUnset` (`:1236`); commit 11b1db2; the tests pass in the run of record |
| 580 | the SHA of record shows `START GATES: MEASURED, PASS`, the release check reads it, and this record carries that line for every gate run | the release check: `tools/ci/check_start_gates.py` (run from `.github/workflows/release.yml`), commits 7267007, 5ec4548, 292bbc6, 5d3dbb6, 9c6cba2; the lines of the lane runs are in the table above; the line of the SHA of record is above, and the check accepts it |
| 581 | the support number's digits drawn in the order typed, on the wall and on the phone; one golden of the toast with a number in three groups at three sizes | commits 84c64da, 3839e43, 04d526d, d6fef72; ctest `keepPhoneNumbersFollowsTheSharedVectors` (`tests/unit/app_shell/test_app_text.cpp:106`), `theToastContactLineKeepsEachNumberInItsTypedOrder` (`tests/unit/app_shell/test_app_contact_order.cpp:48`); Playwright `ruling 739: the number is a tel: link with plain digits ...`; goldens `error-toast-contact-*` (ruling 782); the sweep of other places that show digit groups was not re-read for this row |
| 801, UX-D1 | UX-D1 with ruling 535's settings toasts | the UX-D1 row above; the x-large text dialog: to be read in the run of record |
| 801, UX-D8 | the wall's row for the notice after an update or a rollback | the UX-D8 row above |
| 801, exit codes, event table, package rules | the exit codes with the event table (448), then the package rules (446, 447) | the two rows of the coherence table above (exit codes and event table; package rules); their results are read in the run of record |
| 801, UX-D5's ci step | the ci step for `control.exe timedate.cpl` above the wall | the UX-D5 row above (590c65b, b5e4b2f): to be read in the run of record |
| 801, UX-C16 | the tap on the banner over a doubtful clock opens the time card in view with its button focused and proposes nothing | 51e2af8, a8aad79, 13029eb; the UX-C16 row above |
| 806 | the reconciliation is finished before the gate is read: the mentions each with a closing commit or "none", the guide, the card, the handover page and the release notes read against the screens, the status column brought up to date | the status column of `phase8/UX-AUDIT-TABLE.md` and this section are at `f3d2023`; ruling 846 closes 806 by the critic's reading on two conditions: the mends committed and confirmed by the critic's diff (`e21ab1c..9ae7663`, the last one closed by ruling 847): met; who read the guide and the card against the final pictures: a reviewer (sonnet/high), named in the line "the guide, the card, the handover page and the release notes read against the final screens" above |

Ruling 846: the ten rulings that the coordinator names (545, 568 with 624, 580, 581, 695, 775, 790, 791, 792, 801) are accepted as present in the product or moved by a ruling, as the critic found; 695, 775, 790, 791 and 792 are on the 1.0.4 list above.

### What is not shown

- Nothing here was measured on a mosque's PC, on Windows 7, on a slow disk or with a real phone. The special starts (rulings 783, 784) are the runner's disk, not a mosque's.
- The online update on the real feed from 1.0.2 to 1.0.3 is shown only by the rehearsal of the gate: run `50683294585`, both walls PASS, on GitHub's Windows runners and not on a mosque's PC.
- A download cut in the middle and «install now» on the real feed stay as in RESIDUAL-RISKS (rulings 262, 263, 528).
- The tests named in this section were read, not run. The 60,000 histories are the shim's (ruling 733 above).
- The first paint with the picture doubled (screens from 1920x1440) is not measured by the start gates (ruling 839, sentence above). The splash words' own gates, size and fourth-wait screenshot are not shown until the run of record.

### Verdict of 1.0.3

**PASSED (ruling 852, the director, read once after the walls).** SHA of record `47892d8b7de03afd7b03300248a87be20eceb9e7`, tag `v1.0.3`, never moved.

Every step of ruling 536's gate has its evidence above: all lanes reviewed and landed; ci 16 of 16 on the SHA of record (run 50627815657, attempt 1; 50620529846 and 50630744361 also 16 of 16); `START GATES: MEASURED, PASS` in two runs and no `MEASURED, FAIL` in any; the acceptance of record with 0 failed, 0 waiting, 0 not run; soak B 9 of 9 over 5.0 hours; the guide, the card and the notes read against the strings and the final pictures and mended (rulings 846, 848); this table; signed locally with key A and published; the published-release check; both rehearsal walls (1.0.2 by the delta package, 1.0.1 by the full package) in the scheduled run 50683294585.

The list "What is not closed at f3d2023", read line by line at the SHA of record:
- the splash words' three conditions (rulings 832, 839): met (567,808 bytes; MEASURED, PASS; the fourth wait's picture looked at, both lines whole). The splash that was found under another window (ruling 849) is fixed in 0b2f47b and 032cb0d and shown by `kill-hang`: `launcher.exe` in the middle at every look of waits 1 to 4.
- UX-D5's proof: closed. The step "Date and time window in front of the wall" and its self-test are steps of the `windows` job with no `continue-on-error`, and that job is green in the run of record.
- ruling 663's first real result, ruling 815's clean-quit test, and every cell above that says "to be read in the run of record": each names a test or a step of ci, and ci is 16 of 16 on the SHA of record. They are read as green on that ground; no cell was opened one by one.
- the launcher lanes' "accepted on condition": every condition was a result of the run of record, and each is green there (exit codes and event table, package rules with the published 1.0.0 to 1.0.2, the splash fix, signing).
- the release notes: published with the release, not under `docs/`; approved in ruling 840 with their corrections.
- **still open: ruling 812's second condition.** No record shows that the entries which take the shared hint «ملف من ملفات التطبيق تالف…» were read one by one. What a wrong entry costs: someone is told to reinstall when it was not needed; the settings are kept (shown by the installer tests). It does not take the sentence below away. It is the first item of 1.0.4, with ruling 847's known false case (a sharing violation).

None of the four things ruling 842 rests the sentence on has dropped (the time hole closed, the installer's path rules, the event table, the splash that stays up with its words). So the sentence stands: **1.0.3 is the first release advised for a mosque.** It is true of a wall installed with the 1.0.3 setup file. A wall that reaches 1.0.3 by the online update or the stick keeps the launcher it was installed with (ruling 451): no words under the picture, and the desktop between tries.

What this verdict does not say: nothing was measured on a mosque's PC, on Windows 7, on a slow disk or with a real phone; the walls are GitHub's runners; the tests were read, not run, for this table; "What is not shown" above and RESIDUAL-RISKS stand as written.

## 1.0.4 gate: record and reconciliation

- SHA of record `4f8d413f`, tag `v1.0.4`. Ci run 50829172727, attempt 1, 17 of 17 success; the release's own checks accept its start gates and its clock-set verdict (both MEASURED, PASS); acceptance 0 failed, 0 waiting.
- Soak B: run 50847699994 on the same SHA, 5 hours, 9 of 9 PASS (0 restarts, memory +0.41 MB, 4784 of 4784 phone commands).
- Review: critical-reviewer APPROVED, no blocker or major in the code; six wording findings in the release notes, all applied. Gate: ruling 875.
- Release run 50905222877 success; signed offline with key A (key B refuses, as expected); published 2026-12-22 05:22 UTC. Published-release check: all 7 files downloaded from the public URLs equal the signed ones, signatures and feed OK, both packages answer a range request with 206. The published card differs from the repository's only in line endings (CRLF), as in 1.0.3.
- Both rehearsal walls PASS, in the nightly run 51176116032 of 2026-12-23 (started 00:36 Riyadh): 1.0.3 to 1.0.4 by the delta package, armed 02:00:10; 1.0.2 to 1.0.4 by the full package, armed 02:00:55. Both armed by the window rule, confirmed the trial, had no rollback, and left `config.json` unchanged. On GitHub's Windows runners, not on a mosque's PC; a download cut in the middle and «install now» on the real feed are not shown (rulings 262, 263).

### Reconciliation of 1.0.4 (rulings 853, 870, 873)

State of the tree at `5d90bb5c`, the tip of `l104-int`, read against the 112 rows of the reconciliation (the 75 numbered rows of the 1.0.4 list, the 30 sub-ids of its row M1, and M2 to M8; rows 73 and 77 are not in it: 73 went to the list of the unsure, 77 was deleted). Ids of the form `M1 B8` are the audit table's own ids (`UX-B8`), named as ruling 856 splits them. States:

- **CLOSED**: built or decided in 1.0.4 (or before it, where the row says so), with its commit or ruling.
- **MOVED**: moved to 1.0.5 by a ruling of 1.0.4 before the reconciliation (853 to 872), with that ruling.
- **RODE**: no commit and no earlier ruling moved it; ruling 873 sends it to 1.0.5.

**Count: 112 rows, 63 CLOSED, 40 MOVED, 9 RODE.** The numbered rows are 75: 37 CLOSED, 29 MOVED, 9 RODE; the M1 sub-ids are 30: 19 CLOSED, 11 MOVED; M2 to M8 are 7, all CLOSED. Three rows changed state after the first read: row 13 was read as not done and is CLOSED by `3ae1fb78` (ruling 838, in 1.0.3; the reviewer refuted the first reading); row 21 (the goldens) is CLOSED, regenerated once in `5d90bb5c` (ruling 872); row 63 is CLOSED with the record line below. Rows 14, 15, 17, 19, 23 and 75 ride (ruling 873; row 19 is lane D's), and so do rows 61, 62 and 74.

**Phone-label fit round (F6, D1, F14, F15, E1): all green, ruling 873 (1), commit d8a96a6b.** Fixed by layout (stacking rows, wrapping inside buttons, `min-width: fit-content`, the goto and field rows no longer widen the page, `.sr-only` margin removed); `tests/e2e/specs/fit.spec.mjs` proves each at 320 and 360 px, 100 % and 200 % text, Chromium and WebKit. F14/F15 fit by wrapping (the armed text takes three lines), so 858 point 7's fallback is not taken: 858 conditions it on "does not fit" and names no line count. Reviewer: APPROVED. Nothing goes to lane W from this round; the residual is "not tried on a real phone" (RESIDUAL-RISKS).

**Row 63, record line.** The cold app gate measured medians of 5725, 2709 and 3057 ms against the bound of 10000 ms, in three runs (50696044827 on `l104-int`, 50694931677 and 50693140599; one was flagged noisy). The 9278 ms of the noisy 1.0.3 run (50620529846) was not reproduced. This is the gate-record sentence that ruling 851 point 2 asks for; the watch item closes with it.

| row | what | state | evidence (commit or ruling) | where it went |
|---|---|---|---|---|
| 1 | plural footer «اضغطوا %1» to the singular | CLOSED | 424e8ffa | closed in 1.0.4 |
| 2 | pairing steps to the singular | CLOSED | e378bca6, 85ac03f2 | closed in 1.0.4 |
| 3 | two plural support lines to the singular | CLOSED | 85ac03f2 (pairing), 3d7ee576 (wall) | closed in 1.0.4 |
| 4 | step 1 «بنفس شبكة الواي فاي» to G38 | CLOSED | e378bca6 | closed in 1.0.4 |
| 5 | G01 page sweep «الهاتف» to «الجوال» | CLOSED | f919746d (page and protocol), e378bca6 (wall TimeStepPhone) | closed in 1.0.4 |
| 6 | `remote/web/app.js:1008` «رُفض الموقع على الشاشة» | CLOSED | f919746d | closed in 1.0.4 |
| 7 | hints that need new sentences | CLOSED | eb0e8746 | closed in 1.0.4 |
| 8 | the shared «ملف تالف» hint read entry by entry | CLOSED | eb0e8746 (ruling 858 point 2, option A) | closed in 1.0.4 |
| 9 | «ملف تالف» on a sharing violation | CLOSED | eb0e8746 (`*.read_failed` entries and `legacy_import.city_table`) | closed in 1.0.4 |
| 10 | glossary lint fails on any hit, with the «منطقة المسجد»/«منطقة الوقت» rule | CLOSED | a6ff926c, 1dabba6b, a780b101 (ruling 872) | closed in 1.0.4; lint prints 0 hits in 0 of 92 rules, strict |
| 11 | the card quotes the changed strings | CLOSED | 26f2cbb1, c4c8294e (+ 86fc1163, 1666cbf0 for step 5) | closed in 1.0.4 |
| 12 | the past form «تغيّرت» against «يتغير» | CLOSED | none needed: ruling 858 point 5 keeps «تغيّرت»; «يتغير» stays as the glossary exception | closed in 1.0.4 by ruling |
| 13 | 45 hints that name the support | CLOSED | 3ae1fb78 (ruling 838, in 1.0.3; the reviewer refuted the runner's NONE) | closed (in 1.0.3). Open residual: when no contact is written, the hint's «اطلب من الدعم» and the line below it («اتصل بمن ثبّت الجهاز.») can name two different people; no ruling answers it |
| 14 | guide lines 113 and 337: the support number written joined | RODE | no commit; ruling 845 conditions it on row 19 (spaces allowed), which is not built | 1.0.5 (ruling 873) |
| 15 | guide time section cut to what was asked | RODE | no commit; ruling 790 waits for the first mosque's questions | 1.0.5 (ruling 873) |
| 16 | hint «المدير.» out of view in settings-time-unset | CLOSED | c111c749 (red test cc17828a) | closed in 1.0.4 |
| 17 | time and date shown in two forms on one screen | RODE | no commit; `wallStamp` and `formatWall` unchanged; no ruling answers S1's proposal | 1.0.5 (ruling 873) |
| 18 | help line cut through its letters at the list's end | CLOSED | c111c749 (red test cc17828a) | closed in 1.0.4 |
| 19 | numbers joined with `text::keepPhoneNumbers` at the remaining sites (confirm card, evicted title, phone port) | RODE | no commit; the named sites are untouched | 1.0.5, lane D's (ruling 873 point 4) |
| 20 | message over the clock and «القائمة» | MOVED | 9ec7569b reverts 2G; ruling 871 B: the keep-clear interface and Test A ride, the toast keeps its 1.0.3 width | 1.0.5 (rulings 871, 870 rule 8); the open case is in RESIDUAL-RISKS, section ط |
| 21 | M-G2 layout work and the goldens regenerated once | CLOSED | 5d90bb5c (ruling 872); the layout code merged as a285353a | closed in 1.0.4 |
| 22 | arch under the Unset sentence; centre the place card | CLOSED | aae979b6 (test 9e8def38): the wall half, the mihrab is not drawn behind the unavailable sentence (ruling 772) | closed in 1.0.4 for the wall half; the card half (ruling 773) moved to 1.0.5 by ruling 871 A (0c7670b7) |
| 23 | callout gap | RODE | no commit; no ruling beyond 785 | 1.0.5 (ruling 873) |
| 24 | order of rows in the crowded wall | CLOSED | b644cf30 (rulings 834, 859 B2, 860) | closed in 1.0.4 |
| 25 | the notice's colour does not follow the occasion | CLOSED | 80287db4 | closed in 1.0.4 |
| 26 | buttons centred by their ink, kit-wide | MOVED | d29e92be reverts the kit part of 08703238 and e4ece4c6 to c70cd705's | 1.0.5 (ruling 870 rule 8); the usb_prompt buttons are the same row |
| 27 | the stick question whose body says every pairing goes opens on «لا» | CLOSED | 289e6e2f (red test 92527746; ruling 759) | closed in 1.0.4 |
| 28 | the stick question appears without pulling the stick | MOVED | ruling 872: lane C keeps rows 27 and 30 | 1.0.5 (ruling 872) |
| 29 | larger PIN keys at x-large on 1280x720 | MOVED | ruling 872 | 1.0.5 (ruling 872) |
| 30 | storage.corrupt and config.migration_failed keep their instruction under a keypad | CLOSED | b7aba175 (also 163c9c14, 791617b0, 24b629c5) | closed in 1.0.4; the leftover at x-large 1280x720 is in RESIDUAL-RISKS (2c7ab3f5) |
| 31 | «أخرج الفلاش ثم ركّبه بعد خمس ثوانٍ» | CLOSED | eb0e8746 | closed in 1.0.4 |
| 32 | Arabic keys drawn by the app (UX-D9 part two) | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 33 | failed-write sentence in the text dialog's message slot | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 34 | the dialog knows the PC has no network | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 35 | the limit line hidden while the text changes | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 36 | warning when the phone goes back to the opened text | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 37 | `addImam` over 40 names is silent | MOVED | ruling 872: lane D whole | 1.0.5 (ruling 872) |
| 38 | a row above the update panel moves the followed area | CLOSED | fc72e5b3 (red test 86bc7d25) | closed in 1.0.4 |
| 39 | Enter on «install now» out of view installs unseen | CLOSED | fc72e5b3 (red test 86bc7d25) | closed in 1.0.4 |
| 40 | phone page F9: hint and 15 s on one-word errors | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 41 | phone page F11: tab labels capped; the 200 % view | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872); the E1 fit defect of the same tab is in the fit round below |
| 42 | phone page F13c, F13d: G05, G16, G46 and R-SHD words | CLOSED | f919746d (lane S2, 62 rows); the lint covers G05, G16, G46 with 0 hits | closed in 1.0.4; R-SHD is not lint-checked and was not verified |
| 43 | phone page F15: the refresh word at 12.8 px | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 44 | phone page F16: `page.clock` in the tests | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 45 | phone page F17: hint beside the announcement box | MOVED | ruling 872: F16's element goes with lane W, and its sentence is not shipped without it; the string is absent from the tree | 1.0.5 (ruling 872) |
| 46 | phone page: cap endToast's 5 s re-asks | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 47 | phone page: a second drag over a selection hides the message | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 48 | phone page: a text-size change gives no event (ResizeObserver) | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 49 | settings test: A1 asserts the screen, not the box | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 50 | `showArmed` scroll on old iOS and Chrome | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 51 | a phone whose browser keeps no storage (critical row) | MOVED | ruling 872: lane W whole, named by the director's own ruling; no W commit | 1.0.5 (ruling 872) |
| 52 | pairing: test of `busy` with the previous token | MOVED | ruling 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 53 | UX-C5: the typed-address fallback, larger and grouped (critical row) | MOVED | rulings 856 and 872: lane W whole; no W commit | 1.0.5 (ruling 872) |
| 54 | the ledger's stamp names its version | CLOSED | 9fdc6c79 (tests b703a88d, 6b5bd889) | closed in 1.0.4 |
| 55 | "not staging again": hash check of `staging\` on the worker | CLOSED | 5210a621 (tests 1b77a14b) | closed in 1.0.4 |
| 56 | a stick's «نعم» survives a restart | CLOSED | c5607b19 (tests 5d41eca1; follow-ups 0fd33a17, 6cb88565) | closed in 1.0.4 |
| 57 | a stick's «نعم» overtaken by the feed | CLOSED | a5a8ce4d (tests 481a5a7e) | closed in 1.0.4 |
| 58 | a process that cannot install says so | CLOSED | 4c51b75c (strings ac43019a, ruling 855 Q8; tests 5bd3c74b) | closed in 1.0.4; the true reason behind «غير مُعدّ على هذا الجهاز» stays with 1.0.5 in RESIDUAL-RISKS (ruling 855) |
| 59 | K1: Enter after a native dialog (real Windows) | MOVED | ruling 872: T keeps rows 61 to 63 and 65 only | 1.0.5 (ruling 872) |
| 60 | auto-repeat rule (714) | MOVED | ruling 872 | 1.0.5 (ruling 872) |
| 61 | splash: always-on-top window and a foreign window from boot with an app that never worked (critical row) | RODE | run, not measured: the only always-on-top code is the brief topmost in `launcher/win/splash.cpp`; no acceptance check for a never-healthy app; `l104-t` holds no commit | 1.0.5 (ruling 873). RESIDUAL-RISKS, section ح, the row of ruling 849, says both cases are unmeasured (ruling 873 cites it as row 144; it is line 147 of the file at 5d90bb5c). Measured after 1.0.4 on `l105`, stage `splash-cases`, ci 50985701420: closed by ruling 876 |
| 62 | splash look on Windows 7 and 10 (critical row) | RODE | run, partly: splash pictures on windows-2022 only; wine win7 takes no picture; no Windows 7 or 10 look | 1.0.5 (ruling 873). Same RESIDUAL-RISKS row as row 61. Still open: a picture under Wine only (ci 50985701420), no look on a real Windows 7 or 10 (ruling 876) |
| 63 | cold-start margin on a noisy runner (critical row) | CLOSED | record line below; ruling 851 point 2 | closed in 1.0.4 with its record line |
| 64 | start gates record the cold and warm run counts | MOVED | ruling 872; no commit adds `MIN_PAIRS` or the run counts | 1.0.5 (ruling 872) |
| 65 | failing Qt test lines printed | CLOSED | 85e454b6 | closed in 1.0.4 |
| 66 | golden tolerance, measured per region | MOVED | ruling 872 | 1.0.5 (ruling 872) |
| 67 | golden tolerance, the fourth form (settings-update titles) | MOVED | ruling 872 | 1.0.5 (ruling 872) |
| 68 | time: jump detection, the rest of UX-D6 (critical row) | CLOSED | b4dfc54b (Phase 0), 9fbee2df (Phase 1), c71c9c86 (Phase 2); ruling 854 holds 1.0.4 to Phases 1 and 2 | closed in 1.0.4; Phase 4 (row 74) rides |
| 69 | the last-seen stamp follows a corrected place | CLOSED | 9fbee2df (tests af3da7d3) | closed in 1.0.4 |
| 70 | a phone-set time counts down under a zone warning | CLOSED | c71c9c86 (wall), dfa2e477 (page) | closed in 1.0.4 |
| 71 | protocol field for the `clock_behind` overlap | CLOSED | dfa2e477 (`dashboard.countdown`, `prayer.reason`; v stays 1; tests 37920b3c) | closed in 1.0.4 |
| 72 | the Unset wall reached from a saved correction alone | CLOSED | 424e8ffa (the sentence), 9436f92d (selector dropped) | closed in 1.0.4. Not verified: the wall's own Unset sentence (`clockUnsetSentence`) still reads only the tail, so ruling 858 point 4's one sentence for every Unset state is unrecorded there |
| 74 | prayer names: one table for wall, phone and core (critical row) | RODE | no commit; the names are still held in `app/wall/wall_strings.cpp`, `app/settings`, `app/tracker`, `core/config/diff.cpp` and `remote/web/app.js`; it rode by ruling 854 (Phase 4), no wrong name is known | 1.0.5 (ruling 873). Built after 1.0.4 on `l105`: 7009189f (pins 5d0aa9b7, e3e78802) |
| 75 | glossary C4: one label table for the config fields (COH-C4) | RODE | no commit; the words half is done (ten labels, 424e8ffa, ruling 858), the structural half is not | 1.0.5 (ruling 873) |
| 76 | a middle size of the splash words for 1080 lines | MOVED | ruling 853 point 2: not built, not promised | 1.0.5 (ruling 853), for the next installer that changes the launcher |
| M1 B8 | UX-B8: daily prayer times are small | CLOSED | 54cdd552 (2A), 4243c41d (red tests), 9cee8fba (Phase 3 painter) | closed in 1.0.4 (a holder) |
| M1 B9 | UX-B9: text size capped by the layout | CLOSED | 54cdd552, 890a3776 (12 h at x-large draws at least 1.10 times kibar) | closed in 1.0.4 (a holder) |
| M1 B10 | UX-B10: warning rows take space first | CLOSED | 54cdd552, 4243c41d | closed in 1.0.4 (a holder); its named residual R4 is in RESIDUAL-RISKS, section ط |
| M1 A1 | UX-A1: the guide inside the installer | MOVED | 1702e3dd (the card and its Start-menu shortcut, ruling 863); the guide part moved by 82e2dc53 | closed for the card; the full guide inside the installer is 1.0.5 (ruling 863) |
| M1 A6 | UX-A6: no first-run screen says how to answer | MOVED | ruling 856, 872: lane D, after the keys | 1.0.5 (ruling 872) |
| M1 A7 | UX-A7: no ignore period after a card | MOVED | ruling 856 (with 844's shared click guard) | 1.0.5 (ruling 856) |
| M1 A8 | UX-A8: onboarding text is small | MOVED | ruling 856: the small size is app-wide | 1.0.5 (ruling 856) |
| M1 A9 | UX-A9: mixed names in the installer | CLOSED | 87453a7a (installer rows 14.1 to 14.8) | closed in 1.0.4 |
| M1 A10 | UX-A10: no «installation done» message | CLOSED | c494aa5e (test bd368665; rulings 858 point 3, 863) | closed in 1.0.4 |
| M1 A11 | UX-A11: the firewall question asked every time (= M7) | CLOSED | 46b329ae (test 5b991f4b; ruling 855) | closed in 1.0.4; M7's interactive check is an owner offer |
| M1 A12 | UX-A12: first run never asks the mosque name | MOVED | rulings 856, 872: lane D, after the keys | 1.0.5 (ruling 872) |
| M1 A13 | UX-A13: default-location warning names only F3 | CLOSED | 3d7ee576 (wall row 10.6) | closed in 1.0.4 |
| M1 A14 | UX-A14: coordinates wording; save error without a next step | CLOSED | aa249516 (onboarding rows 1.8, 1.17), eb0e8746 | closed in 1.0.4 |
| M1 B12 | UX-B12: wall instructions name only F3 | CLOSED | 3d7ee576 (wall rows 10.1 to 10.4, 10.6) | closed in 1.0.4 |
| M1 B13 | UX-B13: contrast of the next-prayer label | CLOSED | 80287db4 (2C tokens), b467fa6a (red tests) | closed in 1.0.4 |
| M1 B15 | UX-B15: the menu pill covers the corner | CLOSED | 3e6c158c (2A), b8b85f7a (1C), 4e6c4371 (ruling 864) | closed in 1.0.4 |
| M1 B16 | UX-B16: «الصلاة القادمة» can name الشروق or الليل | MOVED | 0c7670b7 (ruling 871 A: no new string in 1.0.4) | 1.0.5, with the owner's Q4 offer (ruling 871) |
| M1 B18 | UX-B18: reading-screen instruction | MOVED | 5269f514 (the words; row 7.1 not re-checked in the tree) | the words closed in 1.0.4; the size part is 1.0.5 (ruling 856) |
| M1 C13 | UX-C13: one concept, three names | CLOSED | f919746d, 85ac03f2 | closed in 1.0.4 |
| M1 C14 | UX-C14: «امسح رمز QR» | CLOSED | f919746d, 85ac03f2 (ruling 858 point 7) | closed in 1.0.4 |
| M1 C17 | UX-C17: after opening a dua the page stays on the library | MOVED | ruling 872: lane W; no W commit | 1.0.5 (ruling 872) |
| M1 C18 | UX-C18: controls tab order and low-contrast disabled buttons | MOVED | ruling 872: lane W; no W commit | 1.0.5 (ruling 872) |
| M1 C19 | UX-C19: phone help lines at 13.6 px | MOVED | ruling 872: lane W; no W commit | 1.0.5 (ruling 872) |
| M1 D16 | UX-D16: month names | CLOSED | 3d59605, in 1.0.3 (ruling 856: done in 1.0.3) | closed (in 1.0.3) |
| M1 D17 | UX-D17: التطبيق against البرنامج | CLOSED | 46da6308 (help rows 3.x), 3d7ee576 (wall row 10.2) | closed in 1.0.4 |
| M1 D19 | UX-D19: selected library row | CLOSED | 08703238 (the library half; d29e92be kept it) | closed in 1.0.4 |
| M1 D20 | UX-D20: the menu pill fades to 45 % | CLOSED | b8b85f7a (the faded pill at 0.70, ruling 864 point 3) | closed in 1.0.4 |
| M1 D21 | UX-D21: the selected settings tab | CLOSED | a3102e81 (2D'), f28dabe4 (red test), 4c975e89 | closed in 1.0.4 |
| M1 D23 | UX-D23: settings viewport at 720p | MOVED | ruling 856: needs a measured viewport design | 1.0.5 (ruling 856) |
| M1 D24 | UX-D24: backup off greys two buttons without a reason | CLOSED | 424e8ffa (row 5.37, ruling 858 point 6) | closed in 1.0.4 |
| M2 | M2: phone page «ربط» to «إقران» | CLOSED | f919746d (0 «ربط», 3 «إقران» in the page) | closed in 1.0.4 |
| M3 | M3: the day-count formatter (G48) | CLOSED | 775e9514 | closed in 1.0.4; the countdown's hours and minutes are ruling 865 U3, a 1.0.5 line below |
| M4 | M4: «إيقاف» to «إيقاف التطبيق» in the menu and quit | CLOSED | a1d7ad86 (rows 6.x) | closed in 1.0.4 |
| M5 | M5: a cut-short settings file | CLOSED | 424e8ffa (the sentence), c75a239d (second signal, ruling 861 C) | closed in 1.0.4 |
| M6 | M6: the save error says try again first | CLOSED | eb0e8746 (errors catalogue, rows 13.x) | closed in 1.0.4 |
| M7 | M7: the installer looks at the firewall rules before asking | CLOSED | 46b329ae (test 5b991f4b) | closed in 1.0.4; its interactive check is an owner offer |
| M8 | M8: the glossary lint fails on any hit | CLOSED | a780b101 (ruling 872, lane L) | closed in 1.0.4 |

#### Moved to 1.0.5, each with the ruling that moved it

- The fit round's review minors (ruling 873 (1), d8a96a6b): `fit.spec.mjs` repeats the body's 20 px instead of reading it; `scrollW <= clientW` has no +1 tolerance; no spec guards the `.sr-only` change (`expectNoSidewaysScroll` allows 1 px); the coordinates `.row--field` inside the closed `<details>` and the goto row have no named fit assertion; `waitOutTwoTapGap` is imported unused; `.row--field` now splits space 4:1, so the city button is wider at every width (not clipped, unrecorded before).

Every row marked MOVED or RODE above is a 1.0.5 line, with the ruling in its row: lane D (rows 32 to 37, with UX-A6 and UX-A12, ruling 872), lane W (rows 40, 41, 43 to 53, UX-C17 to UX-C19, and F16's element, ruling 872), rows 28 and 29 of lane C (872), rows 59, 60, 64, 66 and 67 of lane T (872), rows 20, 22 (the card half), 26 and UX-B16 (rulings 870 rule 8, 871), UX-A7, UX-A8, UX-D23 and the size part of UX-B18 (856), the full guide inside the installer for UX-A1 (863), row 76 (853), and rows 14, 15, 17, 19, 23, 61, 62, 74 and 75 (873). The lines below are the ones that have no row.

- Ruling 865 U3 (the countdown helper): the wall writes the countdown's hours as «٢ ساعة». Its hours and minutes go on the one helper that the day count (G48) and the lock's minutes use, and the guide's quote at OPS:204 follows the wall. Not built in 1.0.4 (`app/wall/wall_format.cpp` and `wall_strings.cpp` are unchanged), so it is a 1.0.5 line.
- The subtitle orphan «خرائط الجوال» (K's screening, accepted in ruling 873): the words stand alone in the subtitle of the coordinates message. The screen and the fix are unrecorded here.
- K m3: a default-focused control that crosses the viewport's bottom is unpainted by the list's clip but stays focused, so Enter activates it unseen (ruling 691: a given focus does not scroll; `scrolledToAnswer` covers only the time answer and install). The reviewer first confirms that no control reached that way acts without a second question, else it returns to the director (ruling 873 point 6).
- K m4: `listClip` assumes an integer line pitch; a fractional line height could drift 1 to 2 px over several lines.
- T items 61 and 62 (the splash with an always-on-top window, a foreign window from boot, and the look on Windows 7 and 10): run in 1.0.4, not measured (61) and partly (62); they need two acceptance stages. RESIDUAL-RISKS, section ح, the row of ruling 849, says they are unmeasured.
- The reviewer's minor 2 (the review of the top-edge clip fix, `74da2652` and `f92118d7`): a tall row that is not a sentence and is cut by one edge is hidden whole. It is not a regression.
- The owner's offers, carried unchanged from the rulings into the handover written at the gate: O1, the sleep run (ruling 854); the power events on a real Windows and on modern standby (854, 867); M7's interactive check (855); and Q1, Q4 and Q5 with their pictures (859 B5, 871).

## 1.0.5 gate: record and reconciliation

- SHA of record `550f83c1`, tag `v1.0.5`. Ci run 51134022139, attempt 1, 17 of 17 success; `START GATES: MEASURED, PASS` (runner quiet, control cold median 456 ms); clock-set accepted; acceptance 0 failed, 0 waiting, no INCONCLUSIVE in the stage `front`.
- Two earlier runs of the same SHA, both kept: 51091070711 attempt 1 (16 of 17; `linux-asan (UTC)` was cut by its 90-minute limit after its last test had passed; start gates MEASURED, PASS, 394 ms) and attempt 2 (17 of 17, start gates NOT MEASURED, a noisy runner at 1477 ms, so the release would have refused it).
- The Windows 10 trials used the installer of attempt 1 (`e060e730`). Its `mithnah.exe` differs from attempt 2's in 29 bytes, all build times and the checksum; every other file is identical.
- Review: critical-reviewer APPROVED WITH MINORS (three log items, to 1.0.6). Gate: GO, with the signed update on Windows 10 as a condition of publishing.
- Soak: run 51106075364 on the same SHA. A: 730 simulated days, memory +0.05 MB. B: 5 hours, 9 of 9 PASS (0 restarts, memory +0.66 MB, 4784 of 4784 phone commands).
- Release run 51171654852 success; signed offline with key A (key B refuses, as expected).
- The signed update on Windows 10 (a virtual machine, 1.0.4 with the launcher of 1.0.3, the signed delta on a virtual USB stick): the wall came back whole, no taskbar, F3 without a click; the same after one forced end; `event=wall.front way=attached` both times.
- Published 2026-12-22 23:02 UTC, after the rehearsal of 1.0.4 had ended. Published-release check: all 7 files downloaded from the public URLs equal the signed ones, `releases/latest` is `v1.0.5`, the feed and both packages verify with key A, and both packages answer a range request with 206.
- Both rehearsal walls PASS, in the nightly run 51443727870 of 2026-12-24 (started 00:36 Riyadh): 1.0.4 to 1.0.5 by the delta package, armed 02:00:48; 1.0.3 to 1.0.5 by the full package, armed 02:00:51. Both armed by the window rule, confirmed the trial, had no rollback, and left `config.json` unchanged. On GitHub's Windows runners, not on a mosque's PC.

### Reconciliation of 1.0.5 (rulings 873, 874, 876, 877)

Every commit named here is an ancestor of `550f83c1` and not of `v1.0.4` (checked with `git merge-base --is-ancestor`).

| Row | What it asked | State | Commit |
|---|---|---|---|
| 61 | the splash beside an always-on-top window and a foreign window from boot | CLOSED, measured on Windows Server 2022 | 0bf07b34, 831a4ef1, 8753eb39 (ci 50985701420) |
| 62 | the look of the splash on Windows 7 and 10 | CLOSED for Windows 10 only (a virtual machine); Windows 7 stays open, with one picture under Wine | 77d9ef3c, and the trials of 2026-12-22 |
| 74 | one table of prayer names | CLOSED | 5d0aa9b7, 7009189f |
| 865 U3 | the countdown's hours and minutes agree with their number | CLOSED | 0a1981e7, e7d5ea16 |
| 877 A | after an update or a stop the wall stands whole, with the keyboard | BUILT; tried on Windows 10 only | 27cf2e77, b7369e3c, 4d78780f |
| 877 B | the splash covers the screen as it is now | BUILT; reaches a standing wall only through the installer | 01c65af9 |
| small lane | the undo line; «نعم، صحيحان» at the largest text; the pairing screen's last line; a disabled firewall rule; Edge's two warnings in the guide; the card's step 3 | BUILT | b0169cbb, 5e62368c, 84ba20e0, 533ff6d7, 9a29cd23, 321e32c6, e84914ac |

672, 689 and 717 were closed in 1.0.4 (the ledger). Every other row that the reconciliation of 1.0.4 marks "1.0.5" has no commit in this release and moves to 1.0.6 by the cut of ruling 874: lanes D and W, rows 14, 15, 17, 19, 20, 22 (the card half), 23, 26, 28, 29, 59, 60, 64, 66, 67, 75, 76, UX-A7, UX-A8, UX-B16, UX-D23, the size part of UX-B18, the full guide of UX-A1, and the lines below that table other than U3 and T items 61 and 62. New for 1.0.6: the three log items of the review, and the time limit of the `linux-asan` job.

## 1.0.6 gate: record and reconciliation

- SHA of record `ad2295932720bb9202783f7b0e49cbd5bf4e34a7` (branch `l106-settings`, 157 commits after `v1.0.5`).
- Ci runs 51525210293 and 51535406750: green, 17 of 17 jobs, attempt 1 each. Start gates measured on the second (PASS); clock-set and acceptance clean; memory 27.66 MB of 80, cold start 5492 ms of 10000, warm 254 ms of 1000.
- Soak A (two simulated years): green in run 51525235735, whose soak B ended at once because the installer was not uploaded yet. Soak B (5 h): green in run 51535028992.
- Windows 10 trials (2026-12-24, setup of ci 51525210293): clean install, F3 without a click, a forced end (back in about 1.6 s), three starts by logon, and the time set from the wall by keyboard alone with Windows at 1 January 2020, asked again after a restart: PASS. Found, for the next version: the side arrows went past «صباحاً / مساءً». The signed update 1.0.5 to 1.0.6 from a USB stick, without a network: it waited for 30 minutes after isha, installed itself, the wall came back whole, F3 without a click, and one forced end after it: PASS. Published 2026-12-24 18:34 (release run 51605768912); the public files equal the signed ones.
- Review verdict: the whole diff was RETURNED once (one major: a double click straddling the click guard could save a time), its fixes RETURNED once (the same gap on the place screens and in the review of a typed time), the fixes `f974fac1..ad229593` APPROVED with four minors, no blocker or major.
- Gate verdict (Fable, 2026-12-24, before ci and soak ended): GO UNDER THE CONDITION: ci green in one attempt, start gates, clock-set and acceptance clean, both soaks green, the plates row (memory and paint time on 32-bit) green, the Windows 10 trials with the time set from the wall by keyboard among them, and the signed update tried before publishing. Ruling 891.

### Reconciliation of 1.0.6 (rulings 878 to 890)

The promised list: the plan of 2026-12-23, the rows of the 1.0.5 reconciliation marked "new for 1.0.6" or moved to 1.0.6, rulings 879 to 890 (878 is the scope), the owner's approved design and text corrections. Every commit named here is an ancestor of `ad229593` and not of `v1.0.5` (checked with `git merge-base --is-ancestor`). "Closed" means the commit is in the tree; a test run is the ci line above. Rulings 885 and 886 described a wall that was dropped: 887 replaces them, and the plan's W rows are read against 887. For most rows the evidence is the commit and its builder's report, not a reading of the whole diff. What no ruling moved and no commit closes stays OPEN.

**Count: 101 rows: 40 CLOSED, 10 CLOSED in a later form, 41 OPEN, 8 MOVED, 2 REFUSED.**

| Row | What it asked | State | Commit or ruling |
|---|---|---|---|
| E-2 | a clock set by hand out of Unset is asked about | CLOSED | a6575944, fac9b6a0 (881) |
| F-C Missed 1 | an ended announcement stays off after a restart | CLOSED | 5a814c19, ba6e74eb, d727215c |
| A-M1 | clicking the chosen prayer keeps the rakah count | CLOSED | 4ed1c6d6, f3fb5c9e |
| W-8 | a short announcement stands still | CLOSED, later form 887 | 5314c6fd (no moving announcement) |
| W-1, W-2 | one large next line; the event strip | CLOSED, later form 887 | 5314c6fd (885 was not used) |
| W-3 | a clock on the dua and rakah screens | CLOSED, later form 887 | 894f4d5b, e8b56265 |
| W-4 | after midnight the Fajr cell shows tomorrow | CLOSED | 33f23c6e |
| W-7 / UX-B16 | «الصلاة القادمة» named sunrise or midnight | CLOSED, later form 887 | 5314c6fd: the wall no longer draws the label |
| E Missed 2 | in doubt the wall still named the next prayer | CLOSED, later form 887 | 33f23c6e, 5314c6fd: no next column, the line says the time is not confirmed (886 was not used) |
| E Missed 3 (wall) | the Unset line names the phone only when one is paired | MOVED to 1.0.7 (891) | no commit: the wall line still says «من الجوال أو من F3» with no phone paired |
| S-1, M1, M2, M3 | arrows, second click and keys on an unseen row change nothing | CLOSED | 184d49e8, b9e087de (883) |
| E-1a, E-5, E Missed 3 (settings) | settings open on «الوقت» while Unset; pair button; whom to call | CLOSED | 00974c01, 299ba2bc |
| S-4 | the announcement row first; a saved text shows it | CLOSED | a1bb7497, c05fa4b5 |
| S-3, row 37 | an added imam is selected; a full list says so | CLOSED | d7b8062f, aea3b500 |
| UX-D23 | settings viewport at 720p | MOVED to 1.0.7 (891) | no commit answers it (not built by lane S) |
| row 17 / A-3 / E-8 | clock screens: year-first stamp beside a 12-hour wall | MOVED to 1.0.7 (891) | `wallStamp` is still year/month/day; cd64a38d only dropped the leading zero |
| S-8 (cover) | the saved message lay over the row just changed | CLOSED, later form 888 | c97bcbbd (settings); naming the setting is row 818 |
| 818 | the saved message names the setting | MOVED | ruling 884: a later release |
| M5 | the message's undo reverts the newest change, a phone's too | MOVED to 1.0.7 (891) | no commit |
| S-10 | Esc drops typed text without asking | MOVED to 1.0.7 (891) | no commit (the text dialog has no close question) |
| A-1 (fill) | the filled button is not always the one Enter presses | MOVED to 1.0.7 (891) | no commit names it; not verified on screen |
| A-2 | messages with an instruction vanish after 5 s | MOVED to 1.0.7 (891) | no commit; the settings message is still 5000 ms |
| P-1 | a double tap turns one page | CLOSED | b57370dd, 4eb52048 |
| phone tick | editing the announcement ticks «show» | CLOSED | 9d27ad8a, ebdaeb8f |
| C-6 / Missed 2 | 60 to 119 s of difference is not called a match | CLOSED | e9a612ef, 499943a0 |
| P-2 | after 3 failed retries: scan again | CLOSED | 751a080b, e6221145 |
| P-8, P-M4, UX-C17, UX-C18, UX-C19, P-13, P-14, A-13 | phone: lost look, toast, library, controls, text size, margins | CLOSED | b9bc56d3, 2e28e7e1, 3023bb31 (P-14: the optional empty-page line is not built) |
| F-1 | the first question names Hofuf | CLOSED | 4ec88714, 58f51e5b, 812fa531 (884) |
| UX-A7, UX-A6 | one press, one answer; how to answer | CLOSED | eec37ee1, cd0b5f88 |
| P-4 + P-M1 | hotspot offered only where it can work | CLOSED | f20af6de, a1178b09 |
| P-6 | the line after a pairing says how to leave | CLOSED | e14fa06c, 1784c3b0 |
| F-2, F-3, F-5 | the card | CLOSED | b7032322 |
| E-12, arrows line | the guide | CLOSED | 06929307, 265a26ab |
| E-1b | date and time set at the wall | CLOSED | 6abfb10d to 9c0739b4 (879) |
| C-2 (hide) | hide 28 library texts | OPEN | the owner: open, build nothing |
| C-4 | crescent line on the card | REFUSED by the owner | owner's answer in the plan |
| C-1 | Arabic library titles | REFUSED by the owner | ruling 878 |
| log items (review of 1.0.5) | log suffix; retry when the front window closes; the comment | CLOSED | 35eb69dd |
| linux-asan | the job's time limit | CLOSED | 20d60e0b |
| 879 | set at the wall through saveTied | CLOSED | 623ab874, 9c0739b4 |
| 880 | a typed hour is a wall hour | CLOSED | 4efc3ee2, 803c43d5 |
| 881 | only an open question written at once; Unset asked | CLOSED | 3cb73f13, d727215c, fac9b6a0 |
| 882 | after «لا» the focus goes to the first step | CLOSED | 681d74ae, c13d8228, f38bed92 |
| 883 | a key on a row out of view only scrolls | CLOSED | b9e087de |
| 884 | the city named; yes saves the place asked about | CLOSED | 58f51e5b, 812fa531 |
| 887 | the approved wall, its bold cut, four plates | CLOSED | a99c5c47, 556d2fec, 33f23c6e, 5314c6fd (hours of the looks: a proposal) |
| 888 time tab | question and answers first | CLOSED | c2e152e9 |
| 888 PIN pad | larger digits | CLOSED | 595d046d |
| 888 «إغلاق» at the left | one place for close | CLOSED | cfa2bd8c, a4c63e49 |
| 888 hours | no leading zero | CLOSED | cd64a38d |
| 888 phone words | three phone texts | CLOSED | 1272b876 |
| 889 | shared notice row; announcement time; title once | CLOSED | 531f7f07, 421695cc, 2b9df2b8 (the 90 % / 75 % floor: not verified here) |
| 890 | a refused «نعم» starts the guard again | CLOSED | 8b50a07e, 2667ba8f |
| design: the other screens | dua, rakah, settings, time, first question, library, phone | CLOSED | 894f4d5b, e8b56265, 983866f3, 02666e28, 10f75a63, 8fb07d15, 70cd766d, 588271b7 |
| design: cases not drawn | warnings, notices, long texts, text sizes, five screen sizes in pictures | CLOSED | 0acf4c14, f974fac1, ad229593 (scenes exist; one at 3840x2160; not looked at here) |
| design: cost | plates scaled once; memory and paint time on 32-bit | CLOSED | ad229593: ci 51525210293 (27.66 MB of 80; cold start 5492 ms of 10000) |
| prayer texts | corrections against the printed books | CLOSED | 7a416c13, eef2edc4 (owner, 2026-12-24) |
| row 29 | larger PIN keys at x-large 1280x720 | CLOSED, later form 888 | 595d046d |
| UX-A8 | onboarding text is small | CLOSED, later form 887 | 8fb07d15 |
| UX-B18 (size) | reading-screen instruction is small | CLOSED, later form 887 | 0c1f3f90, 2b9df2b8 (subjects read, not measured) |
| K m3 | focused control below the view | CLOSED, later form 883 | b9e087de |
| row 14 | support number joined | OPEN | parked for cost by rulings 874/878; no commit |
| row 15 | guide time section cut | OPEN | parked for cost by rulings 874/878; no commit |
| row 19 | phone numbers kept together at the remaining sites | OPEN | parked for cost by rulings 874/878; no commit |
| row 20 | message over the wall clock and «القائمة» | OPEN | parked for cost by rulings 874/878; no commit |
| row 22 (card half) | centre the place card (card redrawn; vertical centring not verified) | OPEN | parked for cost by rulings 874/878; no commit |
| row 23 | callout gap | OPEN | parked for cost by rulings 874/878; no commit |
| row 26 | buttons centred by their ink | OPEN | parked for cost by rulings 874/878; no commit |
| row 28 | stick question without pulling the stick | OPEN | parked for cost by rulings 874/878; no commit |
| row 32 | Arabic keys drawn by the app | OPEN | parked for cost by rulings 874/878; no commit |
| row 33 | failed-write sentence in the text dialog | OPEN | parked for cost by rulings 874/878; no commit |
| row 34 | the dialog knows there is no network | OPEN | parked for cost by rulings 874/878; no commit |
| row 35 | limit line while the text changes | OPEN | parked for cost by rulings 874/878; no commit |
| row 36 | phone back to the opened text | OPEN | parked for cost by rulings 874/878; no commit |
| row 40 | phone: hint and 15 s on one-word errors | OPEN | parked for cost by rulings 874/878; no commit |
| row 41 | phone: tab labels at 200 % | OPEN | parked for cost by rulings 874/878; no commit |
| row 43 | phone: the refresh word at 12.8 px | OPEN | parked for cost by rulings 874/878; no commit |
| row 44 | phone tests: page.clock | OPEN | parked for cost by rulings 874/878; no commit |
| row 45 | phone: hint beside the announcement box | OPEN | parked for cost by rulings 874/878; no commit |
| row 46 | phone: cap the 5 s re-asks | OPEN | parked for cost by rulings 874/878; no commit |
| row 47 | phone: a second drag hides the message | OPEN | parked for cost by rulings 874/878; no commit |
| row 48 | phone: a text-size change gives no event | OPEN | parked for cost by rulings 874/878; no commit |
| row 49 | settings test asserts the box | OPEN | parked for cost by rulings 874/878; no commit |
| row 50 | showArmed scroll on old browsers | OPEN | parked for cost by rulings 874/878; no commit |
| row 51 | phone browser with no storage | OPEN | parked for cost by rulings 874/878; no commit |
| row 52 | pairing busy test | OPEN | parked for cost by rulings 874/878; no commit |
| row 53 | UX-C5 typed-address fallback | OPEN | parked for cost by rulings 874/878; no commit |
| row 59 | Enter after a native dialog | OPEN | parked for cost by rulings 874/878; no commit |
| row 60 | auto-repeat rule | OPEN | parked for cost by rulings 874/878; no commit |
| row 64 | start gates record run counts | OPEN | parked for cost by rulings 874/878; no commit |
| row 66 | golden tolerance per region | OPEN | parked for cost by rulings 874/878; no commit |
| row 67 | golden tolerance, fourth form | OPEN | parked for cost by rulings 874/878; no commit |
| row 75 | one label table for config fields | OPEN | parked for cost by rulings 874/878; no commit |
| row 76 | middle splash size for 1080 lines | OPEN | not promised (ruling 853); the launcher did not change |
| UX-A12 | first run asks the mosque name | OPEN | parked for cost by rulings 874/878; no commit |
| UX-A1 (guide) | the full guide in the installer | OPEN | parked for cost by rulings 874/878; no commit |
| fit-round minors | review minors of ruling 873 (1) | OPEN | no commit names them |
| K m4 | list clip with a fractional line height | OPEN | no commit |
| subtitle orphan | «خرائط الجوال» alone on a line | OPEN | no commit names it; not verified on screen |
| clip review minor 2 | a tall row cut by one edge is hidden whole | OPEN | no commit (not a regression) |
| owner offers | sleep run, power events, firewall check, Q4/Q5 pictures | OPEN | not run or not asked |

## 1.0.7: record

- SHA of record `400c94c1` (branch `simplify`, after `v1.0.6`): 1.0.6 made simpler inside. Removed: the import of the old Electron app, the spikes, the Najaf job; one click guard and one reader of digits. New for the operator: the question about the time after a start of Windows and after a clock set while the app is closed; the side arrows choose «صباحاً / مساءً».
- Reviews (four, independent, the last on `400c94c1`): APPROVED. Left for later, a minor from before this version: with «صباحاً / مساءً» empty, a HELD up arrow from «التالي» or «رجوع» chooses «صباحاً»; the box and the review show it before «نعم».
- Windows 10 trials (2026-12-24, setup of ci 51611149250): clean install; the time typed by keyboard with the side arrow; Windows' clock set while the app runs and while it is closed (asks), a restart of the app alone (silent), a full restart of Windows with a kept difference (asks); a forced end: PASS.
- A run with `update_goldens=true` ended red as it must (51618296572; the rest of it was cancelled).
- Ci run 51611149250: green, 19 of 19 jobs, attempt 1. Start gates and clock-set MEASURED, PASS on this SHA.
- Soak run 51611193093: A and B (5 h) green; memory +0.43 MB, 4784 phone commands of 4784, no restart.
- The signed update 1.0.6 to 1.0.7 from a USB stick, without a network: the wall was away about 6 s and came back whole, F3 without a click, the installed program equals the one in the signed package, and one forced end after it: PASS. Published 2026-12-24 23:46 (release run 51660509293); the public files equal the signed ones.

## 1.0.8: record

- SHA of record `627f52b7` (branch `l108-keyboard`, after 1.0.7): one fix, ruling 892. After a start of Windows a hidden window could take the keyboard from a whole wall, until a click. The wall now takes it back from a window nobody can see and from the desktop behind it, never from a window or menu in sight.
- Reviews (independent, the last on `627f52b7`): APPROVED. Its two corrections of RESIDUAL-RISKS were made after the tag.
- Seen on 1.0.7 (Windows 10, virtual machine, 2026-12-25): 4 of 5 starts at 04:09 with a dead keyboard, 8 of 8 good later the same day; made at will with a hidden window that takes the front.
- Windows 10 trials of the setup of ci 51756418985: hidden and minimised window, Run box closed, last window closed: the front came back in 2 to 5 s, F3 without a click. Menu, Notepad, Task Manager, Start menu, show desktop, a second virtual desktop, the lock screen: nothing taken. After three takes without a quiet minute it stops, as ruled (seen).
- Ten starts in a row: F3 at the first press 10 of 10; in 7 of them the log shows that a hidden window had taken the front and the wall took it back (`from=hidden_window`), about 6 s after it came up.
- Seen once on an earlier build of the day: the first F3 after a take did nothing, the next one worked; not seen again on this SHA, cause not found.
- Not tried: Windows 7, 8 and 11, two screens, a real machine.
- Ci run 51756418985: green, 19 of 19 jobs. Start gates and clock-set MEASURED, PASS on this SHA.
- Soak run 51756443693: A and B (5 h) green; memory +0.68 MB, 4784 phone commands of 4784, no restart.
- The signed update 1.0.7 to 1.0.8 from a USB stick, without a network (2026-12-26, on a host under heavy load): the waiting picture stood 35 s (6 s at 1.0.7), the wall came back whole, F3 without a click; the installed program equals the one in the signed package: PASS.
- Forced ends after it: two clean ones and one with Notepad open, F3 without a click 3 of 3. One before them FAILED: a PowerShell window left open stood behind the wall and Windows refused the front at the wall's start (`way=raised obstacle=not_given`, then `held_by=shown_window`), so the keys were dead until a click. By the code 1.0.7 has the same limit (it asks at the start only); stated in RESIDUAL-RISKS.
- Published 2026-12-26 19:29 (release run 51971317763); the public files equal the signed ones.

## 1.0.9: record

- SHA of record `5aa76450` (branch `l109-occasion`, after 1.0.8): ruling 893. The coming event is never away from the bottom line, the notices stand in rows above it, and the wall says nothing about updates.
- Review (independent): its findings were fixed and checked, among them an announcement whose time runs out as the turn changes.
- Fast run 51982198396: green. Ci run 51982197877: green, 19 of 19 jobs. Start gates of attempt 1 NOT MEASURED (a noisy runner); attempt 2 MEASURED, PASS, and clock-set on the same attempt.
- Soak run 51982228103: A and B (5 h) green; memory +0.66 MB, 4784 phone commands of 4784, no restart.
- Windows 10 trials (virtual machine, 2026-12-26, setup of ci 51982197877): clean install and first run; a full off and on, the event alone in the line, F3 without a click; a forced end (back in 2.6 s): PASS.
- The signed update 1.0.8 to 1.0.9 from a USB stick, without a network (2026-12-27): the wall came back whole with the event in its line and no word about the update, F3 without a click, the settings show 1.0.9; the installed program equals the one in the signed package; two forced ends after it, back in 2.9 and 4.5 s: PASS.
- Not tried: the published setup file itself (built by the release run; the trial used the one of ci), Windows 7, 8 and 11, two screens, a real machine.
- Published 2026-12-27 02:01 (release run 52007185643), after the rehearsal of the night ended green; the public files equal the signed ones.

## 1.0.10: record

- SHA of record `c0cca4bf` (branch `l110-settings`, after 1.0.9): ruling 894. The settings screen has a list of eight sections at the right, each in groups, with nothing written twice. The owner approved the picture before it was built.
- Reviews (independent): two, with their findings fixed and checked.
- Ci run 52061070164: green, 23 of 23 jobs, attempt 1; start gates MEASURED, PASS; clock-set MEASURED, PASS. Fast run 52061070341: green.
- Soak run 52056959287: A and B (5 h) green; memory +0.59 MB, 4784 phone commands of 4784, no restart. It ran on `48271d79`; the only difference from the SHA of record is under tools/ci (the check of Windows' date and time window and its test), so the program is the same source.
- Windows 10 trial (virtual machine, 2026-12-27, setup of ci 52056956714): clean install and first run, a restart, the eight sections by keys and by mouse, a change saved, a forced end (back in 2.3 s): PASS.
- The signed update 1.0.9 to 1.0.10 from a USB stick, without a network (2026-12-27): the wall came back whole without a word about the update, F3 without a click; the installed program equals the one in the signed package; two forced ends after it, back in 2.0 and 2.7 s: PASS.
- Not tried: the published setup file itself (built by the release run; the trial used the one of ci), Windows 7, 8 and 11, two screens, a real machine.
- Published 2026-12-27 12:45 (release run 52065529492); the public files equal the signed ones.


## 1.0.11: record

- SHA of record `5728d314` (branch `l111-stick`, after 1.0.10): ruling 895. A stick with an update asks nothing and says nothing within an hour before or after fajr, dhuhr and maghrib.
- Review (independent): its findings were fixed and checked; four reference pictures of the question renewed for its new sentence.
- Ci run 52074293969: green, 23 of 23 jobs; start gates MEASURED, PASS; clock-set MEASURED, PASS.
- Soak run 52074323129: A and B (5 h) green; memory +0.73 MB, 4784 phone commands of 4784, no restart.
- Windows 10 trial (virtual machine, 2026-12-27, setup of ci 52074293969): clean install and first run; a stick 36 minutes before dhuhr: nothing of the program for 45 s, and the log says why; the same stick at 13:00: its message at once; off and on, F3 without a click; a forced end (back in 2.8 s): PASS.
- The signed update 1.0.10 to 1.0.11 from a USB stick (2026-12-27; the network was cut before the answer): wall back whole in 11.5 s without a word about the update, F3 without a click; the installed program equals the one in the signed package; two forced ends after it, back in 1.7 and 2.7 s; the stick again 45 minutes before maghrib: nothing: PASS.
- Not tried: the full-screen question as asked by 1.0.11 itself on Windows (it needs a signed package newer than 1.0.11; the automatic tests cover it), the published setup file itself, Windows 7, 8 and 11, two screens, a real machine.
- Known: Windows' own AutoPlay note may stand in the corner when a stick is put in, at any hour.
- Published 2026-12-27 15:34 (release run 52090141892); the public files equal the signed ones.

## 1.0.12: record

- SHA of record `6f27e464` (branch `l112-elderly`, `rebuild` fast-forwarded to it): ruling 901 (no buttons before the worshippers; the phone is enough to control), the screens for the elderly, the library checked against Arabic sources (60 texts hidden).
- Reviews (independent): one of the screens and the library, one of the phone and the fixes, one of the double-click fix (READY); their findings were fixed, but for the last line of this record.
- Ci run 52203487856: green, 23 of 23 jobs. Before it 52165099580 (8d3a8063) was red in three ASan legs only: test_slideshow_corpus met QtTest's own limit of 300 s; the limit was raised, no check was changed.
- Soak run 52167442969: A and B (5 h) green on 8d3a8063, which differs from the SHA of record only in that test's time limit; memory +0.46 MB, 4784 phone commands of 4784, no restart.
- Windows 10 trial (virtual machine, 2026-12-27, setup of ci 52165099580, 8d3a8063): clean install and first run; off and on, F3 without a click; a dua and the counter opened by a double click show no button; one click shows them, gone after some seconds; forced ends: PASS.
- The signed update 1.0.11 to 1.0.12 from a USB stick (2026-12-28, without a network). First try, with the host overloaded and a key pressed during the waiting picture: installed, but the taskbar stayed and F3 did not answer (log: `way=raised obstacle=no_answer`, `held_by=shown_window`); the cause was not proved; the code of the start and the update is the same as in 1.0.11. Second try, hands off on a calm host: wall back whole 7.3 s after the waiting picture, F3 without a click, the installed program equals the signed one, three forced ends after it: PASS.
- Not tried: a real machine, a projector, a real phone, two screens, Windows 7, 8 and 11, the published setup file itself.
- Known: a second dua chosen by a double click while a dua is shown shows its buttons for about six seconds. The vowels of 2,412 words are not ruled, and 46 places in 39 visible texts need a scholar.
- Published 2026-12-28 07:44 (release run 52216186869); the public files equal the signed ones.

## 1.0.13: record

- SHA of record `0547d33b` (branch `l113-screens`, `rebuild` fast-forwarded to it): two screens (ruling 902). The projector shows the worshippers the wall, the dua or the counter alone; the buttons, the menu and the settings stay on the operator's screen. One entry of the menu, «تجهيز شاشة المصلين», sets it up; «تبديل الشاشتين» changes the two over.
- Reviews (independent): one of f4456285 (READY AFTER FIXES, all fixed), one check of the fixes (READY), one of the later changes (READY; four rare points left for the next release).
- Ci run 52276957960: green, 23 of 23 jobs. The start gates were NOT MEASURED in its first attempt (noisy runner, control 1964 ms), so the release run refused; that job was run again: MEASURED, PASS (runner quiet, control 532 ms).
- Before it: ci 52259785015 was red in one job (test_remote_server, a wait on a slow runner; the cause was not proved, the wait was raised to 15 s). Soak A on 1685fedd was red because the test tool counted the menu's rows without the new first entry; the tool was corrected.
- Soak run 52276993425 on the SHA of record: A and B (5 h) green; A 730.2 days, memory +0.42 MB.
- Windows 10 trial (virtual machine, 2026-12-28, setup of 1685fedd, which differs from the SHA of record in one sentence of the product and one test tool): one screen, the button says that no second screen was found; two screens over a remote desktop: changing over, kept over an installation, dua, counter, stopping and starting with both connected, F3: PASS; nothing but the content on the worshippers' screen.
- The signed update 1.0.12 to 1.0.13 from a USB stick (2026-12-28, without a network, hands off): wall back whole 62 s after the yes, right times, F3 without a click, the installed program equals the signed one, two forced ends after it: PASS. Two tries before it had an unfit clock: at 10:00 the machine was before the commit time of the build, so the program called its clock unset; at 14:30 the update waited because of Asr (14:41). Both are the rules as they stand.
- Not tried: a real projector, the press that extends Windows' desktop, a real machine, a real phone, Windows 7, 8 and 11, the published setup file itself.
- Known: right after a second screen is connected the Windows taskbar may stay on the operator's screen (once in about twenty connections, never seen on the worshippers' screen). A second dua chosen by a double click while a dua is shown shows its buttons for about six seconds. The vowels of about 2,400 words are not ruled, and 46 places in 39 visible texts need a scholar.
- Published 2026-12-28 19:52 (release run 52329760811, second attempt); the public files equal the signed ones.
- Correction (2026-12-29): two lines of this record were wrong. The taskbar was later seen on the worshippers' screen too, at the first connection after a fresh start of the program. The buttons of a second dua chosen by a double click were already fixed in 1.0.13 (05c010b1).

## 1.0.14: record

- SHA of record `1a01e7ac` (branch `l114-front`, `rebuild` fast-forwarded to it): the program puts Windows' taskbar behind its own screens in the first seconds after a second screen is connected; the phone permission is one plain `netsh` command instead of a hidden elevated batch, one rule instead of two.
- Reviews (independent): of the taskbar change and of the permission step (READY AFTER FIXES), and a check of those fixes (READY). Left for the next release: RESIDUAL-RISKS.md still speaks of two rules; no runtime test of "the registry says enabled while netsh fails"; the comment in firewall.json calls the old step the cause, which is not proven.
- Ci run 52447084371: green; attempts 2 to 4 re-ran jobs (one group cancelled by an older queued run; start gates: attempt 3 NOT MEASURED on a noisy runner, attempt 4 MEASURED, PASS, control 485 ms).
- Soak run 52451053264: A and B (5 h) green; memory +0.79 MB, 4784 phone commands of 4784, no restart.
- Windows 10, two screens over a remote desktop: on 6395aba8 (the same taskbar code) 6 of 6 connections clean, 5 of 5 with a Notepad open; on the SHA of record both screens clean, and Windows' taskbar is back above a maximised window after the program is stopped and after the second screen is taken away: PASS.
- Windows Defender, ordinary installs (Edge, SmartScreen "Run anyway", «نعم»; newest definitions of the hour): the ci setup 0 events in 7 runs, and 0 in one with «لا» and then the program's own button; the FINAL signed-release setup 0 events in 3 runs (2 clean, 1 over 1.0.13; definitions 1.469.20). Runs in which the test's own clicks opened nothing, or the machine was stopped for lack of disk space, are not counted.
- Known: the ci setup, downloaded and started by PowerShell over 1.0.13, was stopped by Defender once (Trojan:Win32/Bearfoos.A!ml), before the phone question; the same happened to 1.0.13 the same way. The published 1.0.13, installed the ordinary way with «نعم», was flagged once in 4 runs (Behavior:Win32/DefenseEvasion.A!ml, setup file deleted after a complete install). The cause is not proven; the setup is not signed with a code-signing certificate.
- The signed update 1.0.13 to 1.0.14 from a USB stick (2026-12-29, guest clock 15:20, Defender on, definitions 1.469.20): the files changed over 44 s after the update was prepared, right times, F3 at the first press, the installed program equals the signed one, 0 Defender events: PASS. Not filmed to the end: the film script was cut off by its time limit.
- Not tried: a real projector, a real machine, a real phone, Windows 7, 8 and 11.
- Published 2026-12-29 20:14 (release run 52501944214, second attempt: the first refused because the start gates' verdict was of an older attempt); the public files equal the signed ones.
