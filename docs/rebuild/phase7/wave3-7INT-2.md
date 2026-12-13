7-INT commit 2 is done, including your three late items, and ready to push: the Windows build break and the ASan time-outs from CI 49056616862 are fixed. The page fix, the 400-page check and the installed run still need that Windows run. Nothing pushed.

**Commits (on top of others' work, HEAD 0725825):**
- 51313c7 fix(remote): a full page is no longer cut off at the connection's first check
- b7bd241 the phone remote in the app (parts 1-4 and 6-9, ruling 94, WallHost deleted)
- f4fac3a ruling 82 (part 5): the launcher's wall ends a hanging one started by hand
- 28013ce fix(test): Windows build and ASan limits
- 0725825 test: ruling 94 through the app's own wiring
- Earlier: 7c7cdc1, 0e2e3bd, 2e7f566 (the three CI fixes)

**Your CI items**
1. **Windows build:** two leftover unused variables in a Windows-only block of `test_int_instance_guard.cpp`; removed.
   - Every app, integration and remote object now compiles with the MinGW cross toolchain and Windows headers, including the real remote; only linking fails, because Qt5Network is missing here.
   - Caveat: that compiler is gcc 10 with win32 threads, not the official 8.1.
2. **ASan time-outs:** slowness, not a hang.
   - With higher limits both tests pass with no sanitizer finding: config_guard 360 s, remote 400 s.
   - Limits are 1200 s under ASan only, with reasons in the CMake file. The power-cut sweep also gets QtTest's own 300 s per-row limit raised, and its log lines filtered.
   - The phone client now waits up to 30 s for a reply, because the first city search reads the whole list. That wait only bounds a failure.
   - Three zones at about 13 min each is a lot of CI time; split the tests if you prefer.
3. **Lost pages:** a real defect, proven with a forced event order. It fits the CI facts, but it is not yet proven to be what happened on Windows.
   - Cause: a new connection checks once, from the event loop, whether the phone already left. If the request was read before that turn, the page was already written and the socket closing. The check took that for a phone that left and deleted the socket with the page unsent.
   - `test_remote_connection`: 262144 of 300019 bytes arrived before the fix, all after it.
   - The 400-page check has never been seen red: on Linux it passed even without the fix.
   - wsraw now reports how a failed request ended and how many bytes came.
   - Fallback if Windows still cuts pages: shut down the sending side, drain, then close within a bound. Not added, since remote/server should change only where needed.
   - Not the same cause as the "stopped hearing from the socket" case.
4. **test_int_app with a PIN:** a test error, not an app defect.
   - The PIN check is asynchronous now, and the test also picked a closed settings screen still waiting for deletion.
   - `integration.cpp` now finds the open screen through the overlay manager instead of `findChild`. That is hardening, not a fix.
   - The warning still goes only after the right PIN.

**Parts:** 1-9 done. Ruling 78 needed no product code; its two-run test passed as it was.

**Ruling 94:**
- `SessionStore` is now made before `ConfigStore::load()`. The guard writes the flag in `beforeForeignSave`, and takes it back only when `foreignSaved()` is false and the flag came from this run.
- Power-cut sweep: backup at the start, backup given up, every copy damaged at the start, every copy damaged given up. With the old order all four are red; with the new order all pass.
- The app-wiring test is red with the hook line removed and green with it.

**Changed in remote/server (for CR-2):**
- A phone that only answers pings but never reads is dropped (2e7f566).
- A failed listen is logged once.
- The first-check fix (51313c7).

**Checks:**
- Full suite on a plain archive of f4fac3a: 117/117 passed. Hygiene OK. The remote commit builds on its own.
- After the later fixes, on 0a5bb4c: int_*, remote_raw, remote_connection, app_process and app_runtime 13/13; all remote suites passed after the page fix.
- ASan (the 18 tests): everything else passed; config_guard and remote 2/2 after the limits; no sanitizer report.
- Mutations: the earlier 13 plus the two ruling 94 ones each turned their test red.
- Cost, 60 runs each, base before commit 2 vs new:

| | Base | New |
|---|---|---|
| First paint (median) | 85 ms | 86 ms |
| Idle CPU over 60 s | 100-120 ms | 100-110 ms |
| Private memory (Dirty + Clean) | | about +2-8 MB |
| Server listening | no | yes (2 listening sockets) |

- Wine, cross-built with a stub remote: i1, i2, i4-i10 pass, including i10 ("its process was ended") and i9 at 150 s.
  - i11 "page served" fails there because of the stub.
  - i3 time.json still fails even with TZ set: Wine ignores it. Your CI zone fix covers that.

**Verified vs assumed:**
- Not verified: anything on real Windows. That covers the page fix, the 400-page check, i10, i11, the Windows-only process tests, and the exe linked with the real remote.
- Ruling 87 for commit 2 needs its own Windows run.
- How long the first city search takes on a weak PC is not measured.
- Edits to the existing `raw_suite.py` and `wsraw.py` were made on your instruction.

**For commit 3:** `RuntimeOptions::beforeForeignSave` and `onShutdown`, `Integration::configGuard()`, `PhoneRemote`; see app/integration/README.md.

**Needs:** U1 to export the prayer instants (`requestFor`) from app/wall.

**Open items for the director:**
- How an acceptance script learns the pairing code without exposing it.
- A phone gets "conflict" on the month-edge day while a correction is active.
- A wall running beside another stays read-only until the next start.
- The settings' logo save and exports bypass FileOps.
- The Windows firewall prompt may cover the wall when no rule exists.
- Pipelined requests: closing with unread bytes may cause a reset.
- The "stopped hearing" cause on Windows is unproven; the 45 s ping timer bounds it.
- A ping-only phone that reads keeps its slot until it is idle long enough to be evicted.

Files: /home/ali/work/mithnah/remote/server/connection.cpp, /home/ali/work/mithnah/app/integration/config_guard.cpp, /home/ali/work/mithnah/tests/integration/remote/test_remote_connection.cpp, /home/ali/work/mithnah/tests/unit/integration/CMakeLists.txt. Logs are in /tmp/claude-1000/s/303728979244/scratchpad/w3-int/: full.log, asan3.log, cost.log, winc/b/full-b.log.
