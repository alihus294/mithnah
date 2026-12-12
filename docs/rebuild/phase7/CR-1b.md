# CR-1b: wave 1b (2406e35, 6eface4, 1349d10, 0769883, 1d6e6fd, 014fbe6)

**ACCEPTED. No blocking defects.** B1 no longer blocks wave 3. Ruling 28's Windows condition is met: CI run 49035303899 (`dd8ddcf`, which contains `014fbe6`) passed `test_remote_flood` and `test_remote_accept_storm`.

## Items

**1. B1: CONFIRMED fixed**

| Probe | Before | Now |
|---|---|---|
| Hammer, 400 threads, 8 s: phone's worst wait | 8.1 s | 0.01 s |
| Same: memory | up to 300 MB | 33.5 MB |
| Hammer, accept slowed 1.3 ms, 30 s | not run | wait 0.02 s, longest stall 31 ms |
| CR-1's flood4, slowed accept | 6 of 6 only with CR-1's trial fix | 6 runs, 0 failed |
| Windows CI storm | none | wait 0.125 s, stall 97 ms, at most 63 objects |

- **Lifecycle:** I ran 40 rounds on two listeners, closing, rebinding or deleting them between slices. Nothing was stranded, no crash, ASan clean. Accepts were at most 16 per listener per turn.
- **Out of handles for 1 s:** 24 accept errors, 1 ms CPU, no spin. All 60 waiting clients were served afterwards.
- **Deviation from plain "queued"** (one posted handler per listener): correct.

**2. Launcher**
- **N1: CONFIRMED.** With the first, second, both or every rename blocked: lit 3590 of 3600 s, and 590 of 600 s after a reboot. The old version ran on its restored settings.
- **Power cuts: CONFIRMED.** 35,376 double-cut runs across 8 block patterns: 0 lost operator settings, 0 starts of the failed version, 0 unsettled.
- **N3: CONFIRMED** when the tree file is readable (see point 2 below).
- **N4, N5: CONFIRMED.**
- **Ruling 7: CONFIRMED.** Too little space, unknown space and an unreadable list are never counted. See points 3 and 4.

**3. Ruling 13 / N2: CONFIRMED**
- I ran 32 combinations with last-good permanently unreadable. Every one reached the state rulings 13 and 30 ask for.
- Saves during the wait were refused. The unreadable files were byte-identical afterwards.
- With only unreadable backups it stays read-only; ruling 45 already changes that.
- **Clock jumps:** with a single-shot timer it gives up at 60.0 s, later if the clock goes back.
- **Secrets and custom content:** 16 states each, nothing lost.

**4. Ruling 16: CONFIRMED.** Only exact names are deleted. 20 near-miss names, a folder, 3 links and a pipe all survived. A hard link loses only that name.

## Non-blocking

1. **Important, older than 1b: the wall stays dark after a reboot if the journal cannot be written.** `update_applier.cpp:420`, `:159-162`; `supervisor.cpp:55-57`.
   - **Scenario:** 1.1.0 crashes in its trial, `journal.txt` is unwritable, and the PC restarts.
   - **Probe:** `lit 0/600 (1.1.0)`. The journal still says `trial`, so the failed version restarts with backoff until the write works, while `app.old\` is complete.
   - README section 6 mentions the state but not this effect, and section 11 does not list it.
   - **Fix (wave 2b):** if a trial start cannot be recorded and the app then crashes, treat it as a failed trial.
2. **Minor: N3 returns if `app\.mithnah-tree` exists but cannot be read.** `update_applier.cpp:170`. 2.0.0 became 1.0.0, and the old settings came back unless the journal already said `restored yes`. It needs leftovers from a reinstall, which ruling 51 will prevent. Return an error and retry instead.
3. **Medium, add to ruling 50: a damaged copy in `app.new\` bars a good version at once.** `update_applier.cpp:337`. Example: antivirus removes one fresh file. The package itself was fine.
4. **Minor: the third window gets one try, not four.** `update_applier.cpp:286`. An error that had cleared a second later still marked the version bad. Three power cuts while building do the same.
5. **Medium: settings cannot be saved from the second start on.** `atomic_file.cpp:205-207`. This needs a last-good that can be neither read nor replaced: `save=storage.transient` while `health=Normal`. "Leave it alone" lasts only for the run that gave up.
6. **For the director: main and last-good both missing, backups present.** `config_store.cpp:90` starts a writable first run with `Normal` health and ignores the backups. Read literally, that contradicts ruling 30. Onboarding does reappear.
7. **7-INT must use a single-shot timer.** When polled, a forward clock jump ended the wait after 31 s, so the `retryIfDue` comment is too strong.

## CI, for the director

- **Phase gate (ruling 41): FAIL.** Cold runs took 391-501 ms against the 200 ms limit. Median split: entry to window 110 ms, window to paint 316 ms. Warm is at most 30 ms. Launcher minus control: median -1 ms.
- The same run also failed installer lifecycle and load trace (not investigated), and all three ASan jobs. Those failed only on a 64-byte leak in `test_app_pin_check`, which is outside these commits.

## Runs

- **Release, touched modules:** 33 of 33 passed.
- **ASan:** 26 of 27. `test_security_no_leak` failed only because I had silenced logging; it passed when rerun without that.
- **Windows ctest:** 98 of 98.

## Not checked

- Real Windows 7 hardware, real antivirus locks, or a genuinely full NTFS disk. Launcher faults ran on the fake file system.
- Wine, the three time zones (beyond CI), Playwright and real phones.
- The Qt source, which the writer cites. I tested behaviour only.
- New phones pairing on Windows during an attack (ruling 47).

The repo was not changed. Probes: `/tmp/claude-1000/s/303728979244/scratchpad/cr1b/src/tests/**/test_zz_b_*.cpp`; logs: `/tmp/claude-1000/s/303728979244/scratchpad/cr1b/*.log`.
