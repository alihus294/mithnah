# Content pipeline (work order 1B)

Source of truth: `content/decks/<id>.json`, one deck per file (560 decks: 542 dua, 12 ziyarah, 6 taqib).
Schema: `content/schema/deck.schema.json` (JSON Schema draft-07, `additionalProperties: false`).

Requirements: Python 3.8+ and `pip install jsonschema` (validate/pack). `node` is needed only by `migrate.py`
(it evaluates `ziyarat.js` and `taqibat.js`). Tests use `unittest`.

| Tool | What it does |
|---|---|
| `migrate.py` | Legacy decks -> `content/decks/*.json` and the three review lists. Idempotent: a second run changes nothing. `--check` writes nothing and compares. Refuses to overwrite decks marked `reviewed:true` unless `--force`. Prints the codepoint histogram before/after. |
| `validate.py DIR [--expect N]` | Schema + semantic checks (id = file name, unique ids, one leading title slide, no U+06BE/U+06C1). Exit 0 = valid. |
| `fold.py` | `fold(text)` search folding (rules in the module docstring). Vectors: `tests/content/fold_vectors.json`, meant to be reused by the C++ tests. |
| `pack.py` | `pack`, `unpack`, `list`, `check` (pack twice -> same SHA-256, unpack -> byte-exact). |
| `deckio.py` | Shared helpers: canonical JSON writer, the digit+waqf transform. |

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
* `digit-waqf-review.tsv`: every digit run directly followed by U+06D6..U+06DC, with before/after the transform. `tail_marks_cp` non-empty = another mark still follows the digit after the transform. Rows noted `not-moved` are digit runs where a non-waqf mark sits before the waqf mark; the transform does not touch them.
* `incomplete.tsv`: decks whose last text ends in U+2026 or are known stubs (`hidden=yes`), plus decks whose last slide ends in a
  run of 3+ dots (`hidden=no`, for the director to decide).

Note: a re-run of `migrate.py` regenerates `yeh-review.tsv`, so a filled-in `decision` column is lost; copy the decisions into the decks (or a separate file) before re-running.

## Pack format (`pack.py`)
See the module docstring: 32-byte header, per-deck blobs in id order, compressed JSON index at the end. A blob is `qCompress()`
format (4-byte big-endian length + zlib), so QtCore reads it with `qUncompress()`. Lazy load = read header, read the index, then
seek to one deck. Deterministic: sorted, no timestamps. The bytes depend on the zlib build; `contentSha256` in the index does not.
`pack --waqf-transform` (OFF by default) moves waqf marks that directly follow a number to before it; the normative definition is
`spikes/arabic/transform.py`, implemented in `deckio.waqf_transform` and cross-checked by `tests/content/test_waqf.py`.

## Commands
```
python3 tools/content/migrate.py            # regenerate decks + review lists
python3 tools/content/validate.py content/decks --expect 560
python3 tools/content/pack.py pack content/decks -o build/content.pack
python3 tools/content/pack.py check content/decks
python3 -m unittest discover -s tests/content
```
