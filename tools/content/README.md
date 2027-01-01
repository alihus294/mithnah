# Content pipeline (work order 1B)

Source of truth: `content/decks/<id>.json`, one deck per file (560 decks: 542 dua, 12 ziyarah, 6 taqib).
Schema: `content/schema/deck.schema.json` (JSON Schema draft-07, `additionalProperties: false`).

Requirements: Python 3.8+ and `pip install jsonschema` (validate/pack). `node` is needed only by `migrate.py`
(it evaluates `ziyarat.js` and `taqibat.js`). Tests use `unittest`.

| Tool | What it does |
|---|---|
| `migrate.py` | Legacy decks -> `content/decks/*.json` and the three review lists. Idempotent: a second run changes nothing. `--check` writes nothing and compares. Refuses to overwrite decks marked `reviewed:true` unless `--force`. Prints the codepoint histogram before/after. |
| `validate.py DIR [--expect N] [--write-reviews] [--check-reviews]` | Schema + semantic checks (id = file name, unique ids, one leading title slide, no U+06BE/U+06C1, no word of a visible deck that begins with a combining mark). Prints the auto-hidden decks with their number of sites (rulings 1-2). Exit 0 = valid. `--write-reviews` rewrites the two derived review lists, `--check-reviews` fails when they are stale. |
| `corrections.py` | Applies the word corrections of `content/review/text-corrections.tsv`, the whole-slide changes of `text-slides.tsv` and the citations of `text-sources.tsv` (called by `migrate.py`). A row whose old words are not at its place, a row of any review table for a deck that does not exist, and a second row for one place in the letter tables stop the build. |
| `autohide.py` | The auto-hide rule: a digit directly followed by an Arabic combining mark (a) or directly before U+06DD (b) hides the deck with reason `pending-quran-text-review`. Evaluated from the text at validate and pack time; deck files are never edited. |
| `reviews.py` | Derives `pending-quran-text-review.tsv` and `nonarabic-letters-review.tsv` from the decks. |
| `glyph_coverage.py` | Checks that Scheherazade New has a glyph for every code point of every visible deck (and of the city Arabic names). fontTools if installed (`pip install --user fonttools`), else a built-in cmap reader. |
| `letters.py` | Persian and Urdu letter shapes of the visible decks -> Arabic ones, applied by `migrate.py` after the corrections. |
| `cityname.py`, `cities_size.py` | City display name (Arabic if present else English), search keys, packed-size check (ruling 9). |
| `fold.py` | `fold(text)` search folding (rules in the module docstring; fold version 2: U+06D4 folds to `.`). Vectors: `tests/content/fold_vectors.json`, meant to be reused by the C++ tests. |
| `pack.py` | `pack`, `unpack`, `list`, `check` (pack twice -> same SHA-256, unpack -> byte-exact). |
| `deckio.py` | Shared helpers: canonical JSON writer, TSV writer, text iterator. |

## What migrate changes
* Only U+06BE and U+06C1 become U+0647, in every string field. Nothing else is normalised (no NFC, no trimming).
* The word corrections against the printed books, one row each in `content/review/text-corrections.tsv`, and the page added to the deck's citation (`source`).
* Added per deck, before `slides`: `category` (`dua|ziyarah|taqib`, the old openShia kind), `hidden:true` (incomplete decks and those of `hidden-decks.tsv`),
  `review {reviewed:false, source:<legacy file>, notes:[...]}`. The book in the original `source` field is kept; only the page is added after it.
