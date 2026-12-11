## Work order 3C (legacy importer and custom content): report

**Overall: PASS on Linux; Windows not run.** The final commit is `bba847f`. I built it from a clean `git archive` of that commit, with no warnings. The whole suite (42 tests, including 3A/3B/3D) is green in Release and in ASan+UBSan, under each of TZ=UTC, Asia/Baghdad and America/New_York. All 14 deliberate breakages of the rules I was given were caught by a failing test.

The Windows/MinGW build has never been compiled or run here; it stays unverified until Windows CI. I committed locally in 4 commits and did not push; the main session needs to push and run Windows CI.

### Status
| Check | Result |
|---|---|
| Golden JSON fixtures (13 cases, two stages, below) | PASS |
| Over-limit custom item rejected with a defined error, never cut, never evicted | PASS |
| Release, 3 zones, clean export of `bba847f` | PASS, 42/42 in each zone, build_exit=0, warnings_or_errors=0 |
| ASan+UBSan, 3 zones, same export | PASS, 42/42 in each zone |
| Red-then-green: 14 deliberate breakages | PASS, every one caught |
| `tools/ci/hygiene.sh` on the export | PASS ("hygiene OK") |
| Integration with committed 3A (`core/config`) | PASS (`test_legacy_import_config_v3` plus the fuzz) |
| 3D catalogue gate (`test_errors_catalogue`) | PASS. 3D already has entries for every `legacy_import.*` and `content.*` code; I added no new code literal. |
| Windows build | NOT RUN |

### What was built
**`core/legacy_import`** imports the old app's `prayer-config.json` (schema 0, 1 and 2) on first run.
- **Stage 1 (`legacy_config`)** reproduces the old code's `coerce(migrate())`, including its JavaScript rules (`Number()`, `Math.round`, `trim`, UTF-16 `slice`).
- **Stage 2 (`config_mapping`)** maps that result to the new fields and adds one notice per loss. Notices carry codes, field names and numbers only.
- **`toConfigV3()`** hands the result to 3A as a `config::Config` for `ConfigStore::replaceAll()`. If 3A's `parseConfig` would have to repair any field, it refuses with `config.invalid_value` rather than accept a silent default.
- **`importOnFirstRun()`** reads the old file with `FileOps::readAll` only:
  - It skips the import if `config.json`, its `.last-good` or `.corrupt-1` exists.
  - A transient lock is retried with backoff, then returned as `legacy_import.transient`, never as "no legacy file".
- **Errors:** `too_large`, `corrupt`, `future_schema`, `transient`, `io`, `city_table`. In every case nothing is imported and the old file is untouched.
- **`CityIndex`** finds the nearest city in `content/data/cities.json` by great-circle distance, so it works across ±180°.

**`core/content` (`custom_store`)** holds the operator's own duas, ziyarat and taqibat in one durable file through 3-0's storage.
- **Limits:** id `custom:…` ≤80, title ≤200, source ≤120, body ≤20,000 UTF-16 units, 100 items per tab.
- Each limit has its own error code. A full tab refuses new items instead of evicting old ones.
- A lone surrogate is refused as `content.item_invalid`, because it would not survive the UTF-8 file.
- **Imports** `mithnah.custom-content` v2 and `mithnah.custom-duas` v1:
  - files over 5 MB are refused;
  - a tab that is not an array, or an unknown version, refuses the whole file;
  - existing ids and repeats within the file are skipped;
  - the outcome of each entry is reported, and the whole import is written once.
- **Loading:**
  - a corrupt file loads as empty and is copied aside;
  - a transient read refuses every change (`content.not_loaded`);
  - a newer schema loads read-only.

### Evidence
**Golden fixtures** are in `tests/fixtures/legacy/`.
- **Stage 1:** for each `prayer-config/*.input.json`, the C++ result must equal `*.old-view.json`, which the old app's own `config.js` printed under node (`oracle.js`, with `adhan` stubbed).
- **Stage 2:** the result must equal the hand-written `*.expected.json`, config and notices in order.
- **Cases (13):** defaults-v2, typical-v2 (with PIN hash, kiosk lock, intl-islamic, offset 1, GPS fields), schema1 (islamic-tbla), schema0, bounds-max, bounds-min, bounds-extra, out-of-bounds, zero-location, wall-text, antimeridian, schema-string, future-schema.
  - bounds-extra covers a 121-unit location name, 40 imam names of 120 characters (the old 16 KB budget stops at 34), and a 41-character `locationFixedAt`.
- **Corrupt inputs** are generated in the test: every truncation of a real file, non-object top level, a byte order mark, and the 1 MiB boundary. A 3000-case mutation fuzz requires every successful import to pass `toConfigV3` with every field round-tripping.
- **PIN leak check:** no 16-character piece of the fake salt or hash appears in the mapped config, the notices, the stage-1 view or any error message.

