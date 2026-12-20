<!-- Recovered 2026-12-21 from the design meeting's workflow journal (wf_c5bcb967); the original lived only in a scratch folder. Text unchanged except machine paths. Approved by ruling 378-381. -->

# M-G5 verdict: base on Draft A, then graft five parts of Draft B

## Decision
**Draft A is the base.** It keeps the four existing warning bits, the wire enum, the schema and the protocol numbers. Its phases are smaller and touch separate files, and every claim of its I checked matches the code.

Draft B is right about several gaps. But it adds 6 bits, 7 or more persisted keys, a 2^10 mapping test, 30 wall PNGs, a set-time editor, automatic correction retirement, a boot id and a protocol change all at once. That is too much new surface in the area where a mistake means wrong prayer times. It also relies on unverified Windows 7 behaviour: GetTickCount64 across sleep, and a boot id that may not exist on Windows 7.

## Claims checked against the code (both drafts accurate unless noted)
- **The B3/N2 hole is CONFIRMED by reading the code; neither draft has run it.** Both drafts found it independently.
  - `confirmProposal` saves through `setCorrectionMs` (core/time/time_source.cpp:143). That calls `commitConfirmed(ms, nullopt)`, which writes the file with the OLD stamp (core/time/file_time_store.cpp:190-213).
  - The new stamp (time_source.cpp:150) only marks the store dirty (file_time_store.cpp:182-188). It reaches disk at the hourly flush (app/integration/time_hub.h:28).
  - So if the power is cut within that hour, the next boot shows D0 + uptime + C, which raises no warning bit.
  - The existing test `deadCmosRebootAfterCorrectionIsDetected` (tests/unit/time/test_time_source.cpp:345) passes only because MemoryTimeStore writes the stamp at once and the run lasts 66 minutes.
- **The false "confirmed" toast (D4) is wider than the audit said.**
  - settings_overlay.cpp:521 posts `TimeConfirmedToast` on every success.
  - `OsOffsetDisagrees` and `BeforeBuild` are recomputed on every read (time_source.cpp:71-73), so the toast is also false under BeforeBuild.
  - `acknowledgeClock` writes the stamp to "now", even backwards (time_source.cpp:161-167).
- **D26 comes from the bit coupling.** time_source.cpp:76 ORs BeforeLastSeen into every CorrectionUnconfirmed. wall_state.cpp:9 then maps all three date bits to ClockDate, which shows «تاريخ الجهاز قديم» (wall_strings.cpp:46).
- **Phone page facts hold.** remote/web/app.js:450 already computes `skewMs` and never shows it. :472 says «متأخرة» for every ClockDate state. :521 only switches tab.
- **Other code facts hold.**
  - GetTickCount64 is at launcher/client/heartbeat_client.h:41.
  - update_controller.cpp:376-377 returns early on a null `quietNow`.
  - `goldenSizes` is at tests/visual/wall/wall_scenes.cpp:28.
  - `restored` and `restore-incomplete` use BeforeBuild (wall_scenes.cpp:71,78). Their only goldens are 1280x720.
  - The month-name tables are at strings_ar.cpp:256 and wall_strings.cpp:62.
  - `TimeProposalInfo::offsetMs` is at backends.h:59.