* `tasbih.js` is not a deck (phrases and counts, no slides); it is handled by work order 1C (`content/data/tasbih.json`).
* Slide kinds: title, text, section, context, note, opening, step (the old app's set). Observed: all seven.

## Correcting a prayer text
A deck is never edited by hand: the next `migrate.py` run would undo it and CI (`--check`) fails. Add a row to `text-corrections.tsv`:
the word index counts `slide["ar"].split()` of the uncorrected text, `before` must be exactly what stands there, and the witnesses name the
book, the page and the words as printed. No word may be written from memory: copy it from the book. A change needs two books that agree
(one of them older than Mafatih al-Jinan), or the Quran for a verse; one letter that makes a word no word at all (TYPO) or one impossible
vowel (VOWEL) may rest on Mafatih alone. Three kinds of VOWEL row are weaker than "impossible" and say so in `reason`: a case or mood ending that
does not fit its sentence (Mafatih's ending is taken); a word sound in itself that does not fit the sentence (one book); and «الصيغة نفسها في موضع آخر»,
where the witness supplies only the characters and the reviewers decided the place by grammar. «الحمد الله» for «الحمد لله» is a TYPO row though «الله»
is a word: the phrase is quoted, sometimes from another page. When a printing or a footnote of Mafatih has the deck's own word, nothing changes: the
place goes to `text-open.tsv`. The word-by-word check of 2026-12-31 adds two notes in `reason`: «والمصدر لا يضع كل حركات الكلمة» and «والحروف من المصدر» mean the
book gives the letters and part of the marks, and the rest is grammar; there, a vowel that grammar rules out is corrected even when one of the two vowelled
printings of Mafatih repeats it, if the other has the sound form. Then run `migrate.py`, `validate.py --write-reviews` and the tests.
To undo a correction, delete its row (and lower `corrected` in `text-sources.tsv`, which counts the rows of both tables).

A whole slide is left out, added, replaced or given another heading by a row of `text-slides.tsv` (columns and ops: docstring of `corrections.py`).
Slide numbers in both tables are those of the uncorrected deck, so a row never moves another one, and `before` must be the whole text of that slide.
Classes added on 2026-12-27: ONE_BOOK (only Mafatih prints the prayer; accepted by the audit and by its independent review), STUB (dots or «تا آخر» in place
of the text) and EXTRA (words no book has there, taken away).

## Review lists (`content/review/*.tsv`, UTF-8, tab separated, header row, `\n` in text shown as U+23CE)
* `text-corrections.tsv` (input of the build): the corrections. Classes: ERROR (another word than the books), TYPO (no word at all, or a doubled one),
  VOWEL, INCOMPLETE (words restored), SPACE (only a space moved).
* `text-slides.tsv` (input of the build): whole slides left out, added, replaced or renamed, each with its reason and its book and page.
* `hidden-decks.tsv` (input of the build): decks that are not offered to the reader after the audit of 2026-12-27 (duplicates, incomplete texts, texts that
  are not recited), each with its reason in plain Arabic. `migrate.py` sets `hidden:true` and writes the reason in `review.notes`; the pack index gives them the
  reason `incomplete`, as for the other decks hidden in the file (the reader accepts three reasons only). Delete the row to show the deck again.
* `deck-titles.tsv` (input of the build): the Arabic title of a deck and the tab (`category`) it is on. The title goes to `title` and to the first slide, whose Latin line is
  left out. `visible-titles.tsv` lists every title the reader sees; a test compares it with the decks, so a changed title must be read and listed again.
* `letters-yeh.tsv`, `letters-sites.tsv`, `letters-quran.tsv` (inputs of the build), `letters-open.tsv` (record): the Arabic letter shapes of the visible decks
  (`letters.py`, rules in its docstring). Only the shape of a letter changes, never a letter. A quotation of the Quran is taken whole from the Quran file
  (`letters-quran.tsv`, with its sura and verse), without the pause marks; commas inside it go, a stop at its end stays. Where the deck gives a word of the verse
  another case ending because its own sentence asks for it, only the letter shapes change. Slides and words count the finished deck, so a new row in
  `text-slides.tsv` or `text-corrections.tsv` for a deck may stop the build here until these rows are moved.
* `text-sources.tsv` (input of the build): one row per deck. `classes` = MATCH, SPELLING, ERROR, INCOMPLETE, VARIANT, NOT_FOUND, WRONG_PLACE (all that
  apply, the gravest first; `corrected` and `open` say how many places were corrected and how many are left), the nearest heading before the text in the book (a hint, not always the text's own title), book, pages,
  the share of its words found in a book (`checked_percent`; the rest was compared with nothing), and the citation shown.
  Page numbers of Mafatih al-Jinan are those of the al-Alami edition as published online, which the citation names; they differ in other printings.
  Rows added on 2026-12-31 name other digital editions in brackets, with their own page numbers: «تحقيق علي آل كوثر» (no page numbers, the section title stands in «»),
  «مركز القائمية» and «نسخة المكتبة الشاملة»; the older books are cited by the pages of the OpenITI texts. None was compared with scans of the pages.
* `text-open.tsv` (derived by hand-run comparison, not read by the build): places where a book differs and the deck was left as it is, for a scholar to decide.
  None of these tables replaces the review of a scholar: `review.reviewed` stays false in every deck.
* `yeh-review.tsv`: every U+06CC, untouched. Columns: deck, slide (-1 = deck-level field), field, offset (code points), `word_final`
  (yes = no Arabic letter follows, skipping marks and tatweel; only these can be ى instead of ي), 12 characters before and after,
  empty `decision` column for the reviewer.
* `pending-quran-text-review.tsv` (derived, `reviews.py`): every site of the auto-hide rule, one row per site: deck, category, slide, field, offset (code points), pattern (`a` digit + combining mark, `b` digit + U+06DD), digits, `follow_cp` (the marks or U+06DD that follow), context, empty `decision`. 17 decks, 264 sites. The 17 decks are hidden until a reviewer decides; the decks are not edited.
* `nonarabic-letters-review.tsv` (derived): per deck and per letter U+0672, U+06D2, U+06BA, U+06D4, U+06CC: count, what search folds it to, how many are in title fields, word-final count (U+06CC), first site with context, deck state (`visible` or the hide reason). The counts are what `letters.py` leaves (hidden decks only); the letters are folded for search only (ruling 4).
* `incomplete.tsv`: decks whose last text ends in U+2026 or are known stubs (`hidden=yes`), plus decks whose last slide ends in a
  run of 3+ dots (`hidden=no`, for the director to decide).

Note: a re-run of `migrate.py` regenerates `yeh-review.tsv`, so a filled-in `decision` column is lost; copy the decisions into the decks (or a separate file) before re-running.

## Pack format (`pack.py`)
See the module docstring: 32-byte header, per-deck blobs in id order, compressed JSON index at the end. A blob is `qCompress()`
format (4-byte big-endian length + zlib), so QtCore reads it with `qUncompress()`. Lazy load = read header, read the index, then
seek to one deck. Deterministic: sorted, no timestamps. The bytes depend on the zlib build; `contentSha256` in the index does not.
No text transform exists (ruling 1: waqf_transform, the pack flag and test_waqf.py were removed; the spike evidence is in the git history, under spikes/arabic). The pack header `flags` is 0 and a reader must reject anything else; the index carries `foldVersion` 2 and, per deck, the effective `hidden` flag and `hiddenReason` (`incomplete`, `missing-glyph` (a file-hidden deck whose text has a character without a glyph in the display font, phase 4-6 ruling 13: samat) or `pending-quran-text-review`). Deck blobs are the verbatim file bytes.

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
