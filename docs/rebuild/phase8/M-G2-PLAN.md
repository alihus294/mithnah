<!-- Recovered 2026-12-21 from the design meeting's workflow journal (wf_c5bcb967); the original lived only in a scratch folder. Text unchanged except machine paths. Approved by ruling 382. -->

# M-G2 final plan: the wall layout (merged; design only)

I edited, built and committed nothing in the repo. Every claim below was re-checked against `rebuild` @ b31998e. The figures come from a Python copy of `layoutAt` that I calibrated against today's code; it reproduces the effective scale of 1.096, clock 9.6 %, times 3.0 % and strip 10.0 % at 1080p with the strip. The model is `(scratch folder) mg2merge/m3.py`, and `m.py` holds the model of today. **The model is not the proof.** The real-layout tests in §6 are.

**Metric.** Ink height is the ink of the digit ١ (0.568 em) for times and the clock, and of ا (0.671 em) for words, as a % of window height. The audit measured whole ink boxes, which come out about 1.10× larger: 10.6 % and 3.3 % there are 9.6 % and 3.0 % here.

---

## 0. Corrections to the judge and the drafts (re-checked)

1. **The judge's yield order was wrong.** It put the upcoming-strip hide before the secondary text shrinks. That order hides the strip on the everyday screen: at 'كبير' with the strip, the layout only fits once secondary text shrinks a little (1.25 → 1.08). The strip now hides only after the secondary roles reach their floors (§3).
2. **"Secondary roles down to 30 design px floors" is wrong twice.**
   - Several roles are already below 30 at scale 1.0: NextLabel, EventKind and EventDays are 26, EventMeta is 22 (`app/wall/wall_layout.cpp:23-28`). Their floor is their scale-1.0 size.
   - In the corner case "event today + 2-3 warnings (+ banner)", the floors cannot all hold. Secondary text then goes below them, as it does today, and stays no smaller than today's figures. Draft B's R-f ("20 px for every role") is therefore dropped.
3. **Clock rule.** Neither of the drafts' options is the best one. Measured over 10,368 layouts × 3 scales, the minimal change wins: **keep 150 everywhere, and let the clock dip to 132 only as a late emergency step, before the times yield.**
   - With that rule: 0 degraded layouts, 0 text-size failures and 0 hierarchy failures. The everyday clock is unchanged at 9.6 %.
   - Pure 150 (no emergency): 144 triples fail the text-size step, in the banner + warnings corner.
   - B's 132 everywhere: the everyday clock drops to 8.5 %.
4. **The x-large width cap is 104.6 design px (5.5 %), not 107.5 (5.65 %).** B's 107.5 needs its cell-geometry change (R-k), which is deferred. With today's geometry the inner cell is (1728 − 64)/5 − 20 = 312.8 design px, and 312.8 / 2.99 em = 104.6. That is still above the x-large floor of 92.5.
5. **"The setting visibly changes the times" (≥ 1.10× per step) holds by the sweep, not by construction.** The x-large floor (92.5) equals the 'large' target (92.5), so the order of the ladder is what makes it hold.
6. **`eventToday` already exists in the state as `EventLine::today`** (`app/wall/wall_state.h:42`). Only `LayoutInput` lacks it (`wall_layout.h:34-47`).
7. **The 0.6 suffix needs a data change that neither draft listed.** `PrayerCell::time` is one string, "٠٥:١٢ ص" (`wall_state.h:18`). It is built at `wall_model.cpp:80,101`, from the split at `wall_format.cpp:20`.
8. **Confirmed claims.**
   - 1366×768 is height-bound: unit 0.7111 = 768/1080. So 1080p, 1366×768 and 720p give the same percentages.
   - Shahadah contrast: accent on the next cell 2.57:1, accentBright 3.65:1. B's `#d98a8a` gives 4.69 on raised@85 %, and `#e6a6a6` gives 6.12.
   - The faded pill is 3.7-3.8:1 at 0.45 opacity and 6.7-6.9:1 at 0.70 (flat backgrounds).
