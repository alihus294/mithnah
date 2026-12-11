## Status

| Check | Result |
|---|---|
| 0d: re-run of the CHECK loop (4 TZs) plus `sha256sum -c` | **PASS** (re-run by me) |
| 0d: TZ independence, with extra zones Pacific/Chatham, Asia/Kathmandu, America/St_Johns | **PASS** (prayer and legacy) |
| 0d: comparison with a second source (my own PrayTimes.org implementation in scratch, not in the repo) | **PASS with explained outliers.** I compared all 1,358,994 Rounding.None values, not just 20. Dhuhr, sunrise and sunset agree within 2 min almost everywhere. Every case over 2 min has an explanation (below). |
| 0d: NOTES.md claims against adhan 4.4.3 source | **CONFIRMED** for every claim I checked. One adhan behaviour is missing from NOTES (asr in polar winter). |
| 0d: Layer 2 really calls the old calculator | **CONFIRMED** |
| 0a: vision review | **PARTIAL.** I found one real defect in the recommended configuration (path B + Scheherazade New). I did not look at every PNG (coverage below). |

## Evidence: 0d

**Check loop** (`npm ci`, then the README loop over UTC, Asia/Baghdad, America/New_York, Pacific/Auckland, then `sha256sum -c`). Tail of the output:
```
OK: 16 file(s) checked, 0 problem(s), TZ=UTC
OK: 6 file(s) checked, 0 problem(s), TZ=UTC
OK: 1 file(s) checked, 0 problem(s), TZ=UTC
...
../../tests/golden/prayer-diagnostics.json: OK
../../tests/golden/tz-offsets.json: OK
sha exit=0
```
The extra zones (Pacific/Chatham, Asia/Kathmandu, America/St_Johns) all printed `OK: 16 file(s)` and `OK: 6 file(s)`.

**Second source.** I wrote the PrayTimes v2.3 formulas myself: `/tmp/claude-1000/s/303728979244/scratchpad/pt/praytimes.py`, with the driver `compare.py` in the same folder. It reads each method's parameters from the fixture header, removes the adhan minute adjustments, and uses isha = sunset + interval, as adhan does. Results:
- **Agreement:** dhuhr max 0.11 min in all methods. Sunrise max 2.98 and sunset max 4.04 min, but only 6 and 4 values per method go over 2 min (all Chatham and the far north).
- **Total over 2 min:** 8,751 of 1,358,994. 8,548 of them are in cities at |lat| ≥ 55; the other 203 are listed below.
- **Spot checks inside 2 min (diff in min):**
  - Karachi / lahore / 2026-12-21 asr: 0.03
  - Tehran / kathmandu / 2026-03-11 sunset: −0.01
  - Dubai / kiritimati / 2026-03-21 asr: 0.61
  - QatifShia / qatif / 2027-03-20 isha: −0.01
  - Singapore / paris / 2027-06-09 isha: 1.14
  - JafariWide / apia / 2027-09-22 maghrib: −0.004
  - JafariWide / tromso / 2027-11-16 dhuhr: 0.001
  - JafariWide / oslo / 2026-12-06 fajr: 0.08
  - Singapore / reykjavik / 2026-06-21 isha: 0.12
  - QatifShia / helsinki / 2026-11-06 asrHanafi: −1.2
  - …and about 16 more. Kiritimati and Apia agree, which independently confirms how adhan reads the civil date there (NOTES item 6).

**Why some values differ by more than 2 min:**
1. **Chatham fajr and sunrise (about 2.2 min).** I measured the sun's altitude at both instants with an independent ephemeris (`alt.py`). Fajr 2027-02-04 at the adhan instant is −16.004° against a −16° target; at the PrayTimes instant it is −15.72°. Sunrise is −0.833° for adhan and −0.59° for PrayTimes. So adhan is right and my one-iteration PrayTimes is wrong near the antimeridian.
2. **High-latitude fajr and isha** (London, Berlin, Ushuaia, Vancouver, the Nordic cities). These come from the different night-length rules: adhan uses tomorrow's sunrise minus sunset, PrayTimes uses the same day. The values involved are the fallback times, not angle times. Across 9 methods, every fajr, isha and maghrib that is not a fallback sits on its target angle within 0.05°. Sunrise and sunset sit within 0.018°.
3. **Asr in winter at high latitude** (Anchorage, Reykjavik, Helsinki: 2–5 min). The asr altitude there is within about 1.5° of the noon altitude, so a tiny difference in declination moves the time a lot. This is expected sensitivity, not an error.
4. **Tromsø asr: real adhan garbage, not documented in NOTES (new finding).** In Jafari, 7 asr rows come *before* dhuhr, 26 asr rows have the sun *below the horizon*, and 2 come after maghrib. MoonsightingCommittee has the same pattern. Examples: 2026-11-21 asr `09:36:35Z` against dhuhr `10:30:01Z`; 2028-01-20 asr `17:29:07Z` with the sun at −21.8°.
   - These values are not null, so the old calculator's validity check (`calculator.js:74`) lets them through.
   - In the app this is reachable only with MoonsightingCommittee above 65°, because that method skips the polar guard. Tromsø on 11-21 has a valid sunrise, so the app would show it.
   - The fixtures pin this faithfully. The director should decide whether the port reproduces it or guards against it.
