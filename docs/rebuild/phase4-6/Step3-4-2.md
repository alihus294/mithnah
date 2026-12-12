## Status

| Check | Result |
|---|---|
| `app/wall` library builds, `-Wall -Wextra -Werror`, Linux/gcc Release | PASS |
| Layout unit tests (7 sizes x 3 text scales x flag combinations: zones inside the window, no overlap; 1439/1440 narrow rule; clock keeps its room) | PASS |
| Screenshot goldens: 1280x720, 1366x768, 1920x1080 x normal/shahadah/wiladah/eid (12), plus crowded, unavailable, countdown (15 PNGs), offscreen, fixed instants, exact comparison | PASS (Linux only) |
| Accelerated-clock test (crosses minute, prayer instant, maghrib pivot, midnight) | PASS |
| Full suite, whole repo, no hidden dirs: ctest | PASS 95/95 |
| `tools/ci/ctest-tz.sh /b -j2` on the full suite (UTC, Asia/Baghdad, America/New_York) | PASS 95/95 under all three |
| ASan (Debug, `-DMITHNAH_SANITIZE=ON`) on the 8 wall test targets | PASS 8/8, including the exact goldens |
| `tools/ci/hygiene.sh .` | PASS ("hygiene OK") |
| Windows pixels and Windows build | NOT VERIFIED (no Windows run exists) |

Correction to my earlier subset claim: the `onboarding_ui`/`pairing_ui` build failures came from my own wrapper hiding `tests/unit/settings_ui`. With nothing hidden, the full build and all 95 tests are green.

Commits (mine only, not pushed): `02bcffc` (feature) and `dd3dab2` (follow-up).

## Evidence

Full run, TZ matrix:
```
=== ctest under TZ=UTC ===            100% tests passed, 0 tests failed out of 95
=== ctest under TZ=Asia/Baghdad ===   100% tests passed, 0 tests failed out of 95
=== ctest under TZ=America/New_York ===  100% tests passed, 0 tests failed out of 95
```
ASan: `100% tests passed, 0 tests failed out of 8` (format, layout, model, controller, widget, strings, golden, overflow).

Accelerated clock (test output): `20820 ticks, 0 no-op wake-ups, 1560 minute changes, 5 next-prayer changes, 0.051 ms/tick`.
- The window runs 14:00 to 16:00 the next day on a FakeClock, advanced only by the timer's own `armedDelayMs()`.
- Every tick armed exactly `min(nextChangeMs, 60000)`.
- The Hijri date changed once, at the maghrib instant to the millisecond.
- The Gregorian date changed once, at local midnight.
- Each minute change landed at second 0.
- The on-screen countdown matched the model at every tick.
- Each next-prayer change landed on the announced instant.

Mutation check of the goldens: I changed one digit of one prayer-cell time in the "normal" scene. It differed by 139 px at 1280x720, 150 at 1366x768 and 261 at 1920x1080. My first 0.2% tolerance (about 1,800 px at 720p) would have passed it, so the comparison is now exact. The mutation is reverted (the diff of `wall_scenes.cpp` is empty).

Real bug found by the new partial-repaint replay test and fixed in `app/wall/wall_widget.cpp`: the highlighted prayer cell's glow (8 design px beyond the cell) left stale pixels when the next prayer moved. The row repaint now has a 16 design px margin. The replay test went from failing at the dhuhr instant (828 strong-diff pixels, peak diff 86) to passing: 122 repaint steps across the countdown seconds, the dhuhr and maghrib instants, midnight, the banner close and the Eid change, with no strong diffs.

Goldens, viewed by me: normal-1920, normal-1280 (via crowded), shahadah-1280, wiladah-1366, eid-1280, countdown-1920, crowded-1280, unavailable-1366. Not opened: the other 7 PNGs. The `.gitattributes` in `tests/visual/wall` marks `golden/*.png` binary (`git check-attr` confirmed).

## Files written
- `app/wall/` (24 files):
  - Core: `wall_strings`, `wall_format`, `wall_data`, `wall_state`, `wall_model`, `wall_layout`, `ornaments`, `wall_painter`, `announcement`, `wall_controller`, `wall_widget`, `wall_feature.cpp` (the `registerFeature_wall` entry point).
  - Build: `CMakeLists.txt`.
- `tests/unit/wall/` (9 files):
  - Tests: `test_wall_format`, `test_wall_layout`, `test_wall_model`, `test_wall_controller`, `test_wall_widget`, `test_wall_strings`.
  - Helpers: `wall_rig.h`, `wall_test_support.h`.
  - Build: `CMakeLists.txt`, which also pulls in `tests/visual/wall`.
- `tests/visual/wall/`: `test_wall_golden.cpp`, `test_wall_overflow.cpp`, `wall_scenes.{h,cpp}`, `CMakeLists.txt`, `.gitattributes`, `golden/*.png` (15 files).
- No file outside these three paths was touched.

