# Rulings 28–37 (after CR-1)

I read `CR-1.md` in full and the open items of `wave1b-P.md`. No builds.

28. **(a) B1: queued delivery plus a cap.** The cause is inferred, not read in the Qt source, so I do not want the fix to rest on Qt's internal limit alone.
    - `newConnection` is connected queued.
    - The handler takes at most 16 pending connections per event-loop turn, then re-posts itself.
    - Re-check the `stale` test at `remote_server.cpp:82`.
    - Regression test using CR-1's slow-accept probe: under the 400-thread attack a paired phone waits at most 1 s, and memory stays bounded.
    - Test cliff fixed as CR-1 did it (4000 tries, growing random pause).
    - Done only with a green Windows run of `test_remote_flood` and the new test.
    - Owner: F7-A continued.

29. **(b) N1: fix now, F7-B continued.** Same rule as I1: restore the data, start `app.old\` in place after 10 s, finish the renames at the next start.

30. **(c) N2–N5: all now.**
    - **N2** goes with ruling 13 (F7-A continued): an unreadable daily backup is "unreadable", never "absent". Defaults are loaded only when no backup exists at all.
    - **N3** (F7-B continued): the rollback path gets the same version check as the trial. The installer also deletes the journal and snapshot (P).
    - **N4** (F7-B continued): the settings restore happens at most once per rollback, recorded in the journal before the rename.
    - **N5** (F7-B continued): an unreadable `bad-versions.txt` is not rewritten, and no update is applied on that start.

31. **(d) Pre-release versions: forbidden.** `release.yml` accepts only `X.Y.Z` tags, so an installed pre-release cannot exist. Owner: P.

32. **(e) PIN write order: final, keep.** A correct PIN writes nothing; a wrong one saves once. This closes FIX-QUEUE 3. The restart-per-guess case goes on the residual-risk page as "someone at the PC".

33. **(f) Redaction of glued values: accepted as is.** The rule that protects us is that these values are never logged. No further work.

34. **(g) Splash gates: both approved.**
    - Criterion 3 is dropped for the splash gates because the control is the cold reference. Criteria 1 and 2 must hold on every launcher and control run, and the control's cold time is printed.
    - Both gates are judged on the slowest cold pair.
    - `-RequireLauncherPhases` goes on once the launcher writes the two timestamps.

35. **(h) Review of 1b: continue CR-1, no new agent.** It re-runs its own probes for B1, N1, N3, N4, N5 and ruling 13 only. The launcher rollback paths are too risky to leave until CR-2 at the end, and a continued reviewer is the cheapest way.

36. **(i) Order: 1b first, both builders in parallel; then wave 2.** Four builders at once breaks the laptop limit.
    - If you want overlap, U1 may start as soon as one 1b builder finishes.
    - 7-INT commit 1 starts after F7-A's ruling 13 lands, because it must use that state (ruling 37).

37. **Addition to 7-INT commit 1.** When config was restored from a backup or from defaults, the wall shows a plain Arabic warning until the operator opens settings. CR-1 found that nothing in `app/` reports that state today, so a mosque could show Najaf defaults without anyone knowing.

Bring me the footprint and splash numbers only if a gate fails, and CR-1's re-check before wave 3.

# Rulings 38–41 (splash gate)

38. **Neither A nor B alone: gate what is deterministic, and report the noisy part.** With the control alone ranging from 1.8 to 7.3 s, a median over 10 pairs is still mostly the runner's disk, so a 300 ms limit would pass or fail by chance.

39. **The gates are now:**
    - **Launcher size cap.** `launcher.exe` may not exceed its current size plus 25%, written as a fixed number in the gate script. This is the check that catches a launcher grown heavy to load, and it holds on a hard disk: our own cold cost is reading that one file.
    - **Import allowlist before first paint** (already ordered in ruling 3), checked on the built exe.
    - **Phase gate per run:** `wWinMain` entry to painted ≤ 200 ms, cold and warm.
    - **Warm splash ≤ 100 ms**, slowest run.

40. **The differential is kept as an alarm, not a precision gate.** Run 10 pairs, alternating order, print every pair. It fails only if the median difference exceeds 1000 ms. Ruling 3's 300 ms per-pair limit is withdrawn; the absolute cold figure stays report-only.

41. **Phase gate under cold paging:** take the first numbers after wave 1b before changing anything. If cold runs exceed 200 ms, bring me the per-phase split (entry → window created → painted); I will not adjust it in advance.

Your `rateLimits` plan (bound tied to elapsed time) is fine; no ruling needed.

42. `msvcrt.dll` is the fifth allowed import before the first paint (the C runtime MinGW 8.1 always links, present on Windows 7 to 11, and the control has it too), with a comment saying why. The size cap of 576,000 bytes is confirmed.

# Rulings 43–54 (wave 1b open items)

I read the "Interfaces" and "Open items" sections of both wave 1b reports. No builds.

**F7-A2**

43. **(1) Yes, persist it.** 7-INT commit 1 writes a "restore notice pending" flag to `session.json` when `health()` is `RestoredFromBackup` or `Defaults`, and clears it when the operator opens settings. The wall warning shows while the flag is set.
44. **(2) No copy aside.** It needs a double fault, and the loss is at most the changes since the last daily backup. Accepted and documented.
45. **(3) Not acceptable as is.** After the same 60 s of retries, defaults become writable so the operator can set the wall up again. The unreadable backups are left untouched for that run, and the warning stays. Owner: F7-A continued.
46. **(4) Accepted.** Losing the last change is the loss already accepted in the Phase 3 durability ruling.
47. **(5) Accepted.** Paired phones are unaffected; slow new pairings during an attack are tolerable.

**F7-B2**

48. **(1) Confirmed,** with one detail: valid lines are kept and only garbage lines are dropped when the file is rewritten.
49. **(2) Cap that wait at 2 s per start** once the old version is already back. Owner: F7-B continued.
50. **(3) Changed; I agree it is the weakest point.**
    - A delta whose base does not match the installed files is "wrong base": discarded, version not barred, result written as `base-mismatch`.
    - "Bad at once" applies only when the package's own content fails its signed manifest.
    - On `base-mismatch`, the app fetches or accepts the full package (7-INT commit 3), which also repairs the damaged install.
    - Owner: F7-B continued.
51. **(4) Yes, P.** If the installer cannot delete `app.old`, `app.failed`, `update` or the journal after 5 s of retries, it stops with a plain Arabic "close the app and try again" message instead of installing over leftovers.
52. **(5) Accepted.** Item 6 (stale text in `coldstart.ps1`) goes to P.

**Sequence**

53. **Wave 2 starts now,** in parallel with CR-1's re-check: 7-INT commit 1 (rulings 2, 37, 43 and the new interfaces, including the mandatory `retryIfDue` timer and `applicationDirPath()`) plus U1. No objection.
54. **Rulings 45, 49 and 50 form wave 2b:** F7-A continued and F7-B continued, after wave 2 and before wave 3. None of them is needed before wave 2. Ruling 50 must land before 7-INT commit 3. CR-2 reviews wave 2b; ruling 51 rides with P's current fixes.

# Ruling 55 (phase gate, after CI 49035303899)

55. **Phase gate changed to a differential; approved as proposed, with these exact limits.**
   - **Cold:** median of (launcher − control) for entry-to-painted over the 10 pairs ≤ 100 ms. The 200 ms absolute cold limit is withdrawn; cold absolute numbers are printed, not gated.
   - **Warm:** launcher entry-to-painted ≤ 100 ms, slowest run (absolute).
   - **Reason, and why it holds on a weak PC:** the smallest possible program takes 480 ms cold in the same phases, so that time is Windows paging in its own window and drawing code after the purge, not ours. The launcher is no slower than the control in any phase, and its own cost is bounded by the size cap, the import allowlist and the warm limit.
   - Rulings 39 (size, imports, warm splash ≤ 100 ms) and 40 (1000 ms alarm on process-start-to-painted) stay as they are. Owner: P, gate change only.

# Rulings 56–64 (CR-1b)

I read the relevant parts of `CR-1b.md` (points 4–7 and the CI note). No builds.

56. **(1) Must-fix before release, wave 2b, F7-B.** A trial start that could not be recorded, followed by a crash or a reboot, counts as a failed trial: the launcher starts `app.old\`. A dark wall with a complete old tree is never acceptable.
57. **(2) Wave 2b, F7-B.** An `app\.mithnah-tree` that exists but cannot be read is an error with a retry, never "no tree".
58. **(3) Folded into ruling 50.** Only the package's own content failing its signed manifest bars a version. A damaged build in `app.new\` is discarded and counted as one ordinary failed attempt.
59. **(4) Changed, F7-B.** A build interrupted by a power cut (journal shows a build started with no result) is not counted. The third window gets the same tries as the first two.
60. **(5) Wave 2b, F7-A, with ruling 45.** When the main file is writable, saving succeeds; a last-good that cannot be replaced is skipped, logged and shown in diagnostics. `health()` stays Normal, because the settings on screen are the saved ones.
61. **(6) Ruling 30 applies.** Main and last-good both missing with backups present is a partial loss, not a fresh start: restore the newest backup with the warning, and no onboarding. An operator who wants to start over deletes the whole folder. Owner: F7-A.
62. **(7) Yes.** Single-shot timer in 7-INT; F7-A corrects the comment.
63. **Split confirmed:** F7-A takes 45, 60, 61, 62; F7-B takes 49, 50 with 58, 56, 57, 59.
64. **Re-check:** CR-1 continued once more, limited to the launcher items (56–59 and 50), since they decide whether the wall can go dark. The F7-A items go to CR-2.

One item from the CI note needs an owner: the 64-byte leak in `test_app_pin_check` fails all three ASan jobs. U1 owns it (ruling 4's PIN worker) and it must be green before wave 3; the failed installer lifecycle and load trace in that run stay with P.

# Rulings 65-66

65. **Confirmed as you propose, with a back-off.**
   - An interrupted build never counts towards "bad", but it uses up the arming: on the next start the launcher sees phase `build` with the same marker and no result, deletes the marker, keeps `staging\`, starts the app, and writes the postpone reason `build_interrupted`.
   - So there is at most one dark build per arming, and power cuts never bar a good package.
   - **Back-off, 7-INT commit 3:** after three `build_interrupted` results in a row for the same version, the app stops arming it automatically and shows the update as "needs attention" in the settings panel; the operator can retry from there or by USB. A wall that nobody maintains must not go dark every night for a PC that always dies in the build.
   - The launcher records the consecutive count in `last-result.txt`; a successful build resets it. Owner of that part: F7-B.

66. **Yes, F7-B's part of wave 2b may start now.** `launcher/`, `core/update` and `tools/update` are touched by nobody else, and it keeps the laptop at two builders only if it replaces a finished one: start it when either U1 or 7-INT finishes, or now if you count P's freed slot and one of the two is only waiting on CI.

# Rulings 67–71 (U1)

I ruled from your summary of `wave2-U1.md`; I did not open the report.

67. **PIN worker API: approved, owner F7-A in wave 2b** (`core/security/secrets_store.*`): `beginPinCheck()`, pure `pinMatches()`, `finishPinCheck(job, matched)`, `unavailableCode()`.
    - **Counting:** at finish only, exactly as `attempt()` does today. A kill between begin and finish costs the attacker a full restart per guess; this is the same accepted case as ruling 32.
    - **Stale ticket:** a PIN change, a clear, a USB reset, a lockout from another check, or a store reload makes the ticket stale. `finishPinCheck` then refuses with "try again" and counts nothing.
    - **One check at a time:** a second `beginPinCheck` while one is running returns busy.
    - The worker gets only a copy of the salt, hash and iteration count; it never touches the store.
    - Tests: every stale cause, kill between begin and finish, and equality of results with `attempt()` over the existing PIN test matrix.

68. **Wiring:** U1 continued does the shared PIN pad helper and the quit dialog in `app/shell` once the API lands (its own files, context intact); U2 uses that helper in `app/settings` in wave 3. Not 7-INT: it is not seam work.

69. **"ليلة" from maghrib until that night's fajr: accepted.**

70. **31 design px floor, scale 1.109 → 1.096 at 720p with an event strip: accepted.**

71. **F7-A's wave 2b (45, 60, 61, 62 and ruling 67) may start now** in U1's freed slot. CR-2 reviews ruling 67 with the rest of F7-A's 2b work.

# Ruling 72 (phase gate on noisy runners)

72. **Confirmed, with these exact limits.**
   - **Quiet runner** (control's cold median of entry-to-painted ≤ 1000 ms): the cold gate fails if the median of (launcher − control) over the 10 pairs is above 100 ms. Unchanged from ruling 55.
   - **Noisy runner** (control's cold median above 1000 ms): the cold gate fails only if the median difference is above 100 ms **and** the launcher is slower in at least 8 of the 10 pairs. A median above 100 ms with 7 or fewer slower pairs is "inconclusive": printed with a warning and all 10 pairs, not a failure.
   - **Same treatment for ruling 40's alarm** (process start to painted, 1000 ms median): on a noisy runner it also needs at least 8 of 10 slower pairs to fail.
   - **Always absolute, on every runner:** warm entry-to-painted ≤ 100 ms slowest run, warm splash ≤ 100 ms, `launcher.exe` ≤ 576,000 bytes, the five-name import allowlist.
   - **"Done" condition:** the final SHA needs one conclusive pass of the cold gate (quiet-runner branch, or noisy branch with median ≤ 100 ms). A rerun of the job is allowed for that; an "inconclusive" result does not count as the pass.

Reason: the launcher's own cold cost is bounded by the deterministic checks; the differential only has to catch a launcher that is consistently slower than the smallest possible program, and 8 of 10 is the weakest evidence I accept for "consistently" at ±2 s of noise.

# Rulings 73–80 (F7-A wave 2b)

I ruled from your summary; I did not open `wave2b-F7-A.md`.

73. **(1) Yes: at the ruling 45 give-up, the defaults are written to the main file,** and the unreadable backups stay untouched. The next start is Normal, and the ruling 43 flag keeps the warning. 7-INT's rule stays: a run with `RestoredFromBackup` or `ResetToDefaults` is never healthy. Owner: F7-A.

74. **(2) Splash: also hidden 15 s after the first heartbeat,** trial or not. Healthy keeps its meaning and still hides it at once. Owner: F7-B.

75. **(3) A marker, not a hash and not "newest copy".** The PC clock is not trustworthy enough to pick the newest.
    - When a save cannot replace last-good, the store writes a small `last-good.stale` marker next to it.
    - At load, a last-good with that marker is skipped: the daily backup is used, with the warning.
    - The marker is removed when last-good is next replaced successfully.
    - If the marker itself cannot be written, the case is accepted and logged.
    - Owner: F7-A.

76. **(4) Accepted: secrets stay fail-closed with a stuck last-good.** The USB reset in 7-INT commit 3 must be able to delete or replace that last-good and must end in `load()`.

77. **(5) Yes, ruling 60 applies to the three other stores:** saving succeeds when the main file is writable, with the stuck last-good skipped and logged. Owners: F7-A for `core/session/session_store.cpp` and `core/time/file_time_store.cpp` (it owns the pattern and the core stores; 7-INT stays out of `core/`), U2 for `app/library/ui_prefs.cpp`.

78. **(6) Yes.** When the ruling 43 flag says the origin is Defaults, the next start offers onboarding. Owner: 7-INT commit 2.

79. **(7) Confirmed.** Settings save when the main file is damaged mid-run and last-good is stuck, because memory holds the newest copy.

80. **Nothing here blocks wave 3.** F7-A's part (73, 75, 77) runs as "2c" when a builder slot is free and must land before wave 4, because commit 3's USB reset and health rule depend on it. Ruling 74 rides with F7-B's current work. CR-2 reviews 2c with the rest.

# Rulings 81–87 (7-INT commit 1)

I ruled from your summary; I did not open `wave2-7INT-1.md`.

81. **(1) Accepted.** Import right after `ConfigStore::load()` on the FirstRun signal, skipped when the new app's backups exist, logo included.

82. **(2) Changed: never two walls.** Two instances mean two servers and two writers on the same settings files.
    - The launcher-started wall asks the hand-started one to quit and waits up to 3 s.
    - If it is still there, the new wall terminates that process and then runs. The stores are atomic, so a kill loses nothing.
    - If termination fails, the new wall still runs, but without the phone server and with the stores read-only, and logs it.
    - Owner: 7-INT commit 2.

83. **(3) Accepted.** With a PIN set, the restore warning clears only after the PIN is entered.

84. **(4) OK.** U1 adds the warning input to `WallController` (20 px rule, one painter); 7-INT commit 2 removes `WallHost`.

85. **(5) A button, no self-clearing.** A clock that looks steady for some days can still be days wrong, and that shifts prayer times without anyone noticing.
    - In the time panel: the PC's date and time shown large, the question "is this date and time correct?", and one "yes" button that calls `acknowledgeClock()`.
    - The wall warning says where to go (F3, then the time panel).
    - The phone's existing confirmation path stays as the second way.
    - Owner: U2.

86. **(6) OK.** P runs `tests/integration/app/run_installed.py` on the staged Windows build in CI.

87. **(7) Yes, wave 3 may start:** 7-INT commit 2 first, U2 when the next slot frees, never more than two builders. Commit 2 must not be called done before a Windows run shows the launcher plus app past 120 s with zero kills.

# Rulings 88–92 (F7-B wave 2b open items)

I ruled from your summary; I did not open `wave2b-F7-B.md`.

88. **(1) Accepted as a documented limit.** It needs everything in `update\` blocked at once, and both outcomes leave a lit wall on a complete tree.
89. **(2) Yes, same back-off as ruling 65.** Three `staging.incomplete` results in a row for the same version, then the app stops arming it and shows "needs attention" in the update panel. Owner: 7-INT commit 3. The launcher keeps the consecutive count in `last-result.txt`, as for `build_interrupted`.
90. **(3) Accepted.** Valid version lines still bar those versions when the header is damaged; barring too much is the safe side.
91. **(4) Accepted.** A build error that cannot be recorded counts as a cut, and the app's limit of three ends the series.
92. **(5) Accepted as documented** in README section 11. It goes on the residual-risk page in one line: settings saved while a rollback restore is still blocked can be lost.

Nothing here blocks wave 3 or wave 4. I still want the CR-1 re-check result (ruling 64) and the Windows run of the installed app under the real launcher before commit 2 is called done (ruling 87).

# Rulings 93–98 (F7-A wave 2c)

I ruled from your summary; I did not open `wave2c-F7-A.md`.

93. **(1) Accepted as documented.** After a give-up nothing is restored automatically; the newest backup stays out of rotation so support can recover it by hand.
94. **(2) Yes.** 7-INT commit 2 writes the notice flag first and clears it if the give-up wrote nothing. A wall on defaults without a warning is the worse failure.
95. **(3) Accepted.** With all seven slots unreadable there is no daily backup; it is logged and shown in diagnostics.
96. **(4) Yes, ruling 73 extended.** Defaults taken because every copy is damaged are written at once, with the flag, so the next start is Normal and updates can be confirmed. Owner: F7-A.
97. **(5) Yes.** `time.json` uses the ruling 75 stale mark: a marked copy's correction is not trusted, and the clock warning asks the operator to confirm (ruling 85's panel). A silent shift of prayer times is the one outcome we must never allow. Owner: F7-A.
98. **Rulings 96 and 97 are one small F7-A increment now,** when a builder slot is free; it must land before wave 4. CR-2 reviews it with the rest.

# Rulings 99–103 (CR-1c)

I ruled from your summary; I did not open `CR-1c.md`.

99. **(1) Yes, and this narrows rulings 50 and 58.**
    - A staging hash mismatch seen by the launcher is treated like `staging.incomplete`: discarded, not barred, counted for the ruling 89 back-off.
    - `core/update` syncs every staged file and the folder before it publishes `staging\`.
    - **No case is left where the launcher bars on content.** The launcher bars a version only after a failed trial. A package whose content fails its signed manifest is refused by the app at staging time; that is a bad download, discarded and counted for the back-off, not a bad version.

100. **(2) Yes, must-fix before release.** `trialMayBeOpen()` is also true for a missing or damaged journal, with the healthy side protected as in `b7fd984`. A complete `app.old\` with a dark wall is never acceptable.

101. **(3) Fix findings 3, 4 and 6 and the two README gaps in the same increment:**
    - No restore while `app.new\` exists.
    - A healthy version is not barred when the journal can be written but not deleted.
    - An undeletable `snapshot.restored` or `snapshot.confirmed` does not bar later good versions.
    - **Findings 5 and 7 are accepted** (2 of 72,000 chains; three power cuts inside the 60 s trial) and documented in the launcher README.

102. **(4) Yes,** the consecutive count for `staging.incomplete` goes in the same increment.

103. **Owner: F7-B continued, now. Re-check: the same reviewer once more, on these fixes only.** It keeps its probes and context, so it is the cheapest check, and ruling 100 is a dark-wall path I do not want to leave until CR-2. This must land before 7-INT commit 3.

# Rulings 104–106

I ruled from your summary; I did not open `wave2d-F7-A.md`.

104. **(1) Yes, order changed:** the correction-unconfirmed question and the clock-date question come first, the zone-offset warning after. A wrong time matters more than a zone mismatch.
     - Owner: U1 for `app/wall/wall_model.cpp`.
     - `app/integration/phone_dashboard.cpp` is a seam file, so 7-INT makes the same change there in commit 3.
     - One shared test fixes the order for both.

105. **(2) Yes, a visible warning when there is no time source,** with a test; owner U1. Two additions:
     - That state is a broken install, so the app must not report healthy in it. This already follows from the healthy definition (`content/tz` loaded); 7-INT confirms it with a test in commit 3.
     - The warning text tells the operator to reinstall or call support, since nothing in settings can fix it.

106. **Accepted:** deleting every `time.json*` looks like a first run. It needs deliberate deletion.

# Rulings 107–114

I ruled from your summary; I did not open `wave2-U2.md` or `CR-1d.md`.

107. **(1) Help order: yes.** F-keys first, then the screen that is open, then the other screens as short collapsed sections. Goldens of the full real page at 1280×720 and 1366×768. Owner: U1.

108. **(2) Yes, no PBKDF2 on the UI thread anywhere.**
     - F7-A splits core: `makePinHash(pin)` runs on a worker; `commitPin(hash)` and clear run on the UI thread, with the same stale-ticket rule as ruling 67.
     - U2 uses it for set, change and clear; U1 for the pairing gate, which must stop calling the synchronous `attempt()`.
     - A hygiene check then fails the build if `app/` calls `attempt()` or hashes a PIN outside the worker helper.

109. **(3) Yes.** Core's `isLegacyExport` accepts a string `schemaVersion` (F7-A); U2 removes its workaround. This is ruling 18 done in the right place.

110. **(4) Accepted without a journal, with your notice.** A marker file is written before the first write and removed after the last; if it is found at start, the wall says "restore incomplete, run it again". The backup file stays untouched. Owner: U2.

111. **(5) One style: the word «إغلاق» on every screen.** Owner: U2 for library and tracker. The native file dialog stays; a second picker of our own is more to go wrong, and VIS looks at it in the Windows screenshots.

112. **(6) The phone dashboard must not list the four removed toggles** (7-INT commit 3, with a test against the page's settings list). `replaceAll` clearing the undo list is accepted: undo across a full restore would be misleading.

113. **(7) Accepted.** The trailer names the model that did the work; no history rewrite.

114. **Order:** F7-A's part (108, 109) is one small increment now; U1 and U2 follow it in whichever slots are free. All of it lands before CR-2 and R-3. The back-off at three discards stays a required test of 7-INT commit 3, as CR-1d notes.

# Rulings 115–127

I ruled from your summary; the report's open-items list has only the one-line versions you quoted.

**A. Wave 4**

115. **Start both now, as you propose.** 7-INT works on commit 3 but pushes nothing until CI 49063858234 shows ruling 87 met for commit 2. P writes the acceptance and soak scripts only. If commit 2 fails on Windows, 7-INT fixes that first.

**B. 7-INT's open items**

116. **(1) Pairing code for the script: a test hook.** With the existing test switch, the app writes the current code to a file inside its data folder. Someone who can pass that switch and read that folder can already read the secrets store, so nothing new is exposed. Without the switch the code is never written anywhere; a test proves that.

117. **(2) Month-edge "conflict":** accepted only if the phone shows a specific Arabic reason and the wall's own settings can still change the correction. If the phone shows a generic conflict, 7-INT fixes the message in commit 3.

118. **(3) Accepted.** After ruling 82 this happens only when terminating the other wall failed.

119. **(4) Yes.** Logo save and exports go through `FileOps`. Owner: U2.

120. **(5) The wall never triggers the Windows firewall prompt.**
     - If the install record does not say the rule exists, the phone server is not started, so nothing listens and no prompt appears.
     - The pairing screen then explains it and offers one button that runs the installer's elevated rule step, with the operator present; on success the server starts.
     - A missing install record counts as "no rule", except under the test switch.
     - Owner: 7-INT commit 3. I have not verified on which listen calls Windows shows the prompt; the acceptance job checks that no dialog appears on a run without the rule.

121. **(6) Accepted.** Phone browsers do not pipeline to this page; a reset there harms nobody.

122. **(7) Accepted,** bounded by the 45 s ping timer; it goes on the residual-risk page as unproven on Windows.

123. **(8) Accepted,** bounded by the connection caps and idle eviction.

124. **(9) Run those two heavy tests under ASan in one zone only (UTC);** the other two zones run them without ASan. Owner: P. No test split.

125. **(10) Yes.** U1 exports the prayer instants (`requestFor`) from `app/wall`; 7-INT uses it in commit 3.

126. **(11) Measure before changing.** P's acceptance job times the first city search under the weak-PC cap. If the UI thread is blocked more than 250 ms, 7-INT loads the list off the UI thread; otherwise it stays.

127. **Reviews after wave 4 are unchanged:** CR-2 on all 7-INT commits plus F7-A's 2b–2d and ruling 108 work, R-3 on U1, U2, P and DOC, then VIS and FINAL.

# Rulings 128–134

128. **(1) `--test-hooks` on the command line only, no environment variable.** Its only effects are the pairing-code file (116) and the "missing install record counts as rule present" exception (120). It is logged at start, and a hygiene check fails the build if anything else reads it. The launcher never passes it.

129. **(2) Yes.** The feed URL is a configure-time value like the trusted keys. When it is empty no network request is ever made; USB and the settings panel still work. The owner supplies the URL together with the production key; it joins the owner items list.

130. **(3) Nothing of ours runs elevated.** The install folder is user-writable and the build is unsigned, so an elevated exe or script from it is the escalation risk you describe, and it cannot check its own integrity in a way that means anything.
     - The app starts Windows' own binary by full path from `%SystemRoot%\System32` with "runas", using exactly the command line the installer's elevated step already uses for both rules (`app\` and `app.old\`). The consent prompt then shows a Microsoft-signed program.
     - The arguments are built in the app from its own path; no file is read by the elevated process.
     - Success is taken from the elevated process's exit code. The app then rewrites `install-info.ini` itself, unelevated, and starts the server.
     - A declined prompt leaves the pairing screen as it was, with the hint.
     - So P needs no new entry point. P only exposes the rule command line in one shared place (a generated header or a text file checked by a test), so installer and app cannot drift.
     - Not verified by me: whether one consent prompt can cover both rules depends on how the installer already does it; if it needs two prompts, bring it back.

131. **(4) Yes.** U1 adds `PairingHub::firewallRuleRequested()` and `setFirewallStatus(FirewallStatus::Missing)`.

132. **(5) Yes.** F7-A adds `SecretsStore::resetPinFromUsb()` as you describe: usable store keeps the phones and replaces a stuck last-good; unusable store deletes both files; either way it ends in `load()`. Power-cut tests required: after any cut the store is either the old state or the reset state, never a PIN-less store with a stale lockout, and never unreadable.

133. **(6) Yes.** The Failed phase with code `update.needs_attention`, an Arabic catalogue entry with a pinned number, shown in the panel with "check now", which clears the back-off.

134. **Noted for CR-2:** the optional message text in `ErrorExtras` in `remote/server` (ruling 117). It must be a fixed catalogue string chosen by code, never free text from the wall's state, and the protocol schema and README are updated in the same commit.

Note (main session, from packaging/nsis/mithnah.nsi:157,225-230): the installer already adds both rules with ONE prompt: ShellExecute "runas" of %SYSDIR%\cmd.exe /c with a `for %p in (app, app.old) do (netsh delete & netsh add)` line. So ruling 130 needs one prompt too.

# Rulings 135–140

I ruled from your summary; I did not open `wave4-7INT-3.md`.

135. **(1) Option (b) for all four switches; ruling 128 is not extended.** The shipped exe keeps `--test-hooks` with its two effects and nothing else.
     - `--test-update-pub` and `--test-update-feed`: acceptance build only. A test key or a redirectable feed in the shipped exe is unacceptable, as you say.
     - `--test-usb-dir`: acceptance build only. In the shipped exe it would let a folder stand in for a USB stick, including for the PIN reset file.
     - `--test-clock-speed`: acceptance build only. One rule for all four is simpler to prove than a mixed one.
     - **The acceptance build** is the same SHA with one configure option (`MITHNAH_ACCEPTANCE_BUILD=ON`), which compiles in the four switches, the test public key and the loopback feed.
     - **Proof that the two builds differ only there** (owner P):
       - the two staged trees have identical file lists, and only `mithnah.exe` differs;
       - `release.yml` fails if the option is on;
       - the release exe is scanned for the four switch names and the test public key bytes, and must contain none.
     - **Which build runs what:**
       - shipped installer: install, 10 minutes under the launcher, kill and hang, phone pairing and command, firewall-prompt check, Wine win7, soak B;
       - acceptance build: USB package, feed delta, rollback of an unhealthy version, mid-apply kills, unarmed-update check, soak A.
     - The "Done" table gets one line saying so, and the residual-risk page says update apply and rollback were proven on the acceptance build of the same code, not on the shipped exe.

136. **(2) OK.** The acceptance and soak runners write `firewall=ok` like `run_installed.py`; one separate run without it proves no server and no prompt (ruling 120). Owner: P.

137. **(3) Accepted as a unit test** if it scans every source file under `app/`, `core/`, `remote/` and `launcher/` for readers of the flag. If it only checks the firewall module, P moves it to `hygiene.sh`.

138. **(4) Remove the unused AtStartup arming trigger,** and correct the two documents that mention it (`quiet_time.h`, `core/update/README.md`). Owner: 7-INT, small.

139. **(5) Yes: CR-2 and DOC start now; R-3 and VIS when CI is green; FINAL last.** Tiers as ordered.
     - CR-2 states the SHA it reviewed; any fix after that SHA comes back to it as a short continued re-check, not a new agent.
     - DOC writes from the screens as they are at that SHA and adds the owner items list (production key, feed URL, source offer, signing certificate) to the guide's handover page.
     - VIS needs the Windows screenshots from the acceptance job, so it waits for that artefact.

140. **Reminder for FINAL:** ruling 72's conclusive cold-gate pass, ruling 87's 120 s proof, and every row of the "Done" table at one SHA. A row that only WAITs is not done.

# Rulings 141–145 (CR-2)

I ruled from your summary; I did not open `CR-2.md`.

141. **B1 and B2: fixes confirmed as you sent them.** For B2 the rule is: no exit 75 or 76 while any overlay, dialog or slideshow is open; the arming simply waits for the next quiet moment in the same window. Both need CR-2's short continued re-check (ruling 139).

142. **N1: yes.** The phone is refused while an update is armed or the app is exiting, with a specific catalogue reason ("the screen is restarting, try again in a minute"), and `wall_bridge.h` and the code say the same thing. Owner: 7-INT.

143. **N2: narrow interface, and the hygiene check as well.**
     - `remote/server` defines the small interface it needs (pairing and device tokens only); 7-INT implements it in `app/integration` as an adapter over `SecretsStore`. No core change, so F7-A is not needed.
     - `remote/` no longer includes `secrets_store.h`; `hygiene.sh` fails the build if it does, or if anything under `remote/` names `setPin`, `clearPin`, `beginSetPin`, `commitPin` or `authorize`.
     - This turns "the phone cannot reach the PIN" from a reviewed fact into a compile-time one.

144. **N3: yes.** On quit or Windows shutdown the app stops waiting for the consent prompt and does not join that worker. The next start reads the real rule state before trusting `install-info.ini`. Owner: 7-INT. Test: quit during a pending prompt returns within 2 s.

145. **Unencrypted LAN traffic:** already accepted, and already on the residual-risk list from the Phase 7 orders. DOC adds CR-2's detail: a captured token reaches only the remote-control commands, never the PIN, updates or the PIN reset, and removing the phone in settings ends it.

Sequence: 7-INT does B1, B2 and 142–144 as one increment; CR-2 continued re-checks that increment only; R-3 and VIS proceed in parallel once CI is green.

# Rulings 146–149

146. **Idle close: yes, not a residual risk.** A wall whose updates and weekly restart silently never happen is the kind of failure nobody at the mosque would notice.
     - **Panels** (settings, library, pairing, help, time panel, dialogs): close after 10 minutes without a key press or mouse input. Settings are saved per change, so nothing is lost; an unfinished PIN entry is discarded.
     - **Exception:** the custom-content editor with unsaved typed text does not close itself. An elderly operator's half-typed dua is worth more than one night's update. It blocks only that night, and the editor shows a plain "not saved yet" line.
     - **Slideshow and tracker:** close after 3 hours without any input and return to the prayer wall. They are wall content, not panels, and a long prayer or a long night programme must not be cut; three hours without a single page turn means it was left behind.
     - Closing never happens during a running consent prompt or a USB question; those have their own handling.
     - Owner: U1 for the overlay manager in `app/shell`, U2 for the editor exception; one test per overlay, plus one proving that exit 75 goes through after the idle close.

147. **B2 test rows:** 7-INT adds the slideshow and time-panel rows, and one row for the unsaved editor (blocks, as ruled).

148. **Yes, start R-3 and VIS now.**
     - R-3 reviews at the current green SHA; ruling 146 arrives later as a small diff that R-3 re-reads when continued.
     - VIS uses the screenshots from CI 49072175694's artefact plus the unopened goldens. If the idle-close work changes any screen, VIS is continued for those images only.

149. **Still open before FINAL:** P's acceptance script fixes pushed with 7-INT's ruling 135 switches, then one run where the USB, feed-delta, rollback and both soak rows pass instead of waiting (ruling 140).

150. All three confirmed as is: reading the test key from the `--test-update-pub` file in the acceptance build only is stricter than what I ordered (no test key in either binary), real-millisecond timers staying real under the accelerated clock is accepted with the stage timeouts allowing for it, and the testhost reaching `secrets_store.h` through the app's adapter is fine since it is test code never linked into the app; to keep that last point true in future, P adds CR-2's ninja-deps check on the server library's objects to CI as a gate.

# Rulings 151–158 (VIS)

I ruled from your summary and your own look at the time-warning image; I did not open `VIS.md`.

**Blocking**

151. **B1, time warning: as you propose, owner U2.**
     - When the clock is suspect, focus starts on «لا، غير صحيحين», which shows the fix steps in place.
     - «نعم، صحيحان» needs a deliberate move and is never the Enter default.
     - Both buttons and the first fix step are visible without scrolling at 1280×720.
     - Test: Enter on the freshly opened panel never calls `acknowledgeClock()`.

152. **B2, raw values: nothing in Latin letters reaches the operator except a city that has no Arabic name.**
     - **Country:** Arabic name from a table generated from Unicode CLDR's Arabic territory names, not typed by hand. If a code has no entry, the country line is hidden.
     - **Zone:** the id is never shown. One form for all zones, from the offset: «التوقيت: غرينتش +٣». No zone-name table.
     - **City:** Arabic name where the data has one, otherwise the existing name (my Phase 1 ruling stands).
     - **Coordinates:** Arabic-Indic digits and the Arabic comma.
     - **Owners:** U1 for onboarding, help, and the country table with its generator under `tools/content` and `content/data`; U2 for settings. P adds the new data file to `stage-required.txt` and the CLDR notice to the licence texts.
     - Not verified by me: CLDR's licence terms. P reads the licence file shipped with the data before adding the notice.

153. **B3, editor alignment:** right-aligned, right-to-left body text in the library editor. Owner: U2.

154. **B4, key names in help:** Arabic names, with the Latin key cap in brackets only where it is printed on the keyboard, as in «زر الإدخال (Enter)». They come from the same key map as the handlers, so the generated-table rule stays. Owner: U1.

**Non-blocking**

155. **Fix in the same pass:**
     - one name for the PIN everywhere, «الرقم السري»;
     - "PNG" and "GPS" dropped from operator text;
     - the restore-incomplete warning names F3 and says when it disappears;
     - the kiosk-lock hint at `messages_ar.cpp:179-180` removed, since no such row exists;
     - skip label grammar; search placeholder; a next step on the unavailable screen.
     - Owners by file: U1 for shell, onboarding and help; U2 for settings and library; whoever owns `messages_ar.cpp` for the catalogue line.

156. **Accepted as is:** month-name difference between settings and wall, primary-button side, text shrink on a crowded wall, number agreement, tracker combo, the shahadah rose contrast, the «القائمة» pill over the ornament. DOC lists them under "known cosmetic points".

157. **P's two items:**
     - The clock-date warning on a correct date in the Windows wall shots: P must show it comes from the acceptance seed. If a fresh real install shows it too, that is a product defect and goes to 7-INT before anything else.
     - Overlay shots recaptured full-size at 1280×720, plus pairing and the gate screens.

158. **Then:** VIS continued for the changed images only; R-3 continued re-reads the same diffs. Goldens for every changed screen are regenerated in the container and committed with the change, not after.

# Rulings 159–171 (R-3)

I ruled from your summary; I did not open `R-3.md`.

**Blocking**

159. **B1: yes.** `ACCEPTANCE_REQUIRE_ALL` becomes `1` and return code 3 fails the job, as soon as CI 49078531194 shows every stage running. A row that waits is not done (ruling 140). Owner: P.

160. **B2: add the job.** The installed pair under Wine with winver=win7 for 10 minutes, on the real installed tree, is our only run-time evidence for Windows 7, so I do not want to strike it. If it cannot fit in one runner hour, bring me the timing instead of striking the row. Until the job is green, DOC's Wine claim is worded as "installer lifecycle only". Owner: P.

**Non-blocking**

161. **N1: fix, confirm by program path.** A rule counts only if its program equals this install's `app\mithnah.exe` (and the `app.old\` one). Owners: P for `firewall.json`, 7-INT for `firewall_step`. This closes the hole in ruling 120.

162. **N2: fix.** The declined text points to the button on the pairing screen. Owner: P.

163. **N3: fix both.** A `%` guard on `$INSTDIR` before it reaches `cmd`; and the installer stops our launcher through its own quit request, falling back to a kill filtered by executable path, never by image name alone. Owner: P.

164. **N4: fix.** `release.yml` fails without a green `ci` run on the same SHA, runs the provenance and PE audits itself, and uses NSIS pinned by version and hash. Owner: P.

165. **N5: fix.** Soak B installs the installer built from its own SHA. Owner: P.

166. **N6: fix, same rule as 151.** The phone time proposal panel opens with focus on «لا»; applying needs a deliberate move; Enter and Space on the fresh panel never apply. Owner: U1, with the same kind of test.

167. **N7: fix.** Esc in the editor with unsaved text asks «تجاهل النص؟», default "no". Owner: U2.

168. **N8: yes, add arrows and Enter to the floating menu.** Operators are keyboard-first, and pairing, quit and the firewall button must not need a mouse. The help table picks the keys up from the key map. Owner: U1.

169. **N9: DOC adds all four:** the mixed state after a power cut mid-restore, the non-atomic diagnostics export, "an open screen delays updates until it closes itself", and the reset window appearing when the store is unreadable.

170. **N10: turn the warnings into gates where the limit is already ruled.**
     - PBKDF2 ≤ 500 ms uncapped fails the job (145 ms measured, so there is ample margin).
     - "Bad version is not staged again" becomes a real assert.
     - The cold-start "inconclusive" stays a warning by ruling 72; FINAL reads it explicitly and needs the one conclusive pass.
     - Owner: P.

171. **N11: fix cheaply, no thread.** The chooser lists only removable and fixed local drives and skips network drives, so a dead share cannot stall it. Owner: U2.

**Order:** P does 159–165 and 170; U1 does 166 and 168 with its ruling 152–155 work; U2 does 167 and 171 with its 151–155 work; 7-INT does its half of 161; DOC does 169. R-3 and VIS are continued for the diffs only, then FINAL.

# Rulings 172–179 (Al-Ahsa first release)

172. **Fresh-install defaults become Al-Ahsa, as you propose.**
     - Place: the `ahsa` entry, shown as «الأحساء», with its coordinates (25.36467, 49.58764).
     - Zone: `Asia/Riyadh`.
     - Method: `JafariWide`, set explicitly, not `Auto`, so the default wall does not depend on the regions file.
     - Calendar: `jafari`, with the new day from maghrib as already built.
     - Owner: F7-A for `core/config` defaults and tests.

173. **Old installs are untouched.** The legacy import and any existing new-app config keep their own place, zone and method. Only a true first run gets the new defaults. F7-A adds a test that an imported Najaf config stays Najaf.

174. **Onboarding opens with one question: «هل المسجد في الأحساء؟».** "Yes" confirms the default with one key and clears the default-location warning; "no" goes to the city search. Skipping keeps Al-Ahsa and keeps the warning. Owner: U1, with the goldens regenerated in the container.

175. **Pinned Fajr check: yes, but as evidence, not as a target.**
     - A test computes Fajr for the `ahsa` coordinates on 2026-04-21 with `JafariWide` and the app's rounding.
     - If it gives 03:54, the test pins it.
     - If it gives 03:53 or 03:55, nothing is adjusted: bring me the number. We do not know which coordinates the operator's phone used, and the port's rule is exact agreement with adhan 4.4.3, not with one phone.
     - Owner: F7-A.

176. **The country-name table waits.** Until the owner answers the download question, the country line is hidden everywhere; city name and coordinates are enough. This replaces the country part of ruling 152. The rest of 152 stands (no zone id, offset form, Arabic comma and digits).

177. **Nothing else in code changes for Al-Ahsa.** The `Auto` region mapping, the other methods and the QatifShia preset stay as they are.

178. **Owner and reviewer list, Al-Ahsa additions (DOC):**
     - confirm `JafariWide` against the local timetable for a few dates across the year, not only 2026-04-21;
     - confirm the Hijri month starts followed in Al-Ahsa and that the ±1 correction is the accepted way to follow the local announcement;
     - the event dates and marja data review, now explicitly for the Al-Ahsa community.

179. **DOC and handover:** the guide, the residual-risk page and the owner handover page say the first release targets Al-Ahsa and that other regions must run onboarding. Acceptance seeds stay on `Asia/Riyadh`; P checks that no seed or golden still shows Najaf as "the default place" (Najaf as a chosen city in a test is fine).

VIS and R-3 continued pick up the regenerated onboarding and wall goldens with the other diffs.

# Rulings 180–186 (region profiles; these amend 172–179)

180. **No place is hard-coded: defaults come from a region profile.**
     - One JSON file per region under `content/profiles/`, starting with `ahsa.json` and `najaf.json` (today's values, kept).
     - A profile holds: id, default place (city id from the bundled list, Arabic display name, coordinates), zone, method, calendar, and an optional list of pinned checks (date, prayer, expected time).
     - The release profile is chosen at build time by one option, `MITHNAH_REGION_PROFILE`, default `ahsa`.

181. **Build time, not install time.** A generator turns the chosen profile into the compiled defaults, so `core/config` stays free of file reads and a first run can never fail on a missing profile. A future region release is a new profile file plus the build option, no code change. One installer offering several regions can come later on the same files without a redesign.

182. **Profile check (a gate, run for every profile in the folder):**
     - the city id exists in the bundled list and its coordinates match the profile's;
     - the zone exists in the bundled time-zone data;
     - method and calendar ids are valid;
     - the method that region detection gives for those coordinates equals the profile's method, or the profile states a written reason for the difference;
     - each pinned check is computed and compared.
     - A config built from each profile's defaults passes schema validation.

183. **Ruling 175 becomes data.** The Al-Ahsa Fajr value for 2026-04-21 is a pinned check inside `ahsa.json`, entered only after the test shows what we compute. If it is not 03:54, bring me the number as before.

184. **Onboarding text comes from the profile:** «هل المسجد في {الاسم}؟» with the profile's Arabic name. No "الأحساء" literal in code or strings; a hygiene check fails the build if `app/` or `core/` contains a profile's place name or coordinates outside generated files and tests.

185. **Unchanged by this:**
     - Region detection from `regions.json` stays the rule for any place the operator picks.
     - Legacy import and existing configs keep their own values (ruling 173).
     - Events and marja sets stay global for now; the profile format reserves an optional field for a per-region set, unused in this release.

186. **Owners and evidence:**
     - F7-A: profile files, generator, `core/config` defaults from the generated header, the profile check, the Najaf-stays-Najaf test.
     - U1: onboarding question from the profile, goldens regenerated for the release profile.
     - P: the profile check and a build of the `najaf` profile in CI (compile and unit tests only, no installer), which proves the switch works; the release workflow records the profile id in the release notes.
     - DOC: one paragraph in the handover page on how to add a region.
     - CR-2 continued re-reads the `core/config` change; R-3 continued the rest.

# Rulings 187–188

187. **(1) Yes, the shortcuts come from the profile.** A hard-coded Iraqi list in an Al-Ahsa release is exactly the hard-coding ruling 184 forbids.
     - The profile gets an optional ordered list of city ids; the Arabic names shown come from the bundled city data, or from the profile where the data has none.
     - The profile gate checks that every id exists and that the list has at most as many entries as the screen shows without scrolling at 1280×720.
     - `najaf.json` keeps today's list. For `ahsa.json` the worker proposes the list from the bundled data (Al-Ahsa/Al-Hufuf, Al-Mubarraz, Qatif, Dammam and similar), and the owner confirms it; it goes on the owner items list as a one-line question.
     - Owners: F7-A for the field and gate, then U1 for the screen and its golden.

188. **(2) Confirmed for the zone, changed for the method.**
     - **Zone:** a broken zone field falls back to the build region's zone, with the repair warning. Accepted.
     - **Method:** a broken method field in a config whose coordinates are valid falls back to what region detection gives for those coordinates, not to the build region's method. A mosque elsewhere must not silently get Al-Ahsa's method. Only when the coordinates are broken too does it take the profile's method.
     - Either way the repair warning stays on the wall until the operator opens settings.
     - Owner: F7-A, with one test per case (valid coordinates in another region, broken coordinates).

189. Your first proposal: list length is free, the gate checks only that every id exists and that the list is ordered with the region's own cities first (the profile marks how many leading entries are "own", and that count must fit in the visible rows at 1280×720); `najaf.json` keeps its 16 exactly and scrolls as today, with no exemption needed.

# Rulings 190–196 (getting the mosque's position onto the wall)

**Recommendation: the operator picks his village by name from the region's own list; exact GPS is offered as a second route, not the foundation.**

190. **Why not GPS first: it buys nothing here.** Prayer times move by one minute for roughly 25 km east–west at Al-Ahsa's latitude (4 minutes per degree of longitude, about 100 km per degree there). North–south the effect is of the same order or smaller. These are my own approximations, not measured in the app. A village centre is within a few kilometres of its mosque, which is seconds, below the app's one-minute display. So "which village" is all the precision the wall needs, and it is the one thing an elderly operator knows without a device.

191. **Primary route, offline, under a minute: a village list in the profile.**
     - The profile gets a `places` list: Arabic name, coordinates, optional alternative spellings. Data only; a new region or a missing village is a line in a file.
     - Onboarding's first screen after «لا» (and the settings location row) shows these names as large tiles, the region's own first, with the existing search below for everything else.
     - One key press picks a village; the wall shows its name and the resulting prayer times for today for confirmation.
     - Profile gate: every place has an Arabic name, lies within the profile's stated radius, and no two entries are closer than 500 m.
     - **Source of the list:** the GeoNames country file for Saudi Arabia if the owner allows the download; otherwise a list the owner supplies. Either way the owner confirms the Al-Ahsa names before release. This joins the owner items list.

192. **Second route, for a helper with a phone: "paste anything".**
     - The phone page and the wall's manual field accept whatever a map app gives when the user copies a dropped pin: "25.36, 49.58" in Latin or Arabic digits, a `geo:` link, a map link containing coordinates, or a full plus code.
     - Short links that need the internet to resolve are refused with a plain message.
     - One set of test vectors shared by the page's parser and the wall's parser.
     - This works offline and without a secure context, because the phone's own map app reads the GPS, not our page.

193. **Nearest-place check on every coordinate, whatever its source.** The wall says «قرب: {الاسم}، {المسافة} كم» from the bundled data and asks for confirmation on the wall before saving. A typo or a wrong paste that lands in another country is caught by a name the operator can read.

194. **Not now:**
     - **A one-tap "use my location" through a small HTTPS helper page** that hands the position back to the wall's page in the link fragment. It would work, but it needs the phone to have internet and the owner to host a page. It stays an owner decision after the first release.
     - **Windows location on the PC:** rejected; mosque PCs have no sensor and it does not exist on Windows 7.
     - **A self-signed HTTPS page on the wall:** rejected; the browser warning would frighten exactly these users.

195. **Owners and order:**
     1. F7-A: `places` field, the gate, the nearest-place function in core, the coordinate-text parser with the shared vectors.
     2. U1: village tiles in onboarding, the confirmation line, the phone page's paste field and its parser; goldens.
     3. U2: the same tiles and confirmation in the settings location row.
     4. DOC: one page, "choose your village; if it is missing, paste the pin from your phone's map".
     - CR-2 continued re-reads the core part; R-3 and VIS continued take the screens.

196. **Release scope:** 191 and 193 are in the first release, because Al-Ahsa is mostly villages. 192 is in if it lands before FINAL without holding it; otherwise it is the first update.

197. **(1) Accepted: the cap is dropped for `places`.** The tiles scroll, ordered by GeoNames population with the profile's default place first; typing in the search box filters the tiles by the folded Arabic name, so an operator can also just type his village's first letters. Ruling 189's "fits without scrolling" now applies only to the shortcut list of other cities.

198. **(2) Yes: the 500 m rule warns, it never drops.** Two entries closer than 500 m fail the gate unless both carry an explicit "distinct" mark in the profile; الحليلة and الشقيق go back in with that mark, and the owner's confirmation of the 38 names (plus these two) covers whether each is a real separate village.

199. (a): the fit rule is dropped entirely; the gate keeps only the id, name, zone and ordering checks (region's own entries first), everything scrolls and the search filters, and the one thing that must be visible without scrolling at 1280×720 is the first row of village tiles with the profile's default place in it plus the search box, which U1's golden shows.

200. **(1) Accepted:** `ack {outcome:"wall_confirm"}` as an optional schema field, then `location.decided` with the five outcomes to the proposing device only; schema, README, `app.js` and the mock wall change in the same commit, and the phone says "confirm on the screen" instead of «تم تغيير الموقع» until `confirmed` arrives.

201. **(2) Accepted:** one shared confirm widget from U1 (the «قرب» line, place card and five times) with the default focus as a parameter: «نعم» when the operator chose the place at the wall, «لا» when a phone proposed it (ruling 166), with the Enter-never-applies test for the phone case.

202. **(3) Accepted with one change:** 60 s expiry, newer proposal replaces the pending one, `confirmFar` stays, `setCity` out of scope, the prompt blocks idle close and `mayExit` for its 60 s; the change is a 60 s quiet period per device after a decline or expiry (reply `suppressed`, as for time sync), so repeated taps on a phone cannot keep a question on the wall during prayer.

# Rulings 203–210 (VIS-2 polish, all before FINAL)

203. **(1) Now, U1:** times on confirm cards at least 28 px at 720p, names in the normal text colour, not dim grey.

204. **(2) As you propose, and it overrides `802cfac`:** a named place shows its name only (country stays hidden, ruling 176); coordinates appear only on the manual-entry card and in diagnostics; the zone line and the «١٨°» angle appear only in the advanced part of settings; the help card shows the place name. Owners: U1 for onboarding, confirm and help; U2 for settings.

205. **(3) Now, U1:** the coordinates field uses the app font and accepts both digit styles; everything the app itself displays uses Arabic-Indic digits.

206. **(4) Now, U2, and the serif text is a defect, not polish.** It breaks the standing rule that no system font is ever used.
     - U2 fixes the panel; "(Enter)" follows ruling 154's form; all steps are visible or there is a clear scroll cue.
     - U1 adds one test that walks every screen's widgets and fails if any resolves to a family other than the two bundled fonts. That test decides when this is done.

207. **(5) Now, U1:** one focus mark only (the selected row), the search field gets a plain border. «Najafgarh» stays as it is: the data has no Arabic name for it, and my Phase 1 ruling stands.

208. **(6) Now, U1:** key names never wrap (shorter label or wider column); the Latin cap in brackets stays only for keys printed that way on the keyboard (Enter, Esc, PgUp, PgDn), per ruling 154; the phone number uses Arabic-Indic digits.

209. **(7) Only the prayer times on the region card, U1.** The empty areas stay.

210. **After that:** goldens regenerated in the container with each change; VIS continued for the changed images only, with the font test's result; then FINAL.

## FINAL plan (director, 2026-12-14)

211. **The 60→90 minute ASan limit (f04963a) needs no ruling; accepted.** It is a CI limit, not a gate. If the UTC ASan leg ever passes 90 minutes, split it into two jobs rather than raising the limit again.

212. **Evidence SHA.** The SHA of run 49168301527 becomes the evidence SHA if that run is fully green, ASan included. Every row of ruling 213 comes from that one SHA.
     - After it, only two kinds of commit are allowed without redoing reviews and soaks: files under `docs/`, and the owner-confirmed village names in `ahsa.json`.
     - The names commit needs a full `ci` and acceptance run again (profile gate, goldens, suite), but not the soaks or the reviews.

213. **Checks of record at the evidence SHA:**

| Row | Source |
|---|---|
| Linux: full ctest, ASan/UBSan, three time zones, goldens in the container, `najaf` profile build | `ci` run |
| Windows i686: full ctest, W1–W6, no-libm, PBKDF2 ≤ 500 ms, footprint, size and import gates, warm limits, load trace from the staged tree only | `ci` run |
| Cold gate, one conclusive pass (ruling 72) | `ci` run, coldstart step |
| Shipped installer: install, 10 minutes under the launcher, kill and hang, phone pair and command, no-rule run without server or prompt | acceptance job |
| Acceptance build: USB package, feed delta, unhealthy version rolls back and is not staged again, three mid-apply kills, unarmed update not applied | acceptance job |
| Proof that the two builds differ only in `mithnah.exe`, and the release exe has no test switch or key | `ci` run |
| Installed pair under Wine win7 for 10 minutes; Wine installer lifecycle | wine jobs |
| Playwright against mock, testhost and the real app | e2e jobs |
| Soak A (two simulated years, memory flat) and soak B (5 real hours on Windows, this SHA's installer) | manual workflows |
| Reviews accepted: CR-1 to CR-1d, CR-2 to CR-2d, R-3 to R-3c, VIS and VIS-2 with the font test | reports in `docs/rebuild/phase7/` |

214. **The three proofs, mechanical:**
     - **Ruling 72:** read the coldstart output of the evidence run. A pass on the quiet branch, or on the noisy branch with a median of 100 ms or less, is conclusive. If it says "inconclusive", rerun that job, up to three times. If it is still inconclusive, the pairs go to the director.
     - **Ruling 87:** from the acceptance job's ten-minute stage, quote the launcher log lines showing the first heartbeat, healthy, splash hidden, and zero kills and zero restarts after 120 s.
     - **Ruling 140:** `ACCEPTANCE_REQUIRE_ALL=1` is set, and a search of every job log at that SHA finds no `WAIT`, `not_measured`, `cold_not_achieved`, no skipped acceptance stage and no skipped ctest test on either system. Each hit is listed with its reason; a skipped golden is a failure.

215. **Agents: two.**
     - **Runner (haiku/medium):** starts both soaks, then fills the table in ruling 213 with run ids, job names and the quoted lines of ruling 214. No verdicts.
     - **FINAL (critical-reviewer, opus/medium), after the runner:** checks the runner's table against the logs for the three proofs, walks the gap list of `critic-completeness.md` (each item: done, dropped by ruling number, or open), and reads `RESIDUAL-RISKS.md` and the owner handover page against the rulings. It does not re-review code that CR or R-3 already accepted.
     - Any FINAL finding goes back to the director before a fix is ordered.

216. **What stays open after FINAL, by design:** the owner's confirmation of the 20 village names (the release workflow keeps refusing until then), the production signing key and feed URL, the source-offer wording, and the religious review list. None of them blocks FINAL; all of them block publishing the release.

217. **Approved as proposed; the evidence SHA is X**, the commit that adds the soak request file.
     - Push the docs commit plus the request commit (both soaks, 5 hours). Every row of ruling 213, including the three proofs of ruling 214, comes from X's own runs; nothing is carried over from f04963a or from the cancelled run 49168301527.
     - Rerun soak B on X once X's `ci` is green, so it installs X's own installer (ruling 165 kept).
     - The runner records in the table that X differs from f04963a only by `docs/` and `tests/soak/request-*.txt`, with the `git diff --stat` output as proof.

218. **Ruling 212 amended:** commits that touch only `tests/soak/request-*.txt` (adding or deleting a request) are allowed after the evidence SHA like `docs/` commits, with no redo. Deleting the request file afterwards is one of these. Anything else under `tests/` still needs a new evidence SHA.

219. **Move the evidence SHA; do not split it.** Soak B has not run yet, so moving costs only machine time. Soak B is not rerun on X (d26c7a4). After the soak A fix, the new SHA Y carries every row of ruling 213, both soaks included.

220. **Soak A (pairing screen never opened at soak speed, run 49168510973): diagnose before fixing, owner P (builder, sonnet/high).** P owns `tests/soak` and `lib.pairing_ui`.
     - First question, answered with evidence: is this the script, or the app under an accelerated clock? First suspect (a guess, not a finding): the idle close of ruling 146 firing at once under soak speed.
     - **Script or test-clock effect on idle timers:** P fixes it under `tests/soak` (or makes input-idle timers follow real time under `--test-clock-speed`, acceptance-build-only code). R-3 continued reads the diff.
     - **The app misbehaves in a way a real wall could hit** (for example a real clock jump closing or blocking a screen): back to the director before any fix; owner U1 or 7-INT by file, with CR-2 continued.
     - Memory flat at 89.4 MB over the span is noted; the row is not green until the pairing and phone-clock steps pass.

221. **Flakes: one rerun of a failed job on the same SHA is allowed as evidence,** listed in the table with its cause. A second failure of the same job is real.
     - **Xvfb race in e2e-app** («could not connect to display :99»): P adds a wait for the display before the app starts, in the same commit as the soak fix.
     - **`test_remote_flood` on linux-najaf:** rerun accepted for now. If it fails again on Y, CR-1's reviewer is continued on it.

222. **Then:** the fix plus a fresh soak request is pushed as Y; `ci` and soak A run on Y; soak B is rerun once Y's `ci` is green; the runner fills the table from Y only; FINAL follows as in ruling 215.

223. **Fix both tests (usb-full at real clock, footprint contention window); do not file them as follow-ups.** A gate that turns red for about 40 minutes around every prayer would block releases at random, because `release.yml` needs a green `ci` on its SHA. The cause is still inferred, so it is shown first.

224. **P (builder, sonnet/high), in this order:**
     - **Prove the cause:** quote the app's log from the failed usb-full stage (ci run 49179349352, acceptance rerun) showing the quiet-time postponement and its reason. If the log does not show that, stop and bring it to the director: it may be a product fault.
     - **usb-full:** runs on a simulated time outside every prayer window, as feed-delta does, plus one case that starts inside a window and expects "postponed", never "applied".
     - **Other real-clock stages:** the ten-minute stage, screens, mid-apply and the unarmed check are checked for the same exposure, with the result listed for each.
     - **Footprint contention:** runs until one minute rollover has been seen, bounded at 150 s; "rollovers seen: 0" is a failure of the measurement, not a pass or a silent zero.
     - R-3 continued reads the diff.

225. **Product question P answers by reading, before the fix:** when an operator inserts a USB update during a prayer window and confirms it, does the wall tell him it will be applied after the prayer? If the message is missing, it goes to the director (a product change; it changes ruling 226).

226. **Evidence: Z for everything that builds and runs the product in CI; the soaks may stay on Y (219b21d).** Amends rulings 212 and 219.
     - Condition: `git diff Y..Z --stat` touches only `tests/acceptance/`, `tools/ci/`, `tests/soak/request-*.txt` and `docs/`. No product source, no CMake, no content.
     - Then soak A's green run on Y stands, and soak B runs on Y now.
     - Z needs a full green `ci`, acceptance, wine and e2e, with the three proofs of ruling 214 taken from Z.
     - The runner's table names both SHAs and includes the diff stat as proof.
     - If the diff touches anything else, Z carries everything, soaks included.

227. **The unintended acceptance rerun stays in the record as it happened:** the table lists Y's first-attempt pass, the rerun's failure and its proven cause; nobody chooses between them.

228. **Third acceptance attempt on Y approved (unlocks soak B; not acceptance evidence).** Only the acceptance job reruns on Y, after 02:50 UTC (after Fajr's window), ending before Dhuhr's. It goes in the record as the third attempt with its start time in Riyadh time beside the two earlier ones (first attempt about 03:40 Riyadh, pass; second 04:58–05:13 Riyadh, usb-full fail). If it passes, soak B starts on Y; that supports the time-of-day cause but does not replace the log proof of ruling 224. If it fails again outside the window, the explanation is wrong: stop, no soak B on Y, the stage log goes to the director, and soak B runs on Z.

## Rulings 229–233 (soak B on Y, relative data dir)

229. **Approved: the tests-only fix in `tests/soak/soak_b.py`, all three parts** (absolute `--out`, `press=` to `open_pairing`, fail early when the data path is not absolute or `<data>\time.json` is missing after 1 minute). P writes it, R-3 continued reads the diff.
     - Soak B reruns on Z plus this fix through a new request file. Its diff from Z is inside ruling 226's paths, so Z stays the evidence SHA for everything else.
     - Soak A stays on Y; it is green and no product source changed since. No rerun.
     - The soak B row counts only if the log shows the phone paired and `phone_commands` above zero for the whole five hours. The earlier memory and handle numbers measured an onboarding screen and are struck from the table, with the reason.
     - If the rerun fails again, the log goes to the director before any further fix.

230. **Launcher: not touched now.** Only tests pass `--launcher-data-dir`; the shipped product never does. It goes in `RESIDUAL-RISKS.md` and on the first-update list as "a relative data dir is rejected with exit code 2".

231. **First update:**
     - (a) wiring `contention_plan.tests.ps1` into `ci.yml`;
     - (b) the «بعد دقيقة تقريبًا» text, which becomes "after the prayer" inside a prayer window;
     - (c) logging Wait decisions.

     For (b), DOC adds one sentence to the USB page of the operator guide now: near prayer time the update waits until after the prayer, and the stick can stay or be removed. All three go on the owner handover page under "first update".

232. **Order:** soak B green, then the runner completes `FINAL-TABLE.md`, then FINAL (critical-reviewer, opus/medium) per ruling 215. FINAL rules explicitly on each flagged item:
     - e2e-testhost 52 skipped: acceptable only if each skipped spec is one the testhost cannot express and it passes against the mock or the real app. The table lists the count per reason.
     - Wine phone skip: acceptable if phone pairing and commands pass on real Windows in acceptance. The Wine row is then worded "launcher and app for 10 minutes, phone not exercised".
     - W3–W6: FINAL quotes the measured values. A gate that printed no value is "not shown".
     - Ruling 87: the healthy line plus zero kills and zero restarts past 120 s is sufficient. FINAL confirms this from the supervisor code.
     - Each RETURNED review file is paired with the later file that accepted it.

233. **`FINAL-TABLE.md` is committed under `docs/`** before FINAL starts.

## Rulings 234–243 (owner's village names; free release plan)

234. **Village names land as one commit N, pushed after soak B has downloaded its installer.** The owner's list (2026-12-14) is the authority:
     - التويثير، جليجلة، بني معن، الطريبيل، السباط، الشهارين، القرين، القارة، المنيزلة، محاسن، المركز، المراح، الجبيل، الفضول، البطالية، الحليلة، الشقيق, all confirmed;
     - بني عوض، الرقيقة، المحترقة omitted;
     - the old spellings stay searchable through `_alt`.

235. **N is the release SHA.** It needs:
     - full green `ci`, acceptance, wine and e2e on N;
     - no soaks and no code reviews again (ruling 212);
     - the goldens that show village tiles regenerated in the container, in the same commit.

     Rulings 87 and 140 are re-read from N's acceptance run. Ruling 72: Z's conclusive cold pass stands for N, because only content data changed; N's cold result is recorded. `FINAL-TABLE.md` names Z, N and the soak SHAs, with the diff stats.

236. **Review:** R-3 continued reads the diff (the script lines, the names file, the regenerated `ahsa.json`) and opens the regenerated tile goldens. VIS is not needed.

237. **The contention check failed twice the same way after its fix**, so a rerun does not settle it. P finds why the planned window saw no rollover and fixes the measurement in N's push (`tools/ci`). If the cause is in the app's timer under contention, the director decides before any change (Phase 0: rollover at most 2 s late).

238. **Feed on GitHub Releases: approved.**
     - The assets must be publicly downloadable; if the source must stay private, a separate public releases-only repository holds them.
     - The feed URL is the configure-time value of ruling 129, supplied to `release.yml` as a repository variable; `ci` builds keep it empty.
     - Resume support and redirects are proven by the rehearsal (ruling 242).
     - Online update on Windows 7 stays "unproven"; USB is the path there.

239. **Signing key: generated locally, never in GitHub.**
     - Two keys, A and B, are generated with the project's tool on the owner's machine, and both public keys are built in.
     - A's private key stays on the owner's machine, with one offline copy. B's private key goes to offline storage only, as the spare.
     - Release flow: CI makes a draft with unsigned packages, the owner signs locally with one command and attaches the signature, then publishes.
     - The owner's explicit yes is needed. No repository secret is created.

240. **No code-signing certificate now.** DOC tells installers to copy the installer to a stick, and explains the warning a browser download shows and how to pass it. SignPath stays an unchecked later option. Antivirus reaction to an unsigned installer goes on the risk page.

241. **Owners:**
     - P: the feed URL and public keys as `release.yml` variables, and the rehearsal job.
     - DOC: a one-page key procedure and the installer note.
     - Main session, with the owner's yes: key generation and repository visibility.
     - R-3 continued reads P's and DOC's diffs.

242. **Rehearsal, the gate before any mosque is told:** on the Windows runner, the published release build of 1.0.0 is installed. Then 1.0.1 (the first update, carrying ruling 231's list) is published the same way, and the wall updates itself from the real feed, checks the signature and reports healthy. Until then, 1.0.0 is for USB install only.

243. **Order:** N and the contention fix; soak B; runner; FINAL on N. Part B comes after FINAL's verdict and before publishing; it changes no source, so the release SHA stays N.

244. **N = a960827 needs no golden commit.** The onboarding golden shows only the first 10 tiles, and none of them changed. The names evidence is the generated list, not a unit test. `tools/content/build-region-places.py` reproduces `content/profiles/ahsa.json` byte for byte: 37 own places, 0 proposed, 4 distinct. The release gate `tools/ci/check_region_profile.py proposed ahsa` passes (release.yml:62). The old spellings stay searchable as alternative spellings.

245. **Soak B attempt 2 (run 49243716228) failed on the test phone, not the product.** The scripted phone answers pings only while it reads, so the server's 30 s ping rule dropped it at minute 2 (WinError 10053). Fix, tests only:
     - the soak phone drains between cycles;
     - a dropped connection is resumed with the device token at most 3 times, each one logged; a 4th fails;
     - offline unit tests, which also reproduce the failure;
     - an idle-phone test against the real remote-testhost.

246. **S = a tests-only commit on top of N is the release SHA.** A new 5 h soak B runs on S. Soak A from Y and the cold pass from Z carry over. Rulings 87/140 are re-read from S's acceptance run. The table gives the N..S diff stat.

247. **Soak B attempt 2 is supplementary evidence only**, worded "real wall under launcher 5 h with a paired phone but no phone traffic after minute 2": 0 kills, 0 restarts, ws +1.49 MB, handles flat. The soak B row stays open until S.

248. **Order:** fix, R-3, push S, ci green, soak B, the runner's single pass, FINAL. If soak B fails a third time for any reason, the log comes to the director before another fix.

249. **S may touch ci.yml only with the single idle-phone step** (e2e-testhost, `timeout-minutes: 5`). The step must run and pass, never skip. The runner quotes the hunk. The first push hung 44 min because `phone.recv` let pings faster than its wait (testhost `--fast`) hold it open. Fixed in 479fb40: recv keeps its own deadline across pings, with a regression test.

250. **test_remote_flood:** each single, non-recurring failure in this phase is listed in one place. FINAL rules whether "test cliff under load" is accepted or the test goes on the first-update list for hardening.

251. **FINAL accepted; the rebuild is done at S = 479fb40.**
     - Results:
       - S ci run 49350366376: green.
       - Soak B run 49366003357: 299 cycles, 4784/4784 phone commands, 0 resumes, 0 kills/restarts, ws +0.47 MB.
       - All three proofs hold; ruling 72 also passes at S on its own (-477 ms).
       - The gap list is closed apart from ruling 216's items.
       - The 12 findings are document corrections and do not move S.
     - test_remote_flood: the three post-0769883 failures are all on Linux, with one signature (the non-readers did not get in, `pings: 0`). "Test cliff under load" is accepted as consistent, not proven. Hardening the test goes on the first-update list.
     - City search measured 1078 ms (ruling 126 asked that more than 250 ms move off the UI thread). It is accepted for 1.0.0: once per run, on an operator action, inside the 2 s rollover allowance. "Load the city list off the UI thread" goes on the first-update list.
     - "Not shown" stays "not shown". Under Wine the launcher and app ran 10 minutes, with the phone, the splash and the healthy signal not observed. No document claims more about Windows 7 than that, plus the build rules and the import audit.
     - OWNER-HANDOVER lists what blocks publishing, in order:
       1. the five missing villages (not blocking);
       2. keys A and B (blocking);
       3. feed location and repository visibility (blocking for online update only);
       4. source-offer wording (blocking);
       5. the religious review (the owner decides);
       6. the ruling 242 rehearsal (1.0.0 is USB-only until then).
     - The first-update list for 1.0.1 has six items:
       1. relative data dir rejection;
       2. contention test in CI;
       3. USB wording near prayer time;
       4. logging of wait decisions;
       5. flood test hardening;
       6. city list off the UI thread.
     - Review record:
       - The R-3 continued reads of rulings 224, 229, 236, 245 and 248 were given in session and have no file in phase7/.
       - The font test of rulings 206/210/213 is test_font_walk, which passed at S on every system.
       - The UI polish df09821..15e967d was accepted visually per ruling 210.
     - Part B (rulings 238-243) follows the owner's yes and changes no source.

## Part B (2026-12-15)

252. **Keys and visibility: done.**
     - The owner said yes. Keys A and B were generated with `tools/update/keygen.py` on the owner's machine, outside any git tree. The public keys are the repository variables `MITHNAH_UPDATE_PUBKEY_A`/`_B`, read by `release.yml`, and no secret was created.
     - The repository is public, by the owner's choice.
     - Before the switch, a scan of the full history found no tokens or private keys beyond the two intentional test keys, which the release gate rejects.
     - Follow-up: the owner confirms that `key-b.key` is gone from the disk and that both sticks were read back once. The DOC key page carries this as a checklist.

253. **Feed URL:** the variable `MITHNAH_UPDATE_FEED_URL` = `https://github.com/alihus294/mithnah/releases/latest/download/latest.json`. The signature is the same URL plus `.sig`.
     - Package URLs inside the feed point at the versioned tag, never at `latest`.
     - All files are attached to the draft before it is published.
     - A feed whose signature does not match is "try again at the next check" and counts towards no back-off. P confirms this from the code.
     - The URL is built into every wall: never rename or delete the repository or the account without first shipping an update that carries the new URL.
     - Redirects and range requests are proven by the rehearsal.

