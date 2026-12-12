# launcher (work order 6A)

`launcher.exe` is the small Win32 supervisor that sits next to `app\` in the install folder. It holds the single-instance lock, paints an
instant splash, reads the app's files ahead, starts `app\mithnah.exe`, watches its heartbeat, restarts it after a crash or hang with
backoff, applies staged updates, confirms or rolls them back. No Qt, fully static, system DLLs only (kernel32, user32, gdi32, msvcrt).

```
launcher/core/   portable C++17 logic, no Qt, no OS calls: SHA-512, manifest/journal formats, UpdateApplier, Supervisor.
                 Every OS effect goes through FileSystem / Host / Ui interfaces, so all of it is tested on Linux with fakes.
launcher/win/    the Win32 shell: Win32FileSystem, Win32Host (process, events, monotonic clock), splash window, read-ahead.
launcher/main.cpp  wWinMain: parses flags, wires the shell to the core.
launcher/client/heartbeat_client.h   header-only helper the app includes (Phase 7 wiring) to speak the contract in section 4.
```

This file is the **contract between the launcher (6A), the updater in `core/update` (6B), the installer (6C) and the app (Phase 7)**.
Format version numbers are in every file; a reader that meets an unknown version refuses it (the launcher then keeps running the current app).

## 1. Install folder layout

`R` = the install folder (`%LOCALAPPDATA%\Programs\Mithnah`), the folder that holds `launcher.exe`. The launcher never writes outside `R`
except the data folder snapshot restore (section 5).

```
R\launcher.exe
R\app\                    current version (the only tree that is ever started)
R\app\.mithnah-tree       tree manifest of app\ (section 2); written by the launcher as the LAST file of a tree it built.
                          The installer (6C) should write it too; a tree without it is accepted but cannot be re-verified.
R\app.old\                previous version, kept after a confirmed update until the next update (rollback source during a trial)
R\app.new\                tree being built by the launcher (never started)
R\app.failed\             a rolled-back tree on its way to deletion
R\update\staging.tmp\     6B writes a staged update here ...
R\update\staging\         ... and renames it to this name when complete and verified (atomic directory rename) - section 3
R\update\journal.txt      launcher journal (section 6); absent = idle
R\update\snapshot.tmp\    data-folder snapshot being taken
R\update\snapshot\        complete data-folder snapshot (rename of snapshot.tmp)
R\update\bad-versions.txt versions that failed their trial (section 7)
R\update\last-result.txt  outcome of the last apply, for the app to show/log (section 7)
R\update\launcher.log     launcher log, key=value lines, rotated at 512 KiB to launcher.log.1
```

Ownership in time: **6B touches `update\staging*` only while the app runs; the launcher touches `app*`, `update\*` only while the app is
not running** (at launcher start, or after the app exited with code 75). So the two never race. One exception, outside `staging*`: when
a trial is confirmed (section 6) the launcher writes `last-result.txt` and deletes the journal and the snapshot while the app runs.

## 2. Tree manifest format (`app\.mithnah-tree`, and the body of `staging.txt`)

UTF-8 text, one record per line, `LF` or `CRLF`, fields separated by ONE space, no blank lines except an optional final newline:

```
mithnah-tree 1
version 1.4.0
file <sha512> <size> <path>
file <sha512> <size> <path>
...
```

- `<sha512>`: 128 lowercase hex digits of the SHA-512 of the file's bytes. `<size>`: decimal byte count, no sign, at most 12 digits.
- `<path>`: the rest of the line, relative to the tree root, `/` separators, UTF-8. The launcher refuses the whole manifest if any path:
  is empty, starts with `/`, contains `\`, `:`, a control char (< 0x20 or 0x7F), `*?"<>|`, an empty, `.` or `..` segment, a segment that ends
  in `.` or space, a Windows reserved device name as a segment's base name (`CON PRN AUX NUL COM1-9 LPT1-9`, any case, any extension),
  is longer than 200 bytes, equals `.mithnah-tree`, or equals another path case-insensitively (ASCII folding).
- `version`: 1-32 chars of `[0-9A-Za-z.+-]` (6B uses `N.N.N`). The launcher only compares versions for equality.
- At least one `file` line; at most 20000. Unknown keys, a missing/unknown header, duplicates or trailing garbage: the manifest is refused.

## 3. Staged update layout (written by 6B, consumed by the launcher)

```
R\update\staging\staging.txt     = a tree manifest (section 2) whose FIRST line is "mithnah-staging 1" instead of "mithnah-tree 1",
                                   optionally followed by "base <version>" right after the version line (delta packages)
R\update\staging\files\<path>    payload files of the NEW tree, at their manifest paths
```

- `staging.txt` lists **every file of the complete new tree** (full and delta alike). For each entry the launcher takes
  `staging\files\<path>` if it exists, otherwise `app\<path>` (a file unchanged in a delta), and accepts it only if size and SHA-512
  match. Hashes are authoritative; `base` is informational (when present and `app\.mithnah-tree` names a different version, the update
  is still applied if every hash matches, else refused).