9. **`test_wall_layout.cpp:136` (`>= 1.09`) goes red.** The model gives a secondary scale of 1.08.
10. **B14 is confirmed by `tests/visual/wall/golden/normal-1920x1080.png`.** ١٠:٠٠ reads as a ١ followed by near-identical diamonds, because the colon dots and the zeros have the same shape. Spacing alone does not separate identical shapes.

---

## 1. Decisions

- **D1. Two scales instead of one** (Draft A's mechanism, generalised; there is no new allocator module).
  - `secondaryScale` s applies to every role except the five times.
  - `timesScale` r applies to CellTime.
  - Both start at the operator's setting S.
  - The clock's size cap uses S, not s. Today it uses `scale_` (`wall_painter.cpp:279`).
- **D2. The times role.**
  - CellTime goes 52 → **74** design px (`wall_layout.cpp:32`). CellName goes 30 → **34** (`:31`).
  - Per-setting times floor: 74·(1 + 0.5(S − 1)) = **74 / 83.25 / 92.5**.
- **D3. All five times share one px.** It comes from one reference fit of "٠٠:٠٠" plus a ص suffix at 0.6 of the digit size, using the widest digit the way `referenceClockPx` does (`wall_painter.cpp:263-303`). For 24 h it is "٠٠:٠٠" with no suffix.
  - The five names share one px: the minimum over the five fixed names, as the dates do (`:244-245`).
  - The suffix is its own run, baseline-aligned, at 0.6 size.
  - CellTime's band below the baseline goes 0.42 → about 0.25 em (an assumption; the overflow test proves it).
- **D4. Five cells at every size.** This rests on B11, which must be merged into `rebuild` first.
- **D5. The upcoming strip may hide when space runs out. The strip is never hidden on the event's own day.**
- **D6. Kept from today:**
  - the 31 design px floor for location and warnings (`wall_layout.cpp:14-20`);
  - rulings 84 and 110 (row order);
  - the 8 design px drift margin;
  - geometry pure in `LayoutInput`;
  - the overflow check;
  - exact goldens in the pinned environment only;
  - Regular weight and no synthetic bold;
  - `theme::textScaleFactor` (`test_app_theme.cpp:56`);
  - today's cell geometry. B's R-k (margins 96 → 72, gap 16 → 12, pad 10 → 12) is deferred.
- **D7. Deferred to a follow-up, as owner picture calls:**
  - stacked 4:3 mode (R-e stacked);
  - the two-line next block (R-d);
  - the one-line event strip;
  - B's contrast-render test;
  - the cell geometry change (R-k).

---

## 2. Numeric spec (targets; ink % of height)

**16:9.** These apply to 1920×1080, 1366×768 and 1280×720 alike. The layout is 12 h, with location, no banner and no logo. Cells read **today → proposed** at 'كبير' (1.25), except the times, which list n / l / xl.

| Strip | Warnings | Clock | Five times n/l/xl today → proposed | Names | Next name (label, countdown) | Dates | Warning rows | Event title / strip box | Yielded at 1.25 |
|---|---|---|---|---|---|---|---|---|---|
| off | 0 | 13.0 → 11.5 (n 14.7, xl 9.6) | 2.7/3.4/3.7 → **3.9/4.9/5.5** | 2.3 → 2.6 | 3.3 → 3.3 (2.0, 3.0) | 2.3 → 2.3 | – | – | none |
| off | 3 | 9.6 → 9.6 | 2.6/2.6/2.6 → **3.9/4.9/5.5** | 1.8 → 1.9 | 2.5 → 2.3 (1.6, 2.1) | 1.8 → 1.9 | 1.9 (31 floor) | – | tile, secondary |
| on | 0 | 9.6 → 9.6 | 2.7/3.0/3.0 → **3.9/4.9/5.5** | 2.0 → 2.3 | 2.9 → 2.8 (1.7, 2.5) | 2.0 → 2.0 | – | 1.8 → 1.7 / 10.0 → 9.9 | tile, secondary (s = 1.08) |
| on (upcoming) | 3 | 9.6 → 9.6 | 2.0/2.0/2.0 → **3.9/4.9/5.5** | 1.4 → 1.9 | 1.9 → 2.3 | 1.4 → 1.9 | 1.9 | 1.2 / 7.6 → **hidden** | secondary, strip hidden |

**Five-times ink in px, n / l / xl:**

| Size | Proposed | Today |
|---|---|---|
| 1080p | 42 / 53 / 59 | 30 / 32 / 32 |
| 1366×768 | 30 / 37 / 42 | 21 / 23 / 23 |
| 720p | 28 / 35 / 40 | 20 / 22 / 22 |

**1024×768 (4:3).** The unit is width-bound (0.533), so there is more design height. The layout fits at its targets.

| Case | Clock | Times n/l/xl | Names | Next name | Dates | Warnings | Event title / strip |
|---|---|---|---|---|---|---|---|
| Strip on/off, 0 or 3 warnings | 13.8 (strip + 3 warnings: 11.4) | 2.1/2.6/3.1 → **2.9/3.6/4.1** (22/28/32 px) | 1.7 → 2.0 | 2.4 | 1.7 | 1.4 | 1.5 / 8.3 |

Without stacked mode, 4:3 times stay below the 16:9 percentages. That is open question Q6.

**Worst corner: banner + logo + 3 warnings.**
- *Upcoming event, 16:9:* the strip hides, gaps tighten, and the times keep their targets: 3.9 / 4.9 / 5.5.
  - The clock is 9.6 % (8.9 % at xl, on the emergency step). Today: times 1.7 %, clock 8.9 %.
  - Names and dates are 1.9 %, which is 20 px font at 720p. Today they are 1.1 %.
- *Event today, 16:9:* the strip must stay.
  - The clock goes to 132 (8.5 %).
  - The times keep their floors: 3.9 / 4.4 / 4.9 % (28 / 32 / 35 px at 720p).
  - Secondary text goes below its soft floors: dates 1.2-1.3 %, about 13-14 px font at 720p. Today's figure is 1.1 % (no worse).
  - The strip box is 7.2-7.5 %.

**Invariants over 18 sizes × every combination of event (none / upcoming / today), 0-3 warnings, banner, logo, location and 12/24 h × 3 scales (modelled):**
- 0 layouts degraded.
- The times are never below their per-setting floor.
- Location and warnings are never below 31.
- Clock ≥ 1.4 × times in every layout.
- times(1.25) ≥ 1.10 × times(1.0) and times(1.5) ≥ 1.10 × times(1.25) in every layout.
- The clock goes below 150 only with a banner + 3 warnings at x-large, or with an event today + 1-3 warnings.

---

## 3. Priority when space runs out (one ordered ladder)

`computeLayout` walks a constexpr list of stages. Each stage interpolates between two knob settings. The function bisects inside the first stage whose fully-yielded end leaves the clock its minimum. This is still one bisection, over at most about 9 stages of up to 30 steps; today it is 15 full layouts.

| # | Stage | What yields | Limit |
|---|---|---|---|
| 0 | Clock | the flexible area | down to 150 design px |
| 1 | Tile band | hidden | – |
| 2 | Secondary text | s from S down | each role to its soft floor: masthead 36, dates 30, countdown 30, next name 34, salawat 30, banner 30, cell names 30; 26/22 roles at their 1.0 size; location and warnings at their hard 31 |
| 3 | Upcoming strip | hidden (only if `!eventToday`); stages 1-2 restart from the targets with no strip, which is the give-back | – |
| 4 | Compaction | row gaps 8 → 5 design px; next-block padding 36 → 18 | – |
| 5 | Clock emergency | `emergency = true` | 150 → **132** |
| 6 | Five times | r from S down | per-setting floor 74 / 83.25 / 92.5. **Never below.** |
| 7 | Soft floors off | secondary s goes from 1.0 down to 0.5 (today's `kLowestTextScale`), no soft floors; location and warnings stay ≥ 31; `crowded = true` | – |
| 8 | Degraded | outside the tested domain only: `degraded = true`, logged once; the clock gets what is left; the times stay at their floor | – |

**What never yields:** the times' floor, the 31 floor, the row order, the drift margin, five cells, and the strip on its own day.

**Known side effects:**
- At the default size with the strip, the decorative tile band is hidden (stage 1).
- At x-large, secondary text is slightly smaller than at large: s = 1.05 against 1.08.
- Both are shown in the pictures (§5).

---

## 4. How the text-size setting acts

- The setting S sets the targets of every role.
- The five times get 74·S, capped only by the cell width: 104.6 design px at 12 h (5.5 %), 142 at 24 h.
- Only stage 6 can lower the times, and never below 74·(1 + 0.5(S − 1)).
- Visible result at 16:9 in every everyday case: **3.9 / 4.9 / 5.5 %**. Today 'كبير' and 'كبير جداً' are identical (B9 fixed).
- Secondary text follows S as far as stage 2 allows.

---

## 5. Picture plan (owner compares today against the proposal at 1080p and 1366×768; 720p also rendered)

**"Before" goldens.** Phase 1A adds the scenes **at the end** of `extraScenes()` (`tests/visual/wall/wall_scenes.cpp:39-84`), so the existing goldens named by position (`test_wall_golden.cpp:77-79`, `sizes[i % 3]`) keep their names. Each new scene carries an explicit list of sizes (`wall_scenes.h:24`, `goldenSize` becomes `QVector<QSize> sizes`). The "before" pictures are committed on post-B11 code.

| Scene | Sizes | Proves |
|---|---|---|
| normal (existing: 10:00, upcoming strip, 1.25) | 3 | B8, B14 at ١٠:٠٠, everyday clock cost, tile band |
| noevent (`hasEvent = false`) | 3 | rows without the strip |
| textsize-normal (1.0) and textsize-xlarge (1.5) | 3 each | B9: three settings side by side |
| warnings3 (3 warnings + logo + upcoming event) | 3 | B10 and the strip hide |
| worst (banner + logo + 3 warnings + event today, 1.5, 12 h) | 3 | emergency clock and soft floors |
| next-sunrise (between fajr and sunrise) | 3 | B16 |
| shahadah, wiladah, eid (existing) | 3 | B13 |
| normal-1024x768 | 1 | 4:3, for information |
| menu-faded (Phase 3 only, painted by `shell::paintMenuPill`) | 3 | B15, D20 |

That is 22 new goldens (about +5 MB). The 17 existing goldens change in Phase 3.

**Compare sheets: new `tests/visual/wall/test_wall_compare.cpp`.**
- It is skipped unless `MITHNAH_WALL_COMPARE=1`.
- It writes `<scene>-compare.png` to the temp folder, laid out as «اليوم» | «المقترح», using `git show <phase1A>:…png` for the left side. These sheets are never committed.
- It also renders variants for the owner's choices, through test-only parameters:
  - `LayoutInput::clockMinDesignPx` / `clockEmergencyDesignPx` (defaults are the constants) for Q1;
  - `WallPainter::setClockColonStyle(Plain | SpacedDim)` for Q5.
- No golden ever uses a variant.

---

## 6. Phases (disjoint files per builder; tiers are suggestions for the director)

### Phase 0: gate
- B11 is merged into `rebuild`. Today `kNarrowBelowPx` is still at `wall_format.h:46-48`, with its uses at `wall_layout.cpp:62,156` and `wall_painter.cpp:472-473`, and no v1.0.1 or v1.0.2 tag exists.
- The director rules on Q1-Q4.
- No phase starts before both.

### Phase 1: three builders in parallel; each lands alone; wall goldens byte-identical

**1A. Scenes and "before" goldens.** Builder: Sonnet high.
- Files: `tests/visual/wall/wall_scenes.{h,cpp}`, `tests/visual/wall/test_wall_golden.cpp:76-82`, new PNGs in `golden/`.
- Proof: the existing 17 PNGs are untouched in the diff.

**1B. Measurement hook and the tests that will fail.** Builder: Sonnet high.
- `app/wall/wall_painter.cpp:131` records CellName and CellTime as well as Location. After `:313`, add `recordPx(TextRole::Clock, px)`. Proof: every golden stays byte-identical.
- New in `tests/unit/wall/test_wall_readable.cpp`, after `:88`:
  - `theTextSizeChangesTheFiveTimes`: `lastPx(CellTime)` must grow ≥ 1.10× per step at 1080, 1366 and 720, with the strip and 0 warnings. Red today: 1.25 = 1.5.
  - `theFiveTimesKeepTheirFloor`: 0-3 warnings × banner × logo × each scale × event today or upcoming. Requires ≥ round(floor·u·…) − 1 px. Red today: about 20 px at 720p.
  - `theClockStaysTheBiggest`: clock px ≥ 1.4 × CellTime px. A guard; green today.
- The two red tests land with `QEXPECT_FAIL(…, "M-G2", Continue)`, so CI stays green and the red is on record. Phase 3 removes the `QEXPECT_FAIL`, which turns them green.

**1C. Menu pill refactor and D20.** Builder: Haiku high (focused-builder).
- `app/shell/floating_menu.{h,cpp}`: add pure `shell::menuPillRect(QSize)`, which is today's 280×96 at `space::k5`, bottom-left (`:158-163`).
- Add `shell::paintMenuPill(QPainter*, QRectF, const Palette&, const Metrics&, bool faded)`, moved unchanged from `:165-174`. `relayout` and `paintEvent` call both.
- D20: the faded opacity at `:170` goes **0.45 → 0.70**.
- The cursor hide (`main_window.cpp:44-52`) is kept.
- Test (shell unit test): `menuPillRect` stays inside the window; the faded label is ≥ 4.5:1 over bgBase for all four palettes.

### Phase 2: three builders in parallel, disjoint files, no change of pixels

**2A. Layout core.** Builder: Opus medium. This work does not land alone; it feeds Phase 3.
- **First commit, the frozen header** (`app/wall/wall_layout.h`):
  - `LayoutInput` gains `bool eventToday`, `double clockMinDesignPx = kClockMinDesignPx` and `double clockEmergencyDesignPx = kClockEmergencyDesignPx`.
  - `WallLayout` gains `double timesScale`, `bool eventHidden`, `bool emergency`, `bool crowded`, `bool degraded` and `QRectF menuPill`. `textScale` (`:52`) is kept and means the secondary scale.
  - `narrow` goes with B11.
  - `RoleSpec` gains `softFloor`, next to the hard `minDesignPx`, and `designAt(scale, bool softOn)`.
  - New constant `kClockEmergencyDesignPx = 132`. `kClockMinDesignPx = 150` stays (`:75`).
- **`app/wall/wall_layout.cpp`:**
  - role values (`:31-32`) and soft floors (`:18-37`);
  - `layoutAt(in, Knobs)` with Knobs {s, r, tile, event, gap, nextPad, softOn}: row heights at `:50`, `:81-153`, the prayer row at `:117-118` uses r and the new time band, the strip at `:122-126`, the next block at `:132-134`;
  - the stage ladder in `computeLayout` (`:175-197`);
  - B15: `corners[2]` empty (`:168`), `L.menuPill = shell::menuPillRect(size)`, the salawat side = max(sideCorner, pill.right + 16u), the bottom stack ends above `min(salawat.top, menuPill.top)`, and `zones()` (`:42-46`) includes `menuPill`.
- **`tests/unit/wall/test_wall_layout.cpp`:**
  - Extend `cases()` (`:18-31`): add the restoreWarning bit, eventToday, 12/24 h and the 18 sizes of §2.
  - `:114-147`: the clock rule becomes "clock ≥ 150, or ≥ 132 with `emergency`, only in the named corners". The `>= 1.09` assert at `:136` becomes "`timesScale == S`, and `textScale >= 1.0` at 1.25 with the strip". The crowded case at `:137-147` becomes "`!degraded`".
  - `:149-169` `reportEffectiveScales` becomes "`timesScale` floors strictly increasing; ≥ 1.10 step".
  - New tests:
    - `theStripStaysOnItsDay`;
    - `theUpcomingStripYieldsAfterSecondaryText` (3 warnings at 720p gives `eventHidden`; 0 warnings never);
    - `neverDegradedInDomain`;
    - `menuPillIsAZoneAndTheCornerYields`;
    - `fiveCellsEverywhere`.
  - Kept: `zonesStayInsideAndNeverOverlap` and `theRestoreWarningIsTheTopmostWarningRow`.

**2B. State data: B16 and the suffix split.** Builder: Sonnet high. Starts after the 2A header commit.
- `app/wall/wall_state.h:15-22`: `PrayerCell` gains `QString digits, suffix`, also added to `operator==`. `time` stays until Phase 3. `WallState` gains `QString nextLabel`.
- `app/wall/wall_state.cpp`:
  - add `nextLabel` to the diff group at `:22`;
  - `layoutInputFor` (`:33-48`) sets `in.eventToday = s.hasEvent && s.event.today`.
- `app/wall/wall_model.cpp:80-122`: fill `digits` and `suffix` from the `wall_format.cpp:20` split. `nextLabel` is «الصلاة القادمة» for fajr, dhuhr and maghrib, and `strings::nextTimeLabel()` for sunrise and midnight.
- `app/wall/wall_strings.{h,cpp}`: add `nextTimeLabel()` (wording per Q4) and add it to the coverage list at `:70-72`.
- Tests:
  - `test_wall_model.cpp`: between fajr and sunrise the label is the new one; `digits` + `suffix` rebuild `time`.
  - `test_wall_strings.cpp`.
  - The state diff test: `nextLabel` repaints `kGroupNextBlock`.

**2C. B13 text tokens.** Builder: Haiku high.
- `app/theme/tokens.h:31-39` and `tokens.cpp:34-62`: add `accentText` and `accentBrightText`. For normal, wiladah and eid they equal `accent` / `accentBright`. For shahadah they are **`#d98a8a` / `#e6a6a6`**.
- Ornaments keep `accent` and `accentBright`.
- Test in `tests/unit/app_shell/test_app_theme.cpp` after `:52`: for all four palettes, both text tokens are ≥ 4.5:1 on bgBase, on bgSurface@60 % over bgBase, and on bgRaised@85 % over bgBase. Red before the tokens exist; today's shahadah values give 2.57 and 3.65.

### Phase 3: integration. One builder (Opus medium) on one branch, merging 2A + painter + goldens together

**`app/wall/wall_painter.{h,cpp}`:**
- `scale_` (`:548-552`) becomes the secondary scale. The caps at `:86` and `:279` (clock cap uses S) and `:395`, `:424`, `:527` use the right scale per role, with `softOn` from the layout.
- `paintRow` (`:474-499`):
  - five cells from `c.digits` / `c.suffix`;
  - one shared time px from the reference fit (D3);
  - the suffix as its own run at 0.6;
  - one shared name px;
  - remove the narrow filter at `:472-473` (if B11 has not already).
- `:340` draws `s.nextLabel` in `accentBrightText`.
- B13 text call sites move to the text tokens:
  - `accent` → `accentText` at `:340`, `:411`, `:419` and `:456`;
  - `accentBright` → `accentBrightText` at `:233`, `:255`, `:320`, `:364`, `:457`, `:496` and `:503`.
  - The ornaments at `:163-197`, `:221`, `:258`, `:342-343`, `:386`, `:407`, `:431`, `:439`, `:459`, `:488`, `:491`, `:521` and `:524` keep their tokens.
- B14 (both styles built, the owner picks the default):
  - `paintClockZone` (`:306-335`) draws HH, colon and MM as three explicit runs placed left to right, with 0.12 em spacing at each side of the colon.
  - The `SpacedDim` style draws the colon in `accentText` at about 70 %.
  - **No space characters inside the time string.** With them, the AN digit runs reorder at RTL level 1 and ١٠:٠٠ shows as 00:10.
  - The width still comes from `referenceClockPx`.
- `lastPx` is recorded for every role.

**Other files:**
- `app/wall/wall_widget.cpp:141-149`, only if a rect name changes.
- `tests/visual/wall/wall_scenes.cpp` `render()` paints the faded pill on every scene.
- `test_wall_readable.cpp`: remove the `QEXPECT_FAIL`s.
- New `theFiveTimesShareOneSize`.
- New clock-runs order at 10:00: hours ink left of the colon ink, left of the minutes ink (the digits read left to right on the screen, bidi rule W4, as the B14 item above places them), with a colon gap ≥ 0.1 em. (Amended in place after the Phase 3 review, minor m1: the first wording had the sides reversed.)
- `tests/visual/wall/test_wall_overflow.cpp:19`: add 1280×1024 and 1600×900, the new scenes, and `--:--` in cells. Proves the 0.25 em band.
- New `test_wall_compare.cpp`.
- Delete `PrayerCell::time` once nothing reads it.

**Goldens.** Phase 3 is the **only** phase that runs `MITHNAH_UPDATE_GOLDENS=1`, in the pinned Linux environment (/.dockerenv). The overflow list must be empty.

### Phase 4: owner pictures and record (main session)
1. Send the compare sheets at 1080p and 1366×768. The owner answers Q1, Q4 and Q5, and Q6 for later.
2. Apply the answers. Only a constant or a default style changes, so re-render only.
3. Full `ctest`.
4. Merge Phase 3 as one change.
5. Update rows B8, B9, B10, B13, B14, B15, B16 and D20 in `docs/rebuild/phase8/UX-AUDIT-TABLE.md`.

**Order:** 0 → 1A ∥ 1B ∥ 1C → 2A (header first) ∥ 2B ∥ 2C → 3 → 4. One writer per file.

---

## 7. Minors

| Item | Decision | Where |
|---|---|---|
| B13 | text tokens | 2C, 3 |
| B14 | explicit runs; the colour or dim variant is the owner's pick | 3, Q5 |
| B15 | the pill owns the bottom-left corner | 1C, 2A |
| B16 | next label names a time, not a prayer, for sunrise and midnight. **Moved to 1.0.5 with Q4 and row 22's card half (ruling 871 A):** 1.0.4 gets no new string; 2B's `WallState::nextLabel` stays, always «الصلاة القادمة», so no test or picture changes by it | 1.0.5 |
| D20 | faded pill at 0.70 | 1C |
| Row 26 | kit buttons centre their label by its ink. **Moved to 1.0.5 (ruling 870 rule 8: not green after one fix round):** ci 50734440600 missed by 1.5 px (centred by `inkSpan`, «نعم، استعادة» at large 1920x1080: ink 110..158 in 100..171); after the visible-ink fix (e4ece4c6) ci 50748138006 failed the test's own ink check (`bottom - top < inner.height() - 4`, «إلغاء»). Code and test reverted; D19 stays. In 1.0.5 the same row covers usb_prompt's buttons (`shell::drawCentered`, lane C) | 1.0.5 |
| Row 20 (2G) | the toast clear of the pill and of the block below it. **Moved to 1.0.5 whole (ruling 871 B):** the pill half (left edge ≥ 16 design px right of the pill, width cap) was built and reverted (9ec7569b) because the four-line toast at x-large starts above the next block at 1920x1080 and 1280x720 at 1.0.3's width too; the keep-clear-below interface and Test A come with it in 1.0.5 | 1.0.5 |
| B17 | **closed, no bold**: a bold file is a font-policy change (`app/fonts/font_set.h:27`); synthetic bold changes ink bounds (`app/text/text_style.h:34-35`); the times grow about 63 % at the default. Reopen only if the owner calls them thin. | – |
| B11 | kept and tested, owned by 1.0.2 | – |

---

## 8. Rules this plan changes (each needs a director ruling)

- **R1. Clock minimum.** 150 stays. New emergency step to 132, after compaction and before the times, only in the named corners (`wall_layout.h:73-75`; work order `docs/rebuild/phase4-6/Step3-4-2.md:82-86`).
- **R2. The text-size setting sizes the five times first.** One effective scale becomes two. This replaces the pins at `test_wall_layout.cpp:136` and `:149-169`.
- **R3. An upcoming strip may hide** (stage 3).
- **R4. Soft floors may be crossed (stage 7)** only in the "event today + 2-3 warnings" corner. Location and warnings keep 31.
- **R5. Text and ornament colours split** (new text tokens).
- **R6. The pill reserves the bottom-left corner;** the faded opacity becomes 0.70.
- **R7. The 12 h suffix in the cells is drawn at 0.6 size.**

---

## 9. Risks

- **Model error.** About ±5 design px against the real `layoutAt`. The model also leaves out the pill reservation (≤ 4.5 design px) and the painter's width fits (for example a long masthead). The emergency corners sit inside this error, so the Phase 2A domain tests are the proof.
- **Phase 3 is one large change** with every golden changed. It needs one Opus builder plus an independent review before merge.
- **Stage 1 hides the tile band on the everyday screen.** The owner sees it in the normal sheet.
- **4:3 stays at 2.9 / 3.6 / 4.1 % without stacked mode.**
- **The time band below the baseline (0.25 em) is assumed.** The overflow test proves it.
- **Windows pixels stay unverified,** as today.

---

## 10. Open questions

- **Q1 (owner, from pictures).** Clock floor 150 with an emergency dip to 132 only in the crowded corners (recommended)? Or B's 132 everywhere, where the everyday clock falls 9.6 → 8.5 %? Or pure 150, where 144 crowded triples lose the visible large → x-large step?
- **Q2 (director).** May an upcoming strip hide (R3)?
- **Q3 (director).** Confirm the 0.6 suffix (R7). Without it, x-large at 12 h is capped at 89 design px, below the large target, and B9 returns.
- **Q4 (owner).** B16 wording. Proposed: «الموعد القادم».
- **Q5 (owner, from pictures).** Clock colon at 10:00: plain spaced runs, or spaced with a dimmed accent colon?
- **Q6 (director).** Stacked 4:3 mode, the two-line next block and the one-line strip: now or later? Deferring them costs 4:3 times about 1 point of height, and in the "event today + warnings" corner secondary text stays at 13-14 px at 720p (no worse than today).

---

## 11. Assumptions I could not verify

- The model's widths are cmap advance sums from Draft B, with no shaping. The painter's reference fit decides the real width.
- The contrast figures are flat-background arithmetic. The halo and the mihrab glow are judged on the goldens.
- B11 lands as "five cells, `isNarrow` removed". If it lands differently, 2A and 3 rebase on it.
- No shell golden draws the menu pill. If one does, 1C regenerates it in the same change.
- The routing skill was read, but this worker has no Agent tool. The builder tiers in §6 are suggestions for the director: Opus medium for 2A and 3, Sonnet high for 1A, 1B and 2B, Haiku high for 1C and 2C.
