# F7-B report

All order items are done in one local commit, `629a091` on `rebuild` (not pushed). Windows-only behaviour is unverified until CI. One full-suite test is red, `test_settings_ui`, and it is outside my files.

## Status

| Item | Status | Result |
|---|---|---|
| B-B1 | DONE | An oversleep restarts the trial window too, at most 3 times. After that it counts as a hang or failed trial. |
| I1 | DONE | Settings restore, bad-marking and `last-result` now happen even if the rename is blocked. The launcher retries every 1 s, starts the old version from `app.old\` after 10 s, and finishes the rename at a later start. |
| I3 | DONE | Two spellings of one directory are refused by the launcher, `core/update/manifest` and the Python tools. |
| I4 | DONE | A staged version that is not newer is deleted (`staging.not_newer`). A leftover trial journal can no longer roll back a fresh install. |
| Armed marker | DONE | See below. |
| Bad after 3 build failures | DONE | Counted per version. |
| Path limit | DONE | `mkupdate.py` refuses paths over 110 UTF-16 units. |
| READMEs, Wine | DONE | `launcher/README.md` remains the single contract. |

**Marker:** `update\armed` has four lines: `mithnah-armed 1`, `version`, `utc_ms` (raw PC clock) and `uptime_ms` (GetTickCount64).
- It is accepted only if the version matches and both ages are 0 to 10 minutes.
- Otherwise the launcher deletes it, leaves `staging\` in place and starts the app.

## Evidence

**Red before**
- Reviewer B's unmodified probes on a41c795: launcher "7 passed, 7 failed", update "9 passed, 1 failed". They showed B1, I1, I3 (including `manifest.cpp`) and I4. One example: "wall stayed dark for the whole hour".
- 16 guards were removed one at a time, and each turned a named test red. They include each clock check, each clock's 10-minute limit, the in-place start, the trial window and its bound.
- A planted bug also confirmed that the invariant check still catches a broken tree.
- The new Python tests against HEAD's tools: "8 FAILED".

**Green after**
- **Full suite**, three zones via `ctest-tz.sh`, on caa2e81 plus my files: 94 of 95 in each zone.
- **The red test:** `test_settings_ui`, "missing.isEmpty() … (update.auto)". That key came in with 144f13d. I did not run the test on a clean HEAD.
- **ASan**, three zones, launcher, update and error-catalogue tests only: "100% tests passed, 0 tests failed out of 10" in each.
- **Wine:** `RESULT: PASS (0 failed)`. New scenarios: staged but unarmed, stale marker, older version, blocked rollback.
- **Hygiene:** `hygiene OK`.

An earlier ASan run failed in one zone because the fault-injection test hit QtTest's 300 s limit. The test was re-hashing constant data. With that cached, it takes 75-120 s with the same coverage.

## Files and commits

`629a091`: 31 files, all inside my list. New files: `/home/ali/work/mithnah/core/update/arming.h` and `arming.cpp`. No new `core/errors` code was needed; `staging.not_newer` is a launcher reason like its siblings, which are not in the catalogue either.

## Interfaces for 7-INT

```cpp
// core/update/arming.h, namespace mithnah::update
common::Result<void> armStagedUpdate(const QString& updateDir, const common::Clock& osClock, std::int64_t uptimeMs);
common::Result<void> disarmStagedUpdate(const QString& updateDir);
// launcher/client/heartbeat_client.h (returns 0 off Windows)
static std::int64_t LauncherClient::uptimeMs();
```

- At a quiet moment, call `armStagedUpdate(updateDir, common::systemClock(), LauncherClient::uptimeMs())`. Exit 75 at once, and only if it succeeded.
- Pass the raw PC clock, never a corrected app time.
- "Next start" now means the app itself arms after starting. The launcher never applies an update on its own.
- Find the app folder with `applicationDirPath()`, never a fixed `R\app`, because it can be `app.old\`.
- If exit 75 leads to no update, the next exit 75 waits for the crash backoff.

## Verified vs assumed

**Verified:** launcher logic on Linux with the fake file system, and the real `launcher.exe` under Wine.

**Unverified until CI or a real PC:**
- The open-file block in scenario 12 (Wine used a dangling link instead).
- GetTickCount64 across sleep and reboot.
- The in-place start on Windows 7.
- The real delay: one blocked rename can take about 5 s, so in-place start comes 10 s plus the try under way.

d8e2ef8 and 7bb5582 landed after my base. They touch none of my files, and I did not rerun the suite on them.

## Open items for the director

1. **My reading of decision 2:** an interrupted swap also needs a valid marker while the old version can still be put back. The launcher first restores `app\`, then decides. Trials and rollbacks never wait for a marker. Please confirm.
2. **Full disk:** a temporary one can use up all 3 build attempts in about 8 s and bar a good version for good. This follows the order as written. Spacing the attempts or exempting disk-full would fix it.
3. **Firewall:** the rule names `app\mithnah.exe`, so phones may not connect while the wall runs from `app.old\`.
4. **Remaining marker gap:** a PC with a dead battery that loses power between the marker write and the launcher's check, within 10 minutes of switching on, could accept the old marker after a restart.
5. **Known minors, not changed:**
   - A healthy version is rolled back if its confirmation is blocked 3 times.
   - Settings can be lost if the restore step itself fails (8 of 5000 random fault chains).
   - The launcher accepts names like `CON .txt`, `CONIN$` and `MITHNA~1.EXE`.
   - There is no `\\?\` long-path support.
6. **`test_settings_ui`** needs an owner: `update.auto` has no settings screen yet.

