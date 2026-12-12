# F7-A continued (w1b-A)

## Status
| Item | Status |
|---|---|
| 1. Ruling 28 / B1 | DONE on Linux. The ruling also needs a green **Windows** run, which is still open |
| 2. Ruling 13 + 30/N2 | DONE |
| 3. Ruling 16 | DONE |

**B1 cause, read in the Qt 5.15.2 source (github.com/qt):**
- `readNotification()` loops until no client waits or 30 connections are unfetched, then switches its notifier off.
- `nextPendingConnection()` switches the notifier on again, so the cap of 16 strands nobody as long as the handler re-posts.
- Accept errors are emitted inside that loop. The stale check now counts arrivals there, per listener.

**Deviation on "connected queued":** a direct slot only counts the arrival and posts one queued handler per listener. A plain `Qt::QueuedConnection` would queue up to 30 handlers, and each could take 16 in the same turn.

## Evidence
**Accept storm** (new `test_remote_accept_storm`: 400 clients, accept slowed by 1.3 ms, two 5 s rounds, about 12 s in total):

| | Old server | New |
|---|---|---|
| Phone's worst wait | 4.98 s | 0.02–0.10 s |
| Longest timer stall | 5064 ms | 27–37 ms |
| Socket objects at once | 3764 / 3810 | 58 or fewer |

**Flood test with slowed accept:**
- Old server, new test: `FAIL the working phone got … None`, `longestStallMs 8000`.
- New server: `6 runs, 0 failed`.

**Other red runs, by mutating each fix:**
- **Accept handler:** old code took `45 connections in one turn`. Without the re-post, 32 of 45 were accepted.
- **Config:** these mutants each fail their tests: never giving up, letting a clock jump count as waiting, treating an unreadable backup as absent, and not leaving last-good alone.
- **Temp files:** a looser name pattern plus followed links removed 6 files instead of 3.

**Final runs**
- Release, full suite: `100% tests passed, 0 tests failed out of 96`
- ASan, my modules: `0 tests failed out of 24`
- ASan flood: `flood: 20 runs, 0 failed, exit code 0, 0 sanitizer lines`
- ASan raw suite: `174 checks, 0 failed`
- `test_remote_server`: `78 passed, 0 failed`

## Files and commits (not pushed)
- `0769883`: B1, in `remote/server/**`, `remote/protocol/README.md` and `tests/integration/remote/**`.
- `1d6e6fd`: rulings 13 and 30, in `core/config`, `core/storage/atomic_file.*`, `core/content/custom_store.*` and tests.
- `014fbe6`: ruling 16, in `core/legacy_import/first_run.*`, `core/storage/file_ops.*` and tests.

No file outside my list was touched, and there are no new error codes.

## Interfaces for 7-INT
```cpp
// config/config_store.h
enum class ConfigHealth { Normal, RestoredFromBackup, Defaults, ReadOnly };
ConfigHealth ConfigStore::health() const;        // wall warning on RestoredFromBackup and Defaults
void ConfigStore::stateChanged();                // signal: state() or health() changed on a retry
std::int64_t ConfigStore::retryDueInMs() const;  // -1: nothing pending
bool ConfigStore::retryIfDue();
// content/custom_store.h
bool CustomStore::unreadable() const;            // readOnly() is now true as well
// legacy_import/first_run.h: call after the import is saved, next to removeLegacyCorruptCopies()
common::Result<LegacyTempFiles> removeLegacyTempFiles(storage::FileOps&, const QString& legacyConfigPath); // {removed, failed}
```
- **The `retryIfDue` timer is mandatory.** Nothing else ends the 60 s wait.
- Connect both `stateChanged` and `changed`. `changed` now also fires when a retry finds a better copy to show.
- If `failed > 0`, call `removeLegacyTempFiles` again at the next start.

**Behaviour**
- **During the 60 s:** the wall shows the newest readable backup, read-only, instead of Najaf defaults. `health()` already reports `RestoredFromBackup`.
- **Waiting time:** only scheduled waiting counts (retries at 2, 6, 14, 30 and 60 s).
- **Unreadable main file:** it is still never replaced (ruling 4). The backup is shown read-only.

## Verified vs assumed
- **Windows is unverified:** the storm test, its memory reading through `GetProcessMemoryInfo`, and the event order there. The storm prints `acceptErrors`, `longestStallMs`, `knocks` and `peakObjects`.
- **Stale check:** no test separates the new count from the old one. The old logic also passes, by event order. The new one is correct by reading Qt's loop.
- **Memory growth** is asserted only in non-ASan builds. The object count is asserted everywhere.
- **Not run:** the three time zones and Playwright.

## Open items for the director
1. **The warning does not survive a restart.** A restored backup is saved as the normal config, so the next start reports `Normal`. If the PC reboots before the operator opens settings, the warning is gone. Should 7-INT persist a "not yet seen" flag?
2. **"Untouched" lasts for this run and while the file stays unreadable.** After a restart, or once it can be read again, the next save replaces the old last-good, and any newer settings in it are lost. A copy aside would prevent that.
3. **Triple fault:** main damaged, no usable last-good, and the only backups unreadable. Following ruling 30 literally, the wall shows defaults read-only until a backup becomes readable, so the operator cannot save settings. Is that acceptable?
4. **Last-good restores count as `Normal`.** After a damaged main file, `health()` does not report the one change that was lost.
5. **New phones during an attack on Windows:** a client that resets before `accept()` may be reported as an accept error. The server then pauses accepting for 100 ms, so new phones may connect slowly. Paired phones should be unaffected. This comes from the documentation, not from a run.
