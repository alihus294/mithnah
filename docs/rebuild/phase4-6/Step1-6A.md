# 6A launcher: handback

## Status
The order is code-complete and committed locally. All Linux and Wine checks pass. Windows CI has not run. Nothing is pushed: my rules forbid it, so the main session pushes.

| Check | Result |
|---|---|
| Fault injection at every step of apply, confirm and rollback | PASS |
| Same suites under ASan | PASS |
| Hang detection, backoff, trial, stop (unit tests) | PASS |
| Fake-app integration under Wine | PASS, 31/31 |
| 6B staging applied by the real `UpdateApplier` (`test_update_roundtrip`) | PASS |
| `hygiene.sh` | PASS |
| Launcher imports (cross build) | GDI32, KERNEL32, USER32, msvcrt only |
| Official MinGW 8.1 build and Windows integration (ctest `launcher_integration`) | NOT RUN, needs CI |
| Splash <= 1.5 s cold | NOT MEASURED; the hook works |

**Commits (local, `rebuild`):**
- `29e448d`: the previous worker's Win32 shell. I ran its unit and Wine tests (all green) before committing.
- `e847047`: fixes.
- `8be575a`: fixes.

## Defects found and fixed
The inherited tests were all green but missed these. I wrote a test for each and saw it fail before the fix.

1. **Stop request hung.** The stop event stays set, so the launcher spun forever and never ended an app that ignores the quit event. In Wine s8b the launcher was still running after 20 s; it now exits in 5.1 s.
2. **A blocked update kept the wall dark forever.** Blocked renames and a full disk were retried without ever starting the app. After 4 failed tries the launcher now starts the current `app\`. A blocked swap is given up after 8 tries.
3. **Stale data snapshot.** If the old version ran between swap tries, a rollback restored outdated settings. The snapshot is now retaken.
4. **A power cut inside confirm lost the snapshot** while the trial could still be rolled back. Deleting the journal is now the commit point.
5. **Confirm deleted `update\staging` while the app was running**, which could destroy a newer staged update. Staging is now deleted before the trial starts.
6. **A resumed rollback restored the snapshot twice** and overwrote newer settings. My fix for item 2 made this reachable.
7. **Repeated exit 75 while an update is blocked** restarted the app with no delay. It now uses the backoff. This also came from item 2.
8. **Leftovers that cannot be deleted blocked the start**, and `.Mithnah-TREE` in another letter case was accepted as a package path.

## Evidence
Red runs (extracts):
```
FAIL! latchedStopStillTerminatesTheApp()  kills: 0, expected 1
FAIL! blockedUpdateStillStartsTheCurrentApp(...)  starts: 0, expected 1   (3 of 4 rows; the "copy" row was already green)
FAIL! snapshotIsRetaken... / blockedSwapIsGivenUp (20 vs 8) / confirmLeavesANewer... / cutInsideConfirm... / undeletableLeftovers... / unsafePaths(.Mithnah-TREE)
FAIL! resumedRollbackRestoresTheSnapshotOnce (3 rows) / exit75WhileBlockedBacksOff
FAIL  s8b hung app terminated after the grace (rc=None, 20.0s)
```
Green, on the code now at `8be575a`:
```
test_launcher_formats Passed / supervisor Passed / fault_injection Passed 17.78 s / update_roundtrip Passed
100% tests passed, 0 tests failed out of 4          (ASan: the same 4, fault_injection 140.24 s)
single faults: 140+140+192+192 runs; double cuts: 6792+6792+11163+11163 runs; Totals: 35 passed, 0 failed
Wine: PASS s8b (rc=0, 5.1s); s9 'splash_painted_ms=48'; RESULT: PASS (0 failed)
hygiene OK
```
- These runs used an export of `e847047` with my final files on top, because another worker's half-written `remote/server` broke configuring the shared tree. My three directories are identical to HEAD; later commits by others were not built with them.
- The full ctest on the `e847047` export passed 60 of 61. `test_errors_catalogue` failed on 38 `core/` error codes with no catalogue entry, which are not 6A files.

## Files written
- `/home/ali/work/mithnah/launcher/**`; the contract is `/home/ali/work/mithnah/launcher/README.md`, sections 1, 3, 6 and 8 updated.
- `/home/ali/work/mithnah/tests/unit/launcher/**`
- `/home/ali/work/mithnah/tests/integration/launcher/**`; run `run_wine.sh [outdir]`, which needs the `mithnah-launcher-wine` image built from the Dockerfile there.

**Splash hook:** `--launcher-splash-timing=<file>`, or env `MITHNAH_SPLASH_TIMING`. Add `--launcher-splash-only` to skip starting the app.

## Not verified
- **Compiler:** the Wine build uses Ubuntu GCC 10, not MinGW 8.1.
- **Three Win32 additions have no test:**
  - system error dialogs are suppressed, and the app inherits this;
  - window ghosting is disabled during long applies;
  - an app ended by a Windows shutdown or logoff counts as a quit. This changes trial behaviour, so please review it.
- **Wine s8b "no app process holds the tree"** also passed in the red run, so it only means something on Windows.
- **Wine splash times** (47-90 ms) say nothing about a cold PC.
- **Dark time when an update is blocked:** the waits are 1, 2 and 5 s, plus rename retries (up to about 5 s each) and re-hashing per try. The total is unmeasured.
- **Data folder:** `%APPDATA%\Mithnah`, with config, secrets, session and custom content as top-level files, is an assumption. No code in `app/` or `core/` sets it yet.

## Open items for the director
1. **Phase 7 must wire `launcher/client/heartbeat_client.h`.** Until then the launcher kills the real app 120 s after every start. The app must also use `MITHNAH_DATA_DIR`, or config rollback does nothing.
2. **6C, `ci.yml` around line 346:** it runs `launcher.exe` without `--launcher-no-restart`, so a crashing app hangs that step instead of failing it.
3. **6C, `coldstart.ps1`** measures the splash from outside and does not use the hook.
4. **Exit 0 before healthy during a trial** ends the launcher as an operator quit, so no rollback happens on that run. This follows the contract; confirm it is wanted.
5. **If a rollback itself stays blocked,** the failed version may be started without a trial, because the alternative is a dark wall. Each later start retries the rollback.
6. **The splash is a compiled-in const array, not an `.rc` resource** as the order says. The reason is in README section 10.
7. **`test_errors_catalogue` is red** at `e847047` (`core/` owners).