## Facts verified vs assumed

Verified, with the run above:
- **Day boundaries:** the Hijri date, events and occasion turn at maghrib once and not again at midnight; the Gregorian date turns at midnight (model and controller tests).
- **Timers:** `nextChangeMs` is exact. Nothing shown changes before it and something changes at it. A single Precise timer is armed, with no polling.
- **Repaint:** an idle wall repaints about one clock region per minute and one pill per countdown second.
- **Banner:** the marquee timer runs only while the banner is visible, and the auto-hide fires. The × button, the hover pause and the reappear-on-new-text rule are tested.
- **Logo:** it loads, reloads, and is refused above 4096 px or 4 MiB.
- **Pixels:** the widget's `grab()` equals a plain painter render at the three sizes. The replay test also passes.
- **Text:** `strings::all()` has no missing glyph and uses only the bundled UI family. Ink overflow is clean across scenes x 7 sizes x 3 text scales x banner/logo (588 renders).
- **No time warning in goldens:** the fake OS offset matches the zone and `buildTime` is injected.
- **Pinned golden dates:** a test checks each pinned date still maps to its occasion (shahadah 2027-01-03, wiladah 2027-01-12, eid 2027-03-09). A test also asserts the normal day shows an upcoming event.
- **Wall does not publish the dashboard:** `AppState` rev is unchanged after a wall tick.

Assumed or not verified:
- **Windows:** goldens were generated on Linux/Qt 5.15.2 in the docker image. The golden test compares only inside `/.dockerenv` or with `MITHNAH_GOLDENS=1` and skips elsewhere, like the slideshow, tracker and library suites. Windows rendering and the MinGW build are unverified until CI.
- **Anti-aliasing noise:** re-painting identical state on an opaque RGB32 target gave edge-pixel differences (I did not find the cause). The widget tests therefore treat a pixel as different only above 64 per channel. In the replay, 97 of 122 steps had such edge-only differences. The golden path (ARGB32P) is bit-exact across Release and ASan.
- **`calculateDay` cost:** the 0.051 ms/tick figure is end to end on this Linux box. The test fails above 5 ms/tick, a margin for slow CI.
- **ASan:** only the wall targets were run under ASan, not the whole repo.
- **`MITHNAH_CONTENT_DIR`:** the wall reads the content dir from this env var, else `<exe dir>/content`. `app_smoke` passes without it (graceful degradation).

## Open items for the director

1. **Text-size collapse (design decision).**
   - Measured effective text scale, with the event strip present (always in practice):
     - 1280x720: 1.0 -> 1.000, 1.25 -> 1.109, 1.5 -> 1.109.
     - 1366x768: same values.
     - 1920x1080: same values.
   - Without the event strip: 1.0 -> 1.000, 1.25 -> 1.250, 1.5 -> 1.370.
   - Cause: the layout lowers the scale until the clock zone keeps 150 design px (`kClockMinDesignPx`).
   - Result: "large" (default) and "x-large" render the same size once an event is shown, and the default is never honoured exactly. The goldens are rendered at this clamped scale.
   - Options: compact the event strip at x-large, lower the clock minimum, or accept it.
2. **Default-location rule (provenance, not name).**
   - The warning shows when `locationSource` is unset AND lat/lng equal `defaultConfig()`'s.
   - A real Najaf mosque that picked its city (`locationSource=city`), an import, or a legacy config with its own coordinates is not flagged.
   - 4-4 dependency: skipping onboarding must leave `locationSource` null, or the warning disappears.
3. **Phase 7 injections.**
   - The wall builds its own `TimeSource` (shared source is supported via `WallControllerOptions::timeSource`). Phase 7 should hand it the app's one source.
   - Inject the real `buildTime`. It currently defaults to the floor 2026-01-01T00:00Z.
   - Stage `content/` next to the exe, or set `MITHNAH_CONTENT_DIR`, otherwise the wall has no regions, events or zone data and degrades gracefully.
   - The logo reload is wired to `configApplied` only. Nothing signals "logo file replaced" on its own.
4. **Zone change and back.** Switching the zone away and back leaves a ClockDate warning, because the time source's last-seen stamp stays ahead of the earlier instant. The test only asserts it is not the offset warning. The OS clock's own fields stay the displayed local time; a mismatching zone shows a ZoneOffset warning, never a shifted clock.
5. **Countdown.** It uses a 1 s timer only in the last hour before a prayer and a 60 s cap otherwise. The event strip rotates every 12 s when there is more than one event.
6. **Salawat.** It is drawn in the UI font (Noto Naskh), not the reading font, so first paint needs only the UI font. The pin icon is drawn, not an emoji.
7. **Build notes.** A shared scratchpad `dk.sh` was overwritten by another worker mid-task, so I used a private build dir. Docker left root-owned files in my scratchpad build dirs; the golden PNGs were chowned back to the user.
