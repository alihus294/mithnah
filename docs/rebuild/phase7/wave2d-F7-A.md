## Hook (ruling 94), ruling 96 and ruling 97: committed and green on HEAD 95b86d9

**Commits** (on `rebuild`, explicit paths, not pushed):
- **`e4060f7`, hook (94):** `ConfigStoreOptions::beforeForeignSave` and `ConfigStore::foreignSaved()`. Commit id sent to "main". 7-INT `b7bd241` already uses them.
- **`257ebe2`, ruling 96:** the defaults are saved during that load. The damaged main and last-good are copied aside as `config.json.corrupt-N` (without a copy of main nothing is written). Damaged backups stay in their slots until a new backup takes the slot. Includes your approved line in `test_int_legacy_migration.cpp`.
- **`95b86d9`, ruling 97:** a correction counts as confirmed only from an intact `time.json`. In every other state the existing clock warning shows until the operator confirms. A stale-marked last-good gives correction 0 but keeps its last-seen stamp as a lower bound: an older stamp can only raise the warning, never move the time. Checked: main ok/missing/damaged/unreadable/newer × last-good ok/newer/missing/damaged/unreadable × four mark states (100 rows), plus 24 rows with a power cut after every step.

**Evidence:**
- Final HEAD: hygiene OK, full suite 117/117.
- Mutants, unmodified code green each time: hook 8/8, 96 2/2, 97 13/13 caught.
- ASan clean on 11 tests.
- The earlier help-golden and `test_int_app` (PIN) failures also failed on plain `62d7946`; both pass on 95b86d9.

**Needs an app change** (`app/wall/wall_model.cpp:85-86`, `app/integration/phone_dashboard.cpp:194-195`): `OsOffsetDisagrees` is checked first and hides the clock question. `kTimeWarningCorrectionUnconfirmed` should come first.

**Not verified:**
- Windows and real file locks.
- From reading only: `app/wall/wall_controller.cpp` shows Windows time without a warning when no time source exists.
- Deleting every `time.json*` file still looks like a first run.
