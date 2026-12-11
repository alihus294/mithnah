# 2C report: core/hijri and core/events

## Status

Work order 2C is done and committed locally on `rebuild` in two commits. I did not push, so no CI has run.
- `84089f5` feat(2C): the module, tests and fixtures, 23 files. It was `7845f6e` when I made it; someone else's rebase or amend of a 2B commit rewrote local history and gave it this hash. I checked that its content is unchanged.
- `e7c2e11` fix(2C): adds `correctionSettlesOn()` and its tests.
- The branch is 9 commits ahead of `origin/rebuild`.

| Check | Result |
|---|---|
| No difference from the Hijri fixtures over the full range (1356..1500 AH, 51,383 days): `umm-al-qura`, `jafari` (base) and `islamic-civil` | PASS |
| `fromHijri(toHijri(d)) == d` on every supported day, and `toHijri(fromHijri(h)) == h` for every existing Hijri date; also with 264 operator corrections (±1 on every month of 1440..1450) and with shipped data plus a correction | PASS |
| Old fractional cases (spec item 13) now give whole days | PASS (details and the limit of the red run are under Evidence) |
| Release build, ctest under TZ=UTC, Asia/Baghdad and America/New_York (host zoneinfo mounted) | PASS, 14/14 under each zone, on the exact HEAD `e7c2e11` |
| ASan+UBSan build, ctest under the same three zones | PASS, 14/14 under each zone, run on the full change (tree identical to HEAD for my files). `test_hijri_golden` takes about 37-40 s under ASan; its timeout is 600 s |
| `gen-hijri.mjs --check` under UTC, Asia/Baghdad, America/New_York and Pacific/Auckland | PASS |
| `sha256sum -c tests/golden/SHA256SUMS` from `tools/golden` on a clean `git archive HEAD` tree | PASS, 25 OK |
| Published dates cross-check | PASS, 6 dates (sources below) |
| Windows / MinGW 8.1 CI | NOT RUN (not pushed) |
| Your docker command exactly as given (root, no `--user`) | NOT RUN; I ran the same command with `--user` and the zoneinfo mount |
| Build together with the uncommitted 2A prayer code | NOT RUN; my builds used committed HEAD (core/time included) plus my files |

## Evidence

**Final Release run on HEAD `e7c2e11`** (`git archive HEAD` into a scratch dir, then `cmake`, build and `tools/ci/ctest-tz.sh`):
```
-- mithnah core modules: common mithnah_time;mithnah_hijri;mithnah_events
=== ctest under TZ=UTC ===
100% tests passed, 0 tests failed out of 14
=== ctest under TZ=Asia/Baghdad ===
100% tests passed, 0 tests failed out of 14
=== ctest under TZ=America/New_York ===
100% tests passed, 0 tests failed out of 14
```

**ASan+UBSan (Debug, `-DMITHNAH_SANITIZE=ON`):** under each of the three zones `test_hijri_golden` passed in 36.7-40.1 s, and each run ended `100% tests passed, 0 tests failed out of 14`. No sanitizer reports, and no compiler warnings (the build is `-Werror`).

**Golden test slots (ASan run):** `fixturesPresent`, `ummAlQuraZeroDiff`, `jafariBaseIsUmmAlQura`, `islamicCivilZeroDiff`, `outsideRangeIsAnError` and `roundTripWithOverrides` all PASS. Totals: 8 passed, 0 failed.

**Red, then green:**
- **Table mutation (scratch copy only).** I swapped two month lengths of 1447 AH in the generated table, keeping the year's total. `ummAlQuraZeroDiff` and `jafariBaseIsUmmAlQura` then failed with `Actual (compareAll(...)): 30, Expected (0)`, for example `mismatch 2025-08-24: fixture 14470301, got 14470230`.
- **Old algorithm (scratch copy only).** I put a C++ port of the old `upcomingEvents` (29.5-day months) in place of mine. Three tests failed: `fractionalCaseRidaShahadah29DaySafar` (target {1447,3,1} instead of {1447,2,29}), `ridaShahadah30DaySafar`, and `upcomingRules` (window past the end of the table). Totals: 27 passed, 3 failed.
- **Limit of that red run:** the mahdi-imamate case (3/8 seen from 5 Safar) did *not* go red under the old port. C++ `int` truncates the old 32.5 and 8.5 to 32 and 8, which happen to equal the correct values. The test now pins `daysAway == 32 == daysBetween(today, date)` and `hijriTarget == {1447,3,8}`.
- Both mutations are reverted; neither is committed.