**Breakages (red), then green after restoring.** Eleven ran on the tree that became `4425119`. Real lines:
- Truncate the body on import: `FAIL! TestCustomStore::importOverLimitRejectsEachWithItsCode()`.
- Evict when full: `FAIL! TestCustomStore::fullTabRefusesNeverEvicts()`.
- No PIN notice: `FAIL! pinHashNeverLeaves() 'pinNotice' returned FALSE`, plus 2 golden notice mismatches.
- Legacy file renamed after reading: `FAIL! importsWhenNoNewConfig() ... (the importer called a writing file operation)`, 5 failures.
- Future schema accepted: `FAIL! stage1MatchesOldApp(future-schema) ... the old app refused this file; the importer must too`, and more.
- Transient treated as missing: `FAIL! TestLegacyFirstRun::persistentLockIsTransientNotMissing() '!r.ok()' returned FALSE`.
- No forced largeText: `FAIL! stage1MatchesOldApp(schema0) ... (features.largeText: got [false] want [true])`.
- No Hijri-offset notice: 2 golden notice mismatches.
- Re-import over a new config: `FAIL! notFirstRun(main|last-good|corrupt aside)`.
- Adjustment clamped silently: `FAIL! ... (adjustmentsMinutes.dhuhr: got [60] want [0])`.
- PIN hash copied into a field: `FAIL! pinHashNeverLeaves() ... (a piece of the PIN hash leaked)`.

Three more ran on the final code:
- Adapter ignores repairs: `FAIL! adapterRefusesWhatV3WouldRepair()`.
- textSize not a v3 value: golden failures plus `FAIL! everyFixtureIsAValidV3Config() ... (bounds-max.input.json: textSize)`.
- Lone surrogate accepted: `FAIL! loneSurrogateIsRefusedNotAltered()`. This test was also red against the code before the fix: `Actual "ok" Expected "content.item_invalid"`.

**Red runs along the way:**
- The first ASan run (`4425119`) was red because of my own test data: `global-buffer-overflow in corruptInputs_data()`. A `QByteArray(...,14)` read past a 13-byte literal; fixed in `82ae006`.
- The ASan run of `b18d57e` was red in 3D's `test_log_logger` (heap-use-after-free), not my code. 3D fixed it in `dad0936`, and it is green on `bba847f`.

### Files
- Code: `/home/ali/work/mithnah/core/legacy_import/` (`errors.h`, `detail/js_value.{h,cpp}`, `legacy_config.{h,cpp}`, `city_index.{h,cpp}`, `config_mapping.{h,cpp}`, `config_v3.{h,cpp}`, `first_run.{h,cpp}`, `CMakeLists.txt`) and `/home/ali/work/mithnah/core/content/` (`custom_store.{h,cpp}`, `CMakeLists.txt`).
- Fixtures: `/home/ali/work/mithnah/tests/fixtures/legacy/` (`gen-inputs.py`, `gen-custom.py`, `oracle.js`, `gen-old-views.sh`, `prayer-config/`, `custom/`).
- Tests: `/home/ali/work/mithnah/tests/unit/legacy_import/` (js_value, golden, first_run, config_v3) and `/home/ali/work/mithnah/tests/unit/content/test_content_custom_store.cpp`.
- Commits: `4425119`, `82ae006`, `b18d57e`, `bba847f`. Only my paths, not pushed.

### Verified vs assumed
**Verified:**
- The old app's view of every fixture, by running its own code under node 24.
- The mapped configs pass committed 3A `parseConfig`/`validateConfig` with no repairs.
- The old file is only read (operation log) and its bytes are unchanged.
- A power cut at every step of a custom-store add leaves the old or the new list.
- 3A's store writes nothing on `FirstRun` and offers `replaceAll()` (read in `config_store.h`).

**Assumed or unverified:**
- Windows behaviour: no Windows build.
- `tests/fixtures/**` is not in `.gitattributes`, so a Windows checkout may have CRLF. The tests compare parsed JSON, so this should be harmless, but it is unverified on Windows.
- Qt `QJsonDocument` and JS `JSON.parse` may differ on duplicate keys and exotic escapes; not tested.
- `QString::toLower` versus JS `toLowerCase` for de-duplicating imam names differs on rare characters.
- The old exporter's v1 files may carry a version field other than 1; such files are refused.

**Process note:** the scratchpad directory is shared with the 3A worker; we each overwrote the other's `sync.sh` once. My builds then moved to `scratchpad/w3c` and clean `git archive` exports; all runs of record used those exports.

### Open items for the director
1. An invalid location (out of range or (0,0)) becomes Najaf with onboarding off, plus a notice.
2. An adjustment outside ±60 is reset to 0 (the computed time) rather than clamped to ±60, plus a notice.
3. `features.kioskLock` is forced off, because no PIN comes over. The PIN notice fires when a hash was present or when `features.settingsPin` was on, even without a valid hash.
4. No notice is given for the changed base of `jafari` (old ICU astronomical calendar, new Umm al-Qura table). The displayed day may move for every jafari user.
5. Free texts are cleaned to the wall-text rule: tabs and line breaks become spaces; bidi and format characters and lone surrogates are removed; each change gets a notice. This conflicts with CONVENTIONS §7 ("never strip stored Arabic"), and `wall_text.h` leaves the cleaning decision to the importer. Please rule.
6. Custom titles and bodies are not checked against wall text; they are stored verbatim, since bodies contain newlines.
7. `locationSource` keeps the old value. 3A's schema also offers `"import"`; should the importer set it?
8. Out of 3C scope: copying `mosque-logo.png`, and wiring `importOnFirstRun` → `toConfigV3` → `replaceAll` → showing notices (Phase 5).
9. The caller passes the legacy path. The old `productName` is "Mithnah", so the old Electron userData is probably the same `%APPDATA%\Mithnah` folder as the new data (different file names). Unverified.
10. Push and Windows CI for `4425119..bba847f`.