5. **Maghrib and isha semantics:** isha is counted from sunset, and the angle-based maghrib falls back to sunset. Both are expected differences (they are adhan semantics, NOTES items 1 and 2).

**NOTES.md claims against adhan 4.4.3** (`tools/golden/node_modules/adhan/lib/cjs`; `package.json` says version 4.4.3):
- **Local Y/M/D:** CONFIRMED (`SolarTime.js:26`, `PrayerTimes.js:47-49`, `DateUtils.js:20-26`).
- **Floor chain in TimeComponents:** CONFIRMED (`TimeComponents.js`).
- **isha = sunset + interval:** CONFIRMED (`dateByAddingMinutes(sunsetTime, ishaInterval)` in `PrayerTimes.js`).
- **Angle maghrib only when `sunset < angle && isha > angle`:** CONFIRMED. I counted 118 rows myself (Reykjavik 18/18/20/22, Tromsø 8/8/12/12).
- **QatifShia:** `ishaMinusSunsetNot90 = 0` and `ishaMinusMaghribIs90 = 32`: CONFIRMED.
- **Rounding.Nearest keeps milliseconds** (`roundedMinute` uses `getUTCSeconds` plus whole seconds): CONFIRMED. I recounted 5,910 of 1,381,980 Nearest values.
- **No Ramadan rule:** CONFIRMED (`grep -ril ramadan` gives 0).
- **MoonsightingCommittee ≥ 55 uses night/7:** CONFIRMED.
- **Boundary probes:** they patch the export objects, which PrayerTimes reads at call time through `(0, _DateUtils.x)`. The internal call inside `roundedMinute` is not seen by the probe, and that is the intended behaviour. The probes do not change any value: `--check` passes.

**Layer 2:**
- `gen-legacy.mjs:21-24` loads `src/main/prayer-times/{calculator,defaults,cache,index}.js` and calls `calculateForDate` (line 59) and `getTodayAndNext` (line 276).
- `git diff a0fa375 fa97e24 -- src/` is empty.
- `legacy-calc.json` najaf / 2026-03-01 matches the Layer 1 Nearest values exactly and adds the legacy-only `midnight`.

## Evidence: 0a vision review

- **Final run:** 48823374002 (head 0e09608). The linux, windows and compare jobs all succeeded. Its log has `== RESULT: PASS (... path B PASS with 3/3 fonts ...)`.
- **Same images as I reviewed:** I downloaded `arabic-windows` (118 MB) with `gh run download`. `diff -rq` against the local `out/arabic/windows/hb-freetype-hintnone/sheets` found no difference.
- **No HarfBuzz reference images exist.** The references are JSON only (glyph ids and positions), so path B *is* the HarfBuzz 15 rendering. My comparison is path B against path A plus my own reading of the text.

**What I viewed:**
- Path B on Windows FreeType: all 13 Scheherazade New sheets. Sheets 05 and 12 are 3969 and 3921 px wide and were downscaled on display, so I cropped sheet 12.
- Noto Naskh sheets 01, 02 and 09; Amiri sheet 09.
- Composites of s51, s14, s56, s61 and s66 across all 3 fonts × path A and path B, at full size per string.

**Correct in what I viewed:**
- **Joining and RTL order:** s01–s03 times and dates. Latin and Arabic-Indic digit order is right; ١٤٤٨ and 2027 run LTR.
- **Bidi:** s04 mixed "Surah 112 : 1-4" is correct. Parentheses are mirrored in s28 and s71. In s39, "١." is ordered correctly.
- **Ligatures:** لا and لإ/لأ (s11, s37), ﷲ U+FDF2 with shadda and dagger alef (s07, s10, s26, s36, s41), ﷺ U+FDFA (s38, s39, s42–s44).
- **Persian and Urdu letters:** U+06D2 (s16), U+0672 (s13), heh goal and Farsi yeh.
- **Ayah rings:** digits sit inside the ring in s15, s45–s50, s52–s60, s62–s66 for Scheherazade path B.
- **Clipping:** I saw no clipped marks in the sheets, which use padded bands. I did not re-measure G2 pixels myself.

