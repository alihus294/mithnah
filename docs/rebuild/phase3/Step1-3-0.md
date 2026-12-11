## Work order 3-0 (storage primitive): report

The storage primitive is built and tested on Linux, and the core module discovery is now generic. On the final commit, the Release and ASan+UBSan suites both pass under all three time zones, and every deliberate breakage of the write protocol makes a test fail. The Windows code has never been compiled or run: no MinGW is available locally (the `mithnah-wine` image has no compiler), and downloading the toolchain would need the owner's permission. It stays unverified until Windows CI. I committed locally in 3 commits and did not push; my rules forbid pushing, so the main session needs to push and run Windows CI.

### Status
| Check | Result |
|---|---|
| Power-cut test: stop after every step and after every partial write, then read | PASS (Linux) |
| Transient-error retry tests | PASS |
| Release build plus the full suite under TZ=UTC, Asia/Baghdad, America/New_York (clean export of commit `5649893`) | PASS, 19/19 tests in each zone, no compiler errors or warnings |
| ASan+UBSan build plus the same three-zone suite (same export) | PASS, 19/19 tests in each zone |
| Red-then-green: 8 deliberate breakages of `atomic_file.cpp` | PASS, every one caught |
| CI hygiene greps (clock reads, private headers) on `core/storage` | PASS, no matches |
| Windows build | NOT RUN, unverified until CI |

### Evidence
**Power-cut test.** It replays a save and cuts the power after step k, for every k. When step k is a write, it also cuts after every partial prefix of that write. For each cut it builds every disk state the cut can leave behind, reboots, and reads. It also checks that a save which reported success survives a later cut, and that the rebooted machine can save again. Real output from the first green run (final commit has more prefixes per cut):
```
scenario=main-only validator=json cut_points=26 states_checked=177 violations=0
scenario=corrupt-main validator=json cut_points=25 states_checked=164 violations=0
scenario=leftover-temp validator=json cut_points=26 states_checked=332 violations=0
naive in-place writer: violations=150 first=cut after step 1 (partial 0): reader saw <error:storage.corrupt>, expected {"v":"old"} or {"v":"new-value"}
rename-without-flush writer: violations=51 first=completed write lost after power cut: saw
no-dir-sync writer: violations=1 first=completed write lost after power cut: saw {"v":"old"}
```
The last three lines are built-in negative controls: three deliberately wrong writers that the test must catch, and does.

**Breakages run against the final code** (lines from the first run; the final run on `5649893` showed the same pattern):
- Writing the main file in place: `FAIL! firstWrite() first-write: cut after step 3 (partial 0): reader saw <error:storage.corrupt>, expected <not_found> or {"v":"new-value"}`.
- No flush before the rename: `FAIL! ... completed write lost after power cut: saw <error:storage.corrupt>`.
- No directory sync after the rename: `FAIL! ... completed write lost after power cut: saw {"v":"old"}`.
- No per-file lock: `test_storage_platform: Totals: 6 passed, 1 failed` (`oneSerialQueuePerFile`, more than one write in flight).
- A locked main file falls back to last-good: `FAIL! exhaustedTransientReadIsNotCorruption() '!r.ok()' returned FALSE`.
- A corrupt main promoted to last-good: fails in all three test files.
- No retry at all: `FAIL! transientReadIsRetriedWithBackoff() 'r.ok()' returned FALSE`.
- Saving over a last-good marked keep-untouched: `FAIL! keepUntouchedLastGoodIsReadOnly(main corrupt)` and `(main missing)`.

**Three-zone runs on commit `5649893`**, Release and ASan alike, in each zone:
```
10/19 Test #10: test_storage_power_cut ...........   Passed
11/19 Test #11: test_storage_durable .............   Passed
12/19 Test #12: test_storage_platform ............   Passed
100% tests passed, 0 tests failed out of 19
```

**Two red runs along the way:**
- An earlier ASan run on the shared working tree went red because another worker had an unfinished `core/time` edit (`'Suppressed' is not a member of ProposalOutcome`). It was not from my code, and it was green once their commit landed. That is why the final runs used a clean `git archive` export of my commit.
- The clean export of commit `739f6fb` failed 2 of my own tests. A failed aside copy left an empty `.corrupt-1` file, so the next attempt used `.corrupt-2`. I fixed it in `5649893` (the partial copy is now removed) and re-ran everything above.

### What changed and the API for 3A/3B/3C
- **Save:** `DurableFiles::writeDurable(path, bytes, validator)` → `Status`.
- **Read:** `DurableFiles::readDurable(path, validator)` returns the bytes, which copy they came from (main or last-good), a read-only flag, why the main file was not used, and where a corrupt main was copied aside.
- **Validator:** the caller supplies a check that answers Intact, Corrupt or KeepUntouched. KeepUntouched is for a file a newer version wrote: it is readable, but saves are refused with `storage.read_only`.
- **Files next to `<p>`:** `<p>.tmp`, `<p>.last-good`, `<p>.last-good.tmp`, and `<p>.corrupt-N`.
- **Save sequence:**
  1. Read the main file.
  2. If it is intact and differs from last-good, refresh last-good the same way as step 3.
  3. Write the temp file, flush, close, atomic replace, directory sync.
