# Content pipeline (work order 1B)

Source of truth: `content/decks/<id>.json`, one deck per file (560 decks: 542 dua, 12 ziyarah, 6 taqib).
Schema: `content/schema/deck.schema.json` (JSON Schema draft-07, `additionalProperties: false`).

Requirements: Python 3.8+ and `pip install jsonschema` (validate/pack). `node` is needed only by `migrate.py`
(it evaluates `ziyarat.js` and `taqibat.js`). Tests use `unittest`.

| Tool | What it does |
|---|---|
| `migrate.py` | Legacy decks -> `content/decks/*.json` and the three review lists. Idempotent: a second run changes nothing. `--check` writes nothing and compares. Refuses to overwrite decks marked `reviewed:true` unless `--force`. Prints the codepoint histogram before/after. |
| `validate.py DIR [--expect N] [--write-reviews] [--check-reviews]` | Schema + semantic checks (id = file name, unique ids, one leading title slide, no U+06BE/U+06C1). Prints the auto-hidden decks with their number of sites (rulings 1-2). Exit 0 = valid. `--write-reviews` rewrites the two derived review lists, `--check-reviews` fails when they are stale. |
| `autohide.py` | The auto-hide rule: a digit directly followed by an Arabic combining mark (a) or directly before U+06DD (b) hides the deck with reason `pending-quran-text-review`. Evaluated from the text at validate and pack time; deck files are never edited. |
| `reviews.py` | Derives `pending-quran-text-review.tsv` and `nonarabic-letters-review.tsv` from the decks. |
| `glyph_coverage.py` | Checks that Scheherazade New has a glyph for every code point of every visible deck (and of the city Arabic names). fontTools if installed (`pip install --user fonttools`), else a built-in cmap reader. |
| `cityname.py`, `cities_size.py` | City display name (Arabic if present else English), search keys, packed-size check (ruling 9). |
| `fold.py` | `fold(text)` search folding (rules in the module docstring; fold version 2: U+06D4 folds to `.`). Vectors: `tests/content/fold_vectors.json`, meant to be reused by the C++ tests. |
| `pack.py` | `pack`, `unpack`, `list`, `check` (pack twice -> same SHA-256, unpack -> byte-exact). |
| `deckio.py` | Shared helpers: canonical JSON writer, TSV writer, text iterator. |

## What migrate changes
* Only U+06BE and U+06C1 become U+0647, in every string field. Nothing else is normalised (no NFC, no trimming).
* Added per deck, before `slides`: `category` (`dua|ziyarah|taqib`, the old openShia kind), `hidden:true` (only incomplete decks),
  `review {reviewed:false, source:<legacy file>, notes:[...]}`. The original `source` field (book citation) is untouched.
* `tasbih.js` is not a deck (phrases and counts, no slides); it is handled by work order 1C (`content/data/tasbih.json`).
* Slide kinds: title, text, section, context, note, opening, step (the old app's set). Observed: all seven.

## Review lists (`content/review/*.tsv`, UTF-8, tab separated, header row, `\n` in text shown as U+23CE)
* `yeh-review.tsv`: every U+06CC, untouched. Columns: deck, slide (-1 = deck-level field), field, offset (code points), `word_final`
  (yes = no Arabic letter follows, skipping marks and tatweel; only these can be ى instead of ي), 12 characters before and after,
  empty `decision` column for the reviewer.
* `pending-quran-text-review.tsv` (derived, `reviews.py`): every site of the auto-hide rule, one row per site: deck, category, slide, field, offset (code points), pattern (`a` digit + combining mark, `b` digit + U+06DD), digits, `follow_cp` (the marks or U+06DD that follow), context, empty `decision`. 17 decks, 264 sites. The 17 decks are hidden until a reviewer decides; the decks are not edited.
* `nonarabic-letters-review.tsv` (derived): per deck and per letter U+0672, U+06D2, U+06BA, U+06D4, U+06CC: count, what search folds it to, how many are in title fields, word-final count (U+06CC), first site with context, deck state (`visible` or the hide reason). Source text is untouched; the letters are folded for search only (ruling 4).
* `incomplete.tsv`: decks whose last text ends in U+2026 or are known stubs (`hidden=yes`), plus decks whose last slide ends in a
  run of 3+ dots (`hidden=no`, for the director to decide).

Note: a re-run of `migrate.py` regenerates `yeh-review.tsv`, so a filled-in `decision` column is lost; copy the decisions into the decks (or a separate file) before re-running.

## Pack format (`pack.py`)
See the module docstring: 32-byte header, per-deck blobs in id order, compressed JSON index at the end. A blob is `qCompress()`
format (4-byte big-endian length + zlib), so QtCore reads it with `qUncompress()`. Lazy load = read header, read the index, then
seek to one deck. Deterministic: sorted, no timestamps. The bytes depend on the zlib build; `contentSha256` in the index does not.
No text transform exists (ruling 1: waqf_transform, the pack flag and test_waqf.py were removed; the spike evidence stays under spikes/arabic). The pack header `flags` is 0 and a reader must reject anything else; the index carries `foldVersion` 2 and, per deck, the effective `hidden` flag and `hiddenReason` (`incomplete`, `missing-glyph` (a file-hidden deck whose text has a character without a glyph in the display font, phase 4-6 ruling 13: samat) or `pending-quran-text-review`). Deck blobs are the verbatim file bytes.

## Commands
```
python3 tools/content/migrate.py            # regenerate decks + review lists
python3 tools/content/validate.py content/decks --expect 560 [--check-reviews]
python3 tools/content/glyph_coverage.py
python3 tools/content/cities_size.py
python3 tools/content/pack.py pack content/decks -o build/content.pack
python3 tools/content/pack.py check content/decks
python3 -m unittest discover -s tests/content
```
