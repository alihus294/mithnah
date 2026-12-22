<!-- Recovered 2026-12-21 from the design meeting's workflow journal (wf_c5bcb967); the original lived only in a scratch folder. Text unchanged except machine paths. Approved by ruling 378-381. -->

# M-G5 final plan: the untrusted clock

This is a design document only. I edited, built and committed nothing.

I re-checked the code at the branch tip 40bfb23. `git diff v1.0.0 HEAD -- app core` is empty, so every path:line below is the same as in 1.0.0.

I ran this as a single design worker and dispatched no agents. The tiers below are proposals for the director.

---

## 0. Code facts this plan relies on (re-checked)

**F1. The app-side offset already exists.**
- A confirmed phone proposal becomes `correctionMs`, which is added to the UTC derived from the OS (core/time/time_source.h:8-11, time_source.cpp:66-67).
- Windows itself is never changed, so no elevation is needed.

**F2. The warning bits** (time_source.cpp:71-76):
- OsOffsetDisagrees and BeforeBuild are recomputed on every read.
- BeforeLastSeen has a 10-minute tolerance (time_source.h:113).
- `correctionInDoubt()` raises CorrectionUnconfirmed **and** BeforeLastSeen together (:76; documented at time_source.h:75-77).
- The stamp is advanced only while neither BeforeBuild nor BeforeLastSeen is set (:79-82). A zone mismatch does **not** stop the stamp advancing.

**F3. The persistence hole N2 (B3) is confirmed by reading; it has not been run.**
- `confirmProposal` saves through `store_.setCorrectionMs` (time_source.cpp:143). That leads to `FileTimeStore::commitConfirmed(ms, nullopt)` (file_time_store.cpp:190-213, :213), which writes the **old** stamp.
- `setLastSeen(now)` at time_source.cpp:150 only sets `dirty_`, unless the stamp moves backwards (file_time_store.cpp:182-188).
- The flush happens hourly and on quit (app/integration/time_hub.h:5, :28).

**F3a. Correction to both drafts: one durable write is not enough on its own.**
- Even when the stamp is written at confirm time T, the next boot after a CMOS reset gives `D0 + u2 + C = T + (u2 − u1)`:
  - u1 is the uptime when the operator confirmed;
  - u2 is the uptime of the new read.
- BeforeLastSeen fires only if `u1 − u2 > 10 min`, or if a later hourly flush moved the stamp further on.
- So a run that ends within about an hour of the confirmation, where the confirmation came early in the boot, still shows a wrong time as normal.
- Only a correction bound to the run (`perRun`, item 1.2) closes N2. The single write is still needed so that the correction and the stamp can never disagree on disk.

**F4. The existing test is the one that hides N2.**
- `deadCmosRebootAfterCorrectionIsDetected` (tests/unit/time/test_time_source.cpp:345) passes because MemoryTimeStore writes every stamp immediately and the run lasts 66 minutes.
- It asserts `!BeforeBuild` (:367).

**F5. Trap: MemoryTimeStore will silently drop corrections.**
- The default `TimeStore::confirmTime` ignores `correctionMs` (time_source.h:39-42), and MemoryTimeStore (time_source.h:46-67) does not override it.
- `FileTimeStore::confirmTime` (file_time_store.cpp:215-227) does save the correction.

**F6. The false "confirmed" (D4).**
- settings_overlay.cpp:521 runs `report(model_.acknowledgeClock(), str(Str::TimeConfirmedToast))` on every success.
- `SettingsModel::acknowledgeClock` already calls `refreshClock()` (settings_model.cpp:334), and `clockSuspect()` is `warnings != 0` (settings_model.h:199).
- So the toast is false under OsOffsetDisagrees **and** under BeforeBuild.
- `acknowledgeClock` (time_source.cpp:161-167) writes the stamp to "now". When nothing is in doubt it goes through `setLastSeen`, and a backwards move is written to disk at once. This is how "yes" under BeforeBuild moves the stamp back to the BIOS date (N3).

**F7. D26 starts at the bit coupling.**
- The coupling at time_source.cpp:76 feeds `wall::timeWarningFor` (app/wall/wall_state.cpp:9), which maps all three date bits to ClockDate.
- ClockDate shows `clockDateWarning()` «تاريخ الجهاز قديم…» (app/wall/wall_strings.cpp:46-48).
- The settings tab tests only `BeforeBuild|BeforeLastSeen` (settings_model.cpp:449). It relies on the coupling to cover a lost correction, so **the coupling stays**.

