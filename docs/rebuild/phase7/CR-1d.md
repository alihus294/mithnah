**CR-1c on 8c3fb5e and 69f25c4 (ruling 103): ACCEPTED, no blocking defects.** Code reviewed and probes run on 69f25c4; HEAD differs from it only in `core/storage/atomic_file.*`, not in the launcher or `core/update`.

**1. Zeroed staged file:** fixed. Zeroed, truncated or missing payload: `listed=0`, `rejected/staging.hash_mismatch/1`, then 2, 3, 4 on each new go. A good package after that is confirmed and `discards.txt` is cleared.
- Disk sync on Windows: each staged file and `staging.txt` gets `FlushFileBuffers` before the rename (`core/storage/win_file_ops.cpp:64`, used by `core/update/package.cpp` and `core/update/staging.cpp`).
- Folders get only a best-effort flush whose failure is ignored (`win_file_ops.cpp:118-124`). That is acceptable: file data is on disk before `staging\` gets its name, and if the folder rename is lost, nothing is staged and the app stages again.

**2. Zeroed or missing trial journal with a crashing version:** fixed, before 0/600 s lit, now 601/600 s; `listed=1`, no second start of the failed version.
- Journal zeroed or deleted after every step of an update (96 runs): never dark, failed version never started twice, good version never listed, nothing left behind, startup never stuck.
- The rebuild cannot take a half-built `app.new\` for a trial. Its snapshot names the new version while `app\` is still the old one, and an existing `app.new\` blocks it anyway (`launcher/core/update_applier.cpp:209-225`).

**3. Earlier findings 3, 4 and 6, and the README gaps:**
- Finding 3: fixed; the operator's save survives.
- Finding 4: fixed; a healthy version is confirmed, not barred.
- Finding 6: fixed; with an undeletable leftover snapshot (`.restored`, `.confirmed` or `.returned`), 1.1.0 is confirmed.
- README: both gaps closed (lines 111, 310).

**72,000 lasting-fault chains:** no good version listed, every settings loss had the restore or the snapshot rename blocked, longest dark time 13 s, nothing left open.

**4. Attacks on the new code:** no defect found.
- The discard count needs the app's back-off at 3 (`kMaxDiscards`), which comes in 7-INT commit 3. If `discards.txt` cannot be written, the count stays as it was.
- A good version is stopped only until the operator retries.

**5. The three decisions:** all safe.
- **Three failed builds add 3 to the count:** the app stops at once, nothing is barred (`rejected/build.io/3`, `listed=0`).
- **Malformed staging counted under `unknown`:** at worst the app stops early. There is no dark build, because the refusal comes before the arming check.
- **A rollback whose journal is lost at once gets one more start:** one extra 0.3 s crash, then it is recorded.

Launcher and update tests: 4 of 4 pass.

**Not checked:** real Windows or Wine, ASan, CI (size cap and imports), how long the sync takes on a slow disk.
