## Review of 4-2 (wall) and 4-3 (slideshow, library, tracker), HEAD dd3dab2, branch rebuild

Read-only. I built in docker into the scratchpad and edited nothing in the repo.

### Re-run results (my own runs)
| Check | Result |
|---|---|
| Full Release build of the whole tree (693 targets, nothing hidden) | PASS |
| Full `ctest`, offscreen | PASS: "100% tests passed, 0 tests failed out of 95" |
| wall, slideshow, library, tracker targets (20), 3-TZ script (UTC, Asia/Baghdad, America/New_York) | PASS: 20/20 in each zone |
| Goldens re-run (`test_wall_golden` verbose) | 18 passed, 0 skipped |
| `tools/ci/hygiene.sh .` | "hygiene OK" |
| grep of wall, slideshow, library, tracker for system clock, `throw`, `<filesystem>`, private headers | none found |
| ASan/UBSan | NOT RE-RUN |
| Mutation checks (claimed by both reports) | NOT RE-RUN, I did not touch the source |
| Windows / MinGW | NOT RUN |

- 4-3's old "81/81 with other agents' directories hidden" is superseded. The whole tree now runs together and passes 95/95.
- I also ran the real `mithnah` binary offscreen with `--size`, a fresh data dir, `onboardingCompleted:true` and `MITHNAH_CONTENT_DIR=/src/content`. It rendered 1024x768 and 1920x1080 and shows no overlap. With real data it shows the event strip, 4 or 5 prayer cells, the default-location warning and the time-zone warning. The zone warning is expected because the container is UTC and the config says Asia/Baghdad. The floating "القائمة" button sits over the bottom-left ornament, which is acceptable.

### Claims, one by one

**4-2**
- Layout unit tests, 1439/1440 rule, accelerated clock, full suite, 3-TZ: CONFIRMED by my runs.
- Goldens are compared exactly: CONFIRMED. `tests/visual/wall/test_wall_golden.cpp:8` says a tolerance was rejected, and the run has 0 skipped.
- Glow repaint margin fix: CONFIRMED in source at `app/wall/wall_widget.cpp:146` (16 design px margin). The widget replay test passes.
- Pinned dates match their occasions: CONFIRMED by eye. Eid is 2027-03-09, a Tuesday, 1 Shawwal 1448. Shahadah is 2027-01-03, a Sunday, 25 Rajab. Wiladah is 2027-01-12, a Tuesday, 4 Sha'ban. The countdowns match 10:00 against the prayer times.
- Wall does not publish the dashboard: covered by tests that pass (not examined further).
- ASan 8/8: UNCERTAIN, not re-run.

**4-3**
- Paginator stable and back lands on N-1: CONFIRMED. `test_slideshow_ui` passes `paginatorIsStableAndKeepsTheTextExactly` and `backLandsOnThePreviousPageNotTheFirstSubPageOfThePreviousSlide`. `core/slideshow/slideshow.cpp` navigate/repaginate logic read, no defect found.
- Badge equals pages shown: CONFIRMED (`theBadgeEqualsThePagesShownAndEveryPageShowsOnce`). The golden shows "الصفحة ٢ من ٦".
- RTL key map (Left = next, Right = previous, consistent in slideshow, library tabs and tracker): CONFIRMED in `slideshow_overlay.cpp` and `tracker_overlay.cpp`. The hint line "السهم الأيسر: التالي" agrees.
- Library tabs, 150 ms debounce (`library_overlay.h:28`), folded search, favourites (cap 50), recents (cap 8), custom add/edit/delete with a confirm whose safe default is Cancel, export/import, today card: CONFIRMED by tests and by looking at the goldens.
- Custom-content limits match the spec numbers: title 200, body 20000, 100 per tab, import cap, `kBodyWarnAt` 18000.
- Crash-resume through the real first-paint trigger: CONFIRMED by test (`crashResumeReopensTheDeckOnItsPage`, stale session, closed deck).
- 4-3 open item 1 (maghrib provider not wired): CONFIRMED. No call to `setMaghribProvider` or `setTodayProvider` exists in `app/` or `tests/`. The wall already computes `maghribToday` (`wall_model.cpp`), so wiring it is cheap.
- 4-3 open item 2 (`ziyarah:al-hujja` is a stub): CONFIRMED. It is in `content/data/auto-content.json:47` and `content/review/incomplete.tsv:8`.
- 4-3 open item 3 (staging gap): CONFIRMED, and it is wider than reported. `tools/ci/stage.ps1` stages only `content\content.pack`. The wall also reads `content/data/regions.json`, `content/data/events.json` and `content/tz` (`app/wall/wall_data.cpp:21-33`). Without them an installed build has no event strip, no zone-correct times and no zone-offset warning. The default method Jafari still works.

