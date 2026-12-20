<!-- Recovered 2026-12-21 from the design meeting's workflow journal (wf_c5bcb967); the original lived only in a scratch folder. Text unchanged except machine paths. Approved by ruling 382. -->

# M-G2 judgement: Draft B is the base, with Draft A's layout mechanism and phasing grafted in

**Verdict.** Use Draft B as the base. Draft A has a physics error in the cell-width cap that leaves B9 unfixed for the default 12 h clock. Graft in A's smaller mechanism (no new allocator module), A's byte-identical measurement step, and A's phasing. Treat B's clock-floor cut (R-a) as an owner choice made from the pictures, not as a default.

## Claims I checked against the code (all hold unless marked)

- One shared scale, bisected against `kClockMinDesignPx = 150`: `app/wall/wall_layout.cpp:175-197` and `wall_layout.h:75`. **Correct.**
- The row height uses `designPx * s`: `wall_layout.cpp:117-118`. CellTime is 52 and CellName is 30 (`:31-32`). The 31 design px floor for location and warnings is at `:14-20`. **Correct.**
- The clock cap uses `scale_`: `wall_painter.cpp:279`. `fitPx` has a `capScale` parameter (`:84-86`). Each cell's time is fitted on its own (`:496-497`). `lastPx` is recorded only for Location (`:131`) and the warnings. **Correct.**
- **B11 has not landed on rebuild** (B is right; A assumes 1.0.2). `kNarrowBelowPx` is still at `wall_format.h:46-48`, with its uses at `wall_layout.cpp:62,156` and `wall_painter.cpp:472-473`. The repo has no v1.0.1 or v1.0.2 tag. Both plans must gate on B11 being merged. A's "before" goldens "on 1.0.2 code" have no base yet.
- `cases()` in `tests/unit/wall/test_wall_layout.cpp:18-31` has no `restoreWarning` bit (B is right). The `>= 1.09` assert is at `:136`.
- `test_wall_golden.cpp:77-79` uses `sizes[i % 3]` (B is right).
- `app/wall/CMakeLists.txt:8` links `mithnah_app_shell`, so the wall can call shell pill helpers (both plans are right).
- The next label is hard-coded at `wall_painter.cpp:340` (`strings::nextPrayerLabel()`, `wall_strings.cpp:18`). A correctly adds `nextLabel` to the diff group at `wall_state.cpp:22`. B leaves that out; graft it, or the label will not repaint.
- The pill opacity is `setOpacity(0.45)` at `floating_menu.cpp:170`. It applies to both fill and text, so A's assumption holds.
- Shahadah `accentBright` is `#c77474` at `tokens.cpp:30` (both are right).
- `Step3-4-2.md:82-86` already lists "lower the clock minimum" as an option for B9, which supports B's R-a as a legitimate option.

## Draft A's errors and gaps (decisive)

1. **Wrong width assumption, so x-large does not work at 12 h, which is the default** (`core/config/schema.cpp:183`, `clockFormat = "12"`).
   - A takes the widest time as 3.08 em. That is ink width, back-derived from the B11 note.
   - `fitPx` actually tests advance width plus 2 × `kInkInsetEm` (`wall_painter.cpp:92`, `line_box.h:29`).
   - I ran B's cmap script on the bundled font: "١١:٥١ ص" has an advance of 3.319 em, so 3.52 em with the insets.
   - The 16:9 cell inner width is (1728 − 64) / 5 − 20 = 312.8 design px, so a ص cell caps at about 89 design px.
   - A's 'large' is already 72 × 1.25 = 90 design px. So **ص cells (fajr, sunrise, and dhuhr when it falls before noon) look the same at large and x-large**. Meanwhile م cells grow, because each cell is fitted separately, so the row shows mixed sizes.
   - A's 5.9 % figure at x-large is wrong. B9 is only half fixed.
