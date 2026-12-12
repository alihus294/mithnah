# F7-A report

All 12 parts are DONE on Linux. They are in three commits on `rebuild` instead of two, not pushed. Windows is unverified until CI.

**`ctest` stays red on `test_settings_ui` until U2 acts.** The new leaf `update.auto` has no row. Add `QStringLiteral("update.auto")` to `noUi` in `/home/ali/work/mithnah/tests/unit/settings_ui/test_settings_ui.cpp` (about line 162), or add the settings row. I left the file alone because it is not mine.

## Status
**Commit `144f13d`**
- **A-B1:** a last-good that exists but cannot be read now returns its own error, for reads and for writes. One test each for storage, config, secrets and custom_store.
- **Busy and 250 ms:** a locked file gives `storage.transient`, and the phone gets `busy`. Main, last-good and both backups share one 250 ms pause budget.
- **Redaction:** covers secrets after a bare word or an arrow, in an array or `QByteArray(...)`, and by shape.
- **PIN gate:** a right PIN with no earlier failures writes nothing. A wrong one is saved once, and "wrong" is answered only after that save.
- **Inflation:** miniz writes into a buffer of exactly the declared size.
- **Also done:** `update.auto`, deletion of `.corrupt-*.bak` copies, and old-export import.

**Commit `3046cc3`**
- **Devices:** 8, no expiry by time. A ninth pairing evicts the least recently used, choosing unconnected devices first. Recency is record order, not clock time.
- **Listener:** it resumes after `acceptError`.
- **CSP:** `connect-src 'self' ws://<validated Host>`, with one test tying the wall and mock strings together.

**Commit `caa2e81` (extra):** my first export import silently switched off this wall's kiosk lock. The lock now follows the wall.

## Evidence
Red came from reverting or mutating each fix in a scratch copy:

| Defect | Without the fix |
|---|---|
| A-B1 | storage, config, secrets and custom_store tests fail |
| Busy | phone gets `internal` |
| 250 ms cap | `one save paused 650 ms` |
| Inflation | `peak memory grew by 255 MB` |
| Redaction | salt printed in full |
| PIN gate | a right PIN touched the disk |
| Listener | never answers again |
| Ninth device, 90-day expiry, CSP, kiosk lock | their tests fail |

There is no red run for pure additions: `update.auto`, `removeLegacyCorruptCopies`, `importLegacyExport`, `listFiles`.

Final runs:
- **Release, three zones** (at `3046cc3`): `99% tests passed, 1 tests failed out of 95` in each zone, only `test_settings_ui`. After `caa2e81` I re-ran the `legacy_import` tests (4/4) and the full ASan suite.
- **ASan+UBSan** (at `caa2e81`): the same single failure and 0 sanitizer reports. The flood test did all 20 runs (`run 20 ok`).
- **Playwright:** mock wall `124 passed`. Real testhost, page and pairing specs only: `30 passed, 10 skipped`.
- **Reviewer A's probes:** `fd`, `fd2` and `fd3` all recover, `last.py` 20/20 in each phase, `attack.py` `TOTAL 63 failed 0`.

## Interfaces for 7-INT
```cpp
// legacy_import/first_run.h: call after the import is saved, next to removeLegacyPinHash(); if failed > 0, call again at next start
common::Result<LegacyCorruptCopies> removeLegacyCorruptCopies(storage::FileOps&, const QString& legacyConfigPath); // {removed, kept, failed}
// legacy_import/config_v3.h (U2)
bool isLegacyExport(const QJsonObject&);
common::Result<LegacyExportImport> importLegacyExport(const QByteArray&, const MappingContext&, const config::Config& current); // {config, notices}
// RemoteServer signal, just before devicePaired: the wall must show the name
void deviceEvicted(const QString& deviceId, const QString& deviceName);
// SecretsStore
common::Result<PairedDevice> addDevice(const QString& name, const QSet<QString>& inUse = {}); // PairedDevice::evicted
common::Result<std::optional<DeviceInfo>> evictionCandidate(const QSet<QString>& inUse);
// config::Config
bool updateAuto; // "update.auto"
```
- `importLegacyExport` keeps this wall's `updateAuto`, its kiosk lock, and its Hijri correction if the calendar is the same. The caller still keeps `onboardingCompleted` and calls `replaceAll(..., Origin::Import)`.
- `ConfigStore::update`, `replaceAll` and `undo` can now return `storage.transient`.
- `pruneExpiredDevices` is gone. `security.device_limit` is no longer returned, but its number stays reserved.

## Files outside my list
- `/home/ali/work/mithnah/tests/e2e/harness/mock-wall.mjs` lines 26 and 204, and `/home/ali/work/mithnah/tests/e2e/specs/page.spec.mjs` line 49. That is three lines, not the one you allowed, because the host is now part of the string.
- `/home/ali/work/mithnah/tests/unit/errors/test_errors_catalogue.cpp`: one added line. It exempts `update.auto` from the scanner; it is not a code pin.

## Not verified
- **Windows:** `acceptError` recovery, `listFiles`, miniz on 32-bit, and real antivirus locks.
- **PIN timing on Windows:** `pinGateTimingOnTheRealDisk` prints `event=pin.gate_timing` in the `-V` log. On Linux a right PIN took 0.03 ms and a wrong one about 40 ms, with PBKDF2 set to 1 iteration.
- **Older iPhones:** that they need the explicit `ws:` source is an assumption. No real phone was tested.

## Open items for the director
1. **PIN write order** (your FIX-QUEUE item 3): I kept your ruling. If the disk refuses writes, or the app is killed before the save, one guess per app start goes unrecorded. After a guess that could not be saved, even the right PIN is refused until a write succeeds.
2. **A-B1 trade-off, please accept:** a corrupt main plus a permanently unreadable last-good now stays Unavailable. Before, it restored the daily backup.
3. **The 250 ms limit** covers retry pauses, not disk I/O time. Custom-content saves are not capped.
4. **The mock wall** still refuses at 16 devices with `busy` (`mock-wall.mjs:318`); its owner should align it with decision 6. No spec depends on it.
5. **Old `<config>.<pid>.<hex>.tmp` orphans** may also hold the PIN hash. They are not deleted.
6. **Eviction order on disk** is saved at most once per device per day, plus once per device per start. After a restart it can be slightly stale.
7. **An export whose `schemaVersion` is a string** is refused by the new import, though first-run import accepts it. I found no old-app path that writes one.

