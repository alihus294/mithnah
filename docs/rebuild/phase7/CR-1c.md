**CR-1b on wave 2b (0806ea2, d066d88, b7fd984): ACCEPTED, no blocking defects.** The rulings are implemented as written. Findings 1 and 2 are outside their wording, but they answer your main question with "yes". I would fix both before release; please rule on them.

Paths are in `/home/ali/work/mithnah/launcher/core/`.

**Important**
1. **One damaged staged file bars a good version for good** (`update_applier.cpp:376`, `:494`).
   - core/update checks every hash before publishing `staging\`, so a mismatch here is damage done later.
   - `core/update/package.cpp:136` and `staging.cpp` only call `QFile::flush()`, never a sync to disk. A power cut soon after staging can plausibly leave zero-filled files (not tested on Windows).
   - Probe, zeroed payload: `listed=1 rejected/staging.hash_mismatch`.
   - Fix: treat it like `staging.incomplete`, and sync the files.
2. **The wall stays dark if the trial journal is zeroed or missing and the new version crashes** (`:281`, `:321`). This predates the wave.
   - Probe: `lit 0/600 then 0/600`, with `app.old\` complete.
   - `trialMayBeOpen()` already recognises this state, but is used only for an *unreadable* journal.

**Non-blocking**

3. **Operator settings lost** (`:629-643`). Swap and undo both blocked, the old version runs and the operator saves, then after a reboot the journal is unreadable. The old snapshot is copied back: `saved356` became `cfg`. Fix: no restore while `app.new\` exists.
4. **Healthy version barred after three PC starts** (`:670-674`). This happens if the journal can be written but not deleted and the snapshot rename is blocked: `trial.attempts, listed=1`. README section 11 says it is not marked bad.
5. **Failed version started once more** (`:168-177`). Restore and journal write blocked, then the bad list unreadable at the next start: 2 of 72,000 chains.
6. **An undeletable `snapshot.restored` or `snapshot.confirmed`** bars later good versions as `build.io` (`:61-63`).
7. Three power cuts within the 60 s trial window still bar a good version (documented).

**Rulings**
- **48, 49:** OK; a missing record delays the start by 2.0 s.
- **50/58:** as written; see 1.
- **56:** OK. Reboot with the journal unwritable: 590/600 s lit (was 0).
- **57:** OK; no downgrade any more.
- **59/65:** OK. Cut at each of 21 steps with the same marker: never a second build, never barred for a build cut.
- **74:** OK. Splash hidden 15 s after the first beat in trial, after rollback and after restart; healthy hides it at once; the trial still ends at 60 s.

**Earlier probes:** renames blocked for an hour, 3590/3600 s lit. 35,376 double-cut runs, 0 failures. In my 72,000 lasting-fault chains the longest dark time was 13 s.

**The 195 losses:** number reproduced. The cause is nearly right: 4 of my losses had neither block; I reproduced that pattern as finding 3. Not strictly inherent: the launcher could skip a repeated restore if the settings changed since. Ruling 52 accepts it.

**README table:** matches the code and `readApplyResult()`, with two gaps:
- `staging.malformed` says "nothing", but a zeroed `staging.txt` gives it too, so the app should stage again.
- `build.io` also appears at once if `app.new\` disappears mid-swap (`:513`).

**Tests:** 9 of 10 launcher and update tests pass; `test_int_launcher_link` did not run because I did not build it.

**Not checked:** launcher.exe size and imports (CI 49048328870 still running), real Windows or Wine, ASan, the full suite.
