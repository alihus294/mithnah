## 0a-2 report: Qt-native text (path A) + Scheherazade New + pack-time transform

### Status
| Check | Result |
|---|---|
| **The ordered CHECK as written** (canonical rule U+06D6..U+06DC, line box from the font extents, no exemption): `compare.py --require-native --font ScheherazadeNew --transform out/arabic/linux out/arabic/windows` | **FAIL, exit 1** on CI (Linux and Windows alike). Numbers are below. |
| The same check with three amendments switched on (`--marks arabic --gate-box measured --exempt-ring-digit`) | **PASS, exit 0** on CI, both platforms. The amendments need the director's decision. |
| `transform.py --selftest` (20 canonical + 8 amended cases) and `compare.py --selftest` | pass |
| 1B's `deckio.waqf_transform` against the canonical rule | identical on 20/20 cases and on all 53,872 deck strings. 1B's `tests/content/test_waqf.py` passes (3 tests). |
| Untransformed gate (path B, no flags), CI | PASS, unchanged: `G0 ok, G1L ok, G3 ok, G4 ok, G5 ok; path B PASS with 3/3 fonts` |

### Strict result: the order as written fails
Scheherazade New only, from CI run https://github.com/alihus294/mithnah/actions/runs/48837040664 (head b0aebbe, linux/windows/compare jobs green; the strict step is `continue-on-error`). Linux and Windows give identical counts.
- **G1 vs HarfBuzz 15:** 8 differing items of 149 in the main set, and 8 of 105 in the held-out set.
  - Main set: 7 are items that follow a digit with U+0615 or U+06EA..U+06EC, so the first mark after the digit is outside U+06D6..U+06DC and nothing moves (s47, s49, s53, s56, s61, s62, s66). The 8th is s51.
  - Held-out: same cause.
  - Only 4 of the 11 formerly failing items pass: s14, s15, s50 and one more.
- **G2 on the font-extents box (hhea/typo/win ascent, descent, lineGap):** FAIL.
  - Main set (56 px): 4 of 81 lines clip.
  - Held-out (wall size, 102 px): 5 of 70 lines clip, needing up to +48 px above (0.47 em).
  - The native Qt box needs up to +18 px above and +11 below at 56 px.
- **G1L (path A against HarfBuzz 1.7.4):** exact, so the test pipeline itself is sound.

### Amended result: PASS on CI, both platforms
`--marks arabic --gate-box measured --exempt-ring-digit`:
- **G1 vs HarfBuzz 15:** Scheherazade New passes 149 of 149 main items and 105 of 105 held-out items. This count includes the exempted ring items below.
- **Exemptions:** 12, which are the same two items, s51 and h32, counted once per config.
- **G2 on the measured box:** 0 clipping on 81 main lines and 70 held-out lines.
- **G3:** Linux and Windows natural.png are bit-identical (73 main + 40 held-out images).
- **G4, G5:** pass.
- **All 11 formerly failing items:** 10 pass, s51 is exempt.
- **Extents box under the amended marks:** still fails (+15 px above at 56 px, +48 px at 102 px).

### The three deviations for the director (each opt-in, off by default)
1. **Wider mark set (`--marks arabic`).**
   - **Evidence:** the literal U+06D6..U+06DC rule leaves the 8 items above failing in each set.
   - **Amendment:** all Arabic combining marks. The ranges are in `transform.py` as `ARABIC_MARK_RANGES`.
   - **Corpus cost, from `moves()` over all 52,153 source strings:**

     | Rule | Strings changed | Moved runs | Files |
     |---|---|---|---|
     | Literal | 97 | 102 | 15 |
     | Amended | 250 | 264 | 17 |

   - Moved runs follow ١ in 262 of 264 cases (one ٤, one ٢).
   - In every case the number is preceded by a letter or a mark, never by a space or the start of the string.
2. **Font extents are not enough.** The tall waqf and stacked marks sit above hhea/OS/2 limits.
   - **Amendment:** the line box is the font extents united with the real glyph bounds of each wrapped line (`--line-box measured`, using `QGlyphRun`/`QRawFont` glyph boxes).
   - **Side effect:** line heights vary per line (137–154 px at 56 px, measured locally).
3. **Digit directly before U+06DD (`--exempt-ring-digit`).** For these items HarfBuzz 15 and 1.7.4 return different glyph ids and advances.
   - **Sites:** 2 in the corpus (sura-dukhan and sura-waqia). Here they are s51 and h32.
   - **Not fixable by moving marks:** I tried it, and a ZWNJ in between did not help either.
   - **Visual:** Qt draws the ring with its number inside and the stray digit beside it, as the source has it (viewed, Linux).
   - **Open:** cause not analysed. Whether the source text is wrong or either shaper is right is for the religious review.

