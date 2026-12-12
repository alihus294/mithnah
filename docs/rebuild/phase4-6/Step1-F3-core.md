# F3-core (rulings 4, 5, 7-11, 13): PARTIAL

The F3 code is finished and its own tests are green. Two checks are not met:
- **Full ctest is 60/61.** The one failure is `test_errors_catalogue`, caused by error codes from other work orders.
- **There is no Windows CI result** for any F3 code.

Commits on `rebuild`:
- `c7ab1fa`: the previous worker's, already on origin. I reviewed it and tested it.
- `bacb64c`: mine, **local only, not pushed** (my rules forbid pushing). The main session must push it.

## Status
| Check | Result |
|---|---|
| Win32 errors on main: 8, 1450, 4, 170, 21, 32 and unlisted 1117 (config and storage); also 5, 23, 6 (storage) -> degraded, last-good read-only, no writes, recovery leaves main untouched | PASS (injected, Linux) |
| Gate calls < 50 ms with the secrets file locked | PASS (injected lock, Linux). Real weak-disk time not measured |
| Legacy file rewritten atomically without `settingsPinHash` | PASS, but **nothing calls it yet** |
| 0600 on POSIX, incl. last-good and corrupt copies | PASS |
| `e_fmod.c` vendored, no-libm check (Linux ELF) | PASS |
| samat reason `missing-glyph` | PASS |
| Base64 redaction, secrets last-good refreshed on every save (ruling 8) | PASS |
| **Full ctest, 3 time zones + ASan** | **FAIL: 60/61 in all four runs** |
| **Windows (MinGW 8.1, real Windows)** | **UNVERIFIED** |

## What I changed in bacb64c
The first item is the previous worker's uncommitted change, which I checked and kept. I found the other three in review.
1. **PIN lockout:** a "file busy" answer no longer counts as a failed PIN attempt. The PIN was never checked, so an antivirus scan could have locked the operator out.
2. **Security hole, PIN gate failed open:** if `secrets.json` was missing and its last-good copy was unreadable (e.g. Win32 8), storage reported "not found". That meant "no PIN", so the gate opened; config would have started a first run. It now returns the read error and stays closed.
3. **UI freeze:** the scheduled config retry could pause the UI thread for up to 750 ms. It now makes one try with no pause.
4. **Log leak:** salts and hashes in JSON with escaped quotes (`\"salt\":\"...\"`, as QDebug prints it) were not redacted. They are now.

## Evidence
**Red then green**
- `bacb64c`: the new tests against the old code gave 5 failing functions: `retryNeverPauses`, `secretsJsonBase64ValuesNeverSurvive`, `busyAnswersDoNotLockTheOperatorOut`, `missingMainWithUnreadableLastGoodStaysClosed`, `missingMainWithUnreadableLastGoodIsNotNotFound`. All pass after the change.
- Rulings 4, 7, 8, 9, 10: I reverted each behaviour in the current code (not the pre-change tree), and all 6 test programs failed. Example: `authorize took 750 ms`.
- Ruling 13: the real old `autohide.py` fails 2 of 16 tests.
- Rulings 5 and 11: no red run exists.

**Full runs.** The tree was a clean export; its `core/` and `tests/unit/` are byte-identical to `bacb64c`. Later commits by other workers are not covered.
```
=== ctest under TZ=UTC ===               98% tests passed, 1 tests failed out of 61   20 - test_errors_catalogue (Failed)
=== ctest under TZ=Asia/Baghdad ===      98% tests passed, 1 tests failed out of 61   20 - test_errors_catalogue (Failed)
=== ctest under TZ=America/New_York ===  98% tests passed, 1 tests failed out of 61   20 - test_errors_catalogue (Failed)
ASan: 98% tests passed, 1 tests failed out of 61   20 - test_errors_catalogue (Failed)   Total Test time (real) = 160.47 sec
prayer_no_platform_libm Passed   test_fdlibm_fmod Passed
tests/content: Ran 77 tests, OK (skipped=1: fontTools not installed)   hygiene OK
pack index: 560 decks, hidden {'incomplete': 4, 'missing-glyph': 1, 'pending-quran-text-review': 17}
```

**The one failure:** 38 error codes have no entry in `core/errors/messages_ar.cpp`. None is from F3 paths:
- update: 22
- content: 12
- slideshow: 3
- tracker: 1

**Windows**
- CI run 48991851124 stopped at CMake configure (`launcher/win/win32_file_system.cpp` was missing at that commit), so no F3 code was compiled there. Its Linux job was still running when I last looked.
- As a partial substitute I cross-built the storage layer only, with GCC 10, and ran it under Wine with real file locks:
  - Exclusive lock: error 32, reported as `storage.transient`, 0 ms.
  - Handle without delete sharing: `MoveFileExW` error 5, reported as `storage.transient`, 24 ms for a read plus a write.
  - In both cases main stayed intact and no temp file was left.

## Files written
- In `bacb64c`:
  - `/home/ali/work/mithnah/core/config/config_store.{h,cpp}`
  - `/home/ali/work/mithnah/core/log/redact.cpp`
  - `/home/ali/work/mithnah/core/security/secrets_store.cpp`
  - `/home/ali/work/mithnah/core/storage/atomic_file.{h,cpp}`
  - `/home/ali/work/mithnah/tests/unit/config/test_config_store.cpp`
  - `/home/ali/work/mithnah/tests/unit/log/test_log_redact.cpp`
  - `/home/ali/work/mithnah/tests/unit/security/test_security_secrets_store.cpp`
  - `/home/ali/work/mithnah/tests/unit/storage/test_storage_durable.cpp`
- `content/decks/samat.json` needed no edit: the reason is computed when the pack is built, because the deck schema allows no extra field.

## Verified vs assumed
- **Verified:** `e_fmod.c` matches a fresh netlib download (SHA-256 `2657de1a...5809`), and every hash in the fdlibm README matches.
- **Assumed:**
  - MinGW 8.1 compiles both commits without warnings.
  - The Windows directory flush works on real Windows (it is best effort, and failure is ignored).
  - Power-cut behaviour on real Windows disks.

## Open items for the director
1. **Assign the 38 missing catalogue entries** to the 4-0 and 6B owners. The full suite stays red until they are added.
2. **Push `bacb64c` and run Windows CI.**
3. **Decision: corrupt main plus a temporarily unreadable last-good.** I confirmed this case with a throwaway test and did not change it, because ruling 4 only covers an unreadable main.
   - Secrets stay closed with no retry until the app restarts.
   - With no daily backup, config resets to defaults and accepts writes, so later saves can overwrite the good last-good copy. If a backup exists it restores that instead (from reading the code).
   - Treating it like ruling 4 would protect the data. The cost is that config stays read-only if that disk sector is permanently bad. My change 2 already accepts the same cost when main is missing.
4. **Wiring needed in the app:**
   - Call `removeLegacyPinHash()` after the imported config is saved. Until then the old hash stays on disk.
   - Drive `retryIfDue()` on both the config and secrets stores.
5. **Old-app leftovers:** `prayer-config.json.corrupt-*.bak` and stray `*.tmp` files may still hold `settingsPinHash`. Ruling 9 covers only the main legacy file.
6. **Gate speed on a slow disk, unlocked:** a correct PIN now does up to 4 durable writes (ruling 8 doubles each save), each with several flushes. Measure it alongside the PBKDF2 timing (ruling 12).