254. **1.0.0 is R = S + docs + `release.yml` + the one version line.** R needs full green `ci`, acceptance, wine and e2e. Soaks and reviews carry over from S, with the S..R diff stat in `FINAL-TABLE.md`.

255. **Minimal 1.0.1 first.**
     - 1.0.1 = the version bump, the contention test in `ci.yml`, and the flood test hardening.
     - 1.0.2 = the four product items: relative data dir, USB wording near prayer time, logging of wait decisions, city list off the UI thread.
     - Publishing 1.0.2 repeats the rehearsal, with one wall going 1.0.1 → 1.0.2 by delta and one going 1.0.0 → 1.0.2 by the full package.
     - This amends ruling 242.

256. **Rehearsal job (P):** it runs on release published, on the Windows runner. It installs the previous published installer from its real URL. The wall then finds, downloads, verifies, arms, applies and reports healthy on the new version, with no test switch. The job quotes the log lines for each step, and the resume after one deliberate interruption. P first states when the real quiet window is and whether the job fits the runner's limit. If it does not fit, the options come to the director. No test switch is ever added to the shipped exe.

257. **Order:**
     1. P (`release.yml`, version, rehearsal job) and DOC (key page, operator-guide stick advice, handover lines), read by R-3 continued.
     2. `ci` green on R; the owner signs; publish 1.0.0, USB-only.
     3. The two 1.0.1 items; R-3; `ci`; sign; publish 1.0.1.
     4. The rehearsal; its result goes to the director.
     5. 1.0.2: F7-B continued (critical-builder) for the launcher item, reviewed by CR-1 continued; 7-INT continued (critical-builder) for the other three, reviewed by CR-2 continued. Then `ci`, acceptance, soak B once, sign, publish, and the rehearsal again.

