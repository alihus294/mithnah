# Work order 4-3: slideshow, library, tracker. Report

Branch `rebuild`. Five local commits of mine, **nothing pushed**: `f2b4c21` (slideshow), `8d37198` (library), `ec39e44` (slideshow plus library: font scale and resume), `0229b24` (tracker), `a35abe2` (fixes after the advisor review). Each touches only `app/{slideshow,library,tracker}`, `tests/unit/{slideshow_ui,library_ui,tracker_ui}` and `tests/visual/{slideshow,library,tracker}`. I checked every commit's file list for paths outside that scope: none.

## Status

| Check | Result |
|---|---|
| Slideshow: paginator stable, back lands on N-1, badge equals pages shown, goldens, RTL key map | PASS |
| Library: tabs, 150 ms debounced folded search, favourites, recents (8), custom add/edit/delete with confirmation, export then import, today's dua, goldens | PASS |
| Tracker: rakahs, tasbih 34/33/33 plus hadith from tasbih.json, display-only, presets, imam roster, RTL keys, chrome auto-hide, goldens | PASS |
| Release: my 11 targets (`slideshow\|library\|tracker`) under the 3-TZ script (UTC, Asia/Baghdad, America/New_York) | PASS, 11/11 in each zone |
| Release: full ctest, run before the last fix commit | PASS, 81/81 |
| ASan/UBSan, my 7 test binaries including `test_slideshow_corpus` | PASS, after the last fix |
| `tools/ci/hygiene.sh` | PASS ("hygiene OK") |
| Windows / MinGW | NOT RUN: unverified until CI |
| Mutation check | PASS. Swapping `Left` for `Right` in the tracker key map failed 6 tracker tests. Removing the Esc-only condition on clearing the search failed 3 library tests. Sources restored afterwards. |

## Evidence

Final 3-TZ run, same result in all three zones:
```
=== ctest under TZ=UTC ===            100% tests passed, 0 tests failed out of 11
=== ctest under TZ=Asia/Baghdad ===   100% tests passed, 0 tests failed out of 11
=== ctest under TZ=America/New_York === 100% tests passed, 0 tests failed out of 11
```
ASan (`-DMITHNAH_SANITIZE=ON`):
```
test_slideshow_ui 7.30 s, test_slideshow_corpus 129.59 s, test_slideshow_golden, test_tracker_ui, test_tracker_golden: Passed
100% tests passed, 0 tests failed out of 7   (test_library_ui and test_library_golden are the other two of the seven)
```
The corpus test covers 538 visible decks at 5 window/text/font combinations. At the default 1080p wall the smallest non-text-page font size is 32 px.

Test counts at the last run: `test_library_ui` 42 passed, `test_tracker_ui` 22 passed.

## Files written

Production:
- `/home/ali/work/mithnah/app/slideshow/`: text paginator, reading layout, overlay, wiring (prefs and resume).
- `/home/ali/work/mithnah/app/library/`: `LibraryService`, `UiPrefs`, `TodayDuaSource`, `ContentPaths`, library overlay, editor and confirm dialogs, wiring.
- `/home/ali/work/mithnah/app/tracker/`: tracker overlay, strings, wiring, feature.

Tests:
- `/home/ali/work/mithnah/tests/unit/{slideshow_ui,library_ui,tracker_ui}/`
- `/home/ali/work/mithnah/tests/visual/{slideshow,library,tracker}/`: 7 + 6 + 4 goldens.

## Facts verified vs assumed

Verified:
- **Slideshow behaviour** is as in the Status table.
- **Library behaviour** is as in the Status table. A deck opened from a search result, a row click, the today card or the X button closes the library. Only an Esc key press clears the search first. A toggle key (F4/F3) or the close button always closes.
- **Crash-resume** is tested through the real trigger: first paint, deferred load, `loaded()`, resume. A session older than 30 minutes and a cleanly closed deck do not resume. The font scale persists across a restart.
- **Real data:** the real pack and data files load with no problems. Every today's-dua reference (events, weekday, Ramadan) resolves to a visible deck except `ziyarah:al-hujja` (see open items).
- **Goldens:** I looked at the library, editor, confirm, tracker rakah, tasbih, display-only and chrome-hidden images. Layouts were fixed after viewing them: row heights, label overlap, chevron/label overlap.
- **File rules:** hygiene OK, and no `throw`, `<filesystem>` or private headers in my directories. I grepped my app directories and found no system clock in them. `core/` is not touched by my commits.

Assumed or not verified:
- Windows pixels and the MinGW build.
- The goldens are compared only when `/.dockerenv` exists or `MITHNAH_GOLDENS=1`. Elsewhere they SKIP.
- The default `QFileDialog` import/export path is never run by a test. Tests inject a picker.
- The 81/81 full run, and every build and test, ran with other agents' unfinished directories hidden by empty mounts: `app/settings`, `app/wall`, `app/third_party`, `tests/unit/{settings_ui,wall}`, `tests/visual/wall` early on, later `app/pairing`, `app/wall` and their tests. My features were therefore not exercised together with theirs.

## Open items for the director

1. **Maghrib pivot for today's dua is not wired in production.** `TodayDuaSource::setMaghribProvider` exists and `pickTodaysDeck` is tested with and without a maghrib instant, but nothing installs a provider. The card follows the plain local date until the wall (4-2) calls `LibraryService::setTodayProvider` or the source's maghrib hook. `LibraryService` only lets a caller replace the whole provider.
2. **Today's dua on 15 Sha'ban shows nothing.** `eventToDeck["mahdi-birth"]` names `ziyarah:al-hujja`, which is a hidden stub (`content/review/incomplete.tsv`, director verdict). The test pins this exact set, so a content change will fail it and force a decision.
3. **Content staging gap.** `stage.ps1` (6C) stages only the pack. `data/*.json` (display-order, aliases, tasbih, auto-content, events) and the tz files are not staged. Without them the library has no display order or aliases, there is no today's card, and the tracker falls back to plain tasbih names with counts but no hadith. The app reads `<exe>/content`, overridable with `MITHNAH_CONTENT_DIR`.
4. **Font scale** lives in my own `ui-prefs.json` (schema 1: favourites, recents, font scale), not in config. The config schema has no key for it and 3A owns that file. Say if it should be a config key so it appears in backup and phone control.
5. **Not implemented:**
   - The one-time "welcome strip" from the old picker. It was not in the work order, so I removed its string.
   - The old "(غير محفوظ)" suffix on a failed imam save: a failed save now shows the catalogue error toast and reverts the choice.
6. **Page counts** depend on window size, text size and font scale. Repagination happens on open, on font or text-size change, and on window resize, never per key press. Lines per page are capped to what fits the stage, and the font size is capped so at least one line fits.
7. **Shared-dependency notes for the main session:**
   - `slideshow` now links `mithnah_app_library` (resume and prefs). Feature order is library, settings, slideshow, tracker, so the library service exists when the slideshow and tracker look it up.
   - The tracker's Friday-only preset uses the OS wall weekday from the injected clock. `setPrayerSchedule` is not touched.
   - The library installs one application-level event filter while open, only to tell an Esc press from a toggle key, because it cannot see that through `OverlayManager`.
8. **Process note:** the main session should push and run Windows CI. The Windows-only paths (MinGW compile, Qt file dialog, Windows pixels) cannot be confirmed until then. `M_PI` was replaced by a local constant for strict `-std=c++17`.
