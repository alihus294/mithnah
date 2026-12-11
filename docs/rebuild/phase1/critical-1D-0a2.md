## Critical review: 1D remote protocol and 0a-2 vision review

**Bottom line**

- **1D:** no blocking defect. `validate.mjs` passes again, the auth design is sound in outline, and every must-keep function is mapped. Seven issues need fixing before Phase 5 builds against this file: two important, four medium, one nit (below).
- **0a-2:**
  - The order as written fails on CI (exit 1); the amended run passes (exit 0). Both confirmed.
  - The canonical transform ships visibly broken marks. 1B's `deckio.waqf_transform` implements exactly that canonical transform.
  - The amended transform renders cleanly, but its gate cannot see one change: the waqf mark moves off the "١" onto the word.
  - The stray digit at s51 and h32 sits on the far side of the ayah ring.
  - The transform has no guard against a digit at the start of a string (latent: none in the corpus today).

### Status
| Check | Result |
|---|---|
| `cd tools/protocol && node validate.mjs` (rerun) | PASS, exit 0: `examples: valid 50/50 passed, invalid 46/46 rejected as expected`, `types: client 26/26 covered, server 12/12 covered`, `mapping table: 78 rows`, `RESULT: PASS` |
| Every type has its own payload branch | PASS: all 26 client and 12 server types reject `payload:{"__x":1}` |
| Schema accepts invalid messages I built | **FAIL**, see 1D-4 |
| Mapping completeness, checked by hand | PASS: spec "Must keep" lines 265-268 against rows 1-25; every function, listener and `/api/` endpoint in `build-output/mobile-control.js` has a row |
| Decision 8 normative (S1-S15) | **UNCERTAIN**: every clause has a MUST, but the `#p=` QR fragment and connection-bound auth depart from the literal text (README open items 1-2); the director has to rule |
| 0a-2 strict CI step | CONFIRMED FAIL: compare job log line 639 `RESULT: FAIL … path A FAIL with 0/1 fonts`, then `Process completed with exit code 1` |
| 0a-2 amended CI step | CONFIRMED PASS: line 798 `RESULT: PASS … path A PASS with 1/1 fonts`. G1 is 149/149 (s51 exempt) and 105/105 (h32 exempt); G2 measured box 81 and 70 lines with no clipping |
| `transform.py` and 1B `deckio.waqf_transform` are the same algorithm | CONFIRMED for the canonical set U+06D6..U+06DC: read both, 200,000 random strings gave 0 mismatches, and all 20 canonical self-test cases pass. `deckio` does **not** implement the amended ARABIC_MARK_RANGES, and every amended render was judged against code 1B does not have |

### Evidence

**Push status.** `git branch -r --contains 6aabd7a` and the same for `ae119ec` both print `origin/rebuild`. The 1D and 1B claims that "nothing was pushed" are stale.

**Schema probes** (`scratchpad/probe.mjs`, `probe2.mjs`). All of these were ACCEPTED by `$defs/ClientMessage`:
- `announcement.set` with U+2028/U+2029, with U+202E/U+2066 (bidi controls), with C1 controls U+0085/U+009B, with a lone surrogate `\ud800`, and with only U+200B/U+FEFF;
- `deviceName:"   "` and `deviceName` containing RLO + U+2028;
- `nameAr:"‮"`;
- `library.open` with `id` set to `..`, `.` or `a:b`. Real deck ids match `[A-Za-z0-9-]` (0 exceptions in `content/decks`).

**CI.**
- Run https://github.com/alihus294/mithnah/actions/runs/48837040664 (head b0aebbe; windows, linux and compare jobs all success). I read the compare job log through `gh run view --log`.
- From the artifact I downloaded `arabic-windows`. The `arabic-linux` and `arabic-evidence` downloads were still running at handback, so the report numbers come from the job log.
- Pixel compare, CI Windows against the local Linux PNGs I viewed: 40/40 held-out images are pixel-identical. The 11 main items differ by 105-278 pixels with a maximum delta of 1 grey level (anti-aliasing rounding only), so my visual verdicts carry over to Windows.

**Clipping check** (PIL, ink on the border rows and columns of all 51 PNGs): none. The highest ink sits on row 25 in s51, s61, s62, h01, h21, h25, h34 and h36. The measured box therefore ends exactly at the ink, with no headroom (by design).

### 1D findings (critical)

