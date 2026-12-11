# Critical review: 2B core/time, 2C core/hijri+events, F-D protocol fixes

Tree: `git archive HEAD` (HEAD `4e1e5a5`, which includes 2B `7cf114c`/`9c20313`, 2C `84089f5`/`e7c2e11`, F-D `ad8cea9`/`2af26f8`, plus the 2A prayer commits). I built it in `mithnah-qt-dev` with `--user`, the host zoneinfo mounted and `-j4`. Read-only throughout: nothing in the repo was edited, committed or pushed.

## Status
| Check | Result |
|---|---|
| Release build + `tools/ci/ctest-tz.sh` (UTC, Asia/Baghdad, America/New_York) | PASS. 16/16 under each zone (now 16 tests because 2A is in) |
| ASan+UBSan Debug + ctest-tz | PASS. 16/16 under each zone. `test_hijri_golden` 37–38 s |
| Golden/fuzz output lines | CONFIRMED: `tz golden: zones=76 samples=1776 transitions=254 diffs=0`, `footer-only pass: samples=1776 differing=[Africa/Casablanca]`, `fuzz: accepted=1106 rejected=28894` |
| My malformed TZif corpus (66 hand-built files) under ASan+UBSan | PASS. 0 sanitizer reports. Every malformed file is rejected with the right code. The 14 accepted files were exercised at int64 extremes: offsetAt/wallAt at INT64_MIN/MAX, `transitionsBetween(INT64_MIN, INT64_MAX)`, and fromWall in years 1/2/9998/9999 |
| DST gap/overlap semantics, differential test | PASS. 112,588 wall times (76 golden zones, ±90 min around every transition 1975–2075 plus random ones) checked against Python `zoneinfo` (a separate TZif+footer implementation) reading the same `content/tz`, using fold=0/1 rules: 76,074 unique, 18,277 gap, 18,237 overlap, **0 mismatches** in kind, utc and secondUtc |
| `gen-hijri.mjs --check` under UTC, Baghdad, New_York, Kiritimati, Adak | PASS |
| Islamic-civil fixture vs an independent formula (Reingold fixed-from-islamic, written by me in Python) | PASS. 51,383 days, 0 mismatches |
| Umm al-Qura spot dates | PASS. 12 of 12 (1356/1/1, 1500/12/30, 1 Ramadan 1443–1447, 1 Muharram 1420/1446/1447, Eid al-Adha 1445). The expected values come from my memory and the report's sources, not from a fresh lookup |
| Correction sweep: ±1 on all 1,740 months (3,480 calendars) | PASS. Round-trip failures 0 over the full range, month lengths always 29/30, and `correctionSettlesOn()` equals the brute-force "last differing day + 1" for every month except 2 cases at the very end of the table (nit N4) |
| Precedence and limits | PASS. Shipped +1 then correction +1 gives the right first day. Shipped ±2 → `shipped_implausible`, adjacent squeeze → `shipped_conflict`, 1501 → `correction_out_of_range`, Δ=2 → `correction_invalid` |
| Upcoming arithmetic, my own cases | PASS. A day-30 event in a 29-day Dhu al-Hijja is shown on 1447/12/29 = 2026-06-15 (+26 days from 2026-05-20). The year wraps to 1448/1/1 (+27). Ramadan 30 → 9/29 in a 29-day month. `daysAhead` of 0 or -5 gives an empty list |
| `validate.mjs` | PASS, rc=0. `valid 57/57 passed, invalid 80/80 rejected`, `client 26/26, server 12/12`, `RESULT: PASS` |
| Old `probe.mjs` / `probe2.mjs` re-run | CONFIRMED. All wall-text and deck-id probes are rejected. The 4 ACCEPTED (dup_type, page_float_int, timesync_2099, id_dash) are as explained |
| New schema probes (`probe3.mjs`) | PARTIAL (finding F-D-1) |
| Hygiene greps (QDateTime, system_clock, localtime, QTimeZone, getenv) on time/hijri/events | PASS. The only hit is a comment at zone.h:4. All 22 files are `i/lf w/lf` |
| `measure.mjs` sizes | NOT CHECKED. My old scratch copy is stale: it fails on `accuracyM`, which is now correctly rejected. I did not find F-D's updated copy |
| Windows/MinGW CI | NOT RUN (nothing pushed) |

## Blocking / important defects

**B1 (important, 2B vs protocol README 4.3): the "no nagging" suppression does not match the normative text.**
- `core/time/time_source.cpp:108-115` suppresses only when the new proposal's resulting correction is within 2 min of the declined one (`apart > -kIgnoreBelowMs && apart < kIgnoreBelowMs`).
- README 4.3 point 4 says: for 10 min after a decline or timeout, "every `time.sync` whose difference is 2 minutes or more is answered … suppressed, from any device, and the panel is not shown".
- The 2B test pins the divergent behaviour: `tests/unit/time/test_time_source.cpp:244-245` ("a clearly different time still prompts" → `NeedsConfirmation`).
- Failure scenario: a stolen device token sends `time.sync` every 10 s (the rate limit) with a different time each time (+1 h, +3 h, +5 h …). Every one passes, and the panel is back on the wall indefinitely. That is exactly what README 4.3 says suppression prevents.
- 2B's claim that `9c20313` "aligns time.sync with protocol README 4.3" is therefore REFUTED for this point.

**B2 (important, API gap between 2B and F-D): core cannot report "suppressed".**
- `ProposalOutcome` (`time_source.h`) has no Suppressed value. Suppression returns `IgnoredSmall` (time_source.cpp:112).
- The schema rejects `time.synced {outcome:"ignored"}` with |offsetMs| ≥ 120000; my probe shows `exclusiveMaximum@/payload/offsetMs`.
- Phase 5 would have to infer "suppressed" from `IgnoredSmall` plus |deltaMs| ≥ 2 min. Add an explicit outcome, and fix B1 together with it.