**Defects found:**
1. **BLOCKING for "Scheherazade New + path B" as the only font: s51 `طَعَامُ الْاَثِيْمِ٤ۖۛۚ۝۴۴`** (a digit carrying waqf marks right before U+06DD).
   - **Path B Scheherazade:** the ring is drawn **empty**, ۴۴ sits outside it, and ٤ is shrunk and detached far to the left.
   - **Path A Scheherazade** (HarfBuzz 1.7.4) renders it correctly.
   - **Noto and Amiri on path B** render it correctly. They are broken on path A.
   - **Why the gate missed it:** G1 only checks that the app equals HarfBuzz 15, and HarfBuzz 15 itself produces this output.
   - **How common:** 2 occurrences in the app's content (`sura-dukhan.json`, `sura-waqia.json`).
   - **Contradiction:** this conflicts with the 0a claim that Scheherazade "renders ayah numbers inside their rings".
2. **Medium: digit + waqf mark (`١ۚ`, `١ۙ۬`, `١۫`; 113 occurrences in the content).** On path B, in all three fonts, the mark lands over the *preceding letter*, to the right of ١, not over the digit (s14, s56, s61, s62, s66). It is consistent with HarfBuzz 15, so it looks like the fonts lack anchors for digits. Amiri has visible collisions in s61 and s66. Path A is worse: the mark is drawn left of the digit.
3. **Minor:**
   - Amiri places marks very high, sometimes stacked oddly (s49, s50, s53). This matches the large headroom it needs (0.70 em).
   - Noto's ﴿﴾ are plain brace shapes with dots.

## Font recommendation

Path B (app-linked HarfBuzz 15 + QGlyphRun) on FreeType with hinting off, as 0a recommends. For the font itself:
- **Noto Naskh Arabic** is the safer body font for Quranic text. It is correct on s51, has the smallest headroom (0.45 / 0.05 em) and has clean rings.
- **Scheherazade New** is acceptable for dua and UI text only if s51-type sequences are handled. Two options: keep a regression test for s51, or check whether a newer Scheherazade release or HarfBuzz version fixes it.
- **Amiri** I would not use, because of mark collisions and the headroom it needs.

The director should decide. My evidence is the s51 composite at `/tmp/claude-1000/s/303728979244/scratchpad/s51.png` (rows 1–3: path B Scheherazade, Noto, Amiri; rows 4–6: path A in the same order).

## Files written

Scratch only, nothing in the repo:
- `/tmp/claude-1000/s/303728979244/scratchpad/pt/` (`praytimes.py`, `compare.py`, `alt.py`, `altall.py`, `asr.py`, `asr2.py`, `mg.py`, `ch2.py`)
- `/tmp/claude-1000/s/303728979244/scratchpad/ci/win/` (the downloaded artifact)
- `s51.png`, `digitmarks.png`, `dm1.png`, `dm2.png` and the sheet-12 crops (`sch12r.png`, `sch12l.png`) in `/tmp/claude-1000/s/303728979244/scratchpad/`

`npm ci` reinstalled `tools/golden/node_modules`, which is gitignored.

## Facts verified vs assumed

- **Verified:** everything above was measured locally against the adhan 4.4.3 source and the fixtures. The CI run status and log line come from `gh run view`. No web sources were used.
- **Assumed:**
  - My altitude check uses a low-precision solar ephemeris (about 0.01°). It is enough to rank adhan against PrayTimes, but it is not an authority.
  - I did not root-cause the s51 defect (HarfBuzz ≥ 2 handling of U+06DD after a digit with marks, or a Scheherazade lookup).

## Not checked

- **Sheets not viewed:**
  - Noto sheets 03–08 and 10–13.
  - Amiri sheets 01–08 and 10–13.
  - Path A sheets beyond the composites, and the DirectWrite and GDI sheets.
  - All Linux sheets (G3/G5 say they are identical).
  - Scheherazade sheets 03, 04 and 05 were checked only at reduced display scale.
- **0a G2:** I did not re-measure the line-box numbers myself.
- **0d:** I did not re-check `gen-tz` content against an independent tzdata source. I did not check Layer 2's maghrib-delay, adjustments or next-prayer values beyond the najaf row. MoonsightingCommittee fajr and isha (seasonal model) were not compared with any second source.