**F8. The warning texts are in wall_strings.cpp:43-48, not in wall_format.cpp.**
- Zone: «… اضبط المنطقة الزمنية في ويندوز» with no path (:44).

**F9. Settings route (D5).**
- `TimeFixSteps` (strings_ar.cpp:213) and `TimeFixStep1` (:221) tell the operator to press the Windows key and type «التاريخ والوقت».
- Month names are Levantine at strings_ar.cpp:256 and Gulf at wall_strings.cpp:62 (D16).

**F10. The wall proposal panel (D15).**
- app/settings/time_confirm.cpp:90 and :112 format `info_.proposedWall` and `currentWall` with numeric `yyyy/mm/dd hh:mm` (feature.cpp:31-34).
- `info_` is copied only when the backend signals `changed` (time_confirm.cpp:28). So the proposed time looks **static** while the panel is open. README 4.3 says it runs; this is a doc/code mismatch to settle in Phase 3.
- There is no countdown and no difference line.
- Lifetime is 60 s and the quiet window 10 minutes (time_source.h:110-111).

**F11. Phone page.**
- remote/web/app.js:450 computes `skewMs` and never uses it.
- :472 says «متأخرة» for every `clock_behind`.
- :521 only switches tab.

**F12. Goldens.**
- `goldenSizes()` (tests/visual/wall/wall_scenes.cpp:28) gives 1280x720, 1366x768 and 1920x1080.
- The only wall time-warning goldens are `restored-1280x720.png` and `restore-incomplete-1280x720.png`, both driven by BeforeBuild (wall_scenes.cpp:71, :78).
- Settings has settings-time, plus settings-time-warning at 720p (unsuffixed), 1366x768 and 1920x1080.
- No golden covers the time-confirm panel.

**F13. Next highlight and error code.**
- The "next" highlight is set at app/wall/wall_model.cpp:122.
- Catalogue codes 2001-2003 are used (core/errors/messages_ar.cpp:42-47), 2004 is free, and 2010 is zone.

---

## 1. Decisions (the numeric rules)

### 1.1 Trust states (bits unchanged; split only in `wall::timeWarningFor`)

| State | Bits (precedence top-down; ruling 104 kept) | Wall | «نعم، صحيحان» |
|---|---|---|---|
| **Unset** | BeforeBuild | Times, next block, dates and event strip are replaced by one calm sentence «أوقات الصلاة تظهر بعد ضبط ساعة الجهاز». The clock shows «--:--». | **Not offered.** Only a phone proposal confirmed at the wall, or fixing Windows. |
| **Doubt** | BeforeLastSeen and/or CorrectionUnconfirmed | Times shown. The countdown pill reads «الوقت غير مؤكد». There is no "next" highlight. The line uses neutral wording, with no «قديم». | Yes, or a phone proposal or acknowledgement confirmed at the wall. |
| **Zone** | OsOffsetDisagrees only | Times shown, pill «الوقت غير مؤكد», no "next" highlight, the line gives the path. | **Not offered.** It can only be fixed in Windows. |
| **Trusted** | none | Normal. | Offered as today. |

- The wire stays `clockWarning` none / tz_mismatch / clock_behind. Unset and Doubt both map to `clock_behind`.
- There is no schema or protocol change.

### 1.2 Numeric rules

**R-0 (toast).** «تم تأكيد التاريخ والوقت» appears only when the reading taken **after** the action has `warnings == 0`.

**R-a (Unset blanks the times).** BeforeBuild gives ClockUnset, which does not show prayer times. This extends ruling 104.

**R-b (acknowledge-only proposal).**
- While `correctionInDoubt()` or BeforeLastSeen is raised, a phone delta with `|Δ| < 2 min` returns NeedsConfirmation with `ackOnly = true`.
- Confirming it at the wall takes the `acknowledgeClock` path and leaves the correction unchanged.
- Outside Doubt the 2-minute dead band is unchanged (ruling 12 / README 4.3 point 3, changed only under Doubt).