### Golden images I opened at full size
- Wall: normal 1280, 1366 and 1920; shahadah 1280; wiladah 1920; eid 1366; crowded 1280; unavailable 1366; countdown 1920; plus my own live renders at 1024x768 and 1920x1080.
- Slideshow: text 1920, text-eid 1920, chrome 1280, title 1280, section 1280.
- Library: library, search, favourites, sections, editor, confirm.
- Tracker: rakah, tasbih, display-only.
- Arabic shaping, diacritics, Arabic-Indic digits, bidi mixing ("F3") and the circled honorific mark all render correctly. The RTL order is right: tasbih tiles run 34, 33, 33 from the right, rakah dots fill from the right, and the Save button sits on the right in the editor.
- Layout is clean at 1024x768, 1280x720, 1366x768 and 1920x1080: no overlap or clipping, and sunrise is dropped below 1440 wide.
- Occasion theming is distinct. Shahadah is maroon with rose accents, wiladah is olive with green accents, eid is gold on green, normal is tan on green. Text contrast is acceptable in all four.
- Not opened: wall shahadah/wiladah/eid at the other sizes (7 PNGs), slideshow blank, tracker chrome-hidden.

### Blocking defects
None found in 4-2 or 4-3. The code, tests and goldens are consistent with their reports. Items below are for the director to rule on.

### Non-blocking findings
1. **Golden gate does not run in GitHub CI.** The golden suites run only when `/.dockerenv` exists or `MITHNAH_GOLDENS=1` is set (e.g. `tests/visual/wall/test_wall_golden.cpp:22`). `.github/workflows/ci.yml` uses `ubuntu-22.04` with no container, and no workflow sets the variable. On CI the goldens SKIP, so only a local docker run protects pixels. A fix is to run the Linux job in `mithnah-qt-dev`, or set `MITHNAH_GOLDENS=1` there.
2. **Stale page count after editing a custom item.** `app/library/library_overlay.cpp:408` only queues keys not already in `pages_`, and the `changed()` handler calls `rebuild()` (line 297) without clearing `pages_`. A custom item edited in place keeps its old key, so the old "N صفحة" stays until the library is closed and reopened. I found this by reading the code and did not reproduce it with a test.
3. **Director's "ليلة …" recommendation is not implemented** (`DIRECTOR-VERDICT.md:200`). After maghrib the wall shows tomorrow's Hijri date with no label, next to today's Gregorian date. `hijriText` at `wall_format.cpp:70` has no night marker. This needs a decision, not necessarily a fix.
4. **Library cards omit the source** that the spec lists (spec-renderer-2: cards show page count, source and star). Only the title, page count and star are drawn.
5. **Edit icon reads as a diagonal arrow, not a pencil.** `drawPencil` at `library_overlay.cpp:48` draws a line plus two stubs, which looks like "↙" in the sections golden. The star and bin icons have no text label. That is hard to read for elderly operators.
6. **Arabic count grammar.** `strings::pages` (`library/strings_ar.cpp:20`) gives "٣ صفحة". It should be "٣ صفحات" (3 to 10) and "صفحتان" for 2.
7. **Small text at 1280x720.** The location line and the default-location and time warnings are about 12 to 16 px tall. This is fine for the operator at the PC, but poor for a hall display.
8. **Slideshow line gap looks loose.** In the text goldens the two lines are about 3 glyph heights apart. It follows the uniform line-pitch rule, so it is a design call.
9. **Backup scope.** Custom items (`custom-content.json`) and favourites (`ui-prefs.json`) are not referenced by anything outside `app/library`, so the Settings backup does not cover them. The old spec flagged this as a defect. Only the separate Export button covers them.
10. **Brand mismatch (4-4, outside my scope).** `app/onboarding/strings_ar.cpp:16` says "مرحباً بكم في منارة". The shell and the default mosque name use "مئذنة".
11. **Unchecked event date (content).** Fatima al-Ma'sumah's death is carried over from the old data as month 11, day 10 (`content/data/events.json:291-292`). I recall the commonly observed date as 10 Rabi' al-Thani, but I did not check a source. A scholar should confirm.
12. **Smaller points.**
    - The library's "welcome strip shown once" from the old spec is absent. It is not in the work order.
    - `slideshow_overlay.cpp:129` has a comment that contradicts the code about the order of the "+" and "-" buttons. The behaviour is fine.
    - The tracker's imam-picker label sits slightly high in its button.
    - The default `QFileDialog` import/export path is untested and unverified on Windows. Tests inject a picker, and the dialog uses default fonts and styling.

### What I did not check
- ASan/UBSan runs and the claimed mutation checks.
- Windows pixels and the MinGW build.
- `app/main.cpp` wiring beyond the screenshot runs.
- Slideshow and library goldens at other sizes (only 1280x720 and 1920x1080 exist for the slideshow).
- The 538-deck corpus test internals; I only confirmed it passes.
- Core-module logic (`core/events`, `core/hijri`, `core/prayer`) beyond how the wall uses them.
- Whether the editor's text boxes behave well with an IME or paste of very long text.
- Touch input.

### Files
- Wall: `/home/ali/work/mithnah/app/wall/`, `/home/ali/work/mithnah/tests/visual/wall/golden/`
- Slideshow: `/home/ali/work/mithnah/app/slideshow/`
- Library: `/home/ali/work/mithnah/app/library/`
- Tracker: `/home/ali/work/mithnah/app/tracker/`
- Other goldens: `/home/ali/work/mithnah/tests/visual/{slideshow,library,tracker}/golden/`
- Staging gap: `/home/ali/work/mithnah/tools/ci/stage.ps1`
- Build and logs (scratchpad): `/tmp/claude-1000/s/303728979244/scratchpad/b/` (`ctest-full.log`, `tz.log`, `wall-1024x768.png`, `wall-1920x1080.png`)
