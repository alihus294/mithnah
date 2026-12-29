# launcher (work order 6A)

`launcher.exe` is the small Win32 supervisor that sits next to `app\` in the install folder. It holds the single-instance lock, paints an
instant splash, reads the app's files ahead, starts `app\mithnah.exe`, watches its heartbeat, restarts it after a crash or hang with
backoff, applies staged updates when the app arms them, confirms or rolls them back. No Qt, fully static, system DLLs only: kernel32, user32, gdi32, and msvcrt, the
C runtime every MinGW exe starts with. Any other DLL would have to be loaded at run time, after the first paint of the splash; today there is none
(`run_wine.sh` fails on any other import).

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
R\app\                    current version (the only tree that is started, except app.old\ while a trial or a rollback is blocked: section 6)
R\app\.mithnah-tree       tree manifest of app\ (section 2); written by the launcher as the LAST file of a tree it built.
                          The installer (6C) should write it too; a tree without it is accepted but cannot be re-verified. One that is there but cannot be read is an
                          error with a retry, never "no tree file" (section 6).
R\app.old\                previous version, kept after a confirmed update until the next update (rollback source during a trial)
R\app.new\                tree being built by the launcher (never started)
R\app.failed\             a rolled-back tree on its way to deletion
R\update\staging.tmp\     6B writes a staged update here ...
R\update\staging\         ... and renames it to this name when complete and verified (atomic directory rename) - section 3
R\update\armed            the app's permission to apply staging\ now (section 3b); lives for seconds
R\update\journal.txt      launcher journal (section 6); absent = idle
R\update\snapshot.tmp\    data-folder snapshot being taken
R\update\snapshot\        complete data-folder snapshot (rename of snapshot.tmp)
R\update\snapshot.restored\   the snapshot under another name: "the version on trial failed and its data is back" (section 6)
R\update\snapshot.returned\   the same: "its data is back for the old version, the trial is still open" (section 6)
R\update\snapshot.confirmed\  the same: "the version on trial was healthy" (section 6)
R\update\bad-versions.txt versions that failed their trial, nothing else (section 7)
R\update\last-result.txt  outcome of the last apply, for the app to show/log (section 7)
R\update\discards.txt     the launcher's own copy of the last `rejected` with a count, because the app deletes last-result.txt (section 7)
R\update\launcher.log     launcher log, key=value lines, rotated at 512 KiB to launcher.log.1
```

Ownership in time: **6B touches `update\staging*` and `update\armed` only while the app runs; the launcher touches `app*`, `update\*` only while the app is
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
- `<path>`: the rest of the line, relative to the tree root, `/` separators, UTF-8. The launcher refuses the whole manifest if one path breaks a path rule
  (P1-P11) or two of them break a tree rule (S1-S3) of **`docs/rebuild/UPDATE-PACKAGE-RULES.md`**, the one written rule set of the app, the launcher and
  the builder. The launcher's verdict equals the app's, with one recorded deviation: it folds case in ASCII only.
- `version`: 1-32 chars of `[0-9A-Za-z.+-]`. Only `N.N.N` (what 6B stages) has an order; see the refusals in section 3.
- The build tools stop much earlier than 200 bytes: `mkupdate.py` refuses a path of more than 110 characters, so that
  `R\update\staging.tmp\files\<path>` stays inside the 260-character Windows limit under any usual user folder (`tools/update/mup.py`).
- At least one `file` line and at most 5000, each file at most 256 MiB, all together at most 1 GiB (L1-L3 there). Unknown keys, a missing/unknown header, duplicates or trailing garbage: the manifest is refused.

## 3. Staged update layout (written by 6B, consumed by the launcher)

```
R\update\staging\staging.txt     = a tree manifest (section 2) whose FIRST line is "mithnah-staging 1" instead of "mithnah-tree 1",
                                   optionally followed by "base <version>" right after the version line (delta packages)
R\update\staging\files\<path>    payload files of the NEW tree, at their manifest paths
```

- `staging.txt` lists **every file of the complete new tree** (full and delta alike). For each entry the launcher takes
  `staging\files\<path>` if it exists, otherwise `app\<path>` (a file unchanged in a delta), and accepts it only if size and SHA-512
  match. Hashes are authoritative: a `base` other than the version in `app\.mithnah-tree` does not matter if every hash matches. Whether the line is
  there tells a delta from a full package, which decides whose fault a missing file is (below).