- **Minor errors.**
  - B cites `tests/e2e/unit/core.test.mjs`. tests/e2e/unit has no such file; the specs are in tests/e2e/specs/*.spec.mjs.
  - A cites HEAD a810f8d. The branch tip is 40bfb23, but app/ and core/ are unchanged, so this does not matter.
  - The task brief puts the wall warning texts in wall_format.cpp. They are in app/wall/wall_strings.cpp:43-48; B is right.

## Merged plan

### Phase 0 (1.0.2, size S): smallest safe fix for the false "confirmed", on its own
Use Draft A's Phase 0, with Draft B's message that names the cause.
- **Code.** At settings_overlay.cpp:521, after `model_.acknowledgeClock()` (which already refreshes the clock at settings_model.cpp:334):
  - if `!s.ok()`: report the error as today;
  - else if `model_.clockSuspect()` (settings_model.h:199): post a "still warned" text that names the cause;
  - else: post `TimeConfirmedToast`.
- **Strings:** use B's `TimeStillOld` / `TimeStillZone` / `TimeStillWarn`, or A's single string if the director wants the fewest strings.
- **Tests:** A red-then-green test next to tests/unit/settings_ui/test_settings_ui.cpp:1462, with two cases (zone mismatch; date before the build). `timeTabYesAcknowledgesTheClockAndClearsTheWarning` must stay green.
- **No golden changes.**
- **Known residue left in 1.0.2:** under BeforeBuild, «نعم» still moves the stamp back to the BIOS date (A's N3). This is harmless while BeforeBuild keeps firing.

### Phase 1 (core, Opus): Draft A Phase 1, plus grafts
Items from Draft A:
- N3: `acknowledgeClock` refuses before the build.
- `confirmProposal` saves through `confirmTime` in one write.
- `perRun` (A's R-c).
- ack-only proposals under doubt (A's R-b, which is the same as B's R7).
- `useWindowsTime()`.

Grafts from Draft B:
- **R4:** last-seen moves only when the reading has no warning bit at all, zone mismatch included. At time_source.cpp:79, widen `suspect` to any warning bit. This stops an ahead OS clock under a zone mismatch from pushing the stamp forward and later raising a false BeforeLastSeen.
- **R11:** the decline quiet window is 1 minute when the clock is not trusted and 10 minutes otherwise (D15). This changes the README 4.3 [P] number, so it needs a ruling.
- **Optional, director decides:** extend `perRun` to |C| ≥ 24 h, as in B's R10 condition. That closes the case where the board's default date is after the build (A's own unverified assumption). The cost is a phone tap after every reboot on such PCs.

Traps neither draft states, which the builder must handle:
- **MemoryTimeStore will silently stop saving corrections.** The default `TimeStore::confirmTime` (time_source.h:39-42) IGNORES `correctionMs`, and MemoryTimeStore does not override it. Switching `confirmProposal` to `confirmTime` without that override drops every correction in tests. MemoryTimeStore must override `confirmTime`, and the perRun hook if added. There should be a test that the correction survives.
- **`deadCmosRebootAfterCorrectionIsDetected` (test_time_source.cpp:345) changes meaning under perRun.** It asserts `!BeforeBuild`; after perRun the result is BeforeBuild with correction 0. Neither draft lists this; the test must be rewritten on purpose, not deleted.
- **Keep the bit coupling at time_source.cpp:76.** settings_model.cpp:450 tests only BeforeBuild|BeforeLastSeen. B's decoupling would hide lost-correction warnings in settings between B's phases 2A and 3. A's neutral Doubt wording fixes the D26 text without decoupling.

### Phase 2 (wall, Opus): Draft A Phase 2
- States: Unset blanks the prayer times (A's R-a); the countdown reads «الوقت غير مؤكد» (A's R-d); Doubt has its own neutral text.
- Graft from B: in the Doubt and Zone states, drop the "next" highlight (wall_model.cpp:122). "Next" is a claim derived from the clock. This makes the state clear from across the room without adding red.
- Leave B's colour change (red to `accentBright`) and the dimmed digits as a director option (D-1-like). They change today's approved danger styling.
- Goldens:
  - New scenes `clock-unset`, `clock-doubt` and `zone-only`, each at 1280x720, 1366x768 and 1920x1080 (ruling 359).
  - Switch `restored` and `restore-incomplete` to BeforeLastSeen and re-approve them.
  - Re-approve `crowded`.
  - `test_wall_model` covers all 16 bit combinations, and `test_wall_overflow` checks text length.

### Phase 3 (settings, after 0 and 1): Draft A Phase 3
- States: no «نعم» under Unset or Zone; the `timedate.cpl` launcher button; the admin/UAC step; `time.windows`; Gulf month names (D16).
- The proposal panel gets a difference line and a seconds-left line (D15).
- Graft from B: show «آخر تأكيد للوقت» only if `lastConfirmedUtcMs` is added as one additive key at schema 1. Otherwise skip it.
- Golden sizes: as A lists them, plus the time-confirm panel at three sizes. No golden covers that panel today.

### Phase 4 (phone page, parallel): Draft A Phase 4
- A skew banner at ±2 minutes when `clockWarning == 'none'`, reusing `skewMs` (app.js:450).
- One tap on the warning sends `time.sync`.
- Neutral wording for `clock_behind`.
- No wire or schema change. Reject B's new enum values and the `clock_behind` removal.
- Defer B's 180 s proposal lifetime, unless R11 plus the countdown prove insufficient.

### Phase 5 (deferred, both drafts agree)
- In-run step detection with an uptime or monotonic source, and B's automatic retirement (R3).
- Prerequisite: verify on Windows 7 that GetTickCount64 behaves correctly across sleep and resume.

### Phase 6 (director option): B's R8, set the time at the wall
- Q4 explicitly asks for a route without admin rights. Draft A leaves a mosque with **no paired phone and no admin password** stuck at a UAC prompt.
- The app-side offset already exists (time_source.h:8-11), so R8 is a new UI only, with:
  - a review card whose focus starts on «رجوع»;
  - a refusal before the build;
  - the double-correction exit `useWindowsTime`.
- Risks: typed errors, and the taskbar no longer matching the wall. Make this a separate director decision.

## Rejected from Draft B
- New bits `AfterReboot`, `FarBeforeLastSeen`, `LongGap`, `ZoneAcknowledged` and `CorrectionStale`, plus `rtcResets`, `bootId` and the witness file. They add complexity for marginal detection, and the boot id is unverified.
- Zone acknowledgement (R-G5-6): it adds a trusted state that the bundled-rules model did not have.
- R9 (block updates while the time is Unknown): reasonable, but it is not needed for M-G5. Raise it separately.

## Risks, gaps and open questions for the director
1. **R-a blanks the wall after every dead-CMOS power cut** until someone taps a phone or fixes Windows. In Al-Ahsa that may be daily. It is safe but visible. Needs the owner's acceptance, plus the battery-replacement hint.
2. **`control.exe timedate.cpl`** (`QProcess`) is the first process launch from app/settings. Unverified:
   - that it opens above the frameless full-screen wall (app/shell/main_window.cpp);
   - that it behaves the same on Windows 7 through 11;
   - that the UAC prompt is reachable from the kiosk.

   Needs a hardware test before Phase 3 merges.
3. **An ahead clock at power-on with no phone cannot be detected.** Both drafts are honest about this. It needs a RESIDUAL-RISKS entry.
4. **Rulings to change, each needing the director's approval:**
   - ruling 104 extended (Unset blanks the times);
   - ruling 12 / README 4.3 point 3 (ack-only proposal inside 2 minutes under doubt);
   - ruling 97's no-silent-shift extended by perRun;
   - README 4.3 quiet window (R11);
   - ruling 85's step text (the Windows-search route is removed).
5. **Unverified:** whether `proposedWall` on the panel keeps running or is static (time_confirm.cpp:90,112 format it once).
6. **Ordering:** Phase 0, then Phases 1, 2 and 4 in parallel, then Phase 3; Phases 5 and 6 are optional. Phases 0 and 3 share settings_overlay.cpp and strings_ar.*, so they must not run in parallel.