2. **With 3 warning rows, every setting gives the floor** (A's own §1.4). So the required "the setting visibly changes the five times" fails in that case.
3. **A's event-strip drop cannot tell an event today from an upcoming one.** `LayoutInput` has no `eventToday`, so the strip would vanish on the day of the occasion itself. B protects that day.
4. **A changes shahadah `accentBright` globally.** That also changes the next-cell border, the stars and the dot. B's text-only tokens avoid this.

## Draft B's risks (what to trim or put to the owner)

- **R-a lowers the clock minimum 150 → 132, with an emergency floor of 116, and makes the clock yield first.**
  - The everyday clock drops from 9.6 % to 8.6 %.
  - This changes a ruling. Keep it only if the owner picks it from the compare sheets. Render both: A-style with 150 kept, and B-style with 132.
- **The new `wall_budget` module with a 15-step ladder, give-back pass and second pass is heavy for the problem.**
  - A's extended single bisection inside the existing `computeLayout` gives the same yield order with far less code.
  - Recommend A's mechanism, generalised to per-role scales and B's yield order (tile band → upcoming strip → secondary text → times last).
  - Add B's invariants (1-7, §2.4) as the tests.
- **Too many visual changes in one land.** These include the two-line next block (R-d), the one-line event strip, stacked mode at W/H < 1.5 (R-e), the cell geometry change (R-k) and the 0.6 suffix.
  - **Must keep:** the 0.6 suffix (or an equivalent width saving) plus one shared reference-string fit for all five times. Without them, x-large stays capped at 12 h.
  - **Optional, owner picture call:** stacked 4:3, the next-block restructure and the one-line strip. Defer them to a follow-up.
- **B's model admits ±5 design px error, and the emergency corner sits inside it.** The real-layout invariant tests must be the proof (B says so).
- **Phases 2 and 3 must merge together with the goldens** (B states this). That is one large critical change; schedule it for a single Opus builder.
- **About 27 new goldens (+6.8 MB).** Trim to the ruling 359 sizes plus the scenes the owner compares.
- **Small slip:** at 1366×768 the unit is min(1366/1920, 768/1080) = 0.7111 (height-bound), not 0.7115 as B says. It does not change any figure.
- **B's contrast test** (95th-percentile background) is new machinery. It is acceptable, but it is a follow-up rather than a blocker.

## What to graft from A

- **Phase 1a measurement hook:** record CellTime, CellName and Clock in `lastPx` with goldens byte-identical. This gives cheap red tests first (`theTextSizeChangesTheFiveTimes`, `theFiveTimesKeepTheirFloor`), and those tests are red today.
- **Phase 0 "before" goldens:** append the new scenes at the end of `extraScenes()` so existing goldens are not renamed.
- **The disjoint-file phase split:**
  - 0;
  - then layout core in parallel with palette and B16 data;
  - then painter in parallel with the pill;
  - then goldens.
- **D20 at 0.70.** B15 by emptying `corners[2]`, with the pill in `zones()` (B's version, sharing `shell::menuPillRect`).

## Merged spec, in short

- **Times:** about 74 design px at 1.0, and the setting multiplies them. The per-setting floor is B's 74 / 83.25 / 92.5.
- **All five times share one px,** from a reference fit of "٠٠:٠٠ ص" with the suffix at 0.6.
- **Five cells everywhere.**
- **Yield order:** tile band → upcoming event strip → secondary roles down to their 30 design px floors (warnings and location stay at 31) → gaps → clock (150, or 132 if the owner approves R-a) → times last, down to the per-setting floor.
- **The strip is never hidden on the event's own day.**
- **Unit tests:** B's invariants 1-7 over an extended `cases()` that adds restoreWarning, eventToday and 12/24 h.
- **Goldens:** at 1080p, 1366×768 and 720p, as ruling 359 requires.

## Open questions for the director or owner

1. Clock floor: keep 150, or move to 132 with the emergency floor 116 (R-a)?
2. May an upcoming event strip hide when space runs out (R-c)?
3. Suffix at 0.6 size (R-e): confirm, since it is needed for x-large at 12 h.
4. Wording for B16 (proposed «الموعد القادم»).
5. B14 colon spacing: B's warning holds that spaces inside the time would reorder AN runs; use explicit runs only.
6. Stacked 4:3 mode and the next-block restructure: now or later?
7. B11 must merge into rebuild first. Neither plan can start Phase 0 before that.