- 6B has verified the signature, the version policy (no downgrade, not in `bad-versions.txt`) and every hash before the rename to
  `staging\`. The launcher re-hashes every file it copies, and the finished `app.new\` again, because the files sit on disk for hours
  in a user-writable folder. That is an integrity check (torn write, bad sector), not authenticity: anything that can write
  `update\` as this user can also write `app\`.
- To replace a staged update 6B deletes `staging\` first, then renames `staging.tmp\` -> `staging\`.
- The launcher deletes `staging\` as soon as it is used up (after the swap, before the new version first starts), and on a rollback or a
  refusal. From the healthy signal on, the app may therefore stage the next update.
- The launcher refuses (deletes `staging\`, writes `last-result.txt` `rejected`) in the cases below. **It never bars a version for what it finds here**
  (ruling 99): the app checked every byte against the signed manifest before it published `staging\`, so whatever is wrong now was damaged since. Only a
  failed trial bars. Where a later try may succeed, `last-result.txt` has a `count` for the app's back-off (section 7).
  - `staging.txt` is missing a valid header / unknown format version / malformed, or the version is in `bad-versions.txt`;
  - the version is **not newer** than the one in `app\.mithnah-tree`: the same (`staging.same_version`), older, or not `N.N.N`
    (`staging.not_newer`). Compared number by number (1.10.0 > 1.9.0). An `app\` without a tree file, or with a malformed one, has no known version and
    counts as older than anything. If the file is there but cannot be read: an error with retries while the update is armed, else postponed (below);
  - a file in `staging\files\` is not what the signed manifest says (`staging.hash_mismatch`, counted), for example zeros after a
    power cut. (A package that does not match its own signed manifest never gets this far: the app refuses it when staging, `update.hash_mismatch`.);
  - a **delta** does not fit the installed files: a file that is not in `staging\files\` is missing from `app\` or differs there. Result `base-mismatch`
    (`staging.base_mismatch`), **not marked bad**: the app takes the full package of the same version, which also repairs the installed file;
  - a **full** package has lost a file since it was staged (`staging.incomplete`, counted; for example to an antivirus);
  - building `app.new\` failed in 3 separately armed attempts (`build.io`, which adds 3 to the count, so the app stops at once; a delta whose unchanged files cannot be read from `app\` ends as `base-mismatch` instead. An attempt is one arming by the app (section
    3b): however often the launcher tries again with the same marker, it counts once, and all three armings get the same quick retries. A failed attempt is
    any ordinary error: a full disk, a file that cannot be *read*, a finished `app.new\` that is not what was copied into it (bad sector, antivirus).
    Attempts belong to one version. A build that a **power cut** ended is not counted (next list));
  - swapping it in fails 8 times, or `app.new\` disappears in the middle of the swap (`build.io`, counted once).

  A `staging.txt` that is malformed is counted as well, under the version `unknown` (so it starts a series of its own). The first two, and whether three attempts already failed, are checked at every start, armed or not: they only throw a useless folder away.
- The launcher **postpones** an update (deletes the marker, leaves `staging\` as it is, starts the app; nothing is counted towards "bad";
  `event=update.postponed reason=...` in the log; only the first case writes a `last-result.txt`) when:
  - the last build was **cut** by a power failure (`build_interrupted`). The next start builds nothing, so one arming costs at most one dark build, and
    writes `result postponed` / `reason build_interrupted` / `count <n>`: how many builds of this version were cut in a row. The journal keeps the count
    (the app deletes `last-result.txt`); a finished build, another version or a refusal ends it. How a cut is told from an error: while a build runs the
    journal's reason is `-`, an error writes `build.io`. So a *new* launcher that finds `phase build`, a marker and `-` knows that nobody saw the
    build end. (If the disk is too full for `build.io`, an error passes for a cut: not counted, but the app's own limit below still ends the series.);
  - it is not armed (`not_armed`, section 3b);
  - the volume of `R` has less free space than **twice the size of the complete new tree** (the sum of the sizes in `staging.txt`, also for a
    delta, because `app.new\` is always a complete tree), or the free space cannot be found out (`disk_space`). Checked before every build;
  - `bad-versions.txt` is there but cannot be read (`bad_versions_unreadable`, section 7);
  - it is not armed and `app\.mithnah-tree` cannot be read (`app_tree_unreadable`).
- `launcher.exe` itself is never updated by this mechanism (installer only).

## 3b. Armed marker (`R\update\armed`, written by the app, checked by the launcher)

A staged update is applied **only when the app has just said so**. Without this, any launcher start (logon, crash restart, weekly restart)
would apply it and could darken the wall in the middle of an adhan. `core/update/quiet_time.h` decides when; the app then calls
`mithnah::update::armStagedUpdate()` (`core/update/arming.h`) and exits with 75 at once. UTF-8 text, exactly four lines, `LF` or `CRLF`:

```
mithnah-armed 1
version 1.4.0                  the version in staging\staging.txt
utc_ms 1796083200000           the PC clock (raw Windows clock, not a corrected app time): ms since 1970-01-01 UTC
uptime_ms 8123456              GetTickCount64(): ms since Windows started
```

The launcher applies the update only if the version is the staged one and **both** clocks say the marker is 0 to 10 minutes old.
Everything else (no marker, unreadable, malformed, other version, older, from the future) means: delete the marker, leave `staging\` as it
is, start the app. The marker of a build that was cut counts as used up, however young it is. That is not a refusal: no `last-result.txt`, only `event=update.staged ... armed=0 reason=...` in the log, and the app
arms again at its next quiet moment.

Why two clocks: the PC clock may be wrong, jump (time sync, the operator) or fall back to a factory date (flat battery), and the uptime
restarts with the PC. A clock that is wrong but steady does no harm, because only the difference counts. A jump or a restart makes one of
the two disagree, so the marker is refused, never wrongly accepted. What remains: a PC with a dead battery that loses power in the moment
between the marker and the launcher's check, within 10 minutes of switching on, and is switched on again: both clocks can then repeat.

The marker is needed as long as `app\` is still the old version (phases `build` and `swap` of section 6, also when they are resumed after a
cut), and is deleted when the new version is in place. A trial and a rollback never wait for a marker. If the app exits 75 and the update is
not applied (not armed, refused, blocked), the next exit 75 is followed by the restart backoff of section 8.

## 4. App <-> launcher contract (Phase 7 wires the app side; `launcher/client/heartbeat_client.h`, `launcher/client/exit_codes.h`)

Environment variables set for `mithnah.exe` (absent = the app runs without a launcher, e.g. in development):

| Variable | Meaning |
|---|---|
| `MITHNAH_LAUNCHER=1` | started by the launcher |
| `MITHNAH_HEARTBEAT_EVENT` | name of an auto-reset event: `SetEvent` it from a **main-thread** timer at least every 10 s (5 s recommended). A hung event loop then stops the heartbeat. |
| `MITHNAH_HEALTHY_EVENT` | name of a manual-reset event: `SetEvent` it ONCE after the first frame is painted and startup checks passed. Confirms an update trial; hides the splash at once. |
| `MITHNAH_QUIT_EVENT` | name of a manual-reset event the LAUNCHER sets when the installer asks it to stop: the app must quit (exit 0) without the PIN prompt. |
| `MITHNAH_DATA_DIR` | the data folder the launcher snapshots (section 5). The app should use it when set (open item: see report). |

Exit codes of `mithnah.exe`. **They are spelled in one place: `launcher/client/exit_codes.h`** (`mithnah::launcher::kExit*`), which the launcher
core, the app and the tests include. Nothing else may write the numbers (`tools/ci/test/test_exit_codes.py`), and a released value never changes: an old
`launcher.exe` stays next to a newer app, and the other way round. The app builds its log line `armed <version> (<reason>): exit 75` from the constant;
`tools/ci/rehearsal.py` reads that line.

| Code | Constant | Launcher action |
|---|---|---|
| 0 | `kExitQuit` | operator quit: the launcher exits 0 too (the CI "forwards the exit code" check relies on this) |
| 75 | `kExitApplyUpdate` | "apply the staged update now" (the app chose a quiet moment and wrote the marker of section 3b): apply, then start the app again. Without a valid marker: only a restart. **During an update trial that is not confirmed yet (before the healthy signal) 75 counts as a crash**: rollback, not apply |
| 76 | `kExitRestart` | "restart me" (weekly restart): start again at once, no backoff. **During an unconfirmed trial 76 is a crash too** (rollback) |
| 70 | `kExitFatal` | the app only: an uncaught exception in `main()`. A crash for the launcher (last row) |
| 2 | `kExitBadCommandLine` | the app only: a command line it refuses. A crash for the launcher (last row). The launcher's own exit code 2 (section 5, `event=launcher.refused`) is a different thing |
| anything else, or killed | | crash: restart with backoff (section 8). During an update trial before healthy: rollback. |

Timing (defaults; test flags in section 9 change them):
- hang: no heartbeat for **60 s** after the first one -> the launcher kills the app (`TerminateProcess`) and treats it as a crash;
- startup grace: no first heartbeat within **120 s** of start -> same;
- update trial: no healthy signal within **60 s** of start -> rollback.
- splash: hidden by the healthy signal, or **15 s** after the first heartbeat of the run, whichever comes first (section 8). It decides nothing else;
- All timing uses the monotonic, suspend-excluding clock (`QueryUnbiasedInterruptTime`), never the wall clock (the app syncs time).
  A wait that returns more than 5 s past its deadline (machine was suspended or starved) grants a fresh window instead of a kill, for the
  heartbeat, the startup grace and the update trial alike. At most 3 times per trial, and 3 times in a row without a heartbeat: then a late
  wake is a hang (or a failed trial) like any other, so a starved PC cannot keep a broken version on the wall.

Other names: single-instance mutex `Local\MithnahLauncher` (a second launcher exits 0 at once). Stop request for the installer: the named
manual-reset event `Local\MithnahLauncher.Stop` - set it, the launcher sets the app's quit event, waits up to 5 s, then terminates
the app and exits 0. The installer should then wait for `launcher.exe` to end.

## 4b. The log: one table of event names (`launcher/client/events.h`)

Every line of `update\launcher.log` is `<local time> event=<name> key=value ...`. The names are listed **once**, in `launcher/client/events.h`
(`MITHNAH_LAUNCHER_EVENTS`). The launcher writes a line only through `eventLine(EventName)`, and an `EventName` can only be one of the table's constants
(`event::AppStarted` ...): a string literal does not compile, so a name outside the table cannot be written, and nothing else in `launcher/` may spell
`event=` (`tools/ci/test/test_launcher_events.py`).

Each name is `Normal` or `Fault`. What that means to the readers, exactly: the rehearsal (`tools/ci/rehearsal.py`) lets a `Normal` name pass and fails its
check "no rollback, rejection or failed step" on **any** `Fault` name, even if a later attempt succeeded, and on a name it does not know. The soak and the
acceptance run look for less: `app.failed`, `backoff` and `app.start_failed`, and the number of `app.started` (`tests/integration/launcher/launcher_log.py`).
They do not fail on every `Fault`.

A released name and the text of its line never change: an old `launcher.exe` stays in the field, and a newer rehearsal reads its log. **A name is never
taken out of the table.** If the launcher stops writing one, its row stays, its entry in `tools/ci/rehearsal.py` starts with `legacy:`, and **every** test that
wants a story or a use for each row is told so in the same commit, reviewed with the retirement. The C++ test alone is not enough. They are:
- `tests/unit/launcher/test_launcher_events.cpp`: a story writes every row;
- `test_the_stories_together_write_every_name_of_the_table` (`tools/ci/test/test_launcher_events.py`): the same, read from the fixtures;
- `test_the_launcher_sources_write_the_events_the_table_lists` (`tools/ci/test/test_rehearsal_launcher_events.py`): a launcher source uses every row;
- `test_each_failure_event_fails_the_check` and `test_each_benign_event_leaves_the_check_green` (the same file): they take a real line of the fixtures for
  every event the rehearsal classifies, the `legacy:` ones included.

The producer-side test `tests/unit/launcher/test_launcher_events.cpp` (ctest `test_launcher_events`) drives the real supervisor and update applier over the
in-memory file system until **every** name of the table has been written, and compares what they wrote with the files in `tests/fixtures/launcher/`
(byte for byte, CR LF and time stamp included; `index.txt` lists the stories). The stories do not stop at the names: a name that several places of
`update_applier.cpp` write (`cleanup.failed`, `journal.foreign`, `last_result.failed`) has a story for each of those places, and a story that stops
reaching its place fails, even when another place writes the same name. Every log call of the launcher core is reached by at least one story. Those files are what the consumers' tests read
(`tools/ci/launcher_events.py` gives them the table and the files; `tools/ci/test/test_rehearsal*.py`, `tests/acceptance/test_launcher_log_consumers.py`),
so a consumer is never tested against a log line somebody typed. After a deliberate change of a line:
`test_launcher_events --write tests/fixtures/launcher` and commit the files.

## 5. Data-folder snapshot (config rollback)

Data folder = `MITHNAH_DATA_DIR` as passed to the app: `%APPDATA%\Mithnah` unless `--launcher-data-dir=` says otherwise.
A `--launcher-data-dir` must be a plain drive-absolute folder (`core/data_dir.h`, `isAcceptableDataDir`): `X:\` then folder names, at most 200 UTF-16 units; no
relative, drive-relative (`C:x`), root-relative (`\x`), UNC or `\\?\` / `\\.\` path, no `.`/`..` or dot-only segment, no empty segment, no name
Win32 would change (trailing `.` or space) or map to a device (`isReservedDeviceName` in `core/formats.h`, the rule section 2 uses too:
CON, NUL, CONIN$, CLOCK$, COM0-9, LPT0-9 ..., also `CON .txt`), no control character, `*?"<>|`, or `:` after the drive.
The app and the launcher start in different folders, so anything else could name two different folders (rulings 229, 230).
- A `--launcher-data-dir` that fails the rule (also empty, or without `=`), or an app `--data-dir` among the forwarded arguments (the app
  would then use another folder than the one snapshotted), is refused: no splash, no app, no snapshot, no fallback; one line
  `event=launcher.refused reason=data_dir_not_absolute` (or `reason=data_dir_forwarded`) in `update\launcher.log`, never the value; exit
  code 2. This is checked before the single-instance lock, so it also happens while a wall is running. Only tests pass these flags;
  the shipped product passes none.