1. **Important: pairing can be denied by any LAN host** (README 3.2 line 66, 3.4 line 100).
   - Wrong codes from any IP lower `attemptsLeft`, and at 0 the code and the QR are rotated. One IP can therefore rotate the wall's code every 10 minutes.
   - The global trip counts *every* failed auth message, `auth.resume` included. Roughly 31 junk messages from 7 or more IPs refuse every `auth.pair` for 60 s and rotate the secrets, and this can be repeated indefinitely.
   - Confidentiality holds (the guess bound is about 31 per 10 minutes, and pairing has to be opened at the wall). Availability for an elderly operator does not.
   - Fix: exclude `auth.resume` failures from the pair trip, and do not rotate the QR token when only the code locks.

2. **Important: `time.sync` is unbounded.**
   - `phoneUtcMs` accepts anything from 2000 to 2100 (`$defs/UtcMs`), and `time.synced.offsetMs` allows ±100 years.
   - README line 150 never says when `applied` is false.
   - A phone with a wrong clock, or anyone holding a sniffed token (T5: cleartext), can shift prayer times on the wall with one message. No bound, no `confirm_required`.
   - Fix: make it normative, for example a maximum offset plus a confirm step like `confirmFar`.

3. **Medium: global `rev` plus per-topic coalescing (S6, line 248) plus the client rule "ignore lower rev" (line 36) can drop an update.**
   - Scenario: an unsent dashboard push sits in the queue at rev 10. Slideshow rev 11 is queued. Dashboard rev 12 replaces rev 10 *in place*.
   - The phone receives 12, then 11, and discards the slideshow change.
   - The README does not fix the queue order. Fix: compare `rev` per topic, or require that a replaced push moves to the tail.

4. **Medium: schema gaps on strings shown on the wall.**
   - `^[^\u0000-\u001F\u007F]*$` (DeviceName, announcement, query, nameAr) still admits bidi overrides, U+2028/2029 (a QTextLayout line break inside the marquee), C1 controls, zero-width-only text and lone surrogates.
   - A device name with an RLO can spoof "تم اقتران …" and the device list.
   - It is untested how Qt 5 `QJsonDocument` handles a lone surrogate.
   - Fix: exclude Cc, bidi controls (U+202A-202E, U+2066-2069, U+200E/200F/061C) and U+2028/2029, and require at least one non-space character.
   - `DeckId` should drop `.` and `:`. If the server ever builds a path from the id, `..` is dangerous.

5. **Medium: state machine gaps.**
   - The 9th authenticated connection has no defined outcome (7.3 line 235). Only a per-device count of 2 exists, so 4 paired devices can lock everyone else out.
   - The "served" HTTP state (line 74) has no write timer or cap for a client that never reads.
   - "Max 1 auth message" and the per-IP limiter say nothing about whether `bad_json` before auth counts as a failure.
   - The `wall_only` row "Stays" (line 193) applies only after auth. Before auth the close-4401 rule wins; the evaluation order is not written down.

6. **Low: duplicate JSON keys.**
   - `{"type":"app.quit","type":"state.get",…}` is accepted because `JSON.parse` keeps the last key.
   - The README does not say how duplicate keys are handled. It should require rejection, so the C++ validator and the test harness cannot diverge.

7. **Nit:**
   - Row 66 cites `:913` for logout; the listener is at line 914. Offline handling (line 955) is not mentioned in row 75.
   - `source:"gps"` stays in the schema even though the verdict says geolocation cannot work on plain HTTP.

**What I could not break:**
- The per-type `if/then` dispatch is complete.
- The schema rejects reserved names, an envelope `token` field and `deviceToken` in `auth.ok`.
- Brute force on the code is bounded (5 per code, rotation, the 10-minute screen).
- Replay is covered: the pair token is one-use, and the device token is accepted as a LAN risk (T5).
- Revocation closes the connection in the same event-loop turn.

### 0a-2 vision review

**Viewed at full size (Read tool):**
- The 11 formerly failing items: `/home/ali/work/mithnah/out/arabic/linux/tr-arabic-main-measured/png/ScheherazadeNew-Regular/{s14,s15,s47,s49,s50,s51,s53,s56,s61,s62,s66}.png`.
- All 40 held-out strings: `/home/ali/work/mithnah/out/arabic/linux/tr-arabic-held-measured/png/ScheherazadeNew-Regular/h01..h40.png`.
- Zoomed crops of s51 and h32.
- The canonical-transform renders of s47 and s61 in `/home/ali/work/mithnah/out/arabic/linux/tr-waqf-main-native/`.

