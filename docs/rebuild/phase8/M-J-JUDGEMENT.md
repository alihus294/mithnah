<!-- The judge's merged plan of lane J, saved unchanged except the opening note about its own file. Approved with changes by ruling 854, which governs where they differ; the merged plan with those changes is M-J-PLAN.md. -->

## 12-line summary
1. Base: draft B (its two-bound detector, its full case table, and the wall not moving under a phone's time). Grafts from A: the plain wall stays quiet for small steps, the leaner protocol, 74 on the shared vector, and its never-silent fallback.
2. What the drafts actually disagree on is narrower than it looks. A's option (b) and B's absorption are the same arithmetic, `tiedMs -= moved`. They differ only on whether the wall asks afterwards and on how a sleep is told apart from a set.
3. Tied wall (disagreement 1): absorb silently, per ruling 591, only when the jump is judged with no sign of a suspend. Where suspend evidence is missing or unclear, fall back to A: absorb and ask (Doubt), never silent. A's option (a), where the tie follows Windows, breaks ruling 591.
4. Plain wall (disagreement 2): neither draft as written. Ask (Doubt) only when a judged step is 10 min or more either way, the stamp's own tolerance; log steps of 2 to 10 min. This closes the stamp poisoning (verified at `time_source.cpp:180-182`) and keeps the weekly time-service question away.
5. Sleep (disagreement 3): B's rule. Backward steps are always judged; forward steps only with no suspend evidence (`GetTickCount64` against QPC, plus WM_POWERBROADCAST). A's single signal would make a tied wall late by the length of the sleep.
6. Protocol (disagreement 4): two fields, not four. Required `dashboard.countdown` (bool), plus `prayer.reason` when `status` is `unavailable`, which mirrors the wall's existing `PrayerAvailability`. Drop `clockLevel` and `clock.trust`: the page would not read them. Under v=1 there is precedent for a required field (`supportContact`, c2dcc33). The page falls back to `clockWarning` when the fields are absent.
7. Item 69: both drafts agree. The shift is backwards only, and B's write-at-once is picked. Code catch: the shift must sit before the early return at `time_source.cpp:53`.
8. Item 70: both agree. One `countsDown()` beside `trustOf()`; B's extra conditions (no per-run wall, Windows after the build) are taken. Item 72: J supplies the fact (`Unset && windowsWall`) and the test; the sentence belongs to lane S1 (ruling 853).
9. Item 74 is J's under ruling 853(3). B misread "reading", which is the release name, not a lane. Use A's shared `prayerNames` vector. Midnight waits on lane K's 720p fit result.
10. `ClockHold::Jumped` (disagreement 6): not needed in J. Doubt already does not hold the update window in 1.0.3 (`integration.cpp:410-422`), so this is not a new exposure. Any change belongs to lane U.
11. Phases: P0 measures (CI step, then the owner's real PC). P1 builds 68 and 69 in core and can ship with sleep unmeasured. P2 adds the power events and the 72 fact. P3 does 70 and 71. P4 does 74. Only P1 and P2 hold the release.
12. Open for the director: silent absorption against M-G5 Phase 5's "marks unconfirmed", the 10-minute threshold for plain walls, the "time before" line, B's creep accumulator (I recommend dropping it), and Phase 5's "automatic retirement" (R3), which is unplanned. For the owner: the real-PC sleep and hibernate runs.

---

## 0. Evidence base
- No code has changed between the drafts' SHA and HEAD: `git diff --stat 9aefb40 61a9d4c -- core app remote tests` is empty, so every line cited in both drafts still holds.
- `readClock()` is at `core/time/time_source.cpp:118-132`. It computes `moved` (`:123`), sets `clockSet` (`:124`), and its only effect is `endPerRun()` (`:128`).
- `read()` advances the stamp whenever the reading is Trusted and the shown time is 10 min or more past the stamp (`:180-182`). So a forward set of 10 min or more on a plain wall moves the stamp at the next read. B's F9 (stamp poisoning) is confirmed.
- Test `aSetClockEndsNothingButAPerRunCorrection` (`tests/unit/time/test_time_source.cpp:765-781`) pins today's behaviour: the wall moves by the full set and only a backward set gives Doubt, through the stamp. This is the red test.
- `setZone` (`time_source.cpp:48-57`) returns early when there is no `zoneDiffMs`, when the saved time is absurd, or when zones are not tracked (`:53`). A plain wall with nothing saved never reaches past that line.
- `kLastSeenToleranceMs` is 10 min (`time_source.h:241`). `afterReload` turns a correction of 24 h or more into unconfirmed (`time_source.h:89`, ruling 378), so a large absorbed tie still asks at the next start.
- The update gates: `graceNow` gives no grace in Doubt or Unset (`integration.cpp:402-409`). `quietNow` holds only for Unset and LostAtRestart (`:410-422`, `core/update/quiet_time.h:48-52`).
- `phone_dashboard.cpp:177-192` maps Doubt and Unset to `clock_behind`. The wall already has `PrayerAvailability {UnavailableHere, NoData, ClockUnset}` (`app/wall/wall_state.cpp:29-37`).
- Schema: `Dashboard` and `prayer` are both `additionalProperties:false`. `Dashboard.required` already contains `supportContact`, added under v=1 (c2dcc33).
- The mock wall validates every frame the server sends against `ServerMessage` (`tests/e2e/harness/mock-wall.mjs:4-5,30-33`). `remote/server/schema_validator.*` exists. A new required field therefore has to land in the schema, the mock wall, the examples and the vectors in one commit.
- `core.js:349-357`: `timeUncertain`, `clockUnknown` and `prayerNotice` all read `clockWarning`.
- Rulings read: 377, 378, 546, 549, 554, 590, 591, 594, 597, 598, 601, 613, 614, 676, 695, 709, 732, 792, 802, 807, 853, 424, 456. Also M-G5-PLAN Phase 5 (`:446-450`, Q3 `:163-165`) and M-G5-JUDGEMENT `:88-90`.

## 1. The base and why: draft B
- **It answers the remit.** Ruling 613 says "general jump detection, for every wall, is 1.0.4". A leaves plain walls with no detection at all (its 2.2), and its R4 keeps a wrong forward set on a plain wall silent, as in 1.0.3. B covers every saved form.
- **Its sleep rule holds whatever Phase 0 finds.** Ruling 853(2) makes 68 hold the release, and the owner only "may later" run checks on real PCs. The design must therefore be safe with sleep unmeasured.
  - B's rule is: backward steps judged against a lower bound (QPC), forward steps judged only with no suspend evidence.
  - A's option (b) is explicitly conditional on Phase 0 showing that QPC counts across sleep (A 2.1, table row (b)). CI cannot produce that, because a runner cannot sleep. Without it, A's own table row "Resume, monotonic stops in sleep" leaves a tied wall late by the length of the sleep (under Doubt).
- **Its case table is complete and ends each row green or named** (ruling 592), including dead battery, firmware date, a set made together with a zone change, a set during a phone proposal, and a set during the trial.
- **B's errors, corrected in the merge:**
  - (a) Item 74 is assigned to J by ruling 853(3). "Reading" is the release name (rulings 853 and 424), not a lane.
  - (b) B's Phase 1 lists `declined_.reset()` on a jump. That contradicts B's own 2.4 and Q9, and ruling 554. Drop it.
  - (c) B adds `clock.trust` and `prayer.reason` and `clock.countdown`. The page would read only the last two.
  - (d) B asks on a plain wall from 2 min. That means a weekly question on an online PC that drifts about 17 s a day, and B's own R1 admits it.
  - (e) The creep accumulator. Its premise ("about once a second", B F6) is not what `wall_controller.cpp:118` does: the timer is `min(nextChangeMs, 60000)`, so pairs are at most 60 s and the cadence depends on the face. The accumulator adds state for a contrived case, and the weekly restart already resets it. Drop it.

## 2. The grafts from A
1. **The never-silent fallback for tied walls (A 2.1, option (b) with Doubt).** It is used whenever suspend evidence is ambiguous, in place of B's "forward detection off", which falls back to the tie following Windows: today's silent row of ruling 601.
2. **A plain wall stays quiet for small steps.** A's fewest-questions spirit, merged into a 10-minute threshold (section 3).
3. **The protocol is kept small.** One flat boolean on `Dashboard` (A's shape), plus B's `prayer.reason`; no trust field on the wire.
4. **Item 74 checked by a shared vector** (`prayerNames` in `vectors.json`, the pattern of ruling 404). B's new lint script is not used.
5. **A's tests** `aRepairedWindowsUnderANegativeTieIsNeverUnset` and `aSetClockQuestionSurvivesARestart`.
6. **A's plan to replace the test at :765 in place**, keeping the plain-wall half that is still true.

Not grafted:
- A's exemption "a tie within 2 min of Windows behaves as plain". Ruling 597 says k = 0 is allowed and distinct from plain, and under silent absorption the exemption buys nothing.
- A's option (a). It breaks ruling 591.
- A's "accept a late stamp write" for 69. B's write-at-once is the rule of rulings 597 and 614.

## 3. The merged foundation (one page)
**The signal.** For each pair of readings p→n inside one run:
- `step = ΔUTC − Δm`, where `m` is `Clock::monotonicMs()` (QPC).
- `suspended = S || (Δb − Δm ≥ 2 min)`. Here `b` is a new `Clock::sinceBootMs()` (GetTickCount64 on Windows, CLOCK_BOOTTIME on Linux, settable in FakeClock). `S` is set by `TimeSource::suspendSeen()`, which a native WM_POWERBROADCAST filter in `app/shell` calls.
- UTC only, so a zone or DST change is never a jump. The first reading of a run has no pair. `sinceBootMs` lives in `core/common`, so the existing raw-clock grep stays green.

**Judged.**
- `step ≤ −2 min`: always judged, asleep or not. Δm is a lower bound on real time.
- `step ≥ +2 min`: judged only when not `suspended`.
- A forward step across a suspend is not judged, and the wall follows Windows as today. That is the RTC's word; it is named in RESIDUAL-RISKS with ruling 594's line widened to "or asleep".

**What a judged jump does, by saved form.** In `readClock()`, after `endPerRun()`:
- **Tied wall, |step| ≥ 2 min:** `tiedMs −= step`; recompute `correctionMs` and `zoneDiffMs`; write with `keep(s, atOnce)`. The wall does not move (ruling 591).
  - Silent when judged with positive no-suspend evidence: `S` false and |Δb − Δm| < 2 min.
  - Absorbed and marked `unconfirmed` (Doubt) when the step is backward and a suspend was seen. This is A's never-silent fallback: real elapsed time is unknown, so the wall shows its best guess and asks.
  - If, after the step, Windows' own time is before the build, the write goes through the per-run invariant of ruling 546 (`time_source.cpp:271`). The wall keeps the phone's time for this run (`lostAtRestart`, so the scheduled restart is held). That per-run state must not be ended by the same pair that made it.
- **Plain or old wall, |step| ≥ 10 min:** set `unconfirmed` and write with `keep(s, atOnce)`. The result is Doubt with question Confirm, and the stamp freezes (R4), which closes the poisoning.
  - Steps of 2 to 10 min: log only (`event=time.jump kind=logged`).
  - The 10 min is the same tolerance the stamp already allows backwards (`time_source.h:241`).
- **Per-run wall:** `endPerRun()`, as ruling 613 has it.
- **Before the build:** Unset decides first, as today.
- **Never:** Unset because of a jump; touching the proposal timers (ruling 554); a second question while one is already up.

**What clears it** (all existing): «نعم» (`acknowledgeClock`), «وقت ويندوز صحيح» (`useWindowsTime`), or a phone time confirmed at the wall. Each is one write together with the stamp.

**Screens.** No new wall words for the jump: it uses the existing Doubt face, with the times kept, «الوقت غير مؤكد», no highlight, and `clock_behind` on the phone.

**Item 69.** In `setZone()`, before the early return at `:53`:
- On a plain wall, `d = shownAfter − shownBefore` at one reading. If `d < 0` and a stamp exists, the stamp moves by `d`.
- Never forward, never below the build. Written at once, under the first-run rule of ruling 732.
- A tied wall has `d = 0`. Because the stamp and the wall move together, the gap to any earlier backward set is preserved.

**Item 70.** `countsDown(TimeTrust, bool tiedAndKept)` sits beside `trustOf()`:
- Trusted gives true; Zone gives `tiedAndKept`; Doubt and Unset give false.
- `tiedAndKept` means tied, not per-run, and Windows after the build.
- Read by `wall_model.cpp:75` and `phone_dashboard.cpp`; neither derives it again.

**Item 71.**
- `Dashboard.countdown: boolean`, required; this is item 70's value.
- `prayer.reason: "clock_unset"|"not_here"|"no_data"`, required when `status` is `unavailable` (schema if/then), taken from `PrayerAvailability`.
- The page: `clockUnknown := prayer.reason === "clock_unset"`, `timeUncertain := !countdown`, and `prayerNotice` picks its sentence by `reason`. Each falls back to today's `clockWarning` rule when the field is absent.
- `clockWarning` stays as it is, for the banners. v stays 1.

**Item 72.** The selector is `trustOf == Unset && windowsWall`, for words only (ruling 807). The sentence comes from lane S1.

**Item 74.** `core/prayer/prayer_names.h` is the one table, with an optional `shortAr` for the wall's midnight cell. The page's `PRAYER_AR` is held equal to it through `vectors.json` `prayerNames`.

## 4. Phased build plan
- **Phase 0: measure (critical-builder; ci).**
  - `tests/integration/clock/clock_watch.cpp`, modelled on `tz_watch.cpp`. It logs QPC, GetTickCount64, QueryUnbiasedInterruptTime, UTC and the offset, plus WM_POWERBROADCAST and WM_TIMECHANGE.
  - A `time_jump_probe` (a real TimeSource with a MemoryTimeStore) prints its verdicts.
  - CI step "Clock set on the runner": `Set-Date` +5 min, −5 min, +30 s, +12 min, with w32time stopped and restored in `finally` (the pattern of `ci.yml:808-897`). `tools/ci/check_clock_set.py` judges it, with no `continue-on-error`.
  - **What CI proves:** the signal on real Windows Server; that QPC and GetTickCount64 agree when nothing sleeps; the verdicts by form; and that a set of under 2 min does nothing.
  - **What only a real PC can show** (an owner offer, the pattern of ruling 677; Windows 7 and Windows 10 or 11): sleep for 10 min, hibernate overnight, hibernate with the power pulled. That run decides whether the silent path is backed by evidence on each Windows.
  - **Phase 1 does not wait for the real-PC run.** The design is safe either way. The record states that this evidence is not from CI.
- **Phase 1: core, items 68 and 69 (critical-builder, critical-reviewer). This holds the release.**
  - `core/common/clock.{h,cpp}`: `sinceBootMs`; FakeClock gets `sleepMs(ms, monotonicCounts, bootCounts)` and `setSinceBoot`.
  - `core/time/time_source.{h,cpp}`: the detector, `suspendSeen()`, `countsDown()` and `TimeReading::tied`, the stamp shift in `setZone`, and the header table and README.
  - `file_time_store`: a `shiftLastSeen` written at once.
  - Red-first commits, named in the messages.
- **Phase 2: app (critical-builder for the integration; builder for settings).**
  - `app/shell/power_events.{h,cpp}`, installed once by the integration.
  - `wall_model.cpp:75` reads `countsDown`.
  - The 72 selector in settings, with S1's sentence.
  - `test_int_app`: a jump while the wall runs, a jump during the trial, and a jump during a pending proposal through the real server.
- **Phase 3: items 70 and 71, the protocol and the page (critical-builder for the server, builder for the page; critical-reviewer reads the vectors). Rides.**
  - The schema, `phone_dashboard.cpp`, `core.js`, the mock wall, fake_wall and testhost, the examples, and `vectors.json` (`clockDoubt`, `prayerUnavailable`; the ruling 695 row flipped to its exact result).
  - Validated by `validate.mjs`, `test_protocol_vectors.py`, `test_int_remote`, the e2e unit tests, and Playwright at 360 px and 130/200 %.
- **Phase 4: item 74 (builder, reviewer). Rides.**
  - Lands after lane K's 720p fit of «منتصف الليل», and with S1 so that the goldens are redone once (ruling 424).
- **Docs.** RESIDUAL-RISKS ح:
  - The ruling 601 row narrowed to: across a restart, Windows off, a wrong time confirmed, and a forward step across a suspend.
  - The ruling 613 sleep row rewritten from the measurement.
  - The place-correction row (ب) closed.
  - A new line for the drift a tied wall keeps after absorption (B's R4).
  - The UX-D6 row in FINAL-TABLE.

## 5. Red/green tests that must exist
"Red" means the test fails at 61a9d4c.

**Core: `test_time_source.cpp`**
- `aSetClockEndsNothingButAPerRunCorrection`: replaced. The plain ±3 h half becomes the next test; the tied half is split out.
- `aStepOfTenMinutesOnAPlainWallAsksOnce`: forward and back. Red.
- `aStepUnderTenMinutesOnAPlainWallOnlyLogs`: 2 to 10 min; the stamp is not poisoned within the run.
- `aForwardSetOnAPlainWallFreezesTheStamp`. Red.
- `anOperatorSetUnderAPhoneTimeIsAbsorbedBothWays`: ±3 h, the wall unmoved, Trusted. Red.
- `aTimeServiceStepUnderAPhoneTimeIsAbsorbed`. Red.
- `aRepairedWindowsUnderANegativeTieIsNeverUnset` (from A).
- `aSetBelowTheBuildUnderAPhoneTimeKeepsTheTimeForThisRun` and `…AndEndsWhenWindowsIsPutRight` (ruling 546 invariant; ruling 613).
- `aSuspendIsNeverAJumpForward`: one test per evidence path (S; Δb − Δm; both).
- `aClockBehindAfterAResumeAsksAndIsNotSilent`: tied and plain.
- `daysOfHibernationAskNothingAndShowTheNewDay`.
- `aSmallSetAsksNothing`: ±119 s, every form.
- `aZoneChangeIsNotAJump`, `aSummerTimeSwitchIsNotAJump`, `aClockAndZoneSetTogetherAskOnce`.
- `aConfirmedPhoneTimeIsNotAJump`.
- `aJumpLeavesAPendingProposalToItsOwnRules`; the existing `theQuietWindowEndsOnTimeWhateverHappensToWindowsClock` stays green.
- `aSetClockQuestionSurvivesARestart`: the memory store and the file store, with `"unconfirmed": true` on disk at once; readable by the 1.0.2 parser fixture.
- `aJumpBeforeTheFileIsReadStaysAsked` (B's R5).
- Item 69: `aCorrectedPlaceThatMovesAPlainWallBackAsksNothing` (red), `aCorrectedPlaceNeverMovesTheStampForward`, `aCorrectedPlaceLeavesAnEarlierBackSetAsked`, `aCorrectedPlaceWithNothingSavedStillShiftsTheStamp` (the `:53` catch), and `theStampShiftIsOnDiskBeforeSetZoneReturns`.
- Item 70: `aPhoneTimeUnderAZoneWarningCountsDown` (red), `aPlainWallUnderAZoneWarningDoesNot`, `aPerRunPhoneTimeUnderAZoneWarningDoesNot`.

**Other tests**
- `test_settings_ui`: `theUnsetFromASavedTimeSaysTheShownDate` (red), and the 1280x720 test of ruling 792 extended.
- Protocol: vector rows for `countdown` and `reason`; the ruling 695 row flipped; the page tolerates absent fields; an old page ignores the new fields (e2e).
- `test_prayer_names` and the `prayerNames` vector, run from C++ and from `core.js`.
- `test_int_app`: `aJumpDuringTheTrialStillTurnsHealthy`.

## 6. Risks
1. **The silent absorption is only as good as the suspend evidence.** It fails only if QPC stops in sleep, GetTickCount64 also stops, and no broadcast arrives, all at once. In that case the wall is silently late by the length of the sleep. GetTickCount64 is believed to count across sleep, and the launcher already relies on it (`core/update/arming.h:9-11`), but that is unmeasured here.
2. **A tied wall keeps the drift since the phone set it** after absorbing a time-service step (B's R4). `windowsWall` and `useWindowsTime` are the cure by hand; it gets a named line.
3. **A failed absorption write followed by a power cut** gives `O_new + tied_old` at the next start: silent for a forward set (the shape of ruling 614). It gets a named line. A tie of 24 h or more still asks at the next start (`time_source.h:89`).
4. **A plain-wall step of 2 to 10 min is only logged.** A wrong small forward set then moves the stamp at the next Trusted read, as in 1.0.3.
5. **Wire change.** A cached 1.0.4 page against a rolled-back 1.0.3 wall depends on the fallback. Every schema consumer must change in one commit, because the mock wall validates outbound frames.
6. **Not detectable, unchanged:** a set made while the app is closed; UTC moved forward with Windows off; a wrong time confirmed at the wall (the rows of ruling 601).
7. **Not new:** a Doubt wall can restart for an update inside a wrong-time window (`integration.cpp:410-422`). Under the 10-minute plain threshold that exposure grows only slightly.

## 7. Open questions
**For the director:**
- **D1.** Tied walls: silent absorption (ruling 591, B) against M-G5 Phase 5's "marks unconfirmed". The recommendation is silent with evidence, and Doubt when the evidence is ambiguous.
- **D2.** Plain walls: the 10-minute threshold (recommended), against 2 min (B), against never (A).
- **D3.** The in-run "time before" line for a plain-wall jump (B's `wallBefore`, with no button). The recommendation is to defer it unless D2 lands at 2 min.
- **D4.** Drop B's creep accumulator (recommended).
- **D5.** M-G5 Phase 5's "automatic retirement" (R3) is in neither draft. Name it out for 1.0.4 or plan it.
- **D6.** `ClockHold::Jumped`: not built in J. If wanted, it goes to lane U as "Doubt within the run holds Scheduled".
- **D7.** `prayer.reason`: confirm it as the field of its own named by ruling 695 (recommended), or settle for inferring the clock cause from the trust level.
- **D8.** A first-run PC with nothing saved: the jump's Doubt waits for the hourly flush (ruling 732). Accept it or make an exception.
- **D9.** Item 74's order behind lane K's fit result and S1's goldens.

**For the owner:**
- **O1.** Running the sleep, hibernate and power-pull measurement on a real Windows 7 and Windows 10 or 11 PC. It is not required to ship, but it is the only evidence behind the silent path.
- **O2.** The wording of item 72's sentence, through S1. The wall's word «وقت الجهاز» was fixed by ruling 684 (cited from draft A; I did not re-read that ruling).

**Unverified, both drafts:**
- What QPC and GetTickCount64 do across S3 and S4 on Windows 7 to 11.
- That WM_POWERBROADCAST reaches a Qt top-level window on Windows 7.
- That `Set-Date` with w32time stopped works on the GitHub runner.
- When w32time slews rather than steps (`MaxAllowedPhaseOffset` on a standalone PC). This bears on how often a plain wall would ask.