**R-c (perRun).**
- A correction confirmed while the **uncorrected** OS-derived time is before `buildTime_` is saved with `"perRun": true`. This is an additive key at schema 1; `parse()` ignores unknown keys.
- The next `load()` resets it to correction 0, with no unconfirmed flag, so BeforeBuild speaks for itself.
- This extends ruling 97 ("no silent shift").
- **Director option R-c+:** also mark perRun when `|C| ≥ 24 h`. This covers boards whose default date is after the build. The cost is one phone tap after every reboot on such PCs.

**R-d (countdown).** In Zone, Doubt and Unset the countdown is replaced by «الوقت غير مؤكد», and the per-second countdown repaint is skipped.

**R4 (stamp).** The stamp advances only when `warnings == 0`, which includes a zone mismatch. This widens `suspect` at time_source.cpp:79. It stops an ahead clock under a zone mismatch from pushing the stamp forward and later raising a false BeforeLastSeen.

**R11 (quiet window).** After a decline or timeout the quiet window is **1 minute** while `warnings != 0`, and **10 minutes** otherwise. This changes the README 4.3 [P] number and needs a ruling.

**N3 (ack before build).** `acknowledgeClock()` refuses when the effective time is before the build. It returns `time.clock_before_build` (2004) and writes nothing.

**useWindowsTime.** A new `TimeSource::useWindowsTime()` saves correction 0 and the stamp in one write, through `confirmTime(0, osDerivedNow)`. It is refused before the build with 2004. This is the exit from N1 (double correction).

### 1.3 Rules kept unchanged

- The OS offset is never trusted (time_source.h:4-6).
- A phone only proposes; the wall confirms with a deliberate move from «لا» (rulings 12, 151, 166, 206).
- Phone times before the build time are refused.
- The 2-minute dead band applies outside Doubt.
- The 60 s proposal lifetime stays.
- Nothing clears itself (ruling 85).
- The ruling 97 coupling at time_source.cpp:76 stays.
- The schema stays at 1.

---

## 2. Answers to the six questions

### Q1. What the wall shows when the time cannot be trusted
- **Unset:** no times. A wrong season in Al-Ahsa moves the prayers by up to about 1.5 h, and a missing time is safer than a wrong one. The wall uses the existing calm "unavailable" style (wall_painter.cpp:375-377).
- **Doubt and Zone:** the times are kept, because the prayer row is nearly right within a day. Two elements change:
  - the countdown, which is the element that is badly wrong when the clock is hours off, becomes words;
  - the "next" highlight is removed, because it is a claim derived from the clock.
- **From a distance:** no highlighted cell, and words where a number normally sits. Nothing flashes and no new red is added. Today's red warning line stays as the one danger element.
- **Director option:** B's calmer `accentBright` line and dimmed digits. These change approved styling.

### Q2. What survives a power cut, and handling a dead-CMOS reset
- Only files survive: the stamp, the correction, the unconfirmed flag, and the new `perRun`.
- Uptime or monotonic time restarts at boot, so it cannot bridge an outage. It is not added.
- **Detection:**
  - OS time before the build: certain reset, shown as Unset.
  - Stamp more than 10 minutes ahead of the reading: Doubt.
  - perRun makes a correction carried from a reset PC fall back to Unset instead of silently resuming.
- **Least operator action:**
  - With a phone: one tap on the phone banner, then an arrow and Enter at the wall.
  - Without a phone: F3, «الوقت», the launcher button, fix Windows (UAC), then «نعم».
- A battery hint under Unset: «بطارية ساعة الجهاز قد تكون فارغة؛ اطلبوا من فنّي تغييرها». Replacing the battery is the real fix.

### Q3. Can a clock that is ahead be detected offline?
- **At power-on, no.** "The PC was off for 3 days" and "the clock jumped 3 days" look the same. The stamp and file times come from the same clock.
- **Within a run,** a jump could be caught with a monotonic source. That is deferred to Phase 5 until the behaviour of GetTickCount64 across sleep is verified on Windows 7.
- **What is honest:**
  - never claim "confirmed" (R-0);
  - make every paired phone a detector: Phase 4 shows a skew banner at |skew| ≥ 2 min while `clockWarning == none`;
  - add a RESIDUAL-RISKS entry: "an ahead clock at power-on with no phone cannot be detected".

