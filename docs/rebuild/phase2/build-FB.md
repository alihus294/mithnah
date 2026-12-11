# F-B report (builder, Sonnet 5.5)

Commit 0730012 is on local `rebuild`. I did not push (my rules forbid it), so no CI run exists for it. I did not touch `content/decks/**`.

## Status
| Check | Result |
|---|---|
| validate.py exits 0, reports auto-hidden decks with sites | PASS (`--sites` lists every `slide:field:offset`) |
| Test: no visible deck matches pattern (a) or (b) | PASS (`test_autohide.py`, independent regex definition) |
| Pack deterministic (two runs, same SHA-256) | PASS |
| Glyph coverage, zero missing | **FAIL, 1 code point** (see Open item 1) |
| tests/content | PASS: system python 57 tests OK (1 skipped, fontTools absent); fvenv python 57 OK, 0 skipped |
| tests/data | PASS: `sh tests/data/run.sh` gave 10/10 node tests and 28 python tests OK |
| `migrate.py --check`, `pack.py check` | PASS (0 decks differ; round trip PASS) |
| validate with `--check-reviews` | PASS (committed review lists are current) |
| CI run of the new tests | NOT RUN (cannot push) |
| Windows | NOT RUN |

## Evidence
- `validate.py content/decks --expect 560` ends `auto-hidden, reason pending-quran-text-review: 17 decks, 264 sites`, then `visible decks: 539`, `OK`.
  - The 17 decks are ayat-kursi and sura-{aala, ankaboot, dukhan, juma, mulk, naas, naba, nasr, qadr, rahman, room, shams, tawhid, waqia, yaseen, zilzal}.
  - All 264 sites are pattern (a). Pattern (b) has 0 sites.
  - The 4 decks hidden in the file as incomplete (al-hujja, arbaeen, asr, jamia-kabira) do not overlap with these.
  - The 264 sites match the ruling's "262/264".
- Pack: two runs gave `109fcf65303532d58f70a7607bab77fb9a17a9ff4136623addadf48d5152c3b0` (856290 bytes) both times. The index reports `hidden by reason: {'incomplete': 4, 'pending-quran-text-review': 17}`.
  - The pack SHA changed from `687aa003…` to `109fcf65…` because the index now has `foldVersion` 2 and `hiddenReason`.
  - `contentSha256` is unchanged at `59e877b031a217fd617acf32e63c75b669bdd13ba536d9190de571c81f052786`. `tools/ci/pack_report.py` still works unchanged.
- Glyph coverage, run with `glyph_coverage.py --hidden` using the fontTools 4.69.1 engine:
  - Font: Scheherazade New 4.500, `ScheherazadeNew-Regular.ttf`, SHA-256 `794bac8d…`, 800 code points in the cmap.
  - Visible decks: 539 decks, 156 distinct code points. Missing: `U+2735 EIGHT POINTED PINWHEEL STAR` x2, in deck `samat`. Exempt: LF x199.
  - Hidden decks: 21 decks, 0 missing.
  - City Arabic names: 0 missing (it was 15 before the rebuild below).
  - The fontTools and built-in cmap readers gave identical reports, and `test_glyphs.py` asserts they agree.
  - fontTools was installed in a uv venv because the host has no pip. The script falls back to a built-in cmap reader, so CI works without fontTools.
- Cities rebuild:
  - I downloaded the GeoNames dumps from `download.geonames.org/export/dump/` and they matched the pinned SHA-256 values, so no `--update-pins`.
  - `build-cities.py` now accepts only Arabic-script GeoNames names: NFKC, bidi marks removed, stray commas stripped, and any Latin, Cyrillic, Thai, Bengali or Devanagari text rejected. It rejected 16 candidates.
  - Diff against HEAD: 45 rows changed, only in the `ar` column. 8 became null (English shown), 1 presentation-form name was normalised, 36 lost an LRM mark. No id, coordinate, zone, count or order changed. The meta changed in `arabicNameRule`, `arabicNameSources`, `displayRule` and `searchRule`.
- Packed city size (`cities_size.py`): file 2,222,431 bytes, compact JSON 2,186,054, packed (qCompress, zlib 9) **994,506**.
  - That is under the 1,000,000 limit by only 5,494 bytes, so no trim.
  - Under the stricter reading, "packed" means raw JSON (2.2 MB), which would be over 1 MB. I read it as the compressed form. Please confirm.

## What changed
- **Ruling 1:**
  - Removed `waqf_transform`, its helpers in `deckio.py`, the pack `--waqf-transform` flag and the flags bit, and `test_waqf.py` and `digit-waqf-review.tsv`.
  - Pack header `flags` must be 0 (a reader rejects anything else). The index no longer has `transform`.
