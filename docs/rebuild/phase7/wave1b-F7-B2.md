# F7-B continued (w1b-B)

All seven items are done in 4 local commits, not pushed. Windows-only behaviour is unverified until CI.

## Status

| Item | Status | Result |
|---|---|---|
| 1. Ruling 29 (N1) | DONE | The rollback now restores settings, marks the version bad and writes its result first; the renames come last. If a step is blocked while `app\` is the failed version, the old one starts from `app.old\` after 10 s. Later starts finish the renames. |
| 2. N3 | DONE | A rollback journal that does not fit `app\` is dropped, together with its snapshot. |
| 3. N4 | DONE | The journal gets `restored yes` before any tree is renamed, and nothing is restored after that. A cut before the line repeats the restore, which is harmless because no app has run. |
| 4. N5 | DONE | No update is applied on that start and the list is not rewritten. |
| 5. Ruling 7 | DONE | Too little space postpones the update, uncounted. One attempt is counted per armed marker. A mismatch marks the version bad at once. |
| 6. Ruling 3 | DONE | All three timing keys are written after the paint; a key that could not be measured is omitted. |
| 7. README | DONE | Contract updated; accepted limits are in section 11. |

**Also fixed, beyond the letter of item 1:**
- A failed trial that cannot be recorded (journal not writable) also ends in `app.old\`.
- The read-ahead is stopped before a rollback, so our own file handles cannot block the rename.

**Installer (read only):** it deletes `update\` and the `app.*` folders, but ignores a failed deletion for all except `app\`. Leftovers are therefore still possible, and the N3 check is needed.

## Evidence

**CR-1's unmodified probe, one hour with the rename blocked:**

| Blocked | Before (4ca283f) | After |
|---|---|---|
| first rename | `wall lit 0 s of 3600` | `wall lit 3590 s of 3600` |
| second rename | 3590 | 3590 |
| every rename | `0 s` | `3590 s` |

- **N3:** the fresh install went from `app=1.0.0 config=OLD` to `app=2.0.0 config=NEW`.
- **N4:** `cfg=orig (operator had saved operator2)` became `cfg=operator2`.

**Red without the fix:** I reverted 16 guards one at a time. 15 turned a named test red at once. The 16th (`app.old\` still present after a reinstall) survived, so I extended a test and it is now red too.

**Green:**
- **Full suite** on a clean export of e62a247: `100% tests passed, 0 tests failed out of 96`.
- **ASan**, launcher and update tests including fault injection: `100% tests passed, 0 tests failed out of 9`.
- **Wine:** `RESULT: PASS (0 failed)`, on launcher code identical to the commit. The new scenario s13 (first rename blocked) took 12.6 s in all. s9 wrote `main_entry_ms=26, window_created_ms=45, splash_painted_ms=50`.
- **Imports** (Wine cross build): GDI32, KERNEL32, USER32, msvcrt. Ruling 42 allows msvcrt. `run_wine.sh` now fails on any other import.
- `hygiene OK`.

I ran the suite once, not in three time zones.

## Files and commits

- `2406e35`: item 1 alone
- `6eface4`: items 2-5
- `1349d10`: item 6
- `e62a247`: READMEs (`/home/ali/work/mithnah/launcher/README.md`, `/home/ali/work/mithnah/core/update/README.md`)

**ci.yml:** `-RequireLauncherPhases` is on, but my edit was swept into the other writer's `a45ba90`. That is why it is not in my commits. I also replaced the two comment lines that said it was off.

No new `core/errors` code was needed.

## Interfaces for 7-INT

The functions the app calls have not changed:
```cpp
common::Result<void> mithnah::update::armStagedUpdate(const QString& updateDir, const common::Clock& osClock, std::int64_t uptimeMs);
common::Result<void> mithnah::update::disarmStagedUpdate(const QString& updateDir);
static std::int64_t mithnah::launcher::LauncherClient::uptimeMs();
```
New rules for the caller:
- **Arm at most once per quiet window.** Each new marker is a new attempt, so re-arming right after a failure can use up all three in one night.
- **An update can stay staged after exit 75 with no `last-result.txt`.** Causes: not armed, too little space, or an unreadable bad list. Try again in the next window.
- **Use `applicationDirPath()`**, because the app may run from `app.old\`.

Launcher-internal: `UpdateApplier::mustStartOldTree()`, `FileSystem::freeBytes(const std::string&)`.

## Verified vs assumed

**Verified:** the logic on Linux with the fake file system, and the real `launcher.exe` under Wine.

**Unverified until CI or a real PC:**
- The open-file block on Windows (Wine uses a dangling link instead).
- `GetDiskFreeSpaceExW` on a nearly full or quota-limited disk.
- The MinGW 8.1 build, its import table and the size cap.
- The 200 ms phase gate.
- The real delay: 10 s plus the try under way, up to 5 s per blocked step.

**My readings of the rulings:**
- "Package size" is the complete new tree, also for a delta. If free space cannot be read, the update is postponed.
- A file that cannot be *read* is a failed attempt, not a mismatch.
- A `staging.txt` that cannot be parsed is refused but marks nothing bad, because it names no trusted version.

## Open items for the director

1. **Damaged bad list:** "unreadable" covers a file that cannot be read. One that reads but holds garbage still counts as empty and is rewritten, as before. Blocking on it would stop updates until a reinstall. Please confirm.
2. **Unreadable list during a rollback:** the old version comes back, but the rollback stays open until the failed version can be listed. If the file never becomes readable, each launcher start costs about 8 s of retries.
3. **Bad at once, with a delta:** if an installed file in `app\` is damaged, a good version is barred, including its full package. The next version or the installer gets past it.
4. **Reinstalling the failed version over locked leftovers** cannot be told apart from the failed trial, so it is rolled back. If the installer had deleted only part of `app.old\`, that damaged tree would be used. Making the installer report folders it could not delete (owner P) would close this.
5. **A restore that itself fails** can still lose settings saved in between, an accepted minor: 3 of 5000 random fault chains, 8 in the last report.
6. **Stale text:** the timing contract in `tools/ci/coldstart.ps1` still says the two new keys do not exist yet (owner P).