### Q4. The fewest-step confirmation
- **Phone first:** tapping the banner sends `time.sync` directly (one tap), and the wall confirms with an arrow and Enter.
- The wall panel gains a difference line and a seconds-left line (D15).
- R11 stops a stray Enter on «لا» from locking out the phone route for 10 minutes.
- **No phone:** a launcher button runs `control.exe timedate.cpl`. There is no Windows-search typing and no Arabic layout is needed. The steps say Windows may ask for «نعم» or the administrator password.
- **Setting the time without admin rights:** the offset mechanism already exists.
  - A wall-side "set time here" editor is **Phase 6, a separate director decision**.
  - Without it, a mosque with no paired phone and no admin password is stuck at the UAC prompt.
  - Its risks: typing errors, and the taskbar no longer matching the wall. Mitigations: a review card with focus on «رجوع», a refusal before the build, and the `useWindowsTime` exit.

### Q5. What must never be shown as confirmed
1. A «تم تأكيد» toast unless the reading after the action has no warning bits.
2. «نعم» for a date before the build (hidden, and refused in core with 2004).
3. «نعم» under a zone-only mismatch.
4. A pending, expired or declined proposal.
5. A correction from a lost, damaged or stale file until the operator confirms (ruling 97).
6. A perRun correction after a restart.
7. A phone "ignored" reply worded as «مطابق». Use «قريب من وقت هذا الهاتف», and add «أكّد الوقت من الشاشة» while a warning is up.
8. A stamp advanced from any reading with a warning (R4).
9. `clockWarning: none` while any bit is up.

### Q6. Tests
Per phase, below.

---

## 3. Phases

**Ordering.**
1. Phase 0 ships alone as 1.0.2.
2. Then Phases 1, 2 and 4 run in parallel (disjoint files).
3. Then Phase 3, which needs the Phase 1 APIs and shares settings_overlay.cpp and strings_ar.* with Phase 0.
4. Phases 5 and 6 are optional.

The full suite and `tools/ci/hygiene.sh` must be green at each merge.

### Phase 0 (1.0.2, size S, Opus/medium): the false "confirmed" on its own

**Files:**
- app/settings/settings_overlay.cpp:520-521
- app/settings/strings_ar.h and strings_ar.cpp
- tests/unit/settings_ui/test_settings_ui.cpp

**Change:**
```cpp
const common::Status s = model_.acknowledgeClock();   // refreshes the clock (settings_model.cpp:334)
if (!s.ok() || !model_.clockSuspect()) report(s, str(Str::TimeConfirmedToast));
else postInfo(QStringLiteral("settings.info"), stillText(model_.clockView()->warnings));
```
- `stillText` checks BeforeBuild first and returns `TimeStillOld`, then the zone bit and returns `TimeStillZone`, otherwise `TimeStillWarn`. The strings are appended in table order:
  - `TimeStillOld` «هذا التاريخ أقدم من إصدار البرنامج فلا يمكن أن يكون صحيحًا. صحّحه أولًا»
  - `TimeStillZone` «منطقة الوقت في ويندوز ما زالت تختلف عن منطقة المسجد»
  - `TimeStillWarn` «ما زال هناك تنبيه عن الوقت. اقرأ السطر أعلاه»
- If the director wants the fewest strings, use the single `TimeStillWarn` instead.
- The builder confirms the exact accessor name for the ClockView (settings_model.h:187-199).

**Red, then green:** a new test `timeTabYesNeverSaysConfirmedWhileTheWarningStays`, next to :1462, with two cases:
- (a) FakeClock offset 0 with zone Asia/Baghdad (+3), so OsOffsetDisagrees is raised;
- (b) a clock before the build.

For each case: unlock, move to «نعم», activate `time.confirm`, then assert the posted text is the matching "still" text. Today it is `TimeConfirmedToast`, so the test is red.

**Must stay green:** `timeTabYesAcknowledgesTheClockAndClearsTheWarning` (:1462) and the ruling 151 tests (:1485, :1518, :1562).

**Goldens:** none change.

**Known residue in 1.0.2:** under BeforeBuild, «نعم» still moves the stamp back (N3). This is harmless while BeforeBuild keeps firing. Phase 1 fixes it.

### Phase 1 (core time; Opus/medium, critical area, with a critical reviewer)

**Files:**
- core/time/time_source.h and time_source.cpp
- core/time/file_time_store.h and file_time_store.cpp (including the comment table at file_time_store.h:11-24)
- core/errors/messages_ar.cpp
- tests/unit/time/test_time_source.cpp
- tests/unit/integration/test_int_time_store.cpp