- 6B has verified the signature, the version policy (no downgrade, not in `bad-versions.txt`) and every hash before the rename to
  `staging\`. The launcher re-hashes every file it copies, and the finished `app.new\` again, because the files sit on disk for hours
  in a user-writable folder. That is an integrity check (torn write, bad sector), not authenticity: anything that can write
  `update\` as this user can also write `app\`.
- To replace a staged update 6B deletes `staging\` first, then renames `staging.tmp\` -> `staging\`.
- The launcher deletes `staging\` as soon as it is used up (after the swap, before the new version first starts), and on a rollback or a
  refusal. From the healthy signal on, the app may therefore stage the next update.
- The launcher refuses (deletes `staging\`, writes `last-result.txt` `rejected`) when: `staging.txt` is missing a valid header / unknown
  format version / malformed; the version equals the current one or is in `bad-versions.txt`; a file is missing or its hash differs in
  both places; building `app.new\` fails 3 times (disk full, I/O) or swapping it in fails 8 times (`build.io`; not marked bad). `launcher.exe` itself is never updated by this mechanism (installer only).

## 4. App <-> launcher contract (Phase 7 wires the app side; `launcher/client/heartbeat_client.h`)

Environment variables set for `mithnah.exe` (absent = the app runs without a launcher, e.g. in development):

| Variable | Meaning |
|---|---|
| `MITHNAH_LAUNCHER=1` | started by the launcher |
| `MITHNAH_HEARTBEAT_EVENT` | name of an auto-reset event: `SetEvent` it from a **main-thread** timer at least every 10 s (5 s recommended). A hung event loop then stops the heartbeat. |
| `MITHNAH_HEALTHY_EVENT` | name of a manual-reset event: `SetEvent` it ONCE after the first frame is painted and startup checks passed. Confirms an update trial; hides the splash. |
| `MITHNAH_QUIT_EVENT` | name of a manual-reset event the LAUNCHER sets when the installer asks it to stop: the app must quit (exit 0) without the PIN prompt. |
| `MITHNAH_DATA_DIR` | the data folder the launcher snapshots (section 5). The app should use it when set (open item: see report). |

Exit codes of `mithnah.exe`:

| Code | Launcher action |
|---|---|
| 0 | operator quit: the launcher exits 0 too (the CI "forwards the exit code" check relies on this) |
| 75 | "apply the staged update now" (the app chose a quiet moment): apply, then start the app again |
| 76 | "restart me" (weekly restart): start again at once, no backoff |
| anything else, or killed | crash: restart with backoff (section 8). During an update trial before healthy: rollback. |

Timing (defaults; test flags in section 9 change them):
- hang: no heartbeat for **60 s** after the first one -> the launcher kills the app (`TerminateProcess`) and treats it as a crash;
- startup grace: no first heartbeat within **120 s** of start -> same;
- update trial: no healthy signal within **60 s** of start -> rollback.
- All timing uses the monotonic, suspend-excluding clock (`QueryUnbiasedInterruptTime`), never the wall clock (the app syncs time).
  A wait that returns more than 5 s past its deadline (machine was suspended or starved) grants a fresh window instead of a kill.

Other names: single-instance mutex `Local\MithnahLauncher` (a second launcher exits 0 at once). Stop request for the installer: the named
manual-reset event `Local\MithnahLauncher.Stop` - set it, the launcher sets the app's quit event, waits up to 5 s, then terminates
the app and exits 0. The installer should then wait for `launcher.exe` to end.

## 5. Data-folder snapshot (config rollback)

Data folder = `MITHNAH_DATA_DIR` as passed to the app: `%APPDATA%\Mithnah` unless `--launcher-data-dir=` says otherwise.
Before the swap the launcher copies every **top-level regular file** of the data folder (config.json, secrets.json, session.json, custom
content ...; not the `logs\` / `backups\` subfolders) into `update\snapshot.tmp\`, then renames it to `update\snapshot\`. A rollback
writes each snapshot file back over the data folder (copy to `<name>.launcher-tmp`, flush, replace). Files the new version created that
were absent at snapshot time are left alone (the old version ignores unknown files). A missing data folder gives an empty snapshot.
Consequence for the app: **anything in a top-level data file is rolled back with the config** (that is the point); logs and other
history that must survive a rollback belong in subfolders (`logs\`, `backups\`).

## 6. Journal (`R\update\journal.txt`)

Written only by the launcher, always by "write `journal.tmp`, flush, rename over `journal.txt`" (atomic replace). Format:

```
mithnah-journal 1
phase build|swap|trial|rollback
version <new version>
previous <version of app\ before the update, or "unknown">
attempts <n>
reason <code, or "-">            (the rollback reason, written with phase rollback)
```

Apply (`UpdateApplier::apply`) and its recovery (`UpdateApplier::recover`, run at every launcher start before anything else):

| Phase written | Then | Recovery when found at start |
|---|---|---|
| `build` (attempts+1) | delete `app.new\`; copy+verify every file into `app.new\`; write `app.new\.mithnah-tree` last; take the snapshot | `app\` is untouched: start again from `build` (after 3 attempts: refuse) |
| `swap` | re-verify `app.new\` from disk; delete `app.old\`; rename `app\`->`app.old\`; rename `app.new\`->`app\` | finish by disk state: `app.new\` and `app\` present -> attempts+1 (after 8: refuse) and take the snapshot again (the old version may have run since); `app.new\` present -> re-verify it, then continue (a partly deleted `app.old\` is just deleted again; it is never a rollback source in this phase); `app.new\` gone and `app.old\` present -> both renames done |
| `trial` (attempts+1 at every start of the new version) | delete `staging\`; start the app; wait for healthy | start the new version again; after 3 starts without healthy -> rollback. A power cut inside the 60 s window is not a failed trial. |
| healthy | write `last-result.txt` `confirmed`; delete `journal.txt` (the commit point); delete `snapshot\` | before the commit point: another trial start, snapshot intact |
| `rollback` | if `app.old\` present: rename `app\`->`app.failed\`, `app.old\`->`app\`; restore the snapshot, then rename `snapshot\`->`snapshot.tmp\` (used up: never restored twice); add the version to `bad-versions.txt`; delete `staging\`; write `last-result.txt` `rolled-back`; delete `journal.txt`, then `snapshot.tmp\`, `app.failed\` | every step is idempotent or marks itself done: run them all again |

Invariant (checked after every single file-system operation by the fault-injection tests): **`app\` or `app.old\` is always a complete
tree that matches a known manifest**. A failed rename (sharing violation: antivirus, an open handle) is retried a bounded number of times by
the shell, then the step returns an error and the journal stays where it is. The supervisor tries again after 1, 2 and 5 s; if the 4th try
fails too, the `app\` that is there is started anyway, without a trial (the wall must not stay dark), and the next start resumes the
update (the waits come on top of the time each try itself takes). While an update is blocked like this, exit code 75 is followed by the
restart backoff of section 8. `app\` is complete whenever it exists, whatever the phase. Leftovers that cannot be deleted never hold up a start.
A journal that cannot be parsed is handled conservatively: if `app\` is missing and `app.old\` exists, `app.old\` is renamed back; `app.new\`
is deleted; the journal is deleted.

## 7. `bad-versions.txt` and `last-result.txt`

```
mithnah-bad-versions 1          mithnah-update-result 1
1.4.0                           result confirmed|rolled-back|rejected
1.4.1                           version 1.4.0
                                reason <code>     one of: trial.no_healthy, trial.crash, trial.hang, trial.no_heartbeat,
                                                  trial.attempts, rollback.no_source, staging.malformed, staging.hash_mismatch,
                                                  staging.bad_version, staging.same_version, build.io ("-" when confirmed)