- With no flag, `%APPDATA%\Mithnah` is used whenever APPDATA is absolute (drive-absolute, or UNC and other `\\` forms, of any length:
  the strict rule is the flag's only, ruling 436); `<root>\data` only when APPDATA is empty or relative, so the wall still starts.
  `event=launcher.data_dir source=flag|appdata|fallback` says which.

Before the swap the launcher copies every **top-level regular file** of the data folder (config.json, secrets.json, session.json, custom
content ...; not the `logs\` / `backups\` subfolders) into `update\snapshot.tmp\`, adds `.mithnah-trial` (the version it is taken for, nothing else in
it; never copied back), then renames it to `update\snapshot\`. A rollback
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
reason <code, or "-">            (phase rollback: why. Phase build: "-" while it runs, build.io after an error, build_interrupted after a cut.
                                  Phase trial: "confirmed" = it was healthy, the rest of the confirmation is open)
marker <utc_ms> <uptime_ms>      (optional, phase build: the armed marker the last attempt was counted for)
interrupted <n>                  (optional, phase build: builds cut by a power failure in a row, section 3)
restored yes                     (optional, phase rollback: the settings are back and are never restored again)
```

Apply (`UpdateApplier::apply`) and its recovery (`UpdateApplier::recover`, run at every launcher start before anything else):

| Phase written | Then | Recovery when found at start |
|---|---|---|
| `build` (attempts+1 if the marker is another one than the last time; needs a valid marker, section 3b, and room, section 3) | delete `app.new\`; copy+verify every file into `app.new\`; write `app.new\.mithnah-tree` last; take the snapshot | `app\` is untouched. Armed: start again from `build` (after 3 counted attempts: refuse). Not armed: delete `app.new\`, start the app, keep the attempts. Reason `-` and a marker this launcher did not begin with: a cut, see section 3 |
| `swap` | re-verify `app.new\` from disk; delete `app.old\`; rename `app\`->`app.old\`; rename `app.new\`->`app\` | by disk state. `app\` missing: first rename `app.old\` back (undo). Then, `app.new\` present: refuse if `app\` is not older or after 8 attempts; drop `app.new\` and start over if `staging\` is gone or holds another version; not armed -> start the app, everything stays for the next arming; armed -> attempts+1, take the snapshot again (the old version may have run since), re-verify `app.new\`, continue (a partly deleted `app.old\` is just deleted again; it is never a rollback source in this phase). An `app.new\` that is damaged by now: one failed attempt, back to `build`. `app.new\` gone and `app\` the new version -> both renames done; `app\` any other version -> reinstalled, drop everything |
| `trial` (attempts+1 at every start of the new version, **written before that start**, or there is none: see below) | delete `staging\`; start the app; wait for healthy | known to have been healthy or to have failed (below): finish that. Else start the new version again; after 3 starts without healthy -> rollback. A power cut inside the 60 s window is not a failed trial. If `app\` names another version (reinstalled over a leftover journal): drop the journal and the snapshot |
| healthy | write `last-result.txt` `confirmed`; rename `snapshot\` to `snapshot.confirmed\` (the commit point; if that is blocked, write `reason confirmed` into the journal and delete the snapshot); delete `journal.txt`; delete `discards.txt` and `snapshot.confirmed\` | before the commit point: another trial start, snapshot intact. After it: the rest |
| `rollback` | restore the snapshot; write the journal again with `restored yes`; add the version to `bad-versions.txt`; delete `staging\` (unless it already holds another version); write `last-result.txt` `rolled-back`; then, last, if `app.old\` is present: delete `app.failed\`, rename `app\`->`app.failed\`, `app.old\`->`app\`; delete `journal.txt`, then `snapshot\`, `app.failed\` | every step is idempotent or marks itself done: run them all again. No tree is renamed before `restored yes` is on disk; a later step that fails does not keep the trees from being renamed, only the journal from being deleted. If `app\` is another install (below): drop the journal and the snapshot |

Invariant (checked after every single file-system operation by the fault-injection tests): **`app\` or `app.old\` is always a complete
tree that matches a known manifest**. A version once seen to fail is never started again, and the operator's settings survive
(limits: section 11). A failed rename (sharing violation: antivirus, an open handle) is retried a bounded number of times by
the shell, then the step returns an error and the journal stays where it is. The supervisor tries again after 1, 2 and 5 s; if the 4th try
fails too, the `app\` that is there is started anyway, without a trial (the wall must not stay dark; not if `app\` is a version that failed or whose
trial cannot be recorded: see below). If the old version is back and only a record is missing (an unreadable `bad-versions.txt`, no room for `last-result.txt`), all these waits together are at
most 2 s per start of the launcher. A later start resumes the step: a rollback always, an update if its marker is still valid or the app armed it again. (The waits come on top of the time each try itself
takes.) While an update is blocked like this, exit code 75 is followed by the restart backoff of section 8. `app\` is complete whenever it exists, whatever the phase. Leftovers that cannot be deleted never hold up a start.

**Blocked with no usable `app\`.** Any step of a rollback may be blocked: the first rename (`app\` is still the version that failed), the
second one (there is no `app\`), both, or a file that cannot be written. The undo of a swap can be blocked too (no `app\`), and so can the record of a
trial start. Starting what is at `app\` would leave the wall dark. The launcher then retries every second, and once the wall has been dark for 10 s (plus
the try that is under way; one try takes up to 5 s per blocked step) it starts the old version **in place, from `app.old\`**
(`UpdateApplier::mustStartOldTree()`), with its own settings unless the blocked step is the restore itself. The rest is finished at the next start of the
app at which it is possible; until then each start tries once and does not wait 10 s again. For the app all this means: its folder is
`applicationDirPath()`, never a fixed `R\app`. The installer's firewall rule is for `app\mithnah.exe`; from `app.old\` the app looks
for a rule of its own, and without one the phone server stays off and the pairing screen offers its button (1.0.14).

**No trial start without a record** (ruling 56). After a restart of the PC a launcher cannot know what an earlier one saw but could not write down. So it
does not need to: the new version is started only after `attempts` was raised **on disk**. The signal is therefore the write itself. The journal says
`trial`, this start cannot be added to it: the new version is not started, and after 10 s the old one runs from `app.old\`.
- At the first trial start, right after the swap, nothing has run yet: both renames are undone and the old version runs from `app\` as usual.
- Later, the old version gets its settings back from the snapshot first, and the snapshot is renamed to `snapshot.returned\`. When the
  journal can be written again the trial goes on, with a new snapshot of what the operator saved meanwhile.
- A failure that this launcher did see, with the journal unwritable, is written in two other places, each enough by itself: the version is added to
  `bad-versions.txt`, and `snapshot\` is renamed to `snapshot.restored\` (a rename works on a full disk). A `trial` journal next to either of them is a
  rollback to be finished, never another trial.
- A healthy signal is recorded in one of two places as well: `snapshot\` is renamed to `snapshot.confirmed\`, or the journal says `reason confirmed`. Either
  one next to a `trial` journal is a confirmation to be finished: the version runs as any other, at any number of starts. While the app runs the
  launcher tries again every 60 s. The journal is deleted last: a snapshot left without it would look like an open trial (next paragraph).
- These names speak only of the version in their `.mithnah-trial`. One that cannot be deleted stays, and says nothing about a later version.
  `snapshot.restored\` also adds its version to `bad-versions.txt` when the journal of the rollback was lost before that could be done.

The trade-off: on a PC that cannot write its journal a *healthy* new version has to wait, on a wall that stays lit, until it can. It is not marked bad and
not deleted, and it does not lose its trial. In return a broken one can never hold the wall dark. What is left is in section 11.

**`app\.mithnah-tree` that cannot be read** (ruling 57; locked, bad sector). It is not known then which version is at `app\`, so nothing is decided and
nothing is touched: an armed update and an open swap, trial or rollback are errors with the usual retries. If a trial or a rollback is open and
`app.old\` is a complete tree (checked once, file by file), the wall is lit from `app.old\`, with its own settings,
after 10 s; otherwise `app\` is started after the fourth try.

**Settings are restored once.** The old version may run while a rollback is blocked, and what the operator saves then must survive. A power cut
before `restored yes` is written repeats the whole restore, which is harmless: no app has run since it began. After that line nothing is ever
copied back. If the line itself cannot be written, the new name `snapshot.restored\` says the same: there is no `snapshot\`, so nothing is left to
restore. Only if the restore itself fails, or both the line and that rename, is it repeated after the old version ran (section 11).

**A trial journal that is lost** (ruling 100): missing, or damaged (zeroed by a power cut). If the folders show an open trial, that is a `snapshot\` or
`snapshot.returned\` taken for the very version at `app\`, which is newer than the one in `app.old\`, no `app.new\` and no sign of a confirmation, the
journal is written again as `trial` with one start used up and the trial goes on: a good version is confirmed at the next healthy signal, one that
crashes is rolled back. If the version is known to have failed (`bad-versions.txt`, `snapshot.restored\`), the rollback is finished instead. If the
journal cannot be written again, the old version runs from `app.old\` as above. A confirmation never leaves that picture behind, unless all of the
first limit of section 11 comes together.

**Nothing is restored while `app.new\` exists**: the swap did not get through then, so the new version never ran, and the old one may have run since the
snapshot was taken.

**Leftover journal.** The installer deletes `update\` and the `app.*` folders first and stops if one of them cannot be deleted, so this should not
happen; files copied by hand can still do it. A `trial` or `rollback` journal is therefore believed only if it fits `app\`: that must be the version on trial, or, in a rollback, the `previous` version with
`app.old\` gone and `restored yes` written (the launcher's own finished renames). Any other known version was installed since: the journal and the
snapshot are dropped, `app\` and the settings stay. An `app\` without a tree file is taken for the version on trial; the installer always
writes that file. If the version that failed is itself installed again over such leftovers, they cannot be told apart and it is rolled back.

Any other journal that cannot be parsed is handled conservatively: if `app\` is missing and `app.old\` exists, `app.old\` is renamed back; `app.new\`
is deleted; the journal is deleted. A journal that is there but cannot be *read* is an error with retries; if the folders look like an
open trial, `app.old\` is started after 10 s, with its own settings.

## 7. `bad-versions.txt` and `last-result.txt`

```
mithnah-bad-versions 1          mithnah-update-result 1
1.4.0                           result <result>
1.4.1                           version 1.4.0
                                reason <code>
                                count <n>         (only with `postponed`, and with `rejected` where the table says "counted")
```

| `result` | `reason` | What happened | In `bad-versions.txt` | What the app does |
|---|---|---|---|---|
| `confirmed` | `-` | the version runs and was healthy | no | "updated" |
| `rolled-back` | `trial.no_healthy`, `trial.crash`, `trial.hang`, `trial.no_heartbeat`, `trial.attempts`, `trial.unrecorded` (seen to fail, the reason could not be written down), `rollback.no_source` (no old version left) | failed its trial, the previous version is back | yes | wait for the next version |
| `rejected` | `staging.hash_mismatch` | a staged file was damaged after the app checked it; counted | no | stage the same version again; **from `count 3` on stop** (below) |
| `rejected` | `staging.incomplete` | a staged file disappeared; counted | no | the same |
| `rejected` | `staging.malformed` | `staging.txt` was damaged (zeroed); version `unknown`; counted | no | the same, for the version it had staged |
| `rejected` | `build.io` | three armed builds failed (`count` at least 3), or swapping it in failed 8 times, or `app.new\` disappeared during the swap (both add 1) | no | the same |
| `rejected` | `staging.bad_version`, `staging.same_version`, `staging.not_newer` | nothing to apply | as it was | nothing |
| `base-mismatch` | `staging.base_mismatch` | the delta does not fit the installed files; `staging\` is gone | **no** | take the **full package of the same version** (`DeltaPolicy::FullOnly`) |
| `postponed` | `build_interrupted` | the power went during the build, `count` times in a row; `staging\` is still there | no | arm again at the next quiet moment; **from `count 3` on stop arming it by itself**, show "needs attention", and go on only when the operator asks or a USB package is put in |

**The two counts** (rulings 89, 102) are told apart by `result`, and have the same limit of 3, after which the app stops by itself, shows "needs
attention" and goes on only when the operator asks or a USB package is put in:
- `postponed`: builds that a power cut ended, in a row. `staging\` is still there; what the app stops is *arming*. Kept in the journal.
- `rejected`: packages of this version that were thrown away, in a row, whatever the reason was each time. `staging\` is gone; what the app stops is
  *staging*. Kept in `discards.txt`. Ended by a healthy version, or when another version is built or thrown away.

Neither changes the other. A `rejected` without a count says that staging the same package again is of no use. A cut between deleting `staging\` and
writing the count loses that one.

`core/update/staging.h` reads the file (`readApplyResult()`). The app may show and log it and delete it; both counts survive that. A
refused `staging.txt` that cannot be parsed is reported with version `unknown` (its version line is not trusted).

6B must not stage a version listed in `bad-versions.txt`. Every line that is an `N.N.N` version counts, whatever else is in the file: a damaged header,
blank lines and garbage are skipped, and when the launcher adds a version it writes the valid lines back and drops only the rest. No file means an empty
list. A file that is there but **cannot be read** (locked, bad sector) is neither empty nor written over: no update is applied on that start (section 3),
and a rollback puts the old version back as usual but stays open, trying again at each start (at most 2 s), until it could add the failed version.

## 8. Restart policy

Crash or hang -> restart after a backoff of 1, 2, 5, 10, 30, 60, 120, 300, 300 ... seconds (consecutive failures); the count resets once the
app has run 10 minutes. The launcher never gives up on a version that is not under trial (a wall display must keep trying). The splash is
shown as soon as a run has ended and through the whole wait before the next start (up to 1.0.2 only from the next start on: an app that had been healthy left
the desktop in view for the wait; ruling 829), and stays until the app reports healthy or 15 s after the first heartbeat of that run, the same at every start: after
a crash, a rollback, in a trial, from `app.old\`. An app that beats but never gets healthy (restored settings, a missing pack) is thus not hidden behind it.
That does not make it healthy: a trial still ends after its 60 s. An app that ends because Windows shuts down or logs off counts as a quit, not as a crash.
After the operator's quit and after the installer's stop request no splash comes up: the launcher ends too.

**The words below the picture** (rulings 828-832; `core/splash_words.h`, `splash/words.json`). The first paint is the picture alone, then one of two texts:

- «انتظر قليلاً، ولا تطفئ الجهاز.» at a start, an update and the first restarts.
- «التطبيق لا يعمل الآن، والجهاز يحاول تشغيله من جديد وحده.» and «إن بقيت هذه الشاشة ١٠ دقائق أو تكرّرت، فاتصل بالدعم.» from the fourth failure in a row
  (the 10 s wait), or from the first one once the wall has been without the app for 60 s. It stays until the app is on the wall; the first text is back after a
  run of 10 minutes, with the count.

The text is chosen when the splash is shown and when a wait begins, never by a timer, and nothing of the restart policy depends on it. A new text only
repaints: the window does not come forward. An update that takes long is not a failure and keeps the first text. On a screen too narrow for the words
the picture stands alone.

**Above the other windows** (ruling 849). At the start of the launcher the splash is shown like any window. When it comes back after the app had been on
the wall, after the app's end was seen, it is raised once above every window that is open and not itself topmost (topmost and at once not
topmost again), without taking the focus. Until 1.0.2 it did not come back for the wait at all, only before the next start. It is raised once for each run
that had reached the wall (healthy, or 15 s after its first heartbeat) and not at each try: a run that ended before that never hid the splash. A window opened
later comes in front of it and stays there until the app is on the wall again: a try that ends before that leaves it in front.

**The way to the desktop while the splash stands** (a crash loop has no end). The splash is an ordinary window, not topmost, and the launcher has no keyboard
hook: every Windows shortcut works, and a window opened by one comes in front. It has no taskbar button and no Alt+Tab entry, sets no mouse pointer of its own,
and ignores Alt+F4 and clicks (`WS_EX_NOACTIVATE` from the first paint on, and `WM_MOUSEACTIVATE`: a click neither brings
it forward nor takes the keyboard from the window in front). So: Ctrl+Shift+Esc (or Ctrl+Alt+Del), then end `launcher.exe` in the Task Manager; or the Windows key. While it stands it does not
come forward again. But from 1.0.5 on, an app that starts full screen takes the front and the keyboard once, also from a window opened during the wait (log:
`event=wall.front`; if Windows refuses, the wall is only raised above it, `way=raised`, and the keyboard stays where it was; while it runs it asks again only when a
window that is not shown has the front, from 1.0.8 on, ruling 892). In a crash loop that happens at every try that reaches the wall, after waits of 1, 2, 5, 10, then 30 to 300 s: so end `launcher.exe` first, then work. Running the installer also ends it (section 4). The acceptance step
`kill-hang` does it on the runner; on Windows 7 and 10 nobody has tried it.

## 9. Flags

Flags starting with `--launcher-` are the launcher's own; every other argument is forwarded to `mithnah.exe` unchanged, except that an
app `--data-dir` (or `-data-dir`) is refused with exit code 2 (section 5).

| Flag | |
|---|---|
| `--launcher-splash-timing=<file>` | once the splash is painted, append three lines, each a whole number of ms from the creation of the launcher process: `main_entry_ms=` (first statement of `wWinMain`), `window_created_ms=`, `splash_painted_ms=`. A phase that could not be measured has no line. The format is owned by the contract at the top of `tools/ci/coldstart.ps1` (start gates). Env `MITHNAH_SPLASH_TIMING=<file>` does the same. |
| `--launcher-splash-only` | paint the splash, write the timing, exit 0 (measures the splash without starting the app); exit 2 if it did not paint (a refused data folder also exits 2: the log line tells them apart) |
| `--launcher-data-dir=<dir>` | data folder override; must pass the rule of section 5, else exit code 2 with nothing started. An app `--data-dir` is never forwarded: exit code 2 too |
| `--launcher-no-restart` | run the app once and return its exit code (CI and diagnostics) |
| `--launcher-hang-ms=`, `--launcher-grace-ms=`, `--launcher-trial-ms=`, `--launcher-backoff-scale=<percent>` | timing overrides for tests |

## 10. Read-ahead

The splash picture is compiled into `launcher.exe` as a const byte array (`win/splash_image.inc`, generated by
`splash/make_splash.py`; a 480x300 minaret and crescent, run-length encoded, ~3 KB) rather than an `.rc` bitmap resource: same effect
(mapped with the exe, no file to open, no decoder) and no `windres` compile line outside the W2 flag check.

The words are two more pictures (`win/splash_words.inc`), because the launcher has no text shaper and Arabic must never be drawn unshaped. The app's own
text engine and font draw `splash/words.json` in the golden suite `tests/visual/splash`, 40 px high in the 16 levels of the picture's palette, and
`make_splash.py` packs the two strip PNGs. On screens from 1920x1440 up the words and the picture itself, on the first paint too, are drawn at twice the size (up to 1.0.2 the picture had one size
everywhere). To change the words: edit
`words.json`; run ci with `update_goldens=true` and commit the PNGs it makes; run `python3 -I launcher/splash/make_splash.py` and commit the `.inc`; then
a normal ci run. `tools/ci/test/test_make_splash.py` fails when the `.inc` is older than the PNGs, the golden suite when the PNGs are older than the words.

After the splash is painted and any apply is done, a worker thread reads the files of `app\` sequentially in 1 MiB chunks
(`FILE_FLAG_SEQUENTIAL_SCAN`) so that the loader then finds them in the cache: first `mithnah.exe`, the top-level `*.dll` and
`platforms\`, then the rest. The app is started when the first group is read (or after 3 s); the rest continues in the background at low
priority. The thread is cancelled and joined before any update step touches `app\`.

## 11. Accepted limits (PHASE7-RULINGS-1 rulings 7, 9 and 10)

- **A healthy version and a folder where nothing works.** If the journal cannot be rewritten, `snapshot\` cannot be renamed, *and* either the journal or
  `snapshot\` cannot be deleted, only the running launcher knows that the new version was healthy (and `last-result.txt`, until the app deletes it). After a restart of the PC the old version runs, with the settings from before the update, until the
  journal can be written; what the operator saved under the new version is lost. The new version is not marked bad and gets another trial.
- **A failed version and a folder where nothing works.** The same for a failure: if the journal, `bad-versions.txt` and that rename are all blocked, then after
  a restart the failed version gets one more trial once the journal can be written, and that one is recorded. The wall is lit from `app.old\` until then.
- **A restore that fails.** If the snapshot cannot be copied back (full disk, locked `config.json`), the old version runs meanwhile with the settings the
  failed version left, and the restore is repeated at the next start: what the operator saved in between is lost. The same if neither
  `restored yes` nor the rename that replaces it can be written.
- **Three power cuts inside the trial.** If the power goes within the first 60 s of a new version three times in a row, before it was healthy, it is
  rolled back and marked bad (`trial.attempts`), although it may be fine: the launcher cannot tell this from a version that takes the PC down.
- **A failure that only a blocked list knows.** The restore and the journal write were both blocked when the version failed, so only `bad-versions.txt`
  says so, and that file cannot be read at the next start: the failed version is started once more (2 of 72,000 random fault chains). Then it is
  rolled back like the first time.
- **A rollback whose journal is lost at once.** If the journal vanishes before anything else of the rollback was done, the version that failed looks like
  one that was still on trial and gets one more start.
- **Odd file names.** 8.3 aliases like `MITHNA~1.EXE`, which Windows treats specially, are refused by the path rules of section 2 and by 6B before
  anything is staged (`core/update/path_rules.h`; rule P10 of `docs/rebuild/UPDATE-PACKAGE-RULES.md`). The device names (`CON .txt`, `CONIN$`, `CLOCK$`, `COM0`, `COM¹` ...) are refused by both.
- **Long paths.** No `\\?\` support: a path over 259 characters cannot be built. `mkupdate.py` keeps package paths short enough (section 2).
- **Marker and a dead battery**: the last sentence of "Why two clocks" in section 3b.