**For 1B:** if the director adopts deviation 1, `deckio.py` and `tests/content/test_waqf.py` need `ARABIC_MARK_RANGES`. I did not edit their files.

### Evidence
- **CI run:** https://github.com/alihus294/mithnah/actions/runs/48837040664. Compare steps and report dirs: `out/arabic/report-strict` and `out/arabic/report-amended` in artifact `arabic-evidence`. Each has `compare-report-transform.{txt,json}` and `vision-review.txt`.
- **Item counts:** Scheherazade New has 149 main + 105 held-out items. The "447" in the order is 3 fonts × 149, and the other two fonts are not gated here.
- **Local Linux dry run:** Amiri and Noto Naskh still differ on the ring-with-digits items (21 each on the main set). Not on CI; both fonts are out of scope for dua text.
- **Local Linux render and local compare against Linux twice:** only used to debug. All Windows numbers above come from the CI artifact.

### Files
All under `/home/ali/work/mithnah/`:
- `spikes/arabic/transform.py`: canonical spec plus the amendment, `--marks waqf|arabic`, test cases.
- `spikes/arabic/heldout_strings.json`: 40 held-out strings.
- `spikes/arabic/compare.py`: `--require-native`, `--font`, `--transform`, `--marks`, `--gate-box`, `--exempt-ring-digit`.
- `spikes/arabic/render/main.cpp`: `--line-box native|policy|extents|measured`, `--set`, `--sheet-per`, `--only-font`; hashes the strings file with CRLF normalised.
- `.github/workflows/spike-arabic.yml`
- Beyond the named list: `spikes/arabic/select_heldout.py`, `README.md`, `run-linux.sh`, and 8 `reference-{modern,hb174}[-heldout]-transformed-{waqf,arabic}.json` files.
- Commits `7d24771`, `0c25d33`, `b0aebbe` are pushed. `7d24771` was pushed by another agent's push and carries an "Opus 5.5" trailer; the later two carry "Sonnet 5.5". I did not rewrite history.

### Vision review PNGs
- **Local Linux, measured box.** Windows is bit-identical per G3 and in the CI artifact `arabic-windows` (`tr-arabic-*`) / `arabic-evidence`.
  - **Formerly failing 11:** `/home/ali/work/mithnah/out/arabic/linux/tr-arabic-main-measured/png/ScheherazadeNew-Regular/{s14,s15,s47,s49,s50,s51,s53,s56,s61,s62,s66}.png`, plus `.bands.png`.
  - **All held-out strings:** `.../tr-arabic-held-measured/png/ScheherazadeNew-Regular/h01..h40.png`.
  - **Held-out sheets (3 strings each):** `.../tr-arabic-held-measured/sheets/ScheherazadeNew-Regular-01..14.png`.
- **Looked at by me:**
  - s51, h32: rings correct, stray digit beside them.
  - h01: multi-digit numbers; marks sit over the preceding letter.
  - s56, s61: fine.
  - **h03 has a defect:** the digit is at the start of the string, so the moved mark has no base and floats above the line start with nothing under it. This is a corner case for the content review. It never occurs in the corpus.
  - **Not viewed:** the other held-out strings and the Windows PNGs, so the vision review (critical-reviewer) still has to look at them.

### Verified vs assumed
- **Verified:** CI numbers above, the corpus counts, the 1B comparison, and the claim that Qt shapes with HarfBuzz 1.7.4, which G1L confirms.
- **Assumed:**
  - Wall size of 102 px. It is derived from the old CSS (`src/renderer/styles.css:776`, `clamp(64px, min(5.8vw, 9.5vh), 140px)` at 1920×1080) and wraps at 1920 px; the real app's column is narrower.
  - The cause of the HarfBuzz 15 vs 1.7.4 difference before U+06DD.
  - Anything about the religious correctness of moving marks.

### Open items for the director
1. Decide the three deviations above. If they are all rejected, the custom Qt5Gui/HarfBuzz fallback from decision 3 is the next step, because the strict check does not pass.
2. Review lists to produce:
   - 264 moved runs under the amended rule (102 under the literal one);
   - the 2 ring-adjacent digits;
   - the h03-style case (mark with no base), if the content can ever start with a number.
3. Phase 4 should size line boxes from measured glyph bounds, not from hhea/OS/2.