```
6B must not stage a version listed in `bad-versions.txt`. The app may show/log `last-result.txt` and delete it. A refused
`staging.txt` that cannot be parsed is reported with version `unknown` (its version line is not trusted).

## 8. Restart policy

Crash or hang -> restart after a backoff of 1, 2, 5, 10, 30, 60, 120, 300, 300 ... seconds (consecutive failures); the count resets once the
app has run 10 minutes. The launcher never gives up on a version that is not under trial (a wall display must keep trying). The splash is
shown whenever the app is not running. An app that ends because Windows shuts down or logs off counts as a quit, not as a crash.

## 9. Flags

Flags starting with `--launcher-` are the launcher's own; every other argument is forwarded to `mithnah.exe` unchanged.

| Flag | |
|---|---|
| `--launcher-splash-timing=<file>` | append `splash_painted_ms=<ms from launcher process creation to the splash being painted>` (cold-start gate hook, ruling 1). Env `MITHNAH_SPLASH_TIMING=<file>` does the same. |
| `--launcher-splash-only` | paint the splash, write the timing, exit 0 (measures the splash without starting the app) |
| `--launcher-data-dir=<dir>` | data folder override |
| `--launcher-no-restart` | run the app once and return its exit code (CI and diagnostics) |
| `--launcher-hang-ms=`, `--launcher-grace-ms=`, `--launcher-trial-ms=`, `--launcher-backoff-scale=<percent>` | timing overrides for tests |

## 10. Read-ahead

The splash picture is compiled into `launcher.exe` as a const byte array (`win/splash_image.inc`, generated by
`splash/make_splash.py`; a 480x300 minaret and crescent, run-length encoded, ~3 KB) rather than an `.rc` bitmap resource: same effect
(mapped with the exe, no file to open, no decoder) and no `windres` compile line outside the W2 flag check. It has no text on purpose:
the launcher has no text shaper and Arabic must never be drawn unshaped.

After the splash is painted and any apply is done, a worker thread reads the files of `app\` sequentially in 1 MiB chunks
(`FILE_FLAG_SEQUENTIAL_SCAN`) so that the loader then finds them in the cache: first `mithnah.exe`, the top-level `*.dll` and
`platforms\`, then the rest. The app is started when the first group is read (or after 3 s); the rest continues in the background at low
priority. The thread is cancelled and joined before any update step touches `app\`.
