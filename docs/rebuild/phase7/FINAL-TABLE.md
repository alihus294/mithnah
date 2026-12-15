# Phase 7 final evidence table

Scope: rulings 213–214 and 226–227 (`docs/rebuild/PHASE7-RULINGS-2.md`). This file quotes and lists; it makes no verdict. Every quoted line is copied from a job log saved under `/tmp/claude-1000/s/303728979244/scratchpad/final/` (fetched with `gh api repos/alihus294/mithnah/actions/jobs/<id>/logs`), or from the `gh` API output named in the section.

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

Not found: lines starting `W3`, `W4`, `W5`, `W6` (grep `W[3-6]` over `Z-windows.log` returns no PASS/FAIL line). This is recorded as found-not, not inferred.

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
- Attempt 3 (windows job rerun 151398975409): `PHASE GATE: PASS - cold median (launcher - control) entry to first paint = -97 ms over 10 pairs`; `WARM APP GATE: PASS - warm first paint median = 318 ms (limit 1000 ms)`; `WARM SPLASH GATE: PASS - slowest warm launcher splash 44 ms (limit 100 ms)`; `LAUNCHER STATIC GATE: PASS`; `RESULT: PASS  (22 checks, failed: )`.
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
- Job `wine-ten-minutes` 151386684059, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151386684059. Quoted: `=== ten-minutes -> PASS (602.2 s)` (04:16:59Z); `| Installer + launcher + real app, 10 minutes, 0 kills, 0 restarts, splash hidden, healthy | pass | 5 checks |` (04:16:59Z); and `=== phone -> SKIP (602.2 s)` (04:16:59Z), with `SKIP  NOT RUN HERE: not driven here (--skip-phone: under Wine nobody clicks the pairing screen open; the Windows job runs it)` (04:16:59Z).

### 2.8 Playwright against mock, testhost and the real app

- Run 49204062773 (Z), job `e2e-mock` 151368065598, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368065598. Quoted: `126 passed (3.1m)` (03:19:53Z).
- Run 49204062773 (Z), job `e2e-app` 151368066048, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066048. Quoted: `1 passed (1.3s)` (03:18:35Z).
- Run 49204062773 (Z), job `e2e-testhost` 151368066104, success, URL https://github.com/alihus294/mithnah/actions/runs/49204062773/job/151368066104. Quoted: `74 passed (2.1m)` (03:19:57Z); `52 skipped` (03:19:57Z, the same Playwright summary; see section 3 list).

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

Search pattern (case as written): `WAITS?\b`, `not_measured`, `cold_not_achieved`, `Not Run`, `[Ss]kipped`, `\bskip\b`, `not run here`. Each hit: job, log line number, quote. Generated from the 15 Z job logs (`/tmp/claude-1000/s/303728979244/scratchpad/final/Z-*.log`). Hit count per job is in the list.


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

From `soak-b/soak-b.json` in the artifact (downloaded into `/tmp/claude-1000/s/303728979244/scratchpad/soakB-S`, read with `python3 -I`):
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
- Only the acceptance job log of S was searched here.

### S-7. Names evidence (ruling 244)

Not found. Searched: `git grep` for `37` in `tests/` and `tools/`, and for `37 places`, `proposed`, `_alt`, `old spelling`. The names commit a960827 changed `content/profiles/ahsa.json`, `tools/content/build-region-places.py`, `tools/content/region-places-names.json`, `tools/ci/contention_plan.ps1`, `tools/ci/footprint.ps1`, `tools/ci/test/contention_plan.tests.ps1` and `docs/rebuild/PHASE7-RULINGS-2.md`. It changed no file under `tests/golden`, which fits "no golden change was needed". No generated-list test with 37 places exists in the tree. Ruling 244 is not in `docs/rebuild/PHASE7-RULINGS-2.md`, which ends at ruling 243.

Closest existing checks, quoted: `tools/ci/check_region_profile.py:9` "no place of the profile is marked "proposed": true (a village name the owner has not confirmed): release.yml refuses to ship such a profile."; `.github/workflows/release.yml:62` `python tools/ci/check_region_profile.py proposed "$REGION_PROFILE" || exit 1`. These are not the 37-place test requested.

### S-8. test_remote_flood failures in this phase (ruling 250)

Asan, confirmed:
- Run 49332704891 (7bc1cf4; run-level conclusion `cancelled`), job `linux-asan (UTC)` 151805944069, conclusion `failure`, URL https://github.com/alihus294/mithnah/actions/runs/49332704891/job/151805944069. Log lines (`/tmp/claude-1000/s/303728979244/scratchpad/flood/asan.log`):
  - `6/132 Test   #6: test_remote_flood ......................***Failed   88.36 sec`
  - `run 13  FAIL the flood did not get in: {'idle': 60, 'auth': 120, 'churn': 300, 'garbage': 120, 'pings': 0, 'served': 40, 'knocks': 1339} ...`
  - `flood: 20 runs, 1 failed, exit code 0, 0 sanitizer lines, 88 s`
  - Runs 1–12 and 14–20 each read `ok`.

Windows, candidate found, not confirmed as the single failure:
- Run 49052605218 (56c917b, push, 2026-12-13T01:43:39Z, conclusion `failure`), job `windows` 150884959635 (`/tmp/claude-1000/s/303728979244/scratchpad/flood/win-49052605218.log`). Lines: `run  1  FAIL the page is not served ...`, `run  2  FAIL the page is not served ...`, `flood: 2 runs, 2 failed, exit code 0, 0 sanitizer lines, 12 s`, `5/116 Test   #5: test_remote_flood ......................***Failed   11.83 sec`. Two runs out of two, with a different message from the asan one. It does not match "one run, single"; reported as found.

linux-najaf: not found. A scan of every failed `windows`, `linux-najaf` and `linux-asan` job in the 28 failed `ci` runs of branch `rebuild` (the list from `gh run list --branch rebuild --workflow ci --limit 60`, `/tmp/claude-1000/s/303728979244/scratchpad/flood/scan.txt`, 51 job rows) found one flood failure, the Windows one above. The linux-najaf jobs in that list (see the scan file) contain no `test_remote_flood` failure. Run 49130588128 (95063d0) job 151132491044 failed on `test_int_remote`; run 49101500530 (a4d26b9) job 151040421419 shows the flood test passed.

Marking for all three: explanation pending FINAL: test cliff under load vs first-update hardening item.
