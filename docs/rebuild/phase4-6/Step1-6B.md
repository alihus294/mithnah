# 6B update packages: final report

## Status: PARTIAL
The 6B code is finished and all its own tests pass. Two things are still open:
- The full suite is red on one gate in `core/errors`, which is outside my file list.
- The Windows code has not run on real Windows.

| Check | Result |
|---|---|
| Rejects tampered file, tampered manifest, bad signature, downgrade, wrong-base delta | PASS |
| Rejects path traversal (`../`, absolute, drive letters, UNC, ADS `:`) in the manifest and in zip entry names | PASS |
| Resume against the local HTTP server, Linux socket client | PASS |
| Resume through WinINet on Windows | NOT RUN, needs Windows CI |
| mkupdate / sign / keygen round trip with a test key | PASS |
| Full + delta end to end through 6A's `UpdateApplier` (in-memory file system) | PASS |
| Full + delta + rollback through the real `launcher.exe` under Wine (manual run) | PASS |
| ASan, update + launcher tests | PASS, 9/9 |
| Three time zones, update tests | PASS, 6/6 in each |
| Full suite | **FAIL, 60/61**: `test_errors_catalogue` |

**Commits (local, not pushed, because my rules forbid pushing):** `6c39963`, `0341930`, `3905fad` (docs and comments only).

**Which commit was tested:**
- Full suite, time zones and ASan ran on a clean checkout of `0341930`.
- The six update tests were rerun on `df32c56` and passed.
- Nothing was rebuilt after `3905fad`.

## The red gate
38 error codes have no entry in `core/errors/messages_ar.cpp`: 22 are mine and 16 came from 4-0, so it was already red without 6B. `catalogue.h` has no number block for updates, so this needs a block plus Arabic text.

My codes, all `update.*`: `bad_feed`, `bad_manifest`, `bad_path`, `bad_signature`, `bad_version`, `cancelled`, `download_mismatch`, `hash_mismatch`, `http_status`, `io`, `no_package`, `no_trusted_key`, `not_a_package`, `not_newer`, `open_failed`, `package_mismatch`, `too_large`, `transport`, `unsigned`, `url_refused`, `wrong_base`, `wrong_product`.