**Judgment on the amended renders:**
- **Joining and ligatures:** correct throughout, including Allah, lam-alef and `اللّٰهُمَّ`.
- **Tashkeel:** shadda+kasra and tanwin stacks, superscript alef, subscript alef and low marks (U+06EA, U+06E3) are placed correctly.
- **Waqf marks:** stacks of up to 3 are all visible. In s51 the ۖ, ۛ and ۚ are all present.
- **Ayah rings:** the digits sit inside in the right order (۲۵۷, ۱۲, ۳۸, ۶۴, ۱۱).
- **Wrapped lines:** RTL order is correct on h01, h04, h05, h06, h10, h12, h14-h17, h19 and h39. LTR numbers and times read correctly (6:45, ١٤٤٩, 2027/01/09).
- **Clipping:** none (G2 measured box plus the PIL border check).

**Defects and points for review:**

- **CONFIRMED, important: the canonical transform ships broken marks.**
  - In `tr-waqf-main-native` s61, ۪ and ۬ stay with the "١" and are drawn detached to its left (dot top-left, diamond bottom-left).
  - In s47, ؕ straddles ء and ١.
  - That is what `pack.py --waqf-transform` produces today. If the director keeps the literal U+06D6..U+06DC rule, these 8+8 items ship visibly wrong. If the amendment is adopted, 1B must add ARABIC_MARK_RANGES to `deckio` and `test_waqf.py`.

- **CONFIRMED, for the director and the religious review: the transform changes how the text looks compared with HarfBuzz 15 on the source text.**
  - In `reference-modern.json`, s14 shapes digit glyph 1429 and waqf glyph 1374 in one cluster (level 2): HB15 puts the mark **on the "١"**.
  - After the transform, the mark sits on the last letter of the word and a bare "١" stands beside it. This holds for all 11 items and all held-out moves.
  - G1 compares against `reference-*-transformed-*.json`, so it proves the shapers agree on the *rewritten* text, not fidelity to the source.
  - 262 of 264 moves follow "١", which suggests the "١" is an IndoPak carrier, not a numeral. Then a visible "١" in the middle of a verse is itself questionable. Religious review must compare the two renderings side by side.

- **CONFIRMED: inverted order at the ring.**
  - In s51 the stray "٤", and in h32 the stray "٢", lands **left** of the ring: it reads *after* the ayah sign although it comes before it in the text.
  - The cause is bidi: "٤۝۴۴" is one Arabic-number run laid out LTR. The 0a-2 report's "beside it" understates this.
  - For these items HB15 picks different ring and digit glyphs (`qt=[1438,1557,1469,1469] ref=[1439,1556,1468,1468]`), so the exemption hides a real difference. UNCERTAIN which rendering is correct.

- **CONFIRMED, latent: no guard for a digit at the start of a string.**
  - In h03 (synthetic, `١ۚ بسم…`), the transform puts ۚ first in the string and it floats unattached at the top right.
  - The corpus scan over `content/decks` found 0 cases out of 102 (canonical) and 264 (amended) moves.
  - Fix in both implementations: move a run only when a letter or mark precedes the NUMBER.

- **Source-text items for the religious review (not rendering defects):**
  - h14 (`dua-adaab.json`) has U+0020 inside "الدُّ عَاء".
  - h27 (`sura-rahman.json`) has U+0020 inside "مُدْهَآ مَّتٰنِ".
  - h39 has a stray U+0654 after "الْحُسَيْنٌ".

### Files written
Scratchpad only:
- `/tmp/claude-1000/s/303728979244/scratchpad/probe.mjs`
- `/tmp/claude-1000/s/303728979244/scratchpad/probe2.mjs`
- `/tmp/claude-1000/s/303728979244/scratchpad/eq.py`
- `/tmp/claude-1000/s/303728979244/scratchpad/compare-job.log`
- `/tmp/claude-1000/s/303728979244/scratchpad/rv-*.png`

Nothing in the repo was edited.

### Not checked
- The 1D message-size measurements (I did not rerun `measure.mjs`).
- How Qt 5.15 `QJsonDocument` handles duplicate keys and lone surrogates.
- CSP `'self'` with `ws:` on old iOS Safari.
- The `arabic-linux` and `arabic-evidence` artifacts (download unfinished; I used the job log instead).
- I did not view the strict `tr-waqf-*` renders beyond s47 and s61, and did not view the 14 held-out sheets.
- The HB15 rendering of the original s51 and h32 (no `hb-view` available).
- The Amiri and Noto Naskh results.
