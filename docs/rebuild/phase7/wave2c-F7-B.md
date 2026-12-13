Increment for rulings 99-103 is done. Two commits, nothing pushed: 8c3fb5e (the main work) and 69f25c4 (a fix found by the advisor, plus tests). One check is red: the full suite fails in test_int_app, which is not my code.

**What changed** (all in /home/ali/work/mithnah: launcher/core/update_applier.{h,cpp}, launcher/core/formats.h, launcher/README.md, core/update/{package,staging}.{h,cpp}, core/update/CMakeLists.txt, core/update/README.md, plus tests)
- **Ruling 100:** a missing or zeroed journal no longer darkens the wall or restarts a crashing version for ever. The launcher rebuilds the journal from the folders (a trial with one start used, or a rollback if the failure is known). A healthy version is never put on trial again: confirm first renames the snapshot to snapshot.confirmed, or writes `confirmed` in the journal.
- **Ruling 99:** a hash mismatch, an incomplete or malformed staging and a failed build are discarded and counted, never barred. Only a failed trial bars a version. core/update writes every staged file and folder to disk through the core/storage code (core/storage not edited) before it publishes staging\.
- **Ruling 101:** nothing is restored while app.new\ exists. Each snapshot records its version, so a leftover undeletable one says nothing about the next version. A journal that cannot be deleted does not bar a healthy version.
- **Rulings 89 and 102:** last-result.txt carries the count of discards in a row, kept in update\discards.txt. A success or another version resets it. The README explains how the app tells this count apart from build_interrupted.

**Red, then green** (reviewer's probes)
- Lost or zeroed journal with a crashing version: before, lit 0/600 then 0/600; now 601/600 then 601/600.
- Zeroed staged file: before, the version was barred with count 0; now not barred, count 1.
- Undeletable snapshot.restored or snapshot.confirmed: before, the healthy version was barred; now it is confirmed.
- My new tests fail on the b7fd984 launcher (26 failures).
- 30 mutants of the new guards each fail at least one test.

**Checks on 69f25c4**
- Launcher and update tests, plus ASan: 9/9 pass.
- Fault chains (6000 runs, now losing and zeroing journals and staged files): good versions barred 0, no lost-settings case without a blocked restore, longest dark time 9 s.
- Wine: all scenarios pass, including the new s18-s20; imports are only kernel32, user32, gdi32 and msvcrt. hygiene.sh is OK.
- Full suite: 115/116. test_int_app fails at line 291: the restored-config notice stays after the PIN. That file belongs to another agent and is being edited in the working tree now.

**Decisions to confirm**
- Three failed builds no longer bar and add 3 to the count, so the app stops at once.
- A malformed staging is counted under the version `unknown`.
- A rollback whose journal is lost straight away gets one more start; I listed this under accepted limits without a ruling.

**For 7-INT:** packages that fail the signed manifest are not counted by the launcher; the app counts them in its own state and deletes the package. The discard result now carries a count with a limit of 3 (`kMaxDiscards`). `staging.malformed` means stage again.

**Not verified:** the cost of writing to disk on a slow drive (my estimate is 4-20 s on a worker thread, not the UI thread), long paths and file sharing on Windows, and the 576000-byte size cap on the MinGW 8.1 build until CI runs.