258. **Until the first rehearsal passes,** the guide and the handover page keep "online update is not yet proven; update by USB". DOC removes it only on the director's ruling after step 4.

259. **Rehearsal: option D, with the runner set to the wall's real zone.** No clock is touched and no time file is seeded.
     - `tzutil` sets Riyadh's zone, so OS and config agree.
     - The workflow is scheduled for about 00:30 Riyadh (21:30 UTC), plus manual dispatch. The wall idles until its 02:00–03:30 window, inside the 6 h limit.
     - At start, the job ends neutral if no newer published release exists than the last one rehearsed.
     - A and B are rejected. C is rejected for this job only.
260. **Seeding allowed:** only what an operator would have done: config.json with onboarding completed and the profile's defaults, plus firewall=ok.
261. **The job shows, from logs of the shipped exe and launcher:**
     - the real installer download and install;
     - the feed and its signature accepted;
     - the package staged;
     - "armed … (window): exit 75" inside the window;
     - the apply, the trial, healthy and the new version;
     - config unchanged.
     The silent wait is fixed by 1.0.2.
262. **Resume:** proven from a pre-placed true prefix .part (labelled as such), plus one range request to the asset URL with status and headers recorded. A mid-download cut on the real feed is "not shown".
263. **The operator's "install now"** is not part of the rehearsal: "not shown on the real feed".
264. **Sequence as in ruling 257.**
     - The feed variable is set on the owner's yes.
     - The first rehearsal is 1.0.1 against 1.0.0, the night after 1.0.1 is published.
     - P builds the workflow, and R-3 continued reads it with dd9fb60 and 65ffe08.
     - No "armed" by 03:30 is a failure to investigate, not a rerun.