- **Ruling 2:**
  - New `tools/content/autohide.py`: pattern (a) is a digit directly followed by an Arabic combining mark (Mn/Me in the Arabic blocks); pattern (b) is a digit directly before U+06DD.
  - The rule is computed from the deck text at validate and pack time. Deck files are never edited, and `pack.py` applies it even with `--no-validate`.
  - The index `hidden` flag is the effective one, with `hiddenReason` set to `incomplete` or `pending-quran-text-review`.
  - `reviews.py` writes `content/review/pending-quran-text-review.tsv` (264 rows, one per site, empty `decision` column) and `nonarabic-letters-review.tsv` (590 rows, per deck and per letter).
  - `migrate.py` and `validate.py --write-reviews` regenerate both. `--check-reviews` detects stale copies.
- **Ruling 4:**
  - Source text is untouched. `fold.py` already folded U+0672, U+06D2, U+06BA and U+06CC. I added U+06D4 to `.` and bumped fold version to 2; 66 deck titles contain U+06D4, so the folded titles in the index change.
  - Four new fold vectors were added to `tests/content/fold_vectors.json`, and `test_fold.py` now checks the whole corpus instead of 60 decks.
  - `glyph_coverage.py` is new. The five ruling-4 letters all have glyphs in Scheherazade New.
- **Ruling 9:**
  - The old Arabic names from `cities.js`, `timezone-table.js` and the SettingsOverlay presets were already merged in 1C. `test_city_names.py` now proves it: every old Arabic spelling finds its city.
  - New `cityname.py` holds the reference rule for display and search, with vectors in `tests/data/city_search_vectors.json`. `cities_size.py` reports the packed size.
- Docs `tools/content/README.md` and `README-data.md` are updated.

## Facts verified vs assumed
- Verified: everything under Evidence.
- Assumed (a reading of the ruling the director can overrule):
  - "Search keys for both" means keys computed at load time by the app (`cityname.py`: fold, then drop apostrophes and treat `-` and `.` as spaces, substring match per token). Nothing extra is stored in `cities.json`.
  - Preset spellings are kept as shortcut labels, not as the row's `ar`. The labels also serve as search labels, so a search for "الأحساء" finds the Al Hufuf row "الهفوف".
- Not verified: how Qt renders U+2735 (system font fallback); coverage checks the cmap only, not shaping or the line box.

## Open items for the director
1. **U+2735 x2 in deck `samat`, line 448 of `content/decks/samat.json`: `"✵✵ وَٲَنْتَ عَلٰی كُلِّ شَیْءٍ قَدِیْرٌ"`.**
   - Scheherazade New has no glyph for it, and `samat` is visible. This is why I report glyph coverage as FAIL. `tests/content` is green only because `test_glyphs.py` pins this one code point (`KNOWN_MISSING_IN_VISIBLE_DECKS`); any other missing glyph fails the test.
   - I did not change the deck or hide it, since that is outside the four rulings. The options are:
     - (a) replace it in `migrate.py` with a glyph the font has, which is a text change;
     - (b) accept Qt's system font fallback;
     - (c) bundle a symbol font.
   - Remove the pin in `test_glyphs.py` once decided.
2. **CI wiring (I did not edit `ci.yml`):**
   - Add `--check-reviews` to the validate step.
   - Optionally add `pip install fonttools` so the fontTools agreement test runs; without it that one test skips and the built-in reader is used.
   - Optionally add `python3 tools/content/cities_size.py` and `python3 tools/content/glyph_coverage.py`.
3. The pack SHA-256 baseline changed (see Evidence). The Windows reproducibility check compares the two platforms' packs with each other, so it needs no baseline update. Docs `build-1B.md` and `review-1A1B1C.md` still quote `687aa003…`.
4. Pattern (b) has no sites in the corpus. The rule stays in place as a guard.
5. The size margin is thin (5.5 KB under the limit). A different zlib build, or any growth of the city list, could tip it over. If the limit must hold with more room, the options are dropping `name` for cities whose ar is present, or raising the 15000 population cut-off.
6. The 25,378 cities with no Arabic name show English, per ruling 9.

Files (all absolute under `/home/ali/work/mithnah/`):
- New tools in `tools/content/`: `autohide.py`, `reviews.py`, `glyph_coverage.py`, `cityname.py`, `cities_size.py`.
- Changed tools in `tools/content/`: `deckio.py`, `pack.py`, `validate.py`, `migrate.py`, `fold.py`, `build-cities.py`, `README.md`, `README-data.md`.
- Data: `content/data/cities.json`, `content/review/pending-quran-text-review.tsv`, `content/review/nonarabic-letters-review.tsv`.
- Deleted: `content/review/digit-waqf-review.tsv`, `tests/content/test_waqf.py`.
- Tests: `tests/content/test_autohide.py`, `test_reviews.py`, `test_glyphs.py`, `test_pack.py`, `test_fold.py`, `fold_vectors.json`; `tests/data/test_city_names.py`, `tests/data/city_search_vectors.json`.