# M-G2 addendum for 1.0.4 (lane K): the approved layout plan on the 1.0.4 tree

Status: step 1 of lane K, for the director (ruling 856), revised after ruling 859 part B (approved with changes: the 15 corrections of the review are applied and the director's six points are written into section 0 as decided). No product code is written here and nothing has been built (there is no local Qt). This file is
read together with `M-G2-PLAN.md` and `M-G2-JUDGEMENT.md` (approved by ruling 382, R1-R7; conditions of rulings 383-388). It changes nothing of the plan
that it does not name. Every `path:line` is on branch `l104-k` at `d27ff87` (release 1.0.3 code, the glossary lint, version 1.0.4), checked by reading the
files; the plan's old lines were mapped by content against `b31998e`, the tree the plan was written on (`git show b31998e:<file>` against the file today).

What is computed here (the contrast figures, the scale figures) comes from a Python copy of the formulas, with the token colours read from
`app/theme/tokens.cpp`. It is arithmetic, not a render. The pictures from ci are the proof, as the plan says.

## 0. What the director ruled (ruling 859 part B; each item is DECIDED, the reasons are in the sections named)

1. **B13's label colour: `accentBrightText`, in all four looks (section 2). DECIDED.** `accentText` fails 4.5:1 on the real backdrop in every look. This also settles the
   plan's ambiguity (Phase 3 lists the label under both tokens).
   - The dip under a star-lattice line (4.15-4.29 in three looks, section 2) is a **named residual**.
   - **Fallback, with no further ruling:** the director looks at the four pictures; if the label and the next prayer's name read as one block, the label takes `textSecondary`
     (5.09 / 7.03 / 4.83 / 4.62 on the label's backdrop at 0.35; normal / shahadah / wiladah / eid).
2. **Row 24: the time row goes above the shared notice row (section 4.2, row 24). DECIDED.** It amends the word "topmost" of `app/wall/wall_layout.h:40` and plan D6, **not** ruling 110.
   The layout swap and its three layout tests change in one commit of Phase 2A; the painter's order and `test_wall_readable.cpp:293-296` change in Phase 3 (ruling 860, which amends
   859 B2's "same commit"; between the two no picture of a wall with both rows is committed as a golden). Three pictures come to the director.
3. **Row 20: B, plus A as a test (section 4.2, row 20). DECIDED.**
   - B: the toast keeps clear of the «القائمة» pill (a width cap and a left limit).
   - A: a test at every text size holds the toast's top at or below the next block's bottom.
   - The shell takes what it needs through an interface of its own that the wall fills; the shell never includes the wall.
   - That the toast lies over the strip and the prayer cells for its seconds is **accepted and named**.
   - Row 20 rides: if the interface is more than a small change, it goes to 1.0.5 with its line.
4. **Tiers: ruling 388 stands. DECIDED.**
   - Phases 2A and 3: critical-builder (opus/medium), and a fresh critical-reviewer on Phase 3 (one allocator defect makes every wall unreadable; B8-B10 hold the release).
   - Phases 1C and 2C: builder (sonnet/high), not haiku.
   - The rest of K: builder and reviewer (sonnet/high). The critical-reviewer reads B16's commit.
5. **Merge gate: ruling 385 is amended. DECIDED.** `l104-k` merges into `l104-int` with the plan's recommended defaults, on the owner's later word that nothing waits for a per-step answer.
   Q1, Q4 and Q5 go into the handover, with their pictures as an offer; a different answer is a later change, not a hold. B8, B9 and B10 still hold 1.0.4 (ruling 853 point 2).
6. **The two deviations are accepted (section 7):** `Scene` keeps one `goldenSize` (no `QVector<QSize> sizes`), and 12/24 h is not a `cases()` bit.

The **build order** the director gave is section 8; the conflicts with other lanes are section 4.3.

## 1. What 1.0.3 changed under the plan

The plan was approved against `rebuild` at `b31998e`. Four things moved under it.

**1.1 The shared notice row is wider (UX-B10's trigger).**
- Commit `2095cbb` (UX-D8, ruling 569) added `LayoutInput::updateNotice` (`app/wall/wall_layout.h:42`) and made the row appear for the last update's note.
- Commit `3722838` (UX-B6, rulings 803 and 817) added `LayoutInput::securityFile` (`wall_layout.h:43`), the unreadable security file.
- The row is one rectangle, `L.restoreWarning`, placed at `app/wall/wall_layout.cpp:100`:
  `if (in.restoreWarning || in.updateNotice || in.securityFile) L.restoreWarning = row(headSide, rowHeight(TextRole::Warning, s, 8));`
  The three flags share it; a second notice never adds a row (the maximum stays three rows: shared, default location, time).
- What is drawn in it is chosen by `noticeRowFor` (`app/wall/wall_state.cpp:58-65`) and painted by the switch at `app/wall/wall_painter.cpp:225-236`.
  `layoutInputFor` sets the three flags at `wall_state.cpp:76-79`.
- The update note hides itself while a time warning or an unavailable-prayers state is due (`app/wall/wall_model.cpp:188`). It lives 24 h counted while it is
  drawn (`app/integration/update_ledger.h:34`, ruling 815). The security-file row is never hidden by a time warning.
- **Effect:** the case "default scale plus the 31 design px row" is no longer a rare corner. It is the wall of the day after every update or rollback
  (the goldens `updated-*` and `rolled-back-*`) and of every unreadable security file (`security-file-*`).

**1.2 The plan's `cases()` must carry the predicate.**
- `cases()` at `tests/unit/wall/test_wall_layout.cpp:18-31` has no bit for any of the three flags; its mask loop is `mask < 64` (six bits: banner, logo,
  default warning, time warning, event, location).
- Phase 2A's "add the restoreWarning bit" becomes: **add one bit `sharedRow` whose meaning is `restoreWarning || updateNotice || securityFile`**, set in
  `inputOf()` (`:33-46`) through `in.restoreWarning = true` (any of the three gives the same geometry). Add `eventToday` as a bit that is only set
  with `event`. The loop goes to 8 bits: 256 masks x 3 scales x 7 sizes = 5,376 cases (plus the plan's extra sizes); the stage ladder is at most 9 stages of up
  to 30 `layoutAt` calls, so this is well inside the test budget.
- **Invariant the new allocator must keep:** its decisions depend on the OR of the three flags and never on one of them. The 1.0.3 tests that assert it stay
  and must stay green: `theLastUpdateNoteTakesTheRowOfTheRestoreWarning` (`test_wall_layout.cpp:116`, the equality at `:139-141`) and
  `theSecurityFileRowTakesTheRowOfTheRestoreWarning` (`:157`, the equality at `:178-179`).
- 12/24 h is **not** a `cases()` bit: `LayoutInput` has no clock format, and the plan does not add one (only `eventToday`, `clockMinDesignPx`,
  `clockEmergencyDesignPx`). It belongs to the painter-level sweep in `tests/unit/wall/test_wall_readable.cpp` (Phase 1B/3), where the suffix is drawn.

**1.3 The effect on the default scale.**
- The reviewer modelled the default wall (1080p, location, upcoming strip, 'كبير'): scale 1.096 with no notice row, **0.976 with one shared row**, 0.856
  with two rows, 0.736 with three, 0.605 with the banner and three. With one or more shared rows 'عادي', 'كبير' and 'كبير جداً' all end at the same value (B9); with no row 'عادي' ends at 1.0 and the other two at 1.096 (the same copy: 1.0 / 1.096 / 1.096).
- I reproduced those figures with a copy of `layoutAt` (it gives 1.096, 0.976, 0.856, 0.736 and 0.605), so the copy is calibrated.
- A second copy runs the plan's ladder as written: names 34, CellTime 74 x S with the times at their target (S = 1.25), the tile band hidden at stage 1, and **every
  secondary role clamped at its own soft floor** (masthead 36, dates 30, countdown 30, next name 34, salawat 30, banner 30, cell names 30; the 26 / 22 roles at their
  scale-1.0 size; location and warnings 31). At 1080p with the strip kept (event today, or upcoming and not yet hidden):

  | Shared / other rows | s at the end of stage 2 | clock with every role at its floor | after stage 4 (gaps 8 -> 5, next-block padding 36 -> 18) |
  |---|---|---|---|
  | 0 rows | 1.076 (the plan's own 1.08) | 246 | 286 |
  | 1 row | **0.911** | 188 | 230 |
  | 2 rows | none (floors do not leave 150) | 130 | 175 |
  | 3 rows | none | 71 | 119 |
  | banner + 0 rows | 0.837 | 169 | 211 |
  | banner + 1 row | none | 111 | 156 |
  | banner + 2 rows | none | 52 | 100 |

  With the strip hidden (an upcoming event after stage 3): 2 rows give s = 1.07, 3 rows s = 0.884.
- Reading: **one shared row is absorbed by stage 2 alone** (s = 0.91, the strip stays, the times keep their 92.5 design px), so the one-row wall of every update day does
  not reach the strip-hiding stage. Two rows need stage 3 (upcoming day) or stage 4 (event today). **Three rows, or the banner with two, are what reach stages 5-7: that is
  the R4 corner.** 1.0.3 did not add a row, but the shared row makes the corner **more often reachable**: restore + default location + time warning already gave three rows (ruling 84, `theRestoreWarningIsTheTopmostWarningRow`, the golden `restored`); what changed is that the security-file row is never hidden by a time warning, so "security file + default location + time warning" is a three-row wall without a restore (the update note is hidden while a time warning is due, `wall_model.cpp:188`, so it can never be the third row of that corner; it can only be one of the two rows with the banner). The tight case is the banner with one row and the strip kept: 156 against 150 after compaction, inside the model's error of +-5 design px, so it is
  a named case of `neverDegradedInDomain` and a picture (`rolled-back-*` is its sibling), not an assumption.
- Consequence for B10: the one-row wall (every update day) is a test case of its own: `sharedRow` alone, at the three sizes, with the strip, asserting the times at their
  target and no hidden strip; and `updated-*` (it exists, and changes) is its picture. The model is not the proof; the real-layout tests are, as the plan says.

**1.4 Smaller facts that changed under the plan.**
- B11 has landed: `kNarrowBelowPx` and `isNarrow` are gone; the five cells are laid at `wall_layout.cpp:155`; `fiveCellsAtEveryWidth` is
  `test_wall_layout.cpp:252`; the golden `five-cells-1366x768` exists. The plan's Phase 0 gate (B11 merged) is met, and "narrow goes with B11" is done.
- M-G5 Phase 2 has landed (ruling 383's file order): `11b1db2`, in v1.0.3. The three states of ruling 383 are in the goldens already: `clock-unset-*`,
  `clock-doubt-*`, `zone-only-*` (3 sizes each, `tests/visual/wall/wall_scenes.cpp:98-106`). The wall has 39 goldens today, not the 17 the plan counted.
- The security-file row introduced a **new text colour call** the plan does not list: `wall_painter.cpp:229` draws it in `pal.accentBright`
  (section 2, and row 25 below).
- `PrayerCell`, `EventLine` and `WallState` grew: `EventLine::today` is at `wall_state.h:50`; `WallState::updateNote` and `securityFile` are at `:74-77`.

## 2. B13: the label's colour is `accentBrightText`

**The answer: `s.nextLabel` is drawn in `accentBrightText`, in all four looks.** Not `accentText`. The plan's Phase 3 lists the label under both
(`accent -> accentText at :340` and `:340 draws s.nextLabel in accentBrightText`); the first entry is struck: the label is removed from the `accentText` list.

**What the label sits on.** The label is drawn at `wall_painter.cpp:345` (`drawLine(p, strings::nextPrayerLabel(), TextRole::NextLabel, L.nextLabel, pal.accent)`)
inside the clock zone. Its backdrop is built in `ensureBackground` (`wall_painter.cpp:137-189`):
- the vertical gradient `bgAlt` (top) to `bgInset` (bottom), `:145-148`;
- the **halo**, `:168-176`: a radial gradient centred on the clock zone, `withAlpha(pal.accentGlow, 0.35)` at its centre fading to 0 at the radius
  `min(zone width, 1.6 x zone height) / 2`. `withAlpha` **replaces** the token's own alpha (`wall_painter.cpp:21-24`), so the glow is the accent's RGB at 0.35;
- the mihrab (`:177-179`, `ornament::mihrab`, `app/wall/ornaments.cpp:66-88`): two 2 px and 1.2 px lines of the accent at 0.40, outlines only;
- the star lattice at 0.07 (`:150-155`), which is thinner still. It is left out of the unit test's backdrop, not out of the reckoning: it is one of the two bounds below ("Two bounds the picture decides").

The label is the first line of the next block, which starts about 8 design px below the clock (`wall_layout.cpp:138-145`). At the default 1080p wall that puts the
label's centre at about y = 470 of 1080 (0.43 H), a few design px below the zone's centre (about 465). So the label sits almost at the halo's centre, where the
halo is at its strongest: alpha is 0.345 at the label, 0.35 at most.

**Arithmetic (WCAG 2.x relative luminance; each channel c/255 linearised as ((c+0.055)/1.055)^2.4, L = 0.2126 R + 0.7152 G + 0.0722 B; ratio = (L1+0.05)/(L2+0.05)).**
Worked for the normal look, accentBright #e6bc8e as the text:
- gradient at 0.43 H = 0.57 x bgAlt #0e2c27 + 0.43 x bgInset #021b17 = (8.8, 36.7, 32.1);
- under the halo at 0.35 of accent #d4a574 = 0.35 x (212,165,116) + 0.65 x (8.8, 36.7, 32.1) = (79.9, 81.6, 61.5);
- linearised (0.0801, 0.0835, 0.0474), so L(backdrop) = 0.2126 x 0.0801 + 0.7152 x 0.0835 + 0.0722 x 0.0474 = **0.0802**;
- text #e6bc8e linearises to (0.7913, 0.5029, 0.2705), so L(text) = **0.5474**;
- ratio = (0.5474 + 0.05) / (0.0802 + 0.05) = **4.59**. The label as it is today (#d4a574, L = 0.4217) gives (0.4217 + 0.05) / 0.1302 = **3.62**.

**The four looks, at the halo's strongest (0.35) and at 0.30:**

| Look | Backdrop L at 0.35 | Label today `accent` (0.35 / 0.30) | `accentText` (0.35 / 0.30) | `accentBrightText` (0.35 / 0.30) |
|---|---|---|---|---|
| normal (#d4a574 / #e6bc8e) | 0.0802 | 3.62 / 4.05 | 3.62 / 4.05 (same colour) | **4.59 / 5.13** |
| shahadah (#b25656 -> #d98a8a / #e6a6a6) | 0.0442 | 2.31 / 2.47 | 4.22 / 4.50 | **5.50 / 5.87** |
| wiladah (#3dd47a / #6ee39c) | 0.0871 | 3.97 / 4.49 | 3.97 / 4.49 (same colour) | **4.79 / 5.41** |
| eid (#e6b84a / #f0ca70) | 0.0934 | 3.95 / 4.46 | 3.95 / 4.46 (same colour) | **4.67 / 5.28** |

- **The audit's figures (4.07 normal, 2.48 shahadah, a table of the audit, not measured here) are fitted by one halo alpha of about 0.297** (0.30 gives 4.05 and 2.47), which is the halo at about 45 px off the zone's centre. The label's centre in the geometry above sits at 0.344 (label y 469.2, zone centre 464.2, radius 288.9 design px at the default 1080p wall), which gives 3.66 and 2.33 for today's colour, not the audit's pair. **The test therefore uses 0.35, the safe side** (the highest alpha the halo reaches, so the lowest contrast). The researcher's flat 7.27 / 3.45 on `bgBase` and the reviewer's "the real backdrop is not flat" were both right: the halo is what lowers it.
- **The plan's 2.57 / 3.65 are the next prayer's cell** (`bgRaised` at 85 % over `bgBase`, `wall_painter.cpp:490`), a different element. Checked: shahadah accent
  2.57, accentBright 3.65; the plan's new tokens on that backdrop: #d98a8a 4.69, #e6a6a6 6.12. Those stay as the plan has them.
- **Why not `accentText`.** In the three looks where it equals today's accent it changes nothing (3.62, 3.97, 3.95: below 4.5), so it would close B13 in shahadah only and
  barely there (4.22). `accentBrightText` clears 4.5 in every look on gradient plus halo at the halo's maximum. In the normal look the margin is thin (4.59); the unit test below holds it.
- **The label's size:** 26 design px x the scale at 1080p is about 28 px, large text (3:1 is the WCAG floor); at 720p about 19 px, where 4.5:1 is the target. The plan's test uses 4.5 for both.
- **Same backdrop, same fix:** the next prayer's name is drawn in `accentBright` at `wall_painter.cpp:369`, in the same zone; the plan already moves it
  (old `:364`). Its figures are those of the last column (a little better: it sits lower).
- **Two bounds the picture decides (named residuals).**
  - *The star lattice* (`:150-155`, accent at 0.07, 1.7 px at 1080p, drawn before the halo) is not ignored: under a lattice line `accentBrightText` is **4.15 / 5.19 / 4.29 / 4.18** (normal / shahadah / wiladah / eid), below 4.5 in three looks (4.15-4.29). The claim "clears 4.5 in every look" holds for gradient plus halo only, which is all the unit test sees (below). A lattice line is 1.7 px wide behind a 28 px label, and large text needs only 3:1, which holds. **This is the named residual of the director's ruling (section 0, item 1); the pictures decide, and `textSecondary` is the fallback.**
  - *The mihrab stroke* (the accent at 0.40 over the halo): under a stroke pixel the label would be 2.6 (normal) to 3.9 (shahadah). The sides of the arch stand at +-0.39 x the zone's height from the centre (+-141 design px at the default; `mw = min(zone width x 0.5, 0.78 x zone height)`, `:178`), outside the label's ink at 'كبير' (an estimate: the ink width was never measured here), and the strokes are 1.2-2 px wide.
  - **There is no x-large premise.** The label's design size is 26 x s, and s at 'كبير جداً' is never larger than at 'كبير' (today both end at 1.096, B9; under the plan 1.05 against 1.08, plan section 3). The widest label is therefore the one at 'كبير'. Before sheet 6 the builder measures the label's ink width at 'كبير' against `mw` (`:178`) and reports it; the pictures decide the rest.
- **Consequence for the plan's tests.** Phase 2C's contrast test (`test_app_theme.cpp` after `:52`; today `:52` is the accent 3:1 line) gains a fourth backdrop: **the gradient at 0.35-0.70 H
  under the accent at 0.35**, and `accentBrightText` must be >= 4.5 on it in all four looks (gradient plus halo; the lattice and the mihrab are the bounds above, not in the test) (the lowest figure is the normal look at 0.35 H, 4.53; at 0.30 H it would be 4.49, red,
  so the range is an assumption about where the label sits: its top is `topEnd + drift + clockH + gap`, at least about 0.37 H at the default scale even with no location row. The test therefore
  also asserts `layout.nextLabel.center().y() / height >= 0.35` over its cases, instead of assuming it); `accentText` keeps the plan's three backdrops (`bgBase`, `bgSurface` at 60 %, `bgRaised` at 85 %).
- **Consequence for the goldens:** the label's colour changes in all four looks, so `normal`, `wiladah` and `eid` pictures change at the label and the name, not only shahadah.
- **Call sites after this answer (current lines; the plan's old ones are in section 3):**
  - `accentText` (events strip only, on `bgSurface` at 55-75 %): `:415` (the honorific ع), `:423` (today's kind label), `:460` (the badge label). Not `:345`.
  - `accentBrightText`: `:229` (the security-file row, new), `:237`, `:260`, `:325`, `:345` (the label, moved), `:369`, `:461`, `:497`, `:504`.
  - Kept as ornaments with the plain tokens: `:152`, `:165`, `:172`, `:179`, `:182-186`, `:263`, `:347-348`, `:390`, `:411`, `:435`, `:443`, `:463`, `:489`, `:492`, `:522`, `:525`.
  - After B13 alone the existing tests that read the row's colour stay valid: `test_wall_readable.cpp:323`, `:341` (the triangle's fill: ornament, `accentBright`) and `:362` (the text in the default
    palette, which is the normal look where `accentBrightText == accentBright`).
  - Row 25 (section 4) moves five call sites once more, to the fixed notice tokens: `:202` (the band's fill), `:213` (the triangle's fill), `:214` (the default-location line's pin), `:229` and `:237` (one list, section 4.2 row 25; `:213-214` are therefore not ornaments any more). **Then** `test_wall_readable.cpp:301-345` changes (section 4.2, row 25).

## 3. The plan's line numbers on this tree

Plan cite -> current `path:line`. "Same" means the same line (the file did not move there); "gone" means the code the plan cites no longer exists.

| # | Plan cite (what it is) | Now |
|---|---|---|
| 1 | `wall_layout.cpp:14-20` (the 31 floor, `kReadableFloor`) | same (`:14-20`) |
| 2 | `wall_layout.cpp:23-28` (the 26 / 22 roles) | `:23` NextLabel, `:27` EventKind, `:29` EventDays, `:30` EventMeta |
| 3 | `wall_layout.cpp:31-32` (CellName 30, CellTime 52) | same (`:31`, `:32`) |
| 4 | `wall_layout.cpp:42-46` (`zones()`) | `:40-45` (the list at `:42`) |
| 5 | `wall_layout.cpp:50` (`rowHeight`) | same |
| 6 | `wall_layout.cpp:62`, `:156` (`isNarrow`, `narrow ? 4 : 5`) | gone (B11); five cells at `:155` |
| 7 | `wall_layout.cpp:81-153` (the rows) | `:80-152`; the shared row is `:100` (new, section 1) |
| 8 | `wall_layout.cpp:117-118` (prayer row height) | `:116-117` |
| 9 | `wall_layout.cpp:122-126` (event strip) | same |
| 10 | `wall_layout.cpp:132-134` (next block) | `:131-133` |
| 11 | `wall_layout.cpp:168` (`corners[2]`) | `:167` |
| 12 | `wall_layout.cpp:175-197` (`computeLayout`) | `:174-196` |
| 13 | `wall_layout.h:34-47` (`LayoutInput`) | `:34-49` (`updateNotice` `:42`, `securityFile` `:43`) |
| 14 | `wall_layout.h:52` (`textScale`) | `:54` |
| 15 | `wall_layout.h:73-75` (`kClockMinDesignPx` at `:75`) | `:75-78` (`kClockMinDesignPx` `:77`, `kLowestTextScale` `:78`) |
| 16 | `wall_painter.cpp:84-86` (`fitPx` cap, `capScale`) | `:73-75` |
| 17 | `wall_painter.cpp:131` (`recordPx` for Location) | `:120` (in `drawLine`); the Warning one is `:207` |
| 18 | `wall_painter.cpp:263-303` (`referenceClockPx`) | `:268-309` |
| 19 | `wall_painter.cpp:279` (clock cap uses `scale_`) | `:284` |
| 20 | `wall_painter.cpp:306-335` (`paintClockZone`'s clock) | `:311-340` |
| 21 | after `wall_painter.cpp:313` (`recordPx(Clock, px)`) | after `:318` (`const int px = referenceClockPx(...)`) |
| 22 | `wall_painter.cpp:340` (the next label) | `:345` |
| 23 | `wall_painter.cpp:342-343` (the two stars) | `:347-348` |
| 24 | `wall_painter.cpp:395`, `:424`, `:527` (caps by `scale_`) | `:399`, `:428`, `:528` |
| 25 | `wall_painter.cpp:472-473` (narrow filter) | gone (B11) |
| 26 | `wall_painter.cpp:474-499` (`paintRow`) | `:473-500` |
| 27 | `wall_painter.cpp:496-497` (cell name, cell time `drawLine`s) | `:497-498` |
| 28 | `wall_painter.cpp:548-552` (`scale_` and the fit cache key) | `:550-554` |
| 29 | `accent -> accentText` at `:340`, `:411`, `:419`, `:456` | `:345` (now `accentBrightText`, section 2), `:415`, `:423`, `:460` |
| 30 | `accentBright -> accentBrightText` at `:233`, `:255`, `:320`, `:364`, `:457`, `:496`, `:503` | `:237`, `:260`, `:325`, `:369`, `:461`, `:497`, `:504`; **new `:229`** |
| 31 | ornaments `:163-197` | `:152-186` |
| 32 | ornament `:221` (the pin) | `:214` (the call changed with the `LineMark` of 1.0.3) |
| 33 | ornament `:258` (dates dot) | `:263` |
| 34 | ornaments `:386`, `:407`, `:431`, `:439`, `:459` | `:390`, `:411`, `:435`, `:443`, `:463` |
| 35 | ornaments `:488`, `:491`, `:521`, `:524` | `:489`, `:492`, `:522`, `:525` |
| 36 | `wall_format.h:46-48` (`isNarrow`) | gone (B11) |
| 37 | `wall_state.h:15-22` (`PrayerCell`), `:18` (`time`) | same |
| 38 | `wall_state.h:42` (`EventLine::today`) | `:50` |
| 39 | `wall_state.cpp:22` (the diff group of the next block) | `:47` |
| 40 | `wall_state.cpp:33-48` (`layoutInputFor`) | `:67-84` (set `in.eventToday` after `:80`) |
| 41 | `wall_model.cpp:80` (`timeText`), `:101` (`c.time =`) | `:85-88`, `:106` |
| 42 | `wall_model.cpp:80-122` (cells, next) | `:99-128` (`nextName` `:124`, `nextTime` `:125`, `c.next` `:127`) |
| 43 | `wall_format.cpp:20` (the digits / suffix split) | same |
| 44 | `wall_strings.cpp:18` (`nextPrayerLabel`) | same |
| 45 | `wall_strings.cpp:70-72` (the coverage list) | `:79-83` (`all()`, `nextPrayerLabel()` at `:82`) |
| 46 | `wall_widget.cpp:141-149` | same |
| 47 | `floating_menu.cpp:158-163`, `:165-174`, `:170` | same (the file did not move) |
| 48 | `main_window.cpp:44-52` (cursor hide) | `:50-58` (`cursorWatch` `:50`, `setCursor` `:53`) |
| 49 | `tokens.h:31-39` (`Palette`), `tokens.cpp:34-62` (`build`), `tokens.cpp:30` (`kShahadah`) | same |
| 50 | `test_wall_layout.cpp:18-31` (`cases()`) | same |
| 51 | `test_wall_layout.cpp:114-147` (the clock rule, the crowded case) | `:193-225` (`theClockKeepsItsRoomWhateverTheTextSize`) |
| 52 | `test_wall_layout.cpp:136` (`>= 1.09`) | `:214` |
| 53 | `test_wall_layout.cpp:137-147` (the crowded case) | `:216-224` |
| 54 | `test_wall_layout.cpp:149-169` (`reportEffectiveScales`) | `:230-247` |
| 55 | `test_wall_readable.cpp:88` (where the new tests go) | the file is 410 lines now; the new tests go after the last slot (`:402-409`); helpers are `drawnPx`, `paintNote`, `inkNearerTo` |
| 56 | `test_app_theme.cpp:52` (accent 3:1), `:56` (`textScaleIsOneScale`) | same |
| 57 | `test_wall_golden.cpp:76-82`, `:77-79` (`sizes[i % 3]`) | `:141-146`, `:142-144` (and `goldens_data` `:131-148`, `goldens` `:150`) |
| 58 | `wall_scenes.cpp:39-84` (`extraScenes()`) | `:44-156` (append before `return out;` at `:155`) |
| 59 | `wall_scenes.h:24` (`goldenSize`) | same |
| 60 | `test_wall_overflow.cpp:19` (the sizes list) | same (the list already has 1024x768, 1440x900, 1439x810, 2560x1440; the plan's 1280x1024 and 1600x900 are still to add) |
| 61 | `wall_painter.cpp:244-245` (the dates' shared px, "as the dates do") | `:249-250` |
| 62 | `wall_layout.cpp:18-37` (role values and soft floors) | same |
| 63 | judgement: `wall_painter.cpp:92` (`fitPx` tests advance + 2 x `kInkInsetEm`) | `:81` (`line_box.h:29`, `kInkInsetEm`, same) |
| 64 | judgement: `core/config/schema.cpp:183`, `:184` (`clockFormat` "12", `textSize` "large") | same |
| 65 | judgement: `app/wall/CMakeLists.txt:8` (links `mithnah_app_shell`) | same |
| 66 | `docs/rebuild/phase4-6/Step3-4-2.md:82-86` (the clock-minimum option) | same |

Count: **66 table rows** (the plan's and the judgement's cites, ticked off mechanically against a grep of every `:N` in both files): **18 unchanged, 3 gone (B11), 45 moved or split**. Cites the plan makes to files outside the wall (`font_set.h:27`, `text_style.h:34-35`,
the B17 reasons) are unchanged and B17 stays closed.

## 4. Where each of K's rows is fixed

Phase names are the plan's (section 6 there). "Plan" = covered by the plan as approved; "proposed" = not in the plan, this addendum proposes the change.

### 4.1 The Majors and the plan's minors

| Row | Where | What the 1.0.3 tree adds |
|---|---|---|
| **B8** (times small; holds 1.0.4) | Plan: D2 (CellTime 52 -> 74, CellName 30 -> 34 at `wall_layout.cpp:31-32`), D3 (one shared time px, 0.6 suffix), Phase 1B (`theFiveTimesKeepTheirFloor`, red first), 2A (values), 2B (digits and suffix), 3 (`paintRow`) | Same cause as B9. The default is 57 design px today (52 x 1.096), and 51 with one shared row. |
| **B9** (the setting is capped; holds 1.0.4) | Plan: D1 (two scales), Phase 1B (`theTextSizeChangesTheFiveTimes`, red first), 2A (stage 6), rule R2 | With a shared row all three settings end at 0.976, so the red test must run with `sharedRow` set too. The assert at `test_wall_layout.cpp:214` (`>= 1.09`) goes red as the plan says, and the same function's `:206-211` asserts (plain wall keeps 1.0 and 1.25) stay true under the new ladder. |
| **B10** (warning rows first; holds 1.0.4) | Plan: D6 keeps the row order and the 31 floor; the ladder of section 3 gives the secondary text its yield; the R4 corner is the named residual | **Add** `sharedRow` (the predicate of section 1.2) and `eventToday` to `cases()`; add the one-shared-row case. The residual's wording for RESIDUAL-RISKS is section 6. |
| **B13** | Plan: Phase 2C (tokens, test) and Phase 3 (call sites) | The label is `accentBrightText` (section 2); one more call site (`:229`); the fourth backdrop in the contrast test. |
| **B15** (the menu pill covers the corner ornament) | Plan: Phase 1C (`shell::menuPillRect`, `paintMenuPill`), 2A (`corners[2]` empty at `wall_layout.cpp:167`, `menuPill` in `zones()`, the salawat side = max(sideCorner, pill.right + 16u)) | No change from 1.0.3. The pill is x 24u..304u, y H-120u..H-24u (`floating_menu.cpp:158-163`); the ornament was x 44u..122u. |
| **B16** (the block can name الشروق or الليل under «الصلاة القادمة») | Plan: Phase 2B (`WallState::nextLabel`, `nextTimeLabel()`, the diff group), Phase 3 (`:345` draws `s.nextLabel`); wording Q4 | **The critical-reviewer reads this commit** (ruling 856). What it must read: (a) `nextLabel` is set only where `s.hasNext` is set (`wall_model.cpp:120-127`) and cleared with `nextName` when the clock is unset (`:168-176` clears `hasNext`, `nextName`, `nextTime`; it must clear `nextLabel` too, or a stale label would be drawn if the block returned); (b) in clock doubt or zone-only (`unsure`) the block still names the next prayer with no highlight, and the label follows the name, not `unsure`; (c) tomorrow's fajr after midnight gets «الصلاة القادمة» (`nextPrayerWithinDay`, `:115`, falls through to fajr at `:116-119`); (d) the five keys the wall can name are fajr, sunrise, dhuhr, maghrib, midnight (`nextKey`, `:41-49`): sunrise and midnight get the new label, the other three keep the old; (e) `nextLabel` is in the diff group at `wall_state.cpp:47`, or the label does not repaint; (f) the new string is in `strings::all()` (`wall_strings.cpp:79-83`) so the font test covers it. The word is Q4's («الموعد القادم» is the plan's proposal; the owner answers from sheet 6). It is the only new sentence of lane K and goes to the director with the plan's wording; it does not collide with G12 «المناسبة القادمة» in `GLOSSARY.md`. `wall_strings.{h,cpp}` is also S1's file (the wall's half of row 5): K's change there is one function and one list entry, and K rebases on S1 before the Phase 3 merge. |
| **D20** (the faded pill at 0.45) | Plan: Phase 1C (`floating_menu.cpp:170` 0.45 -> 0.70) | Computed here with the code's own order (the fade is per primitive: `p.setOpacity`, then the fill, then the text, `floating_menu.cpp:165-175`, so the text sits on the already faded fill): «القائمة» is **3.73-3.92:1 at 0.45 and 6.69-7.04:1 at 0.70** over `bgBase` / `bgInset` in the four looks (the plan has 3.7-3.8 and 6.7-6.9). 0.70 passes 4.5:1 either way. The cursor hide is kept (`main_window.cpp:50-58`). |
| **D19** (selected library row: muted page count 2.26:1, unfilled star) | **Not in the plan: proposed (Phase 2D, below; it needs no new token)** | Code: `app/library/library_overlay.cpp:827` (`sel ? pal.primaryDim`), `:832` (star: `fav ? accentBright : textMuted`), `:849` (page count `textMuted`). Computed on `primaryDim` #2d8a82: `textMuted` 2.26, `textFaint` 1.73, `textSecondary` 2.61, `textPrimary` 3.51. On `primaryDeep` #195851: `textMuted` 4.48, `textSecondary` 5.18, `textPrimary` 6.97. **Proposal (B):** the selected row's fill becomes `primaryDeep`, its 3 px `accentBright` border stays as the selection mark, and the star and page count use `textSecondary` when selected (5.18); every text and the star then pass 4.5. Fallback (A): keep the fill and use `textPrimary` (3.51, large text and graphics only). I recommend B; it changes the 11 library goldens. |
| **D21** (selected settings tab told by fill only, 1.63:1) | **Not in the plan: proposed (Phase 2D', after U1 merges)** | Code: `app/settings/settings_overlay.cpp:1113-1121` (the fill `primaryDeep` against `bgSurface` at `:1118`; the comment at `:1116` says the border is the focus mark). Computed: `primaryDeep` vs `bgSurface` 1.63; `primaryDim` vs `bgSurface` 3.23; `primary` #4ec1b6 vs `bgSurface` 6.14; the label `textPrimary` on `primaryDeep` 6.97. **Proposal:** keep the fill and the label, and draw a bar of `max(3, 4 design px)` in `pal.primary` along the tab's bottom edge (6.14:1 against the tab strip); the gold border stays the focus mark alone (ruling 207). Every settings picture shows the tab strip, so the settings suite (104 goldens) regenerates. |

### 4.2 The other rows of ruling 853 point 3

| Row | Where it is now | Plan | Proposed change |
|---|---|---|---|
| **16** (the hint under the Windows button: «المدير.» out of view in `settings-time-unset`) | `app/settings/strings_ar.cpp:277` (`Str::TimeOpenNote`); rows are measured at `settings_overlay.cpp:952-970`, laid at `:972-1046`, painted at `:1146`, clipped at `:1124` (`p.setClipRect(l.viewport)`); the viewport is `footer.top - y - margin/3` (`:997`) | No | **Settled by the golden `tests/visual/settings/golden/settings-time-unset.png` (1280x720): row 16 is row 18's mechanism, the same clip.** The hint is a two-line block starting at y = 632; the viewport ends near y = 668; the second line (the word «المدير.») is cut by `setClipRect(l.viewport)`, and the scroll mark shows that more lies below (`:1192`). The fix is row 18's (next row). Preferred: the list **ends on a whole line**, or the existing **tight mode** (`fitLevel()`, `:243`, ruling 706) takes the hint's block before the sentence above it. The fade is only the alternative: it would dim the last fully visible line (the hint's first) and would not show the cut word. After U1 merges (section 8). |
| **18** (the help line below the answers is cut through its letters where the list ends inside it) | the same clip, `settings_overlay.cpp:1124`; the footer at `:996` | No | In `paintEvent`, when `moreLiesBelow(l)` (`:1192`): **first choice, end the viewport on a whole line** (the clip's bottom moves up to the bottom of the last line that fits entirely, so no line is cut through); **second, the tight mode** (`fitLevel()`, `:243`) where the Time tab already has it; **last, the fade** of the final line pitch into `bgBase` (a vertical gradient after the rows and before the scroll mark), which hides a cut but does not show the cut word. The builder picks the first that the row geometry allows and says which. Same mechanism as row 16. Pictures: `settings-time-two-1366x768`, `-two-days-1920x1080`, `-zonechanged-two-1920x1080`, `-zonechanged-two-nobefore` (and its sizes), `-correction-in-force-1366x768`, `-warning` with the Windows button, and `settings-time-unset` (+ sizes) for row 16; every other settings picture whose list overflows changes too (ci names them). After U1 merges (section 8). |
| **20** (a message covers the lower half of the time and the end of «القائمة») | `app/shell/toast_host.cpp:87` (`setGeometry((win.width() - maxW) / 2, win.height() - h - k7, maxW, h)`: bottom-centre, 48 design px up, as tall as its lines; the text is three blocks, `title`, `hint` and a footer, `:83-85`) | No (B15's pill zone is the only part of it) | **DECIDED (ruling 859 B3): B, plus A as a test, through an interface of the shell's own.** **B (the code):** the toast keeps clear of the pill: a width cap and a left limit so that its left edge is at or right of `menuPillRect().right() + 16u` (the pill box is x 24u..304u, y H-120u..H-24u, `floating_menu.cpp:158-163`; at 1920 wide the toast's left edge is at 210u today, so it overlaps). The pill's rectangle is already the shell's (`shell::menuPillRect`, plan Phase 1C), so B needs nothing from the wall. With an overlay open (the settings screen: the toast "must be readable whatever is open", the comment before the `opened` connection in `main_window.cpp`) the cap and limit stay: they only move the toast sideways. **A (a test, at every text size):** the toast's top is at or below the next block's bottom plus the gap. The wall's rectangle reaches the shell through a **neutral interface declared in the shell** (a small abstract class in `app/shell/`, for example `shell::ToastClearance` with `QRectF keepClearBelow() const`) that `WallWidget` implements and `MainWindow` hands to `ToastHost`; **the shell never includes the wall** (`app/wall/CMakeLists.txt:8` links the shell, and `tools/ci/check_link_cycles.py` forbids the other direction). If the toast's height must be capped to satisfy A at some size, `ToastHost` does it through that interface; a test that links both the shell and the wall (not `ShellFixture`) holds it at 'عادي', 'كبير' and 'كبير جداً'. **What A guards and what stays covered:** at the default size A is already true for the pictures named (a four-line toast's top is at y = 651 of 1080 and 431 of 720 in `usb-message-untrusted-1920x1080.png`, against the next block's bottom plus 8 at 644.7 and 429.8: the band under the clock, 645-1032, is 387 px and the toast 380), so A guards the larger text size and taller toasts, not the default. **Accepted and named:** for its seconds the toast lies over the events strip (653-761 at 1080p), the tile band and the five prayer cells (791-941); neither A nor B changes that. The "time" in `usb-message-*` is the stand-in page's big digits, not the wall's clock. **Pictures:** `usb-message-*` (6) and `error-toast-*` (7) come from `ShellFixture` with a stand-in page (`tests/visual/usb_message/test_usb_message_golden.cpp:41-49`, no wall), so they change only through B (the pill is the shell's, so a toast that reaches left of the pill changes; ci names them); A has no picture of its own. **Rides:** if the interface proves more than a small change (the class, one override in `WallWidget`, one pointer in `ToastHost`), row 20 goes to 1.0.5 with its table line and B's width cap alone is kept only if it is a one-line change. |
| **22** (the arch's lines run through the sentence on the Unset wall; centre the place card's two lines when the clock is unset) | the sentence: `wall_painter.cpp:380-381` (`drawLine(... TextRole::Unavailable, L.unavailable ...)`), the arch: `ensureBackground` `:177-179`, `ornaments.cpp:66-88`; the card: `app/place_confirm/place_card.cpp:77-104` (the `clockUnset` branch `:100-102`) | No | **Wall:** when `!L.unavailable.isEmpty()` the mihrab is not drawn behind it (text does not stand on a drawn line, ruling 772): `ensureBackground` adds `L.unavailable.isEmpty()` to its cache key (`:138-140`) and skips `ornament::mihrab` when it is not empty, keeping the halo. **Note the reach:** that condition also removes the arch in **every** prayers-unavailable state (`unavailable-1366x768`, `clock-unset-*`), not only where the sentence's rows are; the pictures show it and the director sees one. **Card:** the «الساعة غير مضبوطة» line is already centred (`Qt::AlignHCenter`, `place_card.cpp:101`); only the coordinates line (label at the right, value at the left, `:86-89`) is not, so "two lines" cannot mean those two, and ruling 773 ("the question and its two answers are where they always are") may be about the card's position. **Not settled**: which change the owner means; the builder confirms on `place-confirm-clock-unset` before building (section 7). The card's file (`place_card.cpp`) waits for `l104-words` (section 8). Pictures: `clock-unset-*` (3, wall suite), `unavailable-1366x768` and `place-confirm-clock-unset`. |
| **23** (the callout sits ~10 px under the last row) | `app/help/help_overlay.cpp:132-136` (the callout line's height and `add`), painted at `:193-199` | No | The callout takes the gap the rows have between themselves: the builder reads that gap on `help-none-1280x720-bottom` and adds it to the callout's top margin in `add(Line::Kind::Callout, ...)` (`:134`). Pictures: `help-none-1280x720-bottom`, `help-none-x-large-1280x720-bottom`, `help-full-1280x720-bottom`, `help-full-1366x768-bottom`, `help-full-settings-open-1280x720-bottom`, `help-bottom` (6). Ruling 782's check (two goldens of different names must not share bytes) stays true: `help-none` and `help-none-x-large` differ in size. |
| **24** (the security-file band sits above the time warning) | `wall_layout.cpp:100-102` (the order of the three rows); the header comment of `wall_layout.h:40` ("the topmost warning row") | No; plan D6 keeps "rulings 84 and 110 (row order)" | **DECIDED (ruling 859 B2): the time's row goes above the shared notice row; the default-location row stays last.** Ruling 834: "the time's line first, since it is the room's". It amends the word "topmost" of `wall_layout.h:40` and plan D6; **it does not amend ruling 110** (the phrase "the restore warning is the topmost warning row" is not in ruling 110, which is about the restore marker "run it again", `PHASE7-RULINGS-2.md:277`; it is the header comment, the test's name and plan D6). Only `:100-102` swap; the three rows have equal heights, so the clock, the zone and the scale are unchanged. **The tests that change** (ruling 860: the three layout tests in the commit of the swap, Phase 2A; the painter's order and the readable test in Phase 3) (the order now: location, time, shared, default, dates): in `theRestoreWarningIsTheTopmostWarningRow` (`test_wall_layout.cpp:80`) the four relations at `:97-100` (location to shared, shared to default, default to time, time to dates): `:97`, `:99` and `:100` go red and only `:98` stays, so all are rewritten, and the test is **renamed** (it is no longer "topmost") with its comment at `:78-79`; `theLastUpdateNoteTakesTheRowOfTheRestoreWarning` (`:143`, the update row above the time row) and `theSecurityFileRowTakesTheRowOfTheRestoreWarning` (`:180`) change the same relation; `test_wall_readable.cpp:293-296` ("the order, as drawn": `said.first() == securityFile`, `said.at(1) == defaultLocationWarning`) follows the painter's call order at `wall_painter.cpp:225-239`, so the painter's three calls are **reordered** (time warning, shared notice, default location) in Phase 3 and the readable test is rewritten to match (with a time warning due: time, security file, default; without it: security file, default), its comment too; and the header comment of `wall_layout.h:40` loses "topmost". **Pictures to the director (three):** `restored-1280x720`, `restore-incomplete-1280x720` and `security-file-crowded-*` (all three rows present; the 1280x720 one, ruling 860; the other two sizes come with it). |
| **25** (the notice's warning colour follows the occasion's accent) | `wall_painter.cpp:229` (the security-file row, `pal.accentBright`, `LineMark::Caution`, fill `withAlpha(pal.accent, 0.28)` at `:202`), `:237` (the default-location line, `accentBright`, `LineMark::Pin`) | No | Two fixed tokens, the same in all four looks, in `tokens.{h,cpp}` by the same writer as 2C: `noticeText` = #e6bc8e (the normal look's `accentBright`; 9.2-9.5:1 on every `bgBase`) and `noticeFill` = #d4a574 (the normal look's `accent`, used at 0.28 as today). One list of call sites: `:202` (the band's fill), `:213` (the triangle's fill), `:214` (the default-location line's pin, which otherwise stays the occasion's #b25656 on a shahadah day, the colour this row says must not follow the occasion), `:229` and `:237` (the two texts). On a shahadah day `accentBright` is #c77474, 1.57:1 against the danger red #b8443f; the tan is far from it. Tests: `test_app_theme.cpp` (the tokens equal in all four looks, >= 4.5 on each `bgBase`) and the shahadah picture `notice-shahadah-*`. **An existing test changes:** `theSecurityFileTrianglesMarkIsFarDarkerThanItsFillInEveryLook` (`test_wall_readable.cpp:301-345`) runs in all four looks and finds the triangle by `pal.accentBright` (`:323`) and measures the mark against it (`:341`); with a fixed `noticeText` fill it must read `pal.noticeText` instead (it would fail in shahadah, wiladah and eid otherwise). `:362` (the text, default palette = normal look) is unchanged. |
| **26** (buttons centred by their ink, kit-wide) | `app/settings/kit.cpp:106-118` (`drawButton` calls `drawLine`, which centres the line box, `:61-65`); `drawInkLine` and `inkSpan` exist (`kit.cpp:55-59`, `kit.h:39-47`) | No | `drawButton` draws its label with `drawInkLine` and an `InkSpan` for its sample words, centred in the button; the one change reaches every `kit::drawButton` caller: `pin_entry_panel.cpp`, `pin_help_overlay.cpp`, `dialogs.cpp`, `settings_overlay.cpp`, `time_confirm.cpp`, `onboarding/location_overlay.cpp`, `place_confirm/confirm_overlay.cpp`, `pairing/pairing_overlay.cpp`. **Not reached, and not K's:** `usb_prompt` draws its own buttons (`app/integration/usb_prompt.cpp:198-202`, a lambda with `shell::drawCentered`) and its file is lane C's, so its 14 pictures and its buttons go to lane C after K (ruling 859 B); the library's dialogs (`library_dialogs.cpp:66`) and the floating pill are not kit buttons either. Pictures: every golden that shows a kit button (upper bound: settings 104, onboarding 13, pairing 9, place_confirm 3, and the PIN-panel and dialog pictures, which are lanes C's and D's own screens); ci names them. |

**Phases and writers for rows 16-26 and D19, D21** (one writer per file; the plan's phases keep their names, 2D-2G are new; tiers are the director's, ruling 859 B4; order is section 8):

| Phase | Rows | Files | Tier (ruling 859 B4) | Order |
|---|---|---|---|---|
| 1C (plan) | D20 (`floating_menu.cpp:170` 0.45 -> 0.70), `shell::menuPillRect`, `paintMenuPill` | `floating_menu.{h,cpp}` | builder (sonnet/high) | now |
| 2A (plan) | 24 (swap `wall_layout.cpp:100-102`, the header comment, and its three layout tests: the renamed order test, `:143` and `:180`, section 4.2 row 24; the painter's order and `test_wall_readable.cpp:293-296` are Phase 3, ruling 860), `menuPill` in `zones()` and `corners[2]` (B15) | `wall_layout.{h,cpp}`, `test_wall_layout.cpp` | **critical-builder (opus/medium)** | now |
| 2C (plan) | B13 tokens; row 25's `noticeText`, `noticeFill` (new `Palette` fields, so `test_app_theme.cpp:23-24`'s colour list is extended); the fourth backdrop test | `tokens.{h,cpp}`, `test_app_theme.cpp` | builder (sonnet/high) | now; before 3; the **only** writer of the tokens |
| 2D (new) | D19, 26 (`drawButton` by ink) | `library_overlay.cpp`, `kit.cpp` | builder + reviewer (sonnet/high) | any time (existing tokens only: `primaryDeep`, `primary`, `textSecondary`; there is no dependency on 2C) |
| 2D' (new) | D21 (the tab bar) | `settings_overlay.cpp` (the tab loop `:1113-1121` only) | builder + reviewer (sonnet/high) | after U1 merges (same function as 2E, section 4.3) |
| 2E (new) | 16, 18 (the viewport's end) | `settings_overlay.cpp` (`:1124`, `:1192` region) | builder + reviewer (sonnet/high) | after U1 merges, after 2D' (same file) |
| 2F (new) | 22's card half, 23 (the callout's gap) | `place_card.cpp`, `help_overlay.cpp` | builder + reviewer (sonnet/high) | `help_overlay.cpp` any time; `place_card.cpp` after `l104-words` merges |
| 2G (new) | 20 (B and the interface; A as a test) | `toast_host.{h,cpp}`, `main_window.cpp`, the shell interface header, `wall_widget.{h,cpp}` (implements it) | builder + reviewer (sonnet/high) | after 2A and 1C; rides to 1.0.5 if more than a small change |
| 3 (plan) | 22's wall half (no arch behind the sentence: `ensureBackground`), row 24's painter reorder, 25's call sites (`:202`, `:213`, `:214`, `:229`, `:237`), B13, B14, B16 (+ `wall_strings.{h,cpp}`) | `wall_painter.{h,cpp}`, `wall_strings.{h,cpp}` and the goldens | **critical-builder (opus/medium)**, a fresh **critical-reviewer**; the critical-reviewer also reads B16's commit | last; `wall_strings.{h,cpp}` after `l104-words` merges |

### 4.3 Lanes: where K's files meet other lanes' (review K-12)

- **(a) U1 and `settings_overlay.cpp`.** U1 (`U-plan.md:162-190`, rows 38 and 39) edits `scrolledToAnswer` (`settings_overlay.cpp:464-481`, `:541`), the `paintEvent` followed-area block (`:1099-1104`) and `settings_overlay.h:202`. K's 2D' (the tab loop, `:1113-1121`) and 2E (`:1124`, `:1192`) are in the same `paintEvent` a few dozen lines away, and `LATER-104.md:45` already records a silent merge trap in this very function. **K's edits to `settings_overlay.cpp` come after U1 is merged into `l104-int`, and K rebases on it.**
- **(b) S1 and `place_card.cpp`.** S1's row 19 edits `:43` and the drawn line `:82` (`S1-sentences.md:307`); K's 2F edits `:77-104`. K rebases on `l104-words`.
- **(c) S1 and `wall_strings.{h,cpp}`.** S1's B12 rewrites eight F3 strings at `wall_strings.cpp:39-61` (and ruling 858 point 1 changes the wall's lines); K's change there (B16) is one function and one list entry (`:82` region), and K rebases on `l104-words` before Phase 3's merge.
- **(d) Goldens.** S1's wall sentences change `restore-incomplete`, `security-file*`, `unavailable` and `clock-*` PNGs that K also regenerates (a binary conflict if both regenerate). K's row 26 and D21 change pictures of lane C (`pin_entry_panel.cpp`) and lane D (`dialogs.cpp:156`, `:378-379`). So: **the wall's goldens are regenerated once, after K's Majors and the words are both on `l104-int`; lanes C and D regenerate their own screens later** (ruling 859 B). Where the settings and library regeneration is needed earlier, it is a separate run of its own suites.
- No file overlap was found with lane W (the phone page, remote and web code).

## 5. The pictures, by name

Ruling 384: goldens and the compare sheets come from ci, not a local container; the reviewer reads them before they are committed. Ruling 385 as amended by ruling 859 B5: Q1, Q4 and Q5 go
into the handover with the pictures as an offer, and no merge waits for the answer.

### 5.1 How ci makes them (a tooling change K needs; lane T owns the same files, so it rebases last)

- **Goldens:** `ci.yml` run by hand with `update_goldens=true` (the existing input, `ci.yml:56-57`) runs `tools/ci/goldens.sh --update` and uploads the artifact `goldens-regenerated`
  (changed or new PNGs under their repo paths). Two runs: after Phase 1A (the "before" of the new scenes, on unchanged code) and after Phase 3 (every change).
- **Compare sheets (new):** an input `wall_compare` of the same workflow and a `--compare` mode of `tools/ci/goldens.sh` / `goldens_inner.sh`: it runs only `test_wall_compare` inside the
  docker image with `MITHNAH_WALL_COMPARE=1`, and the "today" side read from a folder of goldens that the host step exports first with
  `git archive <phase-1A-commit> tests/visual/wall/golden` (the commit that lands Phase 1A's "before" goldens of the new scenes; for the 39 old pictures those are the same files as at `d27ff87`) (the plan's `git show` inside the test cannot work: `goldens.sh` mounts the repo read-only with its `.git`, but update mode copies the tree without it, `goldens_inner.sh:27`, so the export is done by the host step). The `goldens` job's checkout is shallow (`ci.yml:354`, no `fetch-depth`), so that step needs history (`fetch-depth: 0` or a fetch of the Phase 1A commit). `ci.yml` pushes only on `rebuild` (`:50-52`), so the compare run is a **manual dispatch on `l104-k`**. Output: the artifact `wall-compare-sheets`.
  The sheets are never committed. The test is skipped unless the variable is set (plan section 5).

### 5.2 Wall goldens (suite `test_wall_golden`): 39 change, 31 are new, 70 in all

**The 39 that exist and all change** (the times grow, the pill and the ornament, the label colour, or the clock/next block move). 12 occasion pictures, 3 sizes each
(1280x720, 1366x768, 1920x1080): `normal-*`, `shahadah-*`, `wiladah-*`, `eid-*`. 6 extra at one size: `crowded-1280x720`, `unavailable-1366x768`, `countdown-1920x1080`,
`restored-1280x720`, `restore-incomplete-1280x720`, `five-cells-1366x768`. 9 clock states (ruling 383): `clock-unset-*`, `clock-doubt-*`, `zone-only-*`. 6 of D8: `updated-*`, `rolled-back-*`.
6 of UX-B6: `security-file-*`, `security-file-crowded-*`.

**The 31 new** (22 from the plan's section 5 plus 9 for the 1.0.4 rows; each at 1280x720, 1366x768, 1920x1080 unless stated):

| Scene | Count | Proves |
|---|---|---|
| `noevent` (`hasEvent = false`) | 3 | the rows without the strip |
| `textsize-normal` (1.0), `textsize-xlarge` (1.5) | 3 + 3 | B9: three settings side by side with `normal` |
| `warnings3` (3 rows + logo + an upcoming event) | 3 | B10, the strip hides |
| `worst` (banner + logo + 3 rows + event today, 1.5, 12 h) | 3 | the emergency clock and the soft floors (R4's corner) |
| `next-sunrise` (between fajr and sunrise) | 3 | B16 with «الموعد القادم» |
| `normal-1024x768` | 1 | 4:3, for information |
| `menu-faded` (painted by `shell::paintMenuPill`) | 3 | B15, D20 |
| **new for 1.0.4:** `next-midnight` (between maghrib and midnight) | 3 | B16's second name |
| **new:** `notice-shahadah` (a shahadah day, default location, security file) | 3 | row 25: the notice colour on a red day |
| **new:** `zeros` (cells with ٠٥:٠٠ ص, ٠٦:٠٠ ص, ١٢:٠٠ م, ٠٦:٠٠ م, ١٠:٠٠ م and the clock at ١٠:٠٠) | 3 | B14 and ruling 383.1: the zero-digit time in the cells and the clock, at the smallest size too |

The plan's `warnings3` is satisfied by nothing existing (`restored` is one size); `updated-*` already is the "default scale plus one shared row" picture and is not duplicated.
The plan's `normal` and the three occasions are the existing ones. Repository weight: the 39 average 280 KB; the 31 add about 9 MB.

### 5.3 Other suites that change for K's rows (ci names the exact set; these are the ones I expect)

| Row | Goldens |
|---|---|
| 16, 18 | `settings-time-unset` (+ `-1366x768`, `-1920x1080`; row 16 is the same clip as row 18), `-time-two-1366x768`, `-time-two-days-1920x1080`, `-time-zonechanged-two-1920x1080`, `-time-zonechanged-two-nobefore` (+ sizes), `-time-correction-in-force-1366x768`, `-time-warning` (+ sizes); other settings pictures whose list overflows |
| 20 | `usb-message-untrusted-*` (3), `usb-message-not-newer-*` (3) and `error-toast-*` (7), drawn by `ShellFixture` with a stand-in page; they change only through B's left limit (ci names which) |
| 22 | `place-confirm-clock-unset` (and the wall's `clock-unset-*` and `unavailable-1366x768`, counted above) |
| 23 | `help-none-1280x720-bottom`, `help-none-x-large-1280x720-bottom`, `help-full-1280x720-bottom`, `help-full-1366x768-bottom`, `help-full-settings-open-1280x720-bottom`, `help-bottom` |
| 26 | every suite that shows a `kit::drawButton` button (upper bound: settings 104, onboarding 13, pairing 9, place_confirm 3, and the PIN-panel and dialog pictures of lanes C and D). `usb_prompt` (14) is **not** in the bound: it draws its own buttons and is lane C's |
| D19 | the library pictures with a selected row (the library suite has 11) |
| D21 | all settings pictures (the tab strip is on every one; 104) |

Rows 16, 18, 21 (D21), 26 and D19 overlap in the settings suite; one `update_goldens` run produces them together. The reviewer reads a contact sheet of the changed set, not 100 files one by one.

### 5.4 The compare sheets (new `tests/visual/wall/test_wall_compare.cpp`)

Ruling 385: at most six sheets for the owner, each «اليوم» | «المقترح», at 1080p and 1366x768; 720p is rendered too (the plan's section 5) and goes to the reviewer, not the owner. Each sheet carries
its own variants for the owner's choices; no golden ever uses a variant.

| Sheet | Shows | For |
|---|---|---|
| 1 `everyday` | 10:00, upcoming strip, 'كبير': `normal`; also the lost tile band and the zero-digit ١٠:٠٠ | B8, B14 |
| 2 `textsizes` | `textsize-normal`, `normal`, `textsize-xlarge` side by side | B9 |
| 3 `warnings3` | `warnings3` (the strip hides), plus `updated` (the one-row wall of 1.0.3) | B10 |
| 4 `worst` | `worst` in two variants for Q1: clock floor 150 with the emergency 132 (recommended), and 132 everywhere | Q1 |
| 5 `colon` | the clock and the cells of `zeros`, in two variants for Q5: plain spaced runs, and spaced with the dimmed colon | Q5, ruling 383.1 (the dim colon drawn in the cells with no added width; dropped from the cells if it costs width) |
| 6 `next-and-shahadah` | `next-sunrise` and `next-midnight` with «الموعد القادم» (Q4), and `shahadah` with its text tokens, and `notice-shahadah` | Q4, B13, B16, row 25 |

The three clock states of ruling 383 (`clock-unset`, `clock-doubt`, `zone-only`) are in the sweep and the goldens, and each of the 70 scenes has its own
`<scene>-compare.png` in the artifact for the reviewer and the director. They are **not** a seventh owner sheet (ruling 385's limit of six); say if you want one.

**Count: 70 wall goldens (39 changed + 31 new), 6 owner sheets (12 files, 6 per size), 18 sheet files in all with 720p, and one compare image per scene in the artifact.**

### 5.5 Order of the runs

1. Phase 1A lands 28 of the 31 scenes on unchanged code (the three `menu-faded` are Phase 3 only, plan section 5); `update_goldens=true` run 1 gives their "before" goldens (the 39 existing ones are the "before" of the old scenes at `d27ff87`).
2. Phases 1B, 1C, 2A-2G, 3 land; **the wall's goldens are regenerated once, when K's Majors and `l104-words` are both on `l104-int`** (section 8): `update_goldens=true` run 2 gives the 70 "after" and the changed set of K's own suites; `wall_compare=true` gives the sheets. Lanes C and D regenerate their own screens later.
3. The reviewer reads the contact sheet and the 70 before/after pairs; the critical-reviewer reads B16's commit and Phase 3; the director sees the changed goldens (ruling 381's habit for state-deciding changes).
4. Q1, Q4 and Q5 go into the handover with sheets 1-6 as an offer (ruling 859 B5 amends 385): nothing waits for the owner's answer; a different answer later changes only a constant or a default, so it is a re-render, not a hold.

## 6. B10's residual (R4): the wording for RESIDUAL-RISKS

B10's residual stays as the plan has it (the plan's section 2 "Worst corner", rule R4, ruling 856): in the corner **event today + 2-3 warning rows (+ banner)** (by the model of section 1.3: three rows, or two with the banner; the three-row case is the restore or the security-file row, the default location and the time warning, because the update note is hidden while a time warning is due, `wall_model.cpp:188`; the update note belongs only to the "two rows with the banner" case) the dates fall to
1.2-1.3 % of the height (13-14 px type at 720p; 1.1 % today), the strip box stays at 7.2-7.5 %, the clock goes to 132 and the five times keep their floors. It is a limit, not a defect to
fix. 1.0.3 made the rows more common (section 1), so the sentence says which cases reach it and which do not: one shared row alone does not (model, section 1.3), and it is more often reachable, not newly reachable (restore + default + time was already three rows).

For `docs/rebuild/RESIDUAL-RISKS.md`, a new section «ط. حدود يحملها الإصدار 1.0.4», one row, in the file's five columns (البند | ما قد يحدث | الاحتمال | ما يراه المشغّل | ما يحدّه). It goes in with the code (Phase 3), and the percentages are corrected to what the pictures measure:

> | تاريخا اليوم (الهجري والميلادي) يصغران حين تزدحم سطور أعلى الشاشة في يوم مناسبة (أحكام ٣٨٢ و٨٥٦، قاعدة R4 من خطة تخطيط الشاشة) | إذا كان اليوم مناسبة (فيبقى شريطها ظاهراً ولا يختفي) وظهرت معه ثلاثة سطور من سطور التنبيه (الاستعادة أو ملف الأمان، وتحذير الموقع الافتراضي، وتحذير الوقت)، أو سطران مع شريط الإعلان (ويدخل في هذه الحالة الأخيرة سطر ملاحظة التحديث أيضاً)، نزل خط التاريخين تحت حدّه المريح إلى نحو ١٫٢ إلى ١٫٣ بالمئة من ارتفاع الشاشة، أي نحو ١٣ إلى ١٤ بكسل على شاشة ٧٢٠. وهذا ليس أصغر مما كان في 1.0.3 (نحو ١٫١ بالمئة) | منخفض: يحتاج مناسبة في يومها مع ثلاثة سطور معاً، أو سطرين مع شريط الإعلان. سطر ملاحظة التحديث لا يبلغه إلا مع سطر آخر وشريط الإعلان، لأنه يختفي كلما استحق تحذير الوقت | تاريخان أصغر من بقية الشاشة، مقروءان ولا يُقصّان. الساعة والأوقات الخمسة لا تصغر | مقصود (حكم ٣٨٢): الموقع والتحذيرات لا تنزل عن ٣١ وحدة تصميم، والأوقات الخمسة لا تنزل عن أرضها، والساعة لا تنزل عن ١٣٢. يزول بزوال أحد السطور (ملاحظة التحديث تنتهي بعد ٢٤ ساعة تُحسب وهي معروضة، حكم ٨١٥) أو بانتهاء يوم المناسبة |

## 7. Deviations from the plan, and what is not settled

**Deviations (both ACCEPTED, ruling 859 B6):**
- **`Scene` keeps one `goldenSize`.** The plan's Phase 1A makes `goldenSize` a `QVector<QSize> sizes` (`wall_scenes.h:24`). Since 1.0.3 every multi-size scene is simply pushed once per size
  (`wall_scenes.cpp:101-106`, `:109-113`, `:123-130`, `:134-138`, `:146-153`), so the struct, `goldens_data` (`test_wall_golden.cpp:131-148`) and `test_wall_overflow.cpp` stay as they are, and Phase 1A touches fewer files. The first six extra scenes keep their positional sizes (`sizes[i % 3]`, `:142-144`), which is why new scenes are only ever appended.
- **12/24 h is not a `cases()` bit** (section 1.2).
- **The compare test cannot `git show` inside the image** (section 5.1); the "today" side is exported by the ci host step (this one is a means, not a plan deviation of the director's list).
- **Struck from the plan:** the label under `accentText` (section 2). **Added to the plan:** Phases 2D-2G; the call site `:229`; two scenes `next-midnight` and `notice-shahadah`, and `zeros`; the tokens `noticeText` and `noticeFill`.

**Settled by the ruling or by the review since the first draft:** the label's token and the lattice residual; row 24's order; row 20's design (B, A as a test, the shell interface); the tiers; the merge gate; and that rows 16 and 18 are one clip (the golden `settings-time-unset.png`).

**Not settled (for the builder's first look at a picture, or for the director):**
- Which change row 22's card half means (the coordinates line is the only one not centred; ruling 773 may be about the card's position). The builder confirms on `place-confirm-clock-unset`.
- Whether the arch's sides cross the label's ink at 'كبير' (the widest label, section 2). If they do, the label's contrast under the stroke is 2.6-3.9:1 for a 1.2-2 px line, and the remedy is not the colour but the arch (stop it above the next block), which is a change of the plan's ornaments and would come to the director.
- Whether the label and the next prayer's name read as one block in the four pictures (the director's `textSecondary` fallback, section 0 item 1).
- Which of "whole-line end" and "tight mode" the geometry of rows 16 and 18 allows (the fade is the last resort).
- The size of row 20's shell interface: if it is more than a small change it rides to 1.0.5 (section 0 item 3).
- The scale figures are from a copy of `layoutAt` calibrated to 1.096, 0.976, 0.856, 0.736 and 0.605, with the plan's role values: model error about +-5 design px, as the plan says; the real-layout tests are the proof.
- Rows 20 and 26 reach files outside `app/wall/` (shell, kit): their pictures are many and are named by ci, not by me.
- Windows pixels stay unverified (the goldens are compared in the pinned Linux image only).
- Nothing was built or run here (no Qt): every `path:line` was read, and the checks I ran are `tools/ci/hygiene.sh` and `tools/ci/glossary_lint.py` on the tree with this file in it.

## 8. Build order (ruling 859 B)

1. **Now, on `l104-k`, touching layout and painter only:** Phase 2A (critical-builder), with 1C and 2C beside it (builder, sonnet/high). Phase 2A starts from `l104-int` when a critical-builder is free. Row 24's layout swap and its tests are in 2A.
2. **After U1 merges into `l104-int`:** rows 16 and 18 (2E), with D21's tab bar (2D', same function; K rebases on U1, section 4.3 a).
3. **After `l104-words` merges into `l104-int`:** the rows in `place_card.cpp` (row 22's card half, 2F) and `wall_strings.cpp` (B16's list entry, and the wall lines of ruling 858 point 1). U1 and the words merge into `l104-int` first, then K rebases and does these rows.
4. **Row 26:** the kit's buttons stay in K (2D); `usb_prompt`'s own buttons go to lane C after K.
5. **Goldens:** the wall's goldens are regenerated **once**, when K's Majors and the words are both on `l104-int`. Lanes C and D regenerate their own screens (PIN panels, dialogs, the stick's question) later.
6. **Row 20** (2G) comes after 2A and 1C; it rides to 1.0.5 with its line if the shell interface is more than a small change.
7. **Merge:** `l104-k` into `l104-int` with the plan's recommended defaults (section 0 item 5).