- **Corrupt main:** it is copied aside before anything replaces it, and the save fails if that copy cannot be written. The same bytes are never copied twice, so a restart loop adds no files. Aside copies are never deleted.
- **Transient errors** (file locked, antivirus): retried 5 times with pauses of 50, 100, 200 and 400 ms, capped at 1000 ms. If they persist, the result is `storage.transient`, never a fall-back to last-good and never treated as corruption.
- **Serial queue:** synchronous, one lock per file path (case-folded on Windows), held in a `DurableFiles` object built once in `main()`.
- **Error codes:** all `storage.*` codes are in one place, `file_ops.h`, for 3D's catalogue.
- **Fault injection for 3A/3B/3C:** `MemoryFileOps` is an in-memory file system with power cuts, enumeration of every post-cut disk state, injected failures, and a record of every call and pause.
- **Windows replace call:** `MoveFileExW(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)` after `FlushFileBuffers`, rather than `ReplaceFileW`. The reasoning is in the header comment of `win_file_ops.cpp`: `ReplaceFileW` has no write-through option, fails on the first save, can leave the main path missing on partial failure, and merges the old file's attributes and ACL.
- **POSIX:** fsync the file, rename, fsync the directory.
- **Build discovery:** `core/CMakeLists.txt` now adds every `core/<dir>` that has a CMakeLists.txt, sorted and re-scanned when directories appear. Each must define `mithnah_<dir>` or configure stops with an error; `third_party/fdlibm` stays listed by name. CONVENTIONS §2b is updated.

### Files written (commits `72e88af`, `739f6fb`, `5649893`)
- `/home/ali/work/mithnah/core/storage/file_ops.h`
- `/home/ali/work/mithnah/core/storage/file_ops.cpp`
- `/home/ali/work/mithnah/core/storage/atomic_file.h`
- `/home/ali/work/mithnah/core/storage/atomic_file.cpp`
- `/home/ali/work/mithnah/core/storage/posix_file_ops.cpp`
- `/home/ali/work/mithnah/core/storage/win_file_ops.cpp`
- `/home/ali/work/mithnah/core/storage/memory_file_ops.h`
- `/home/ali/work/mithnah/core/storage/memory_file_ops.cpp`
- `/home/ali/work/mithnah/core/storage/CMakeLists.txt`
- `/home/ali/work/mithnah/tests/unit/storage/CMakeLists.txt`
- `/home/ali/work/mithnah/tests/unit/storage/test_storage_power_cut.cpp`
- `/home/ali/work/mithnah/tests/unit/storage/test_storage_durable.cpp`
- `/home/ali/work/mithnah/tests/unit/storage/test_storage_platform.cpp` (real file system: Arabic directory name, 4 writer threads plus an unlocked reader)
- `/home/ali/work/mithnah/core/CMakeLists.txt`
- `/home/ali/work/mithnah/docs/rebuild/CONVENTIONS.md` (§2b only)

The breakage script is in `/tmp/claude-1000/s/303728979244/scratchpad/mutate.py` and `/tmp/claude-1000/s/303728979244/scratchpad/mut.sh`; it is not committed.

### Verified vs assumed
**Verified on Linux:** everything in the Status table, the error-code mapping for both platforms (written as plain numbers, so the Windows table is tested on Linux too), and real POSIX error codes.

**Assumed, not verified:**
- The Windows code compiles cleanly under MinGW 8.1 with warnings as errors, and behaves correctly.
- `MOVEFILE_WRITE_THROUGH` makes a same-volume NTFS rename durable on return. I reasoned this but did not check it against the documentation.
- My claims about `ReplaceFileW`'s failure states come from memory of the documentation, not a fresh check.
- The in-memory file system models the POSIX worst case, not NTFS specifically.
- `ERROR_ACCESS_DENIED` is classified as transient, because on Windows it is usually an antivirus handle. A genuine permission problem will therefore show as `storage.transient` after about 750 ms of retries.
- **Likeliest Windows CI failure:** `oneSerialQueuePerFile`. Its reader keeps opening the main file while writers rename onto it. On Windows that rename fails until the handle closes, so it depends on the retry; the reader is throttled to one read per millisecond to make this unlikely.
- `std::thread` in the tests links without an explicit Threads dependency. That is fine on Linux; not checked on MinGW.

### Open items for the director
1. **Lock in core.** The per-file queue is synchronous, using a mutex inside core. That conflicts with the CONVENTIONS §6 line "no locks in domain code". It was chosen because 3A needs to know synchronously whether a save failed (no undo entry for failed saves). Approve the exception, or ask for an asynchronous queue.
2. **Files beyond the order's list.** I added `file_ops.cpp` (error mapping) and `memory_file_ops.{h,cpp}` (the fault-injecting file system, kept under `core/storage` so 3A/3B/3C can reuse it).
3. **Aside-copy cap.** After 50 distinct aside copies of one file, a corrupt main is replaced without a further copy, so saves keep working. Strictly, that departs from "never deleted"; confirm.
4. **Contract notes for 3A/3B/3C:**
   - The data directory must already exist; otherwise the result is `storage.not_found`.
   - Always pass a validator; without one, garbage could become last-good.
   - The validator runs under the file's lock and must not call back into the store.
   - Backslash-only paths are not split into directory and name; that is harmless on Windows, where the directory sync does nothing.