265. **Default branch:** the rehearsal workflow runs only from the default branch, which is `main` (the old Electron code). The recommendation to the owner is to make `rebuild` the default. That changes no history, keeps `main` and the `legacy-electron` tag, and is undone in one setting. A merge into `main` is not recommended. This is the owner's decision.
266. **Stick split:** A and B never travel together.
     - Key A: on the owner's machine plus stick 1.
     - Key B: on stick 2 only, kept in a different place.
     - Encryption is optional.
     - Both keys lost or both exposed means a manual reinstall on every wall with new keys.
     - The ruling 252 checklist is updated.
267. **0daccbb:** the spoof-proof marker (only this repository's own rehearsal.yml runs on the default branch, by schedule or dispatch), the marker uploaded only after a real rehearsal, and the seed equal to the schema defaults, each with a test, are required before push.
268. **0daccbb notes accepted:**
     - latest start 02:15, with "too late tonight" ending neutral with a summary;
     - a missing marker for an older release is "needs attention", not a silent rerun;
     - API errors other than 404 fail the job;
     - the runner image is pinned;
     - a lone B is labelled B;
     - a resume probe in the wall's own form, with a shrink shown as FAIL.
269. **dd9fb60 and 65ffe08 notes accepted.** No machine-specific path appears in any document pushed to the public repository; the unpushed range is checked before the push.
270. **Order:** P and DOC fix; R-3 re-reads; the owner decides the default branch and the feed variable. Nothing is pushed until R-3 accepts and the path check is clean.

271. **Marker only when the wall step started.** A cancelled or timed-out wall step still writes -failed. A failure before the wall is not a rehearsal: that night is red, and the next night tries again. Its logs go under `prewall-<tag>-<run_id>`. This amends ruling 264 ("never retried" applies once the wall has started).
272. **No marker, ready ≤ 85 days: rehearse.** Ready more than 85 days ago: "needs attention", with no rerun. `previous_night_slot` goes. This amends ruling 268.
273. **"Needs attention" stays green.** It is mostly an OK marker that expired after 90 days.
274. **"Too late tonight"** for a release with no marker, ready more than 72 h, ends red ("not rehearsed for N nights"). One late night stays neutral.
275. **Probe** `Range: bytes=n-` (the wall's form): 206 and `Content-Range: bytes n-(size-1)/size`, reading 16 bytes only.
276. **Marker lookup:** artifacts by name with --paginate, plus one runs/<id> call per candidate. Python decides: not expired, same repository by id, schedule or dispatch, default branch, rehearsal workflow path. Names are compared case-insensitively, and any API error fails the job.
277. **A shrinking .part is a failing check.** The "no switch passed" heading appears only when the command lines were read. A seed key-set test.
278. **Tests:** a night × state table with one test per row; the two-night sequences; the marker-filter cases, including a second page; the probe form and the bounded read; the workflow conditions.
279. **Recommended to the owner:** "Require approval for all outside collaborators" (Settings → Actions → General). It does not block the push.
280. **Fix round 2 by a critical-builder** (opus/medium), on evidence: the first round missed an explicit note, and B2 was a defect inside the first fix. The re-read is by the same reviewer, from e13de18.
281. **Order:** fix and tests; rulings; re-read; path check; one push. A third RETURNED with a blocker stops the work and goes to the director. The owner's three items do not block the push; the first real rehearsal needs the default branch and the feed variable.

282. **Marker + force + cannot start = neutral,** with the summary "force was asked, nothing ran tonight".
283. **Row 12 is red by ruling 274** (no marker, ready more than 72 h, could not start). Force only lifts ruling 272's "not rerun".
284. **The colour no longer depends on the hour.** No marker + ready more than 72 h + could not start in the window = red, for a schedule or a dispatch, at any hour. The event name changes only the wording.
285. **Each rejected marker candidate is logged** by the names of the fields that failed, plus one `::warning`.
286. **An `expired` that is not a bool fails the job.**
287. **The prewall name carries `run_attempt`.** A `total_count` that differs from the number of artifacts read fails the job. It was verified live that every page repeats the same total.
288. **These follow-ups land now, not in 1.0.1,** by the same critical-builder. The re-read is from be723fe; this is not a third fix round.
289. **R = be723fe.** The follow-up is pushed only after every run of ruling 254 on be723fe has finished. 1.0.0 is signed and tagged at be723fe.

290. **e2e-testhost failure on R (job 152315466264):** rerun once, plus a critical-reviewer reading of the cause. A green rerun alone does not make R count.
291-293. **(b) must show the server's answers, that the socket was not authenticated at the revoke, and why.** R counts on a green rerun plus a proven test race. A second failure or an unexplained disconnect returns to the director.
294. *(superseded by 302)*
295. *(superseded by 301)*
296. **R on hold:** the cause was unproven. (b) refuted the test race (the harness already waits for the authenticated state).
297. **Diagnostic:** frame and close capture, at least 200 runs under --fast.
298. **List of what each server close code does when its close frame is lost.**
299. **R counts when:**
     - the diagnostic shows B (session.closing{revoked} and 4403 sent, the page saw 1006 or an unclean close, no unrequested close);
     - the ruling 298 list shows no bypass and no self-sustaining loop;
     - acceptance and wine are green.
300. **A, a loop or bypass, or no reproduction returns to the director.**
301. **If B: the product fix is a 1.0.2 item:**
     - (i) the page honours closingReason after a 1006;
     - (ii) the server completes the close handshake before closing TCP.
     Both are critical-builder work with a critical-reviewer.
302. **The 1.0.1 test change:** the frame and close capture stays in the spec, and the spec waits for the debounced browse before the revoke. The strict wording assertion returns only after ruling 301.
303. **The 4409 multi-tab loop does not block R.** It needs 3 or more tabs plus repeated frame loss. Ruling 299's second condition is amended to "no bypass, no self-sustaining loop", which is met.
304. **The hold stays on the diagnostic alone.**
305. **Ruling 301(i) is widened:** any already-received closingReason or authReplyErr is authoritative on 1006. Tests per reason, plus the 3-tab case.
306. **Known issues on the risk page:**
     - "a revoked phone may occasionally be told 'expired'";
     - "several tabs of one phone may reconnect repeatedly for a short time; close the extra tabs".
     Both are fixed in 1.0.2.
307-310. **The diagnostic runs on rebuild as new test files only,** through a request-file workflow (diag-revoke.yml), reviewed and pushed after R's runs. Its capture moves into the regular spec in 1.0.1, and the diag files are deleted then.

311. **Outcome (recorded by the coordinator under rulings 299/304).**
     - The e2e-testhost rerun on be723fe passed (attempt 2, job 152353056374).
     - acceptance and wine-ten-minutes passed.
     - The diagnostic (run 49490450578 at c9d6fca) gave 499/500 passes and 1 failure (index 13).
     - The critical-reviewer's verdict is **B PROVEN**:
       - the server sent session.closing{revoked} and the close frame 88 02 11 33 (4403) on an authenticated, open socket (the server's own view: connected, 1 connection);
       - 56 µs later the server's TCP reset ([R.]) instead of a FIN, because Qt 5.15.2 QWebSocket::close() closes the socket at once (qwebsocket_p.cpp:368) while the client's debounced library.browse frame (97 bytes, which arrived 1.35 ms earlier) was still unread, so Linux sent RST;
       - the page reported 1006 / wasClean false, resumed, and got auth_failed ("expired").
     - The other 498 captured closes ended in FIN (the capture stopped before the close of the last passing run, so 499 runs have a captured close). No unrequested close.
     - **R = be723fe counts.** The fix is ruling 301(ii) (the server completes the close handshake) plus 305, in 1.0.2.

312. **The hold of ruling 296 is lifted.** R = be723fe is the 1.0.0 release SHA.
313. **Docs on top of rebuild:**
     - FINAL-TABLE gets both e2e attempts, the diagnostic and the ruling 250 entry;
     - RESIDUAL-RISKS gets the two known issues of ruling 306, marked fixed in 1.0.2.
     The tag stays on be723fe, and the 1.0.0 release notes carry the two known issues in one line each.
314. **1.0.2 item five in scope:**
     - (ii) the server sends the close frame, keeps reading and discarding until the client's close or a short linger, then disconnects, for every close code;
     - (i) the page treats a received closingReason or authReplyErr as authoritative on 1006;
     - the regression test makes the race deterministic (a client frame in flight at the close).
     Ruling 302 stands for 1.0.1.
315. **1.0.0 waits on the owner only:**
     - sign;
     - set MITHNAH_UPDATE_FEED_URL;
     - tag be723fe;
     - before the first rehearsal, make rebuild the default branch and set the outside-collaborator approval.

---
Rulings 316 onward: [PHASE8-RULINGS.md](PHASE8-RULINGS.md).