Items, each with a red-then-green test:

**1. N3.** `acknowledgeClock` returns `Error{"time.clock_before_build"}` and writes nothing when `now < buildTime_`.
- Catalogue entry 2004, next to messages_ar.cpp:46: «تاريخ الجهاز أقدم من هذا البرنامج فلا يمكن اعتماده» / «اضبطه من الجوال أو من ويندوز».
- Test `ackBeforeBuildIsRefusedAndKeepsTheStamp`. Today it returns ok and moves the stamp back.

**2. N2 single write plus perRun.**
- `confirmProposal` (time_source.cpp:143-150) saves through `store_.confirmTime(newCorrection, now, perRun)`, where `perRun = osDerivedUtc < buildTime_` (plus `|C| ≥ 24 h` if R-c+ is approved). It no longer calls `setCorrectionMs` followed by `setLastSeen`.
- Extend `TimeStore::confirmTime` with the `perRun` argument, with a default.
- **MemoryTimeStore must override `confirmTime`** to store the correction, the stamp and perRun (F5). It must also simulate the reload drop through a `reload()` helper, or a new TimeSource over a store that keeps the flag.
- FileTimeStore: parse and write the optional `"perRun"` (file_time_store.cpp:33-58, 153-175). `load()` (84-151) on an intact file with perRun sets correction 0, perRun false and dirty, with no unconfirmed flag.
- Tests:
  - `confirmedCorrectionSurvivesInMemoryStore`: guards the F5 trap.
  - `deadCmosPowerCutBeforeFlushIsNotSilent` in test_int_time_store, on FileTimeStore: confirm at BIOS + 30 min uptime, run 20 min, cut before `flush()`, reload with the clock at BIOS + 1 min. Expect warnings to include BeforeBuild, and correction 0. Today warnings is 0 (**red**).
  - `confirmationWritesStampAndCorrectionTogether`: one write; the file shows both values without a flush.
  - `correctionConfirmedAfterBuildSurvivesReload`: regression for a healthy RTC.
  - **Rewrite on purpose** `deadCmosRebootAfterCorrectionIsDetected` (:345). Under perRun the rebooted reading has correction 0 and carries BeforeBuild. Assert BeforeBuild, `correctionMs == 0` and `utc == 2010` instead of `!BeforeBuild`. Do not delete it.
  - Must stay green: `noStateShiftsTheTimeSilently` (test_int_time_store.cpp:181) and `powerCutsNeverShiftTheTimeSilently` (:340).

**3. R-b ackOnly.**
- In `proposeFromPhone` before the IgnoredSmall return (time_source.cpp:106-109): under Doubt, `|Δ| < 2 min` gives NeedsConfirmation with `Pending.ackOnly = true` (struct at time_source.h:153-158).
- `confirmProposal` with ackOnly calls `acknowledgeClock()` and leaves the correction unchanged. The quiet window still applies.
- The reply stays `wall_confirm`; time_sync_reply.h is unchanged.
- Tests:
  - `phoneAgreeingWithDoubtedWallNeedsWallConfirmation`;
  - `ackOnlyConfirmKeepsCorrectionAndClearsDoubt`;
  - `correctionIgnoredUnderTwoMinutes` (:132) stays green outside Doubt.

**4. R4.** time_source.cpp:79 becomes `const bool suspect = out.warnings != 0;`.
- Tests:
  - `zoneMismatchNeverMovesTheStamp`;
  - `zoneFixAfterAheadMismatchRaisesNoFalseBack`.

**5. R11.** `kDeclineQuietMs` is split into 10 minutes when the reading at decline time was Trusted and 1 minute otherwise. Record the trust state in `Declined`.
- Tests:
  - `quietWindowIsOneMinuteWhenNotTrusted`;
  - `quietWindowIsTenMinutesWhenTrusted`;
  - the existing quiet-window tests stay green.

**6. `useWindowsTime()`.**
- Tests:
  - `useWindowsTimeDropsTheCorrectionAndConfirms`: correction +3 h, OS clock fixed, call it; the reading equals the OS time and has no warnings;
  - `useWindowsTimeRefusedBeforeBuild`.

### Phase 2 (wall; Opus/medium). Independent of Phase 1: it uses the existing bits only

