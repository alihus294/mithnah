# M-J plan: clock jumps on every wall (the rest of UX-D6) and the time items of 1.0.4

The merged plan of lane J: the judge's merge of drafts A and B (`M-J-JUDGEMENT.md`, beside this file) with the director's changes of ruling 854, which
governs where the two differ. Items: 68 (jump detection), 69 (the stamp and a corrected place), 70 (countdown under a zone warning), 71 (the protocol
fields of ruling 695), 74 (one table of prayer names). Item 72 (the Unset wall reached from a saved correction alone) is not built in J (ruling 858). What holds 1.0.4: Phases 1 and 2.
Phases 3 and 4 ride (ruling 854).

Rulings relied on: 12, 377, 378, 546, 549, 554, 591, 592, 594, 597, 598, 601, 613, 614, 676, 695, 709, 732, 792, 807, 853, 854, 858. M-G5 Phase 5
(`M-G5-PLAN.md`, "Phase 5 (deferred)") is superseded where ruling 854 says so: a tied wall absorbs a jump; it is not marked unconfirmed (ruling 591).

---

## 1. The decisions of ruling 854, as built

| | Decision | Where it is in this plan |
|---|---|---|
| D1 | Tied wall: silent absorption with evidence; Doubt when a suspend was seen and the step is backward. The life of `S` is written and tested in both orders. A backward step with `Δb − Δm ≥ 2 min` is a suspend whatever `S` says. The operator in «الوقت» sees Windows' time beside the wall's, with «وقت ويندوز صحيح» | 2.2, 2.3, 2.4; rows 4, 10, 12 |
| D2 | Plain wall: 10 minutes. Steps of 2 to 10 minutes are logged only | 2.4; row 3 |
| D3 | The "time before" line is not built (1.0.5 list) | not built |
| D4 | No creep accumulator. Repeated steps each under 10 minutes never ask and still move the stamp: named | row 8 |
| D5 | Automatic retirement (M-G5's R3) is out of 1.0.4 (1.0.5 list). The drift a tied wall keeps after absorbing a time-service step: named, with the cure by hand | row 28 |
| D6 | `ClockHold::Jumped` is not built in J. A forward jump into 02:00-03:30 is named; whether Doubt in the run holds a scheduled restart is a question for lane U's plan | row 19 |
| D7 | `prayer.reason` is ruling 695's field, with `dashboard.countdown`; no trust field on the wire; v stays 1; schema, mock wall, examples and vectors in one commit | Phase 3 |
| D8 | Ruling 732's first-run rule stands: a PC that has saved nothing writes nothing because of a jump; its Doubt lives in memory until the hourly flush. "On disk at once" is for a wall that has a `time.json` | row 25 |
| D9 | Item 74 lands after lane K's 720p fit and with S1's goldens | Phase 4 |
| + | Leaving Unset: when the earlier reading of a pair was before the build, a forward step is not judged on a plain wall; the result is exactly 1.0.3's | 2.3; row 7c |
| + | Rollback: what 1.0.4 writes after a jump is read by 1.0.3's reader and by the 1.0.2 fixture, and neither shows a silent wrong time | row 29 |
| + | Phase 0 is its own ci job; it proves the set held before judging, says NOT MEASURED otherwise, restores the clock and the time service in `finally`, and never runs in the rehearsal (ruling 259) | Phase 0 |

---

## 2. The foundation

### 2.1 What a jump is
A step of Windows' UTC that real time did not take. It is measured in UTC, never in wall fields, so a change of zone or a switch of summer time is
never a jump (ruling 600's ci step shows UTC steady under `tzutil /s`). Everything is decided in `TimeSource::readClock()`, the one way core/time
reads the clock, so every caller judges: the wall's reading, a phone's proposal and its confirmation, «نعم», «وقت ويندوز صحيح» and `setZone`.

### 2.2 The signal
For each pair of readings p→n in one run:
- `step = ΔUTC − Δm`, where `m` is `Clock::monotonicMs()` (QElapsedTimer: the performance counter on Windows). Whatever the counter does in a sleep,
  `Δm` is a lower bound on the real time that passed. It never runs fast; it may stop.
- `b` is `Clock::sinceBootMs()`, new: `GetTickCount64` on Windows, `CLOCK_BOOTTIME` on Linux, the monotonic time for any other clock unless it says
  otherwise. It is believed to count while the PC sleeps (Phase 0 and the owner's run measure it). It is evidence that a suspend happened, never a
  time to anchor to.
- `S` is the suspend flag (2.3).
- `suspended = S || (Δb − Δm ≥ 2 min)`.
- The first reading of a run has no pair. A clock that is not real time (the acceptance build's accelerated clock, `--test-clock-speed`) says so,
  and no pair of it is judged.

| The pair | Judged? |
|---|---|
| `step ≤ −2 min` | always, asleep or not: UTC went back against a lower bound of real time |
| `step ≥ +2 min`, not `suspended` | yes |
| `step ≥ +2 min`, `suspended` | no: a gain across a sleep is the hardware clock's word, and nothing on the PC knows better (named, row 24) |
| `|step| < 2 min` | no (ruling 12's number: steps of seconds from the time service, timer jitter) |
| the earlier reading of the pair had Windows' own time before the build, and `step > 0` | no: leaving Unset (2.3) |

### 2.3 The life of `S`, and leaving Unset
- `TimeSource::powerEvent(Suspend | Resume)` is called by the app (Phase 2: a native `WM_POWERBROADCAST` filter in `app/shell`). Either event sets
  `S`. A resume also marks that the next judged pair is "the first pair after the resume".
- `S` is cleared only after the first pair judged after a resume event. A suspend event alone never clears it.
- A first reading after a resume that arrives before the resume event: that pair is judged by the tick comparison alone (`Δb − Δm`); when the event
  arrives, the next pair is judged as suspended (the cautious side), and `S` is cleared after it.
- A backward step with `Δb − Δm ≥ 2 min` is a suspend whatever `S` says.
- Leaving Unset (ruling 854): the time service correcting a PC with a dead battery at boot, or the operator repairing the date, is a forward step
  whose earlier reading was before the build. It is not judged, on a plain wall as ruling 854 says, and on a tied wall for the same reason: a tie that
  is not per-run with Windows before the build comes only from a file read after a dead battery, and a tie keeps its relation to Windows' own time
  whatever date Windows says, so following Windows when it is repaired gives back the relation that was confirmed. Whether the reading is in Doubt
  meanwhile is `afterReload`'s rule, not this one: a tie of a day or more is marked unconfirmed (`kDoubtCorrectionMs`, `time_source.h`), a smaller
  tie is not, and its wall is Unset while Windows is before the build and Trusted once it is repaired (`leavingUnsetIsNotAJump`, the 5-minute case).
  A per-run tie still ends by ruling 613's comparison, unchanged. The result is exactly 1.0.3's.

### 2.4 What a judged jump does, by the saved form
In `readClock()`, after ruling 613's `endPerRun()` (which keeps its own rule: any move of 2 minutes or more, either way):
- **Tied, not per-run, |step| ≥ 2 min:** the step is absorbed: `tiedMs −= step`, `correctionMs = tiedMs − zoneDiffMs`, kept with `keep(s, true)`.
  The wall does not move (ruling 591).
  - Silent when the pair has positive evidence of no suspend: `S` false and `|Δb − Δm| < 2 min`.
  - Absorbed **and** `unconfirmed` (Doubt) otherwise: a backward step with a suspend seen, or ticks that disagree. Real time is not known there: the
    wall shows its best guess and asks (ruling 588: never silent).
  - If Windows' own time after the step is before the build, the tie is kept per-run (ruling 546: Windows' own time decides). The wall keeps the
    phone's time for this run: `lostAtRestart`, so the scheduled restart is held. The same pair does not end it; Windows put right later does (ruling 613).
  - A step that would carry the tie past the bound every saved value is held to (400 years, `absurd`) is not absorbed: nothing kept changes, and
    `lastJump()` says `NotAbsorbed` (fix round 1, M4: `core/time` has no logger; the app's jump line prints it in Phase 2).
    `aStepThatWouldMakeATieAbsurdIsNotAbsorbedAndSaysSo`.
- **Plain or old, |step| ≥ 10 min:** `unconfirmed`, kept with `keep(s, true)`. Doubt with the question Confirm. The stamp does not move while it
  stands (ruling 377 R4), which ends the poisoning of the stamp by a wrong forward set.
- **Plain or old, 2 ≤ |step| < 10 min:** logged only (`TimeSource::lastJump()`, written to the log by the app in Phase 2).
- **Per-run:** `endPerRun()` as ruling 613 has it.
- **Before the build:** Unset decides first, as today.
- **Never:** Unset because of a jump; the phone's timers touched (ruling 554); a second question while one is up; a write on a PC that has saved
  nothing (ruling 732, D8).

What ends the Doubt is what ends it today: «نعم» (`acknowledgeClock`), «وقت ويندوز صحيح» (`useWindowsTime`), or a phone's time confirmed at the
wall. Each is one write with the stamp.

### 2.5 What is shown
- **The wall:** no new words. A plain-wall jump shows the Doubt face of 1.0.3 (the times kept, «الوقت غير مؤكد» in place of the countdown, no cell
  highlighted). An absorbed jump shows nothing.
- **«الوقت» after a silent absorption (D1 ii):** `windowsWall` is set, because the wall and Windows now differ by 2 minutes or more, so the screen shows
  Windows' time beside the wall's, with «وقت ويندوز صحيح» (the existing contract of `core/time/README.md`, "Windows' time without a question").
  Pinned in core by `anAbsorbedStepShowsWindowsTimeBesideTheWall` and on the screen in Phase 2.
- **The phone:** what it shows for Doubt today (`clock_behind`, its banner, no countdown, the «ضبط الوقت» card). From Phase 3, `countdown: false`.

### 2.6 Persistence, power cuts and rollback
- No new key. A jump writes the keys that exist: `utcOffsetMs`, `correctionMs`, `zoneDiffMs` for an absorbed tie, `unconfirmed` for a Doubt.
  1.0.0 to 1.0.3 read `unconfirmed` (1.0.2's reader is in the fixture of `test_int_time_store.cpp`), and 1.0.0 to 1.0.2 read `correctionMs`, which is
  kept equal to `utcOffsetMs − zoneDiffMs` (ruling 597).
- Written at once where a `time.json` exists; on a PC that has saved nothing, with the hourly flush (ruling 732, D8).
- A store whose file is not read yet ignores `keep`, and is in Doubt already (`correctionUnconfirmed()` while the load is pending). When the file is
  read later, a correction other than the one in use keeps the question (`file_time_store.h`, "main unreadable"); so does a set clock judged
  meanwhile, which `TimeSource` tells the store with `TimeStore::jumpJudged()`. That signal is the jump's own, not every `keep` of a time already
  unconfirmed: on a plain wall the set changes nothing kept, and the zone tracking keeps the unconfirmed time of the failed read again on its own,
  which must not ask after every transient read failure (row 26, plain; `aFileReadLateWithoutAJumpAsksNothingMore`). Never silent.

### 2.7 Item 69: the stamp follows a corrected place
In `setZone()`, before its early return: `d` = what the time shown moved by at one reading. If `d < 0` and a stamp exists, the stamp moves by `d`,
never forward and never below the build, through `TimeStore::moveLastSeenBack()`, on the disk at once where a `time.json` exists (ruling 732
otherwise). A tied wall has `d = 0`. Because the stamp and the wall move together, the gap to an earlier backward set is kept: that question still asks.
It raises no question (ruling 598).

### 2.8 Item 70: one function says whether the wall counts down
`constexpr bool countsDown(TimeTrust, bool tied)` beside `trustOf()`: Trusted is true, Zone is `tied`, Doubt and Unset are false. `TimeReading::tied`
is true only for a phone's time that is kept (not per-run, not held in memory only) while Windows' own time is after the build: then Windows' zone
plays no part in the instants. `wall_model.cpp` (Phase 2) and `phone_dashboard.cpp` (Phase 3) take it from there; neither derives it again
(rulings 549, 807). The zone warning stays on both.

### 2.9 Items 71, 72, 74
- **71 (Phase 3):** `Dashboard.countdown` (boolean, required: item 70's value) and `prayer.reason: "clock_unset" | "not_here" | "no_data"`,
  required when `status` is `unavailable` (from the wall's `PrayerAvailability`). The page reads them and falls back to `clockWarning` when they are
  absent. `clockWarning` stays for the banners. v stays 1.
- **72: not built in J (ruling 858).** Every Unset state shows one sentence, built by lane S1; the selector `trustOf == Unset && windowsWall` and
  its test are dropped.
- **74 (Phase 4):** `core/prayer/prayer_names.h` as the one table, with a short form for the wall's midnight cell while lane K's fit says it is needed;
  the page's names held equal through `vectors.json` `prayerNames`.

---

## 3. The case table (ruling 592: every row green or named)

"Green" names the test that proves the row. "Named" is a line in `RESIDUAL-RISKS` ح, written in Phase 4. Unit tests are in
`tests/unit/time/test_time_source.cpp` unless another file is named; `int_time_store` is `tests/unit/integration/test_int_time_store.cpp`.

| # | Case | Form | Result | Green or named |
|---|---|---|---|---|
| 1 | the time service or a person moves Windows by under 2 min | every | nothing | `aSmallSetAsksNothing` |
| 2 | the time service steps Windows by 2 min or more while the app runs | tied | absorbed, silent; the wall does not move | `aTimeServiceStepUnderAPhoneTimeIsAbsorbed` |
| 3 | a person or the time service moves Windows while the app runs | plain | 10 min or more: Doubt, asked once. 2 to 10 min: logged only | `aStepOfTenMinutesOnAPlainWallAsksOnce`, `aStepUnderTenMinutesOnAPlainWallOnlyLogs` |
| 4 | a person sets Windows forward or back while the app runs | tied | absorbed, silent; «الوقت» shows Windows' time beside the wall's | `anOperatorSetUnderAPhoneTimeIsAbsorbedBothWays`, `anAbsorbedStepShowsWindowsTimeBesideTheWall` |
| 5 | a wrong forward set of 10 min or more | plain | Doubt; the stamp does not move | `aForwardSetOnAPlainWallFreezesTheStamp` |
| 6 | Windows set under a time of this run only | per-run | ends (ruling 613) | `aSetClockEndsAPerRunCorrection` (the per-run half of the old test) and the 613 tests as they are |
| 7 | Windows set back below the build | plain | Unset, and asked once Windows is repaired | `aClockSetBelowTheBuildOnAPlainWallIsUnsetThenAsked` |
| 7b | Windows set back below the build | tied | absorbed and kept for this run (ruling 546); ends with Doubt when Windows is put right (613) | `aSetBelowTheBuildUnderAPhoneTimeKeepsTheTimeForThisRun`, `aSetBelowTheBuildUnderAPhoneTimeEndsWhenWindowsIsPutRight` |
| 7c | leaving Unset: the earlier reading before the build, a forward step (the time service at boot, the operator's repair) | plain, tied | not judged: exactly 1.0.3 | `leavingUnsetIsNotAJump` |
| 8 | repeated steps, each under 10 min | plain | never asked; the stamp moves (D4) | named: "repeated small sets of a plain wall" |
| 9 | a second jump while the question is up | plain | one question | `aSecondJumpAsksNoSecondQuestion` |
| 10 | sleep, then resume (minutes to hours), hardware clock sound | every | nothing; one test per evidence (`S` from a suspend event, `S` from a resume event, the ticks, all) | `aSuspendIsNeverAJumpForward` |
| 10b | the life of `S`, both orders | every | as 2.3 | `theSuspendFlagLivesUntilThePairAfterTheResume`, `aReadingBeforeTheResumeEventIsJudgedByTheTicks` |
| 11 | hibernation for days | every | nothing; the new day shows | `daysOfHibernationAskNothingAndShowTheNewDay` |
| 12 | resume with UTC behind the time before the sleep | tied | absorbed and Doubt | `aClockBehindAfterAResumeAsksAndIsNotSilent` |
| 12b | the same, 10 min or more | plain | Doubt (2 to 10 min: logged, as row 3) | `aClockBehindAfterAResumeAsksAndIsNotSilent` |
| 12c | a backward step with the ticks apart and no event | tied | a suspend: absorbed and Doubt | `aBackwardStepWithTheTicksApartIsASuspendWhateverTheFlagSays` |
| 13 | the hardware clock reset while the PC was off or hibernated (dead battery) | every | Unset (before the build) or Doubt (the stamp), as 1.0.3; with the app running, row 12 | `deadCmosPowerCutBeforeFlushIsNotSilent` (int_time_store), row 12's test |
| 14 | the hardware clock reset to a firmware date after the build | every | Doubt through the stamp, as 1.0.3 | `aDeadBatteryAfterARestartWarnsAndKeepsTheStamp` (int_time_store; its last part, a set to 2009 within the run, is now row 7's Unset then asked) |
| 15 | Windows' zone changed | every | not a jump; the zone rules of 1.0.3 | `aZoneChangeIsNotAJump` |
| 16 | a switch of summer time | every | not a jump | `aSummerTimeSwitchIsNotAJump` |
| 17 | the clock and the zone set together | plain | one question | `aClockAndZoneSetTogetherAskOnce` |
| 18 | a jump while a phone's question is pending | every | the proposal keeps its own rules; the quiet window is not touched (ruling 554) | `aJumpLeavesAPendingProposalToItsOwnRules`, `theQuietWindowEndsOnTimeWhateverHappensToWindowsClock` |
| 18b | the phone sets the time (a confirmed proposal) | every | not a jump: Windows' UTC did not move | `aConfirmedPhoneTimeIsNotAJump` |
| 19 | a forward jump into 02:00-03:30 | plain | Doubt; a scheduled update may still apply (as 1.0.3 under Doubt) | named (D6), the question to lane U |
| 20 | a jump during the 60 s trial of an update | every | health does not depend on the trust | `aJumpDuringTheTrialStillTurnsHealthy` (`test_int_app`, plain and tied; Phase 2) |
| 21 | UTC moved forward while Windows was off | every | not detectable | named: the ruling 601 line, as it stands |
| 22 | a wrong time confirmed at the wall | every | not detectable by design | named: the ruling 601 line, as it stands |
| 23 | Windows set while the app was not running | every | no pair: the stamp catches a large backward move only | named: the ruling 601 line, narrowed to this |
| 24 | a forward step across a suspend, or a hardware clock that lost part of a sleep | every | not judged | named: ruling 594's line widened to "or asleep" |
| 25 | a jump on a PC that has saved nothing | plain | Doubt in memory, nothing written; on the disk at the hourly flush | `aJumpOnAPcWithNothingSavedWritesNothing` (int_time_store); named: a power cut inside that hour (the wall then follows Windows, as 1.0.3) |
| 25b | a jump where a `time.json` exists | every | on the disk before the reading returns | `aJumpIsOnTheDiskAtOnceWhereATimeJsonExists` (int_time_store) |
| 26 | a jump before the file could be read | every | Doubt, and asked when it is read | `aJumpBeforeTheFileIsReadStaysAsked` (int_time_store; tied and plain, with and without last-good), and its control `aFileReadLateWithoutAJumpAsksNothingMore` |
| 27 | an absorbed tie that cannot be written, then a power cut | tied | the next start shows Windows plus the old tie | named (the shape of ruling 614); a tie of a day or more still asks (ruling 378) |
| 28 | the drift a tied wall keeps after absorbing a time-service step | tied | the wall stays as right as the phone was, plus the drift | named (D5), the cure by hand «وقت ويندوز صحيح» |
| 29 | rollback after a jump | tied, plain | 1.0.3's reader and 1.0.2's fixture show the same time, or ask | `aJumpIsReadTheSameByTheOlderReaders` (int_time_store) |
| 30 | the question of a jump across a restart | plain | still asked | `aSetClockQuestionSurvivesARestart` (int_time_store) |
| 31 | the acceptance build's accelerated clock | every | no pair judged | `aClockThatIsNotRealTimeJudgesNoJump` |
| 32 | item 69: a corrected place moves a plain wall back | plain | no question; the stamp follows | `aCorrectedPlaceThatMovesAPlainWallBackAsksNothing`, `aCorrectedPlaceNeverMovesTheStampForward`, `aCorrectedPlaceLeavesAnEarlierBackSetAsked`, `aCorrectedPlaceWithNothingSavedStillShiftsTheStamp`; on the disk: `theStampShiftIsOnDiskBeforeSetZoneReturns` (int_time_store) |
| 33 | item 70: a phone's time under a zone warning | tied | counts down | `aPhoneTimeUnderAZoneWarningCountsDown`, `aPlainWallUnderAZoneWarningDoesNot`, `aPerRunPhoneTimeUnderAZoneWarningDoesNot` |

Count (checked by script against the test files, Phase 1 build): 40 rows (with the lettered ones). Green in Phase 1: 31. Green in Phase 2: 1 (row 20). Named: 8 (rows 8, 19, 21, 22, 23, 24, 27, 28); row 25 is
green and also has a named line.

**The record of Phase 1 (ruling 859 A).**
- The eight named rows go to `RESIDUAL-RISKS` with the code (ruling 781), in Phase 2's docs commit: 8, 19 (in the words of ruling 855), 21, 22, 23,
  24 (with its cause: a gain across a sleep is the hardware clock's word), 27, 28 (with its cause: the drift a tied wall keeps, and across a sleep the
  step it cannot tell from the hardware clock's).
- `Clock::judgesJumps()` is pinned on for the shipped app (`theShippedAppsClockJudgesSetClocks`, test_app_runtime: `RuntimeOptions` without an
  `osClock` builds on `systemClock()`, and both the raw clock and the wall's judge) and for `systemClock()` (`fakeClockSleepsAsTold`). Off, by
  design: the acceptance build's `ScaledClock` (`theClockRunsFaster` pins it) and the test host's `ShiftedClock`.
- Off for Phase 1, in test fixtures only, to be turned on in Phase 2 where a test moves the clock on purpose: `tests/unit/integration/app_fixture.h`
  (`App::Options::judgesJumps`, default false), `tests/unit/app_shell/shell_fixture.h` (the constructor), `tests/unit/wall/wall_rig.h` (the
  `Rig` constructor). The list still off at the gate is written here when Phase 2 ends.

**The record of Phase 2.**
- Built: `app/shell/power_events` (installed by `Integration::onFeaturesReady` with the time source, removed at shutdown; a Resume of its own
  2 minutes after a Suspend with no resume message), the jump line `event=time.jump outcome=<name> step_ms=<n> number=<n>` from `TimeHub` through
  `TimeSource::setJumpObserver` and `outcomeName()` (every outcome, `NotAbsorbed` included), `event=power.suspend` / `event=power.resume`, and
  `computeWall` counting down by `countsDown(trustOf, tied)` from `Moment::tied` (item 70 on the wall). The «الوقت» screen needed no change: two
  times that differ under a trusted time already show both with «وقت ويندوز صحيح».
- In the running app with the judgement on (`test_int_app`): `aSetClockWhileTheWallRunsIsAskedAndLogged` (row 3), `aJumpDuringTheTrialStillTurnsHealthy`
  (row 20), `anAbsorbedSetShowsWindowsTimeOnTheTimeTab` (rows 2 and 4, D1 ii on the screen), `aSleepWindowsReportsIsNoSetClock` (rows 10 and 10b
  through the filter), and the ordinary run `healthyOnceWithEverythingInPlace`; through the real server (`test_int_remote`):
  `aSetClockLeavesAPendingPhoneTimeToItsOwnRules` (row 18). Item 70 on the wall: `aPhoneTimeUnderAZoneWarningCountsDown` (test_wall_model) and
  `aPhoneTimeUnderAZoneWarningIsCountedDownOnTheWall` (test_wall_controller). The filter itself: `test_power_events`.
- **Off at the gate, in test fixtures only:** `App::Options::judgesJumps` (default false; on in the six tests above that take `judging()` or set it);
  `ShellFixture` (the shell's own tests move the date as time passing); the wall's `Rig` (the same, for the wall's tests). Off by design: the
  acceptance build's `ScaledClock` and the test host's `ShiftedClock`. On: `systemClock()` and every app built from `RuntimeOptions` without an
  `osClock` (`theShippedAppsClockJudgesSetClocks`).
- The eight named rows are in `RESIDUAL-RISKS` section ط (rows 8, 19 in 855's words, 21 to 23 as one line, 24 with the sleep cause and the PCs that
  may send no sleep message (not measured), 27, 28 with the sleep cause), with row 25's named line. Phase 4 still narrows the ruling 601 line of section ح.
- D7, built in Phase 2 as the coordinator asked (ruling 859; the plan had it as Phase 3's): `dashboard.countdown` (required, the wall's own
  `countsDown()`) and `prayer.reason` (`clock_unset` | `not_here` | `no_data`, required while unavailable, forbidden while ok), `v` stays 1. The page
  uses both and falls back on `clockWarning` and the pair for a 1.0.3 wall. No new sentence: `not_here` and `no_data` keep the existing sentence
  that sends to the location, and only `clock_unset` hides the Hijri date (the overlap of ruling 695 ends on a 1.0.4 wall). Tests: the vectors
  `clockDoubt` and `prayerUnavailable` (both forms of every row, read by `core.test.mjs`, the mock wall and `test_protocol_vectors.py`), five new
  invalid examples, `test_int_remote` `theDashboardSaysWhetherTheWallCountsDownAndWhyNoTimes` and `aPlaceWithoutPrayerTimesSaysNotHere`, and
  `home.spec` (item 70 on the phone; the far-north mosque in Doubt).
- The native half of the filter on Windows: `theWindowsMessageIsReadOnceFromTheWindowProcedure` (the windows job only). Whether real Windows sends
  the message to the app's window on sleep, and on a PC with modern standby at all, is not measured; it is the owner's to see (handover).

---

## 4. Phases

**Phase 0 (measure; its own ci job `clock-set`).** `tests/integration/clock/clock_watch.cpp` (modelled on `tz_watch.cpp`) logs, per sample, the
monotonic time, `GetTickCount64`, `QueryUnbiasedInterruptTime`, UTC and the offset, and the power and time-change messages a hidden window receives.
`tests/integration/clock/time_jump_probe.cpp` runs the real `TimeSource` over a memory store, plain and tied, and prints a verdict per reading. The job
stops the time service, sets the clock +5 min, −5 min, +30 s and +12 min with `Set-Date` while both run, checks that each set held before judging
(otherwise NOT MEASURED, which is not a pass), and restores the clock and the time service in `finally`. `tools/ci/check_clock_set.py` judges, with a
self-test. No `continue-on-error`; never in the rehearsal (ruling 259). Ruling 859 A(6), 580's pattern: NOT MEASURED prints its verdict line and the
job exits 0; MEASURED FAIL fails it; the job uploads `clock-set-verdict.json` (artifact `clock-set-verdict`), and `release.yml` runs
`check_clock_set.py find` after the start gates: one successful ci run of exactly the SHA of record must carry a MEASURED PASS of its own run and
attempt. If no run can ever hold a set, that goes to the director with the log, and the evidence is then the fake-clock tests and the real PC,
said so in the record. What only a real PC shows (sleep 10 min, hibernation overnight, the power
pulled while hibernated, on Windows 7 and 10 or 11) is written in the handover as an offer to the owner (O1), not asked now. Phase 1 does not wait for it.

**Phase 1 (core, items 68 and 69, and 70's function; critical-builder, critical-reviewer). Holds the release.** `core/common/clock` (`sinceBootMs`,
`judgesJumps`, FakeClock's sleep helpers), `core/time/time_source` (the detector, `powerEvent`, `lastJump`, `countsDown`, `TimeReading::tied`,
the stamp shift before the early return of `setZone`), `core/time/file_time_store` (`moveLastSeenBack`, at once), the header table and
`core/time/README.md`; the accelerated acceptance clock says it is not real time. Tests first, red, in their own commit.

**Phase 2 (app; critical-builder for the power events and the integration). Holds the release.** `app/shell/power_events`
(the native filter calling `powerEvent`), installed once by the integration; the jump in the log; `wall_model.cpp` from `countsDown`; the «الوقت» screen after an absorption (D1 ii); `test_int_app`: a jump while the wall runs, during the trial, during a
pending proposal through the real server.
Phase 2 conditions (review of Phase 1, ruling 859): the power filter must deliver a Resume after a cancelled or failed sleep too (a
`PBT_APMSUSPEND` without its resume would leave `S` up and no forward set judged until the next Resume, `theSuspendFlagLivesUntilThePairAfterTheResume`);
its `test_int_app` tests turn `judgesJumps` on, the trial and the pending proposal included (M2, M5); the jump line in the log prints every
`ClockJump::Outcome`, `NotAbsorbed` included (M4).

**Phase 3 (items 70 and 71 on the wire; rides).** Schema, `phone_dashboard.cpp`, `core.js`, the mock wall, testhost, examples and vectors in one commit.

**Phase 4 (item 74, and the docs; rides).** The names table after lane K's fit and with S1's goldens. `RESIDUAL-RISKS` ح: the named rows above; the
ruling 601 line narrowed; the ruling 613 sleep line rewritten from Phase 0; the place-correction line (ب) closed; UX-D6 in `FINAL-TABLE`.

---

## 5. Not built, and why
- The "time before" line (D3), the creep accumulator (D4), automatic retirement (D5), `ClockHold::Jumped` (D6): the 1.0.5 list or lane U.
- Detection across a restart of the app: a pair needs two readings of one run. App restarts last seconds; a restart of Windows resets `b`.