## What changed after the resume
The ASan leak was in a test helper (`writeZip` never freed miniz's buffer), not in shipped code. The previous worker had already fixed it, and ASan is now clean.

Problems I found in the inherited work and fixed:
1. **Feed went stale on signing.** `latest.json` pins the `.mup` file's hash, but signing rewrites that file. A feed built before signing would have made every device fail with `update.download_mismatch`. `mkupdate.py latest` now refuses unsigned packages, and the README gives the signing order.
2. **Bad versions.** `stagePackage` now reads `bad-versions.txt` itself, so a caller cannot forget it.
3. **Endless delta refusal.** `choosePackage` would pick the same misfitting delta forever. The new `DeltaPolicy::FullOnly` is the way out.
4. **Windows device names.** `CONIN$`, `CONOUT$`, `CON .txt` and `COM¹` are now refused.
5. **Antivirus locks.** The final delete and rename in staging now retry for up to 750 ms each. No test covers this.
6. **WinINet.** It uses smaller reads and keeps bytes that arrived before an error.
7. **Python tools.** They now reject unlisted or duplicate entries and a version with a trailing newline.
8. **Tests.** The connection cut is now deterministic.

## Evidence
**New tests, red before the fixes:**
```
FAIL!  : manifestPathTraversal(device, space before the extension) / (console device) / (console device out) / (device, superscript digit)
FAIL!  : TestUpdatePackage::stagingReadsBadVersionsItself()
FAIL feed refuses an unsigned package
FAIL package with an unlisted payload file rejected
FAIL version with a trailing newline refused
FAIL device name variants refused
test_update_feed: error: 'DeltaPolicy' has not been declared   (red was a compile error)
```

**Inherited tests.** I disabled one guard at a time in a separate worktree. The clean code passed 5/5 before and after.
```
signature          -> rejectsTamperedManifest, rejectsBadSignature, productionKeysEmptyByDefault, usbScanPicksNewestValid
payload hash       -> rejectsTamperedFile
version compare    -> rejectsDowngradeSameAndBadVersion
delta base version -> delta(other base version)
delta base bytes   -> delta(base file modified)
manifest path      -> manifestPathTraversal (all 23 rows)
zip entry path     -> zipEntryTraversal(files/../, drive, backslash, ADS)
Content-Range      -> lyingContentRangeRestarts
200 to a Range     -> serverIgnoringRangeRestartsCleanly (missed at first; test tightened)
final hash         -> corruptPartIsDetectedAndRedownloaded
prayer margin      -> prayerMargins, graceAfter48Hours, prayerServiceAdapterCoversMidnight
```

**After the fixes:**
```
Full suite:  98% tests passed, 1 tests failed out of 61   (20 - test_errors_catalogue)
TZ=UTC / Asia/Baghdad / America/New_York: 100% tests passed, 0 tests failed out of 6 (each)
ASan update|launcher: 100% tests passed, 0 tests failed out of 9
```

**Real `launcher.exe` from `df32c56` under Wine**, with Python-built packages staged by the C++ code:
```
stage 2.mup -> ok   result confirmed   2.0.0   APP == 2.0.0 (full)
stage 3.mup -> ok   result confirmed   3.0.0   APP == 3.0.0 (delta)
stage 4.mup -> ok   result rolled-back 4.0.0 trial.no_healthy   APP == 3.0.0 (rolled back)
stage 4.mup -> update.bad_version
```

## Files written
- `/home/ali/work/mithnah/core/update/**`
- `/home/ali/work/mithnah/core/third_party/monocypher/**` and `/home/ali/work/mithnah/core/third_party/miniz/**`
- `/home/ali/work/mithnah/tools/update/**`
- `/home/ali/work/mithnah/tests/unit/update/**`

## Verified vs assumed
**Verified**
- Monocypher 4.0.3 (CC0 or BSD-2) and miniz 3.1.2 (MIT): I downloaded the official archives again. Their SHA-256 match the READMEs, and all 8 vendored files are byte-identical.
- The WinINet source, built with GCC 10 and a small QString stand-in, passed a manual run under Wine. It covered plain download, Range, a cut connection, redirect with Range, 404 and abort.
- 6C's `mup_tool` tests passed with my tool changes (5/5).

**Not verified**
- Apart from that one file, nothing in `core/update` or its tests has been compiled for Windows or with MinGW 8.1.
- `removableDriveRoots()` and resume through WinINet on real Windows have never run.
- Upstream release dates and the Monocypher SHA-512 note are inherited from the previous worker.

## Open items for the director
1. **Error catalogue:** assign a number block and Arabic text for the 22 codes. 4-0's 16 codes need entries too.
2. **Online feed (6C / owner):** the owner steps in `release.yml` stop at signing the `.mup` files. Nothing builds or attaches `latest.json` and its `.sig`, and no feed URL or host is decided. Online updates cannot work until then; USB updates do not need the feed.
3. **Production key (owner):** 6C wired `MITHNAH_UPDATE_PUBKEY_A` into the release. The owner must generate the key offline and set that variable. Until then a build trusts no updates.
4. **Quiet-time choices to confirm:**
   - The prayer margins also block "install now" and apply-at-startup.
   - Unknown prayer times skip the prayer rule.
   - After 48 hours staged, any quiet moment qualifies, not only 02:00-03:30.
5. **USB:** only drives Windows reports as removable are scanned. Large external disks often report as fixed and would be missed.
6. **Phase 7 wiring:** stage only after the healthy signal, and only on a worker thread. Notes are in `core/update/README.md`.
7. **Existing bug, not my file:** `parsePart` in `core/src/version.cpp` can overflow a 32-bit `long` on a 10-digit version part before its length check runs.
8. **Shared tree:** when last tried, configure failed on another worker's unfinished `remote/server` (`tests/integration/remote` had no `CMakeLists.txt`).