## Non-blocking
- **F-D-1 (medium, `remote-protocol.schema.json` `$defs/WallText`): some invisible or format characters are still accepted.**
  - Accepted anywhere: U+206A–206F, including U+206C INHIBIT ARABIC FORM SHAPING; U+FFF9–FFFB; the noncharacters U+FFFE and U+FDD0.
  - Accepted as the only "visible" character: U+2061–2064, U+3164 and U+115F (Hangul fillers), U+2800, a lone U+0651, a lone U+FE0F, U+E0041 (tag), U+0600 and U+FFFC.
  - So an announcement or `deviceName` of `"ㅤ"` passes the rule that it must have at least one non-space character, and shows blank. How Qt renders U+206A–206F is UNCERTAIN; I did not test it.
- **N1 (`time_source.cpp:150`).** `acknowledgeClock()` clears the pending proposal but not `declined_`. This is harmless.
- **N2 (`time_source.cpp:104-109`, an integration note).** A panel timeout counts as a decline only if the app calls `discardProposal()`. If it doesn't, and a new proposal arrives after the 60 s, nothing suppresses it. The Phase 5 wiring has to call it.
- **N3 (`events.cpp:113-116`).** `upcomingEvents` fails the whole list (`hijri.out_of_range`) once the 40-day window crosses 2077-11-16. I reproduced this from 2077-10-20. It is documented and 51 years away.
- **N4 (`hijri_calendar.cpp:119`).** For a +1 correction on 1500/11 or 1500/12, `correctionSettlesOn()` returns 39401, the new end. Day 39401 is still 1500/12/30 in the uncorrected calendar but out of range in the corrected one. This matches the header's "lastDay()+1" wording, so it is a nit.
- **N5 (protocol vs core).** `hijri.correction.set forMonth.year` allows 1300..1700, while core supports 1356..1500. README's `conflict` rule (not the current month) covers this in practice.
- **N6 (`occasion.cpp:23-31`).** Deck ids read from the auto-content file are not checked against the DeckId pattern. This is shipped data, so the risk is low.

## Claims: CONFIRMED / REFUTED / UNCERTAIN
- **2B:**
  - 76-zone zero diff: CONFIRMED.
  - Casablanca is the only footer-only difference: CONFIRMED.
  - Unit and sanitizer runs green under 3 zones: CONFIRMED (16/16 at HEAD).
  - Fuzz counts: CONFIRMED.
  - Gap = shift forward, overlap = first occurrence plus the second reported: CONFIRMED by the independent differential.
  - Parser strictness and totality: CONFIRMED by my 66-file corpus.
  - "Aligned with 4.3": REFUTED (B1, B2).
  - Red-then-green runs: UNCERTAIN, not re-run.
  - Gaza/Hebron disagreement set: not re-checked.
- **2C:**
  - Zero-diff fixtures and full-range round-trip: CONFIRMED.
  - Generator `--check`: CONFIRMED.
  - The civil table: CONFIRMED independently.
  - `correctionSettlesOn` semantics: CONFIRMED by brute force (2 end-edge cases per N4).
  - Precedence: CONFIRMED.
  - Whole-day upcoming: CONFIRMED.
  - Red runs: UNCERTAIN, not re-run.
  - SHA256SUMS: CONFIRMED (25 OK).
- **F-D:**
  - `validate.mjs` PASS with the stated counts: CONFIRMED.
  - Old probes now rejected: CONFIRMED.
  - Remaining ACCEPTED explained: CONFIRMED.
  - Mutation tests and red run: UNCERTAIN, not re-run.
  - Size figures: UNCERTAIN, not re-measured.
  - Review item 4 is fixed for the listed classes, but the gaps in F-D-1 remain.

## Evidence files
All are in my scratch area: `/tmp/claude-1000/s/303728979244/scratchpad/rv2/`.
- TZif corpus: `gen.py` and `cases/`; harness `probe.cpp`; results `files.out`.
- Wall-time differential: `walls.py`, `walls.in`, `walls.exp`, `walls.out`.
- Hijri/events: `hprobe.cpp` and `hprobe.out`. The "settle mismatch" lines in `hprobe.out` come from a bug in my own probe's early stop. The full brute-force sweep in `h3.cpp` superseded it: `settleBad=0 edgeOnly=2 roundtripBad=0`.
- Protocol: `probe3.mjs`.
- Build logs: `/tmp/claude-1000/s/303728979244/scratchpad/work/{rel,asan}.ctest`.

## Not checked
- Windows/MinGW 32-bit compile and CI.
- Qt rendering of the characters in F-D-1.
- Qt `QJsonDocument` handling of duplicate keys and lone surrogates in `events.json`.
- How README 4.3's "proposed time keeps running" maps onto the core's fixed delta: by reasoning it is equivalent, but I did not test it.
- Re-running the authors' red runs and mutation tests.
- `measure.mjs`.
- The 2A prayer code, beyond its tests passing.

## Open items for the director
1. Rule on B1. Either change core and its test to README 4.3 ("suppress every ≥2 min proposal for 10 min after a decline, from any device"), or amend README 4.3. The current core behaviour defeats the anti-nagging purpose stated there.
2. Add `ProposalOutcome::Suppressed` (B2).
3. Decide whether to tighten WallText for F-D-1: exclude U+206A–206F, U+FFF9–FFFB and noncharacters, and add the Hangul fillers, U+2800, U+2061–2064, combining marks, variation selectors and tags to the class of characters that do not count as visible.