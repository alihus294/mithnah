## Work order 3A (ConfigStore): report

ConfigStore is built and tested on Linux. It is in two local commits, `0c529b4` and `3da5906`, which are not pushed because my rules forbid pushing. The main session needs to push and run Windows CI.

On a clean export of `3da5906`, the Release and ASan+UBSan builds both pass the whole suite (42/42) under all three time zones. Every deliberate breakage of the save order, undo and state rules makes a test fail.

The Windows build has not been compiled or run. It stays unverified until CI.

### Status
| Check | Result |
|---|---|
| Release build plus the three-zone suite (UTC, Asia/Baghdad, America/New_York), export of `3da5906` | PASS, 42/42 in each zone, no compiler errors or warnings |
| ASan+UBSan build plus the three-zone suite, same export (UBSan halts on error: `-fno-sanitize-recover=all`) | PASS, 42/42 in each zone |
| Property tests: random or garbage JSON gives a valid config or a defined verdict | PASS |
| Power cut through the 3-0 fault injection, at every step | PASS, 0 violations |
| Undo: phantom-entry cases and PIN/security cases | PASS |
| Newer schema gives a read-only state | PASS |
| Red-then-green: 12 deliberate breakages plus 2 new red tests | PASS: 10 breakages and both red tests fail with a FAIL line, 2 breakages abort a test (detail below) |
| CI hygiene greps (`tools/ci/hygiene.sh`) | PASS, "hygiene OK" |
| 3D catalogue has an entry for each of my 8 `config.*` codes | PASS (`core/errors/messages_ar.cpp`, codes 6001-6008) |
| Windows build | NOT RUN |

### Evidence
**Three-zone runs on `3da5906`.** The same lines appear in each zone, Release and ASan alike:
```
 8/42 Test  #8: test_config_schema ...............   Passed    3.02 sec   (ASan 18.24)
 9/42 Test  #9: test_config_store ................   Passed    0.07 sec
10/42 Test #10: test_config_undo .................   Passed    0.02 sec
11/42 Test #11: test_config_power_cut ............   Passed   17.22 sec   (ASan 103.73-113.41 s, timeout 600)
20/42 Test #20: test_legacy_import_config_v3 .....   Passed    0.08 sec
100% tests passed, 0 tests failed out of 42
```

**Power cut, real output.** For each step of a store operation it cuts the power, including partial writes. It then checks every disk state the cut can leave, reboots and loads. The config must be the complete old one or the complete new one, a save reported as successful must survive, and the store must be able to save again. For a migration, the migrated file must never exist on disk without its pre-migration backup.
```
scenario=update cut_points=24 states_checked=10840 violations=0
scenario=new-day cut_points=61 states_checked=17522 violations=0
scenario=first-run cut_points=54 states_checked=9748 violations=0
scenario=undo cut_points=107 states_checked=39634 violations=0
scenario=migrate cut_points=76 states_checked=23924 violations=0
```

**Property tests.** They are seeded and start from valid configs, then damage them at random:
```
property runs=20000 repaired=17847
garbage runs=20000 judged_intact=278
```
Every result passes `validateConfig` and round-trips exactly. A further 5000 random valid configs round-trip bit for bit, doubles included.

**Breakages.** Each was applied to an isolated copy, with sources touched so the build really recompiled. A first round ran on stale objects and is discarded; these are the results of the clean round:
- Undo recorded before the save: `FAIL! failedSaveChangesNothing() '!rig.store.canUndo()' returned FALSE`.
- Signal emitted before the save: `FAIL! ... Actual (spy.count()): 2`.
- Security fields undoable: `FAIL! securityAndOnboardingFieldsAreNeverUndone() ... undoList().size(): 3`.
- Newer schema judged Intact: `FAIL! verdictOfFileBytes(v4)` and `FAIL! newerSchemaIsReadOnlyAndNeverWritten()`.
- No-op written to disk: `FAIL! mutationOrderAndNoOps() Actual (fs.steps()): 2`.
- Coalescing keeps the phantom entry: `FAIL! coalescingBackToTheStartDropsTheEntry()`.
- Migrated file written before its backup:
  - `FAIL! migrateOnLoad() cut after step 14 (partial 0): migrated main without a durable pre-migration backup`
  - `FAIL! migrationBackupFailureKeepsTheOldFile()`
- Transient error resets to defaults: `FAIL! transientReadErrorIsUnavailableNeverDefaults()`.
- Undo not sealed after it runs: `FAIL! undoIsNeverCoalescedIntoAfterwards() ... size(): 1`.
- No strict validation: `FAIL! noOpsAndFailedSavesLeaveNoPhantomEntry()`.
- (0,0) accepted: `FAIL! locationBounds(zero-zero)`.
- For the last two, `test_config_store` aborted (reading the error of a successful result) instead of printing a FAIL line. In `3da5906` the tests check `codeOf()` / `!r.ok()` before reading an error, but I did not re-run these two breakages after that change.

**Two real bugs found in review, fixed in `3da5906`.** Both new tests were red against `0c529b4` and are green now:
```
FAIL! dailyBackupsSurviveSparseDays()  Actual (days.size()): 1  Expected (kDailyBackups): 7
FAIL! realFileSystem() 'saved.ok()' returned FALSE. (config.save_failed)
```
- **Daily backups on a weekly PC:** the slot was the day number mod 7, so a PC run once a week kept a single backup. Slots are now chosen by content: an empty slot first, then a future-dated slot, then the oldest day.
- **First save on a fresh install:** the data folder does not exist yet, and the first save failed with `storage.not_found`. It is now created before every save.

