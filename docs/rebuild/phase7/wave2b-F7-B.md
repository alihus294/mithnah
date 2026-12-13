## Wave 2b launcher part + ruling 74: all parts DONE. Windows behaviour is unverified until CI.

**Commits** (not pushed): `0806ea2` (rulings 48-50, 56-59, 65), `d066d88` (ruling 74), `b7fd984` (bug I found in my own ruling 56 work).
**Files:** `/home/ali/work/mithnah/` `launcher/core`, `launcher/README.md`, `core/update/{staging.*,README.md}`, and the launcher and update tests.

| Ruling | Result |
|---|---|
| 56 | A new version starts only after its trial start is on disk. After a reboot, the signal is that write itself. If it fails, the swap is undone or `app.old\` runs after 10 s with its own settings. A failure that was seen is also recorded in the bad list and by renaming the snapshot. |
| 57 | Unreadable tree file: error with retries, nothing is decided. With an open trial or rollback, the wall is lit from `app.old\` after about 10 s. |
| 50/58 | Only a wrong staged file bars a version at once. A wrong base gives `base-mismatch`. A damaged `app.new\` is one ordinary failed attempt. |
| 59/65 | A cut build uses up the arming, is not counted, and is reported with a count. The third window has full retries. |
| 49 / 48 | At most 2 s extra per start. Valid lines of the bad list are kept, by the launcher and by core/update. |
| 74 | Splash goes 15 s after the first heartbeat, at every start. Trial deadlines are unchanged. |

**Ruling 56 trade-off:** on a PC that cannot write its journal, a healthy version waits (wall lit, not barred). Both sides are tested.

## Evidence
- **CR-1b probe, reboot with every write blocked:** before `lit 0/600 (1.1.0)`, after `lit 590/600 (1.0.0(in place))`.
- **Lasting-fault chains (new):** 6000 runs, 45,025 sessions. Longest dark time 9 s; no version with a recorded failure was started again.
  - Settings were lost 195 times, only in chains where the restore or the snapshot rename was blocked.
- **Red without the fix:** 31 guards reverted one at a time, each with failing tests. Example: `lit 0 of 600 s after a restart`.
- **The bug behind `b7fd984`:** with the journal and tree file both unreadable, a good version was marked bad. Red test first, now green.
- **Final checks on `b7fd984`:**
  - Full suite: `100% tests passed, 0 tests failed out of 114`.
  - ASan, launcher and update tests: 9/9.
  - Wine: `RESULT: PASS (0 failed)`, 67 checks, new scenarios s14-s17.
  - Hygiene OK.

## For 7-INT commit 3
- `readApplyResult(updateDir)` returns `ApplyResult{kind, version, reason, count}`. Full value table: `launcher/README.md` section 7.
- **`base-mismatch`:** take the full package of the same version (`DeltaPolicy::FullOnly`). Remember that until it is confirmed, or the delta is staged again.
- **`postponed` / `build_interrupted` / `count n`:** arm again at the next quiet moment. From `kMaxInterruptedBuilds` (3) stop auto-arming and show "needs attention"; go on only by operator or USB. Keep that state in the app.
- **New reasons:** `staging.base_mismatch`, `staging.incomplete` (may be staged again), `trial.unrecorded`. None is in the Arabic catalogue, like the other launcher codes.
- **`staging\` gone and no result file:** the launcher could not write it. Stage again unless the version is listed bad.

## Tests changed on purpose
- **Old rulings:** `damagedCopyIsAMismatch` (replaced), `refusals`, `persistentBuildErrorIsRefusedAfterThreeArmings`, `unreadableBadListInARollback`, `blockedRollbackForAnHour` (no second trial accepted any more), `badVersionsFromLauncher`.
- **Harness:** recovery re-arms with a new marker; `LateHost` is late only at real deadlines.
- `launcher_integration` timeout raised from 300 to 600 s (about 145 s under Wine).

## Not verified
- **Size cap (576,000):** not measured. The Wine cross build is 1,261,194 bytes, about 32 KB more than the previous wave's. With the 460,800 baseline that suggests room, but only CI can tell.
- **Imports:** kernel32, user32, gdi32 and msvcrt, checked on the Wine build only.
- **Real Windows locks and MinGW 8.1:** not tested.

## For the director
1. **Everything in `update\` blocked** (journal, list and rename). After a reboot a crashed version gets one more recorded trial. A healthy version confirmed only in memory gives way to the old one with its old settings, so later saves are lost.
2. **`staging.incomplete` is my reading of ruling 58:** a full package that lost a staged file is refused but not barred. An antivirus that always removes the file would repeat this every night; a limit in the app may be wanted.
3. **Damaged header in `bad-versions.txt`:** its version lines still bar those versions.
4. **Disk too full to record a build error:** that error passes for a cut, so it is not counted towards "bad". The app's limit of 3 ends the series.
5. **Restore still blocked:** what the operator saves meanwhile is lost (existing limit, README section 11).