**Files:**
- app/wall/wall_state.h and wall_state.cpp
- app/wall/wall_model.cpp
- app/wall/wall_painter.cpp
- app/wall/wall_strings.h and wall_strings.cpp (also the glyph and corpus list at :72-74)
- app/integration/phone_dashboard.cpp:175-181
- tests/unit/wall/*
- tests/visual/wall/wall_scenes.cpp and the goldens

**Enum and mapping.**
- wall_state.h:32 becomes `enum class TimeWarning { None, ZoneOffset, ClockDoubt, ClockUnset, NoTimeSource }`.
- `timeWarningFor` (wall_state.cpp:7-12): BeforeBuild gives ClockUnset; CorrectionUnconfirmed or BeforeLastSeen gives ClockDoubt; otherwise zone.
- Update the doc comment at wall_state.h:30-39.
- phone_dashboard.cpp maps ClockUnset and ClockDoubt to `clock_behind`.

**Strings** (wall_strings.cpp:43-48). Each must be no longer than today's `clockDateWarning`:
- Zone: «منطقة الوقت في ويندوز تختلف عن منطقة المسجد — راجعها من F3 ثم «الوقت»»
- Doubt: «لم يتأكد وقت الجهاز، وقد تكون أوقات الصلاة خاطئة — راجعه من F3 ثم «الوقت»»
- Unset: «ساعة الجهاز غير مضبوطة — اضبطها من الجوال أو من F3 ثم «الوقت»»
- `clockUnsetSentence()` «أوقات الصلاة تظهر بعد ضبط ساعة الجهاز»
- `timeUnconfirmed()` «الوقت غير مؤكد»

**Model** (wall_model.cpp):
- When `timeWarning ∈ {Zone, Doubt, Unset}`:
  - `s.countdown = strings::timeUnconfirmed()`;
  - no `c.next` (:121-122);
  - skip `countdownNextChangeMs` (around :169).
- When Unset (after :70):
  - `s.prayers = PrayerAvailability::ClockUnset` (new value, wall_state.h:24-28);
  - cells cleared, `hasNext = false`;
  - clock «--:--» with no suffix;
  - Hijri and Gregorian dates empty;
  - `hasEvent = false`.
- `out.schedule` is left as computed; this is display-only.

**Painter** (wall_painter.cpp:375-377): a third case of the unavailable sentence.

**Unit tests (red first):**
- `test_wall_model`: all 16 bit combinations through `timeWarningFor`, against a table written from §1.1. This is red, because ClockDoubt and ClockUnset do not exist yet.
- Countdown text per state; no next cell under Doubt and Zone; the ClockUnset fields; NoTimeSource unchanged.
- `test_wall_overflow`: every new line fits at 720p.
- Font corpus: the new glyphs are present.

**Goldens (ruling 359, through `goldenSizes()`):**
- New scenes, each at 1280x720, 1366x768 and 1920x1080 (9 PNGs):
  - `clock-unset` (BeforeBuild);
  - `clock-doubt` (CorrectionUnconfirmed|BeforeLastSeen);
  - `zone-only` (OsOffsetDisagrees).
- Switch `restored` and `restore-incomplete` (wall_scenes.cpp:71, :78) from BeforeBuild to BeforeLastSeen, so they keep their three-row 720p intent, then re-approve them.
- Re-approve `crowded` (:48), whose countdown and zone text change.
- The director reviews every changed PNG.

### Phase 3 (settings Time tab and wall panel; after Phases 0 and 1; Sonnet builder with an Opus review)

**Files:**
- app/settings/settings_model.h and settings_model.cpp (:319-349, :437-477; ClockView at settings_model.h:187)
- app/settings/settings_overlay.cpp (:516-521)
- app/settings/strings_ar.h and strings_ar.cpp
- app/settings/time_confirm.cpp
- app/settings/feature.cpp (the launcher seam)
- tests/unit/settings_ui
- tests/visual/settings and the goldens

**Rows by state:**
- **Unset:**
  - the clock (compact);
  - the danger line;
  - the battery hint;
  - the phone step;
  - the launcher row `time.open` «افتح ضبط التاريخ والوقت في ويندوز»;
  - the admin note;
  - **no** yes/no.
- **Doubt:** today's layout (rulings 151 and 206: «لا» focused, both buttons on one line, first step visible at 720p). The steps become:
  1. «من جوال مقترن: اضغط التنبيه في صفحة مئذنة، ثم اعتمد هنا»
  2. the launcher button
  3. «قد يطلب ويندوز «نعم» أو كلمة مرور المسؤول»
  4. «ثم اضغط «نعم، صحيحان»»
- **Zone:**
  - the clock and the zone line;
  - the launcher, with the step «اختر «تغيير المنطقة الزمنية»… الرياض»;
  - no yes/no;
  - no "correct the time" wording.
- Remove `TimeFixSteps` and `TimeFixStep1` (strings_ar.cpp:213, :221).

**`time.windows`** «اعتمد وقت ويندوز»:
- shown only when `correctionMs != 0` (add `correctionMs` to ClockView);
- calls `useWindowsTime()`.

**Launcher:**
- An injected `env_.openWindowsTime`. Production runs `QProcess::startDetached("control.exe", {"timedate.cpl"})`, wired in feature.cpp; tests count the calls.

**Toasts:** `time.confirm` and `time.windows` choose the toast by R-0, which generalises Phase 0.

**D16:** `monthName` (strings_ar.cpp:255-258) uses the Gulf list.
- Single source: expose `wall::strings::gulfMonthName`, or duplicate it with an equality test for months 1-12.

**D15** (time_confirm.cpp:74-115):
- A difference line from `info_.offsetMs` (backends.h:59), for example «ساعة الشاشة متأخرة ٣ ساعات و ١٠ دقائق» or «متقدمة».
- A seconds-left line «يُلغى بعد ٤٥ ثانية», with a 1 s repaint timer while the panel is open.
- Resolve F10: either refresh `currentWall` and `proposedWall` every second, or correct README 4.3.
- An ackOnly proposal shows «الجوال يؤكد أن وقت الشاشة صحيح. أتعتمد ذلك؟».

**«آخر تأكيد للوقت»:** only if the director approves one additive schema-1 key, `lastConfirmedUtcMs`, in Phase 1. Otherwise skip it.

**Tests (red today: Unset and Zone rows contain `time.confirm`):**
- `beforeBuildOffersNoYes`
- `zoneOnlyOffersNoYesAndNoDateSteps`
- `unsetShowsLauncherAndItCallsTheSeamOnce`
- `doubtKeepsRuling151Layout` (:1485, :1562 unchanged)
- `timeWindowsOnlyWithACorrection`
- `confirmedToastOnlyWhenNoWarningAfter`
- `panelShowsDifferenceForPositiveAndNegativeOffsets`
- `panelCountsDownSeconds`
- `settingsDateUsesGulfMonthNames`
- `everyKeyNameInTheTimeTextsIsInTheFormOfRuling154` (:1535) still green

**Goldens, each at 1280x720, 1366x768 and 1920x1080:**
- `settings-time` (month name)
- `settings-time-warning` (new steps)
- new `settings-time-zone`
- new `settings-time-unset`
- new `time-confirm-panel`
- new `time-confirm-ack` (no panel golden exists today)

**Hardware gate before merge:**
- `timedate.cpl` opens above the frameless full-screen wall (app/shell/main_window.cpp);
- the UAC prompt is reachable;
- the same on Windows 7 SP1, 10 and 11.

### Phase 4 (phone page; parallel; Sonnet)

**Files:**
- remote/web/app.js (and index.html only if a node is needed)
- tests/e2e/specs/home.spec.mjs, with harness/mock-wall.mjs

There is no wire or schema change. B's new enum values and the removal of `clock_behind` are rejected.

**Changes:**
- **Skew banner:** in `setDashboard` (:448-452), show «ساعة الشاشة تختلف عن هذا الهاتف. اضغط لاقتراح وقت هذا الهاتف» when `|skewMs| ≥ 120000` and `clockWarning === 'none'`.
- **`clock_behind` text** (:472): «وقت الشاشة غير مؤكد. اضغط لاقتراح وقت هذا الهاتف».
- **One tap:** the `warn` tap (:521) sends `time.sync` through the existing handler (:862-871), except for `tz_mismatch`, which keeps the tab switch.
- **"Ignored" toast:** wording per Q5.7.

**Playwright tests** at 360 px, 130 % and 200 % font:
- skew of ±3 min shows the banner;
- skew under 2 min does not;
- one tap sends exactly one `time.sync`;
- the `clock_behind` text;
- the ignored-with-warning toast.

Red today: a skewed dashboard shows nothing.

### Phase 5 (deferred): jump detection within a run, and automatic retirement
- Add `monoMs` to ClockReading (core/common/clock.h:16-56) and FakeClock.
- A jump of 2 minutes or more against uptime while a correction is in effect marks the correction unconfirmed.
- B's retirement (R3) requires a Trusted reading just before the step and never clears `unconfirmed`.
- **Prerequisite:** a Windows 7 32-bit test of GetTickCount64 across sleep and hibernate (launcher/client/heartbeat_client.h:41).

### Phase 6 (director option): set the time at the wall
- `TimeSource::setTimeAtWall(CivilDateTime)` sets `C = utc − osDerived` and saves through `confirmTime`.
- It refuses a time before the build, out of range, or in a DST gap.
- The UI: date and hour steppers, a review card with focus on «رجوع», and the `useWindowsTime` exit.
- Tests: refusals, store failure changes nothing, and Enter on the review card never applies.
- Goldens: `settings-time-set` and `settings-time-set-review` at three sizes.

---

## 4. Rejected

These are rejected for M-G5:
- B's new bits: AfterReboot, FarBeforeLastSeen, LongGap, ZoneAcknowledged, CorrectionStale, ClockStepped.
- `rtcResets`, `bootId`, and the witness file.
- Zone acknowledgement (it adds a trusted state the bundled-rules model never had).
- Decoupling the bits (F7).
- A 180 s proposal lifetime (revisit only if R11 plus the countdown prove insufficient).
- R9, blocking updates while the time is Unknown. Raise it separately.

---

## 5. Risks

1. **R-a blanks the wall after every dead-CMOS power cut** until someone taps a phone or fixes Windows. In Al-Ahsa this may happen daily. It is safe but visible, and needs the owner's acceptance. The battery hint is the mitigation.
2. **perRun means a phone tap after every app restart** (update or crash) on a reset PC, even without a reboot.
3. **Boards whose default date is after the build** fall to Doubt, not Unset. perRun does not trigger for them unless R-c+ is approved. N2 then stays open for that hardware.
4. **The first process launch from app/settings** (`QProcess`). Its foreground, UAC and kiosk behaviour on Windows 7 through 11 is unverified.
5. **An ahead clock at power-on with no phone is undetectable.** It needs a RESIDUAL-RISKS entry.
6. **Phase 0 and Phase 3 share files** (settings_overlay.cpp and strings_ar.*), so they must not run in parallel.

---

## 6. Open questions for the director or the owner

1. **Rulings to change.** Each needs approval:
   - ruling 104 extended (R-a: Unset blanks the times);
   - ruling 12 / README 4.3 point 3 (R-b: acknowledge-only under Doubt);
   - ruling 97 extended (R-c perRun; R-c+ yes or no);
   - README 4.3 quiet window (R11: 1 minute when not trusted);
   - ruling 85 step text (the Windows-search route is removed);
   - R4, which widens a documented invariant (time_source.cpp:78).
2. Phase 0 wording: three "still" strings, or one.
3. Is B's calm colour and dimmed digits wanted (a change to approved danger styling)?
4. Add the `lastConfirmedUtcMs` key for «آخر تأكيد للوقت»?
5. Is the proposed time on the panel meant to run (README 4.3), or is it static as the code does (F10)?
6. Phase 5 yes or no; Phase 6 (setting the time at the wall without admin rights) yes or no.
7. Does D16 move from 1.0.4 into Phase 3?

## 7. Assumptions I could not verify

- N2 / F3a was traced by reading only. The Phase 1 test `deadCmosPowerCutBeforeFlushIsNotSilent` is the proof.
- BIOS reset dates are before every build date.
- `control.exe timedate.cpl`:
  - opens above the frameless full-screen wall;
  - behaves the same on Windows 7 SP1 through 11;
  - lets a standard user change the zone without elevation.
- No CI rule or CONVENTIONS.md entry forbids QProcess in app/settings (CONVENTIONS.md not read).
- Paired phones have network-set, correct clocks.
- A phone page cached from 1.0.x keeps working, because the wire is unchanged.
- The exact ClockView accessor in SettingsModel for `stillText` (settings_model.h:187-199) is for the builder to confirm.