**Published dates** (tests in `test_hijri_calendar.cpp::publishedDates`):
- The range is published by R.H. van Gent ([converter](https://webspace.science.uu.nl/~gent0113/islam/ummalqura_converter.htm)): "valid from 1356 AH (14 March 1937 CE) to 1500 AH (16 November 2077 CE)". The code gives 1356/1/1 = 1937-03-14 and 1500/12/30 = 2077-11-16.
- Saudi Supreme Court decisions: 1 Ramadan 1445 = 2024-03-11 ([Saudi Gazette](https://saudigazette.com.sa/article/641095)); 1 Dhu al-Hijja 1445 = 2024-06-07, Arafah 2024-06-15, Eid al-Adha 2024-06-16 ([Saudi Gazette](https://saudigazette.com.sa/article/643395)).
- These are moon-sighting decisions. They coincide with the table; they are not the table itself.

## Files written (all mine; committed with `git add <paths>`)

- **Generator:** `/home/ali/work/mithnah/tools/golden/gen-hijri.mjs`. It produces the fixtures and the C++ table from the same ICU run; `--check` covers both.
- **Fixtures:**
  - `/home/ali/work/mithnah/tests/golden/hijri-umalqura.json` and `/home/ali/work/mithnah/tests/golden/hijri-civil.json`: plain JSON, about 465 KB each, no gzip. They record Node v24.22.1, ICU 78.3 and Unicode 17.0.
  - `/home/ali/work/mithnah/tests/golden/SHA256SUMS`: 2 lines added.
- **Golden test:**
  - `/home/ali/work/mithnah/tests/golden/hijri_test.cpp`
  - `/home/ali/work/mithnah/tests/golden/CMakeLists.txt`: my block appended after 2B's block (`# >>> 2C core/hijri ... # <<< 2C core/hijri`).
- **core/hijri** (`/home/ali/work/mithnah/core/hijri/`):
  - `CMakeLists.txt`
  - `calendar_id.h/.cpp`: ids, legacy mapping, Arabic month names
  - `hijri_calendar.h/.cpp`
  - `maghrib_pivot.h/.cpp`
  - `umm_al_qura_table.inc`: generated
- **core/events** (`/home/ali/work/mithnah/core/events/`):
  - `CMakeLists.txt`: links `mithnah_hijri`
  - `events.h/.cpp`
  - `occasion.h/.cpp`: occasion theming and auto-content
- **Unit tests:**
  - `/home/ali/work/mithnah/tests/unit/hijri/{CMakeLists.txt,test_hijri_calendar.cpp}`
  - `/home/ali/work/mithnah/tests/unit/events/{CMakeLists.txt,test_events.cpp}`

## How it behaves

**Hijri model.** Each Hijri month has a start day number. The base is the Umm al-Qura table for `jafari` and `umm-al-qura`, and 30-year-cycle arithmetic for `islamic-civil`. `toHijri` finds the last month start on or before the day; `fromHijri` is that start plus d - 1. A day outside 1356..1500 AH returns `hijri.out_of_range`; it does not fall back silently to the civil calendar.

**Calendar ids** (`parseCalendarId`):
- `jafari`, `umm-al-qura` and `islamic-civil` are the current ids.
- `intl-islamic`, `islamic` and `astronomical` map to `jafari`.
- `islamic-tbla` maps to `islamic-civil`. Those users see a Hijri day one less than before (2026-04-19 was 1447/11/3 under tbla and is 1447/11/2 under civil); a +1 correction restores it.
- Any other text gives nullopt, and the caller falls back to `jafari`.

**Precedence:** operator correction > shipped month starts > base table.
- A shipped entry may move its month start by at most 1 day.
- When a month would end up 28 or 31 days long, neighbouring starts move by the same day, outward, until a month has room.
- A cascade that would move a start another shipped entry set is `hijri.shipped_conflict`. Other errors: `shipped_implausible`, `shipped_duplicate`, `shipped_out_of_range`, `correction_invalid`, `correction_out_of_range`.
- The operator correction is a delta of ±1, applied after the shipped data, and it may move starts that shipped data set.

**Maghrib pivot:** `pivotedDay(localDate, now, optional maghrib, enabled)`. When the pivot is on and now >= maghrib, it returns `{localDate + 1 day, eve = true}`. With no maghrib instant there is no pivot. It does no 24-hour arithmetic on instants and reads no clock.

**Events:**
- Both parsers (`events.json`, `auto-content.json`) return an error value for any bad input instead of crashing, and have negative tests.
- `kDay30Rule = ShowOnDay29` (pending the reviewer) applies both to today's events and to the upcoming list.
- Upcoming list: walks days today+1 .. today+40 one at a time (40 included, today skipped), nearest first, ties in file order, limit 3. A window that runs past the end of the table is an error.

## Facts verified vs assumed

**Verified:**
- ICU 78.3 carries Umm al-Qura data for 1300..1600 AH. Only 1356..1500 is shipped, because that is the published table range.
- The 6 published dates above.
- The old spec's values: 2026-06-16 is 1448/1/1 in Umm al-Qura and 1447/12/30 in civil; `fromHijri(1447,1,30)` is 2025-07-25; 1447/2/30 does not exist.
- Safar 1447 has 29 days.
- The old `autoContent.start()` called from `lifecycle.js:128` does not exist, so `pickAutoDeck` never ran in production.

**Assumed or chosen by me, not ruled:**
- **Occasion on a day with several events:** priority shahadah > eid > wiladah. The old renderer used whichever event its 12-second rotation happened to show.
- **Auto-content inputs:** the events and Hijri date of the pivoted day, but the weekday of the local, unpivoted date, so that Thursday evening keeps Kumayl.
- **Golden scope:** the Umm al-Qura table and its fixture come from the same ICU run. A zero diff proves the lookup code, not the table. The only independent evidence is the 6 dates above.

## Open items for the director

1. **The "±1 applies to the current month only, expires at month end" rule cannot hold as written.**
   - A +1 on a 30-day month, or a -1 on a 29-day month, would make that month 31 or 28 days.
   - I keep every month at 29 or 30 days by also moving the next month start (forward), or earlier starts (backward), until a month absorbs the day. About half of all corrections are affected.
   - So the effect can outlast the corrected month. The new `correctionSettlesOn()` gives the first day from which the calendar equals the uncorrected one. It is tested on all 264 cases: from that day on the dates match; the day before still differs.
   - The app must keep the stored correction until that day. Deleting it at month end makes the wall jump back a day.
   - Please confirm the cascade, or rule otherwise.
2. **The operator correction is a delta applied on top of shipped data.** If an update later ships the same corrected start, the delta applies again and the date moves a day in mid-month. The other option is to store the operator's result as an absolute start day. Please rule; the `precedence` test currently pins the delta behaviour.
3. **A failed `create()`** (bad shipped data or correction) returns an error. The caller is expected to retry without the faulty input and log it. This is a contract for Phase 3.
4. **The range ends 2077-11-16.** Past it every call is an error value, including any upcoming-events window that crosses the end.
5. **Not wired (files I don't own):**
   - `gen-hijri.mjs --check` is not in CI or in `tools/golden/README.md`.
   - `core/hijri/umm_al_qura_table.inc` has no explicit eol attribute. It is checked in as LF (`i/lf w/lf`), and C++ does not care about line endings.
6. **Shared working tree, for the main session:**
   - The on-disk `tests/golden/CMakeLists.txt` is now 2A's in-progress version. It has dropped both the 2B and the 2C blocks. If 2A commits it as is, it deletes `test_time_tz_golden` and `test_hijri_golden`.
   - A `git add` of that file had briefly staged 2A's version into my commit. I fixed the commit by writing the index entry directly; the commit has 2B's block plus mine. I did not change 2A's working-tree file.
   - The shared scratchpad `src/` directory was also overwritten by another worker partway through my run. I moved my builds to `scratchpad/w2c-hijri/`.
7. **For the religious reviewer:** the Day30 rule, which is the owner question already pending.