`futureDatedBackupIsReplacedFirst` also passed on the old code, by coincidence, so it guards the new rule rather than proving the fix.

### What changed (API for 3B/3C/Phase 5)
Module `mithnah_config`, linking storage, prayer, hijri and time.
- **`schema.h`**
  - `Config`: v3, every field.
  - `defaultConfig()`.
  - `parseConfig(QJsonObject)`: lenient, total. A broken field gets its default and is named in `issues`; unknown keys are dropped.
  - `normalizeConfig` and `validateConfig`: strict.
  - `configToJson`, `serializeConfig`.
  - `judgeConfigBytes`: the storage verdict. A `schemaVersion` above 3 gives KeepUntouched.
- **`config_store.h`, `ConfigStore` (QObject, main thread):**
  - `load()` returns a `LoadReport` whose state is one of FirstRun, Loaded, RestoredFromLastGood, RestoredFromBackup, ResetToDefaults, ReadOnlyNewerSchema or Unavailable.
  - `update(edit, Origin)` is the single mutation entry. It validates, diffs, saves durably, and only then updates memory, records undo, takes the daily backup and emits `changed(ConfigChange)` once.
  - `replaceAll(Config)` is for import. It always writes in FirstRun and clears undo.
  - `undo()`, `undoList()` (Arabic summaries), `canUndo()`.
- **`undo.h`:** 10 field-level entries; `onboardingCompleted` and `features.kioskLock` are never undone; same-field edits within 2 s coalesce (clock injected).
- **`backups.h`:** 7 daily slots plus `config.pre-migration-v<N>.json`.
- **`migrations.h`:** an injectable chain. The production chain is empty.
- **`diff.h`:** leaf diff plus the Arabic label table. The old labels are verified byte for byte against `src/main/prayer-times/index.js` (24 compared).

### Files written
- `/home/ali/work/mithnah/core/config/` (CMakeLists.txt; schema, diff, undo, migrations, backups and config_store, each as `.h` + `.cpp`).
- `/home/ali/work/mithnah/tests/unit/config/` (CMakeLists.txt, `config_test_support.h`, `test_config_schema.cpp`, `test_config_store.cpp`, `test_config_undo.cpp`, `test_config_power_cut.cpp`).
- Build trees are under `/home/ali/work/mithnah/out/3a/` (git-ignored) and can be deleted.

### Facts verified vs assumed
**Verified by tests:**
- The rules and bounds:
  - lat ±90 and lng ±180, checked as a pair; (0,0) rejected
  - adjustments ±60, maghrib delay 0-60, auto-hide 0-3600
  - free text must pass the ruling-13 WallText check
  - surrogate-safe truncation on read
  - the imam list is deduplicated
- No PIN, hash or token can reach the file.
- Every load state.
- No eager write on FirstRun.
- A wrong-thread call is refused.
- Re-entrant `update()` from a slot works.
- The real POSIX file system, including a data folder that does not exist yet.

**Assumed (no spec source; please rule):**
1. `textSize` is the enum normal / large / x-large, default large. It replaces `features.largeText` and zoom.
2. The clock default is "12" (old `defaultConfig`); the old coerce defaulted to "24".
3. The default location name is "النجف" (`cities.json` spelling), zone `Asia/Baghdad`, method `Jafari`.
4. Arabic labels for fields the old table lacked (zone, textSize, hijriCorrection, lat/lng, madhab, and others).
5. `locationSource` allowlist adds city, phone and import. `marja` must match `[A-Za-z0-9_-]{1,64}`.
6. The production migration chain is empty, because v3 is the first `config.json` version. A v1/v2 `config.json` is therefore judged corrupt.
7. `replaceAll` records no undo entry and clears the stack.
8. Undo is not PIN-gated inside the store; the caller decides who may call it.

**Omitted against "every field", by ruling:**
- `settingsPinHash`: secrets.json.
- `calendarDayOffset`: replaced by `hijriCorrection`.
- `features.settingsPin`: whether a PIN is set is asked of the secrets store.
- `features.largeText`: now `textSize`.

**Not verified:** Windows/MinGW build and run.

### Open items for the director
1. Push `0c529b4` and `3da5906`, then run Windows CI.
2. A 3C commit, `bba847f`, says it hands the import to 3A as `config::Config`. I have not reviewed that hand-off. Wiring `importOnFirstRun` → `replaceAll` in FirstRun is Phase 5.
3. Undo after onboarding: if onboarding finishes in the same `update()` as location and method, undoing that entry reverts location and method while onboarding stays completed. Decide whether onboarding should finish in a separate `update()`.
4. `hijriCorrection` expiry (`correctionSettlesOn`) belongs to the app; the store never expires it.
5. The `FileOps` seam has no directory listing or mkdir. Folder creation goes through `ConfigStoreOptions::ensureDir` (QDir::mkpath), which bypasses the seam.
6. `test_config_power_cut` takes about 113 s under ASan locally, against a 600 s timeout; watch it on slower CI runners.
7. The ASan run of my first commit's export, `0c529b4`, showed ASan failures in 3C (`test_legacy_import_golden`) and 3D (`test_log_logger`). Fix commits `82ae006` (3C) and `dad0936` (3D) say they address them, and the ASan run on `3da5906` is fully green.