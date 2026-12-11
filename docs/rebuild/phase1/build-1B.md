## Status
Work order 1B: all five checks PASS. Committed locally on `rebuild` (45407c4, ae119ec). NOT pushed and CI not run: my session rules forbid pushing, so the push step in the task text was not done. The co-author trailer is "Claude Sonnet 5.5", per the session attribution, not the task's "Opus 5.5".

| Check | Result |
|---|---|
| `validate.py content/decks --expect 560` | PASS, exit 0 |
| second `migrate.py` run, empty diff | PASS |
| codepoint histogram differs only in ھ ہ ه | PASS |
| pack/unpack byte-exact, two pack runs same SHA-256 | PASS |
| `python3 -m unittest discover -s tests/content` | PASS, 28 tests |

The count is exactly 560: 542 data files + 12 ziyarat + 6 taqibat. `tasbih.js` is not a deck. It holds phrases and counts with no `slides`, and `content/data/tasbih.json` belongs to 1C. The old app built a 2-slide tasbih deck from it at runtime (spec line 51), so the new app has to do the same from that data file.

## Evidence
```
$ python3 tools/content/validate.py content/decks --expect 560; echo exit=$?
560 decks (dua 542, taqib 6, ziyarah 12), 24946 slides, 4 hidden, 0 reviewed
slide kinds observed: context 5, note 7, opening 3, section 16, step 29, text 24326, title 560
slide kinds in schema, none observed: -
OK
exit=0

$ python3 tools/content/migrate.py   (second run, after staging the first)
migrated 560 decks (...); 0 files written/changed
$ git diff --stat -- content tools/content tests/content    -> empty
$ git status --porcelain -- content/decks content/review tools/content/migrate.py   (after the final run) -> empty
$ migrate.py --check -> check: 560 decks, 0 differ from content/decks

codepoint histogram, before (legacy) vs after (content/decks), differing codepoints only:
  U+0647  ARABIC LETTER HEH           22605   24706   +2101
  U+06BE  ARABIC LETTER HEH DOACHASHMEE  925       0    -925
  U+06C1  ARABIC LETTER HEH GOAL        1176       0   -1176
  total codepoints: before 1364914, after 1364914
  histogram check: PASS (differs only in U+06BE U+06C1 U+0647)
```
The histogram compares the string values of the original fields only. It excludes the added `review`, `category` and `hidden`. It is also run by `migrate.py` and by `tests/content/test_migrate.py`.

```
$ pack.py pack ... -o c.pack  and a separate run -o d.pack
687aa0030c0a970fb87cb3ea480d32af92aec0a2fdbc0063c1a13b8dfd9ba4ab  c.pack  (856081 bytes; decks are 3.8 MB)
687aa0030c0a970fb87cb3ea480d32af92aec0a2fdbc0063c1a13b8dfd9ba4ab  d.pack
$ pack.py unpack c.pack -o unp && diff -r unp content/decks   -> DIFF-R-CLEAN
$ pack.py check content/decks: determinism PASS, round trip PASS (560 decks, 0 differ from source bytes)
$ pack.py check content/decks --waqf-transform: determinism PASS; 15 decks differ from the source, as expected
$ python3 -m unittest discover -s tests/content -> Ran 28 tests ... OK
```

## Files written (all committed)
- `/home/ali/work/mithnah/tools/content/migrate.py`
- `/home/ali/work/mithnah/tools/content/validate.py`
- `/home/ali/work/mithnah/tools/content/pack.py`
- `/home/ali/work/mithnah/tools/content/fold.py`
- `/home/ali/work/mithnah/tools/content/README.md`
- `/home/ali/work/mithnah/tools/content/deckio.py` (not in your file list: shared canonical JSON writer and the waqf transform)
- `/home/ali/work/mithnah/content/schema/deck.schema.json`
- `/home/ali/work/mithnah/content/decks/*.json` (560 files)
- `/home/ali/work/mithnah/content/review/{yeh-review,digit-waqf-review,incomplete}.tsv`
- `/home/ali/work/mithnah/tests/content/` (test_fold, test_waqf, test_pack, test_validate, test_migrate, `_path.py`, `fold_vectors.json`)

## Design as built
- **Deck metadata:** `category` (dua|ziyarah|taqib, the old openShia kinds) and `review {reviewed:false, source:<legacy file>, notes:[...]}` sit before `slides`. `hidden:true` is present only on incomplete decks. The original `source` field (book citation) is untouched.
- **Slide kinds:** all 7 old kinds are in the schema enum, and all 7 occur in the corpus. The schema uses `additionalProperties:false`.
- **Pack format:**
  - 32-byte header, deck blobs in id order, then a compressed JSON index.
  - Each blob is in Qt `qCompress` format (4-byte big-endian length + zlib), so C++ reads it with `qUncompress`.
  - Lazy load is header, then index, then seek to one deck. Each deck carries a SHA-256 that is checked on load.
  - The pack bytes depend on the zlib build. `contentSha256` in the index does not.
- **Waqf transform:** `pack --waqf-transform` is OFF by default. It follows the normative rule in `spikes/arabic/transform.py` (0a-2). `deckio.waqf_transform` is checked against that file on all corpus text by `test_waqf.py`, and the 18 selftest cases are copied into the tests.
- **`migrate.py` safety:** it refuses to overwrite decks marked `reviewed:true` unless `--force`.

## Facts verified (all measured locally; no downloads)
- **Yeh:** 5846 U+06CC occurrences in 11 decks. 2739 are word-final, i.e. no letter follows once marks and tatweel are skipped. Only those can be ى instead of ي. `yeh-review.tsv` has a blank `decision` column.
- **Digit-waqf:** `digit-waqf-review.tsv` has 106 rows.
  - 102 rows are moved by the transform, across 15 decks.
  - 25 of those 102 still have another mark after the digit post-transform (`tail_marks_cp` non-empty), e.g. `١ۚ۬` becomes `ۚ١۬`.
  - 4 rows are noted `not-moved`. A non-waqf mark sits between the digit and the waqf mark, so the spec'd transform leaves them alone: sura-ankaboot 69, sura-mulk 34, sura-yaseen 40 and 73.
  - 1 row (sura-dukhan 47, `٤ۖۛۚ۝۴۴`) is flagged `ayah-sign-follows`.
  - The earlier docs' figure of 113 was not reproduced. These counts use the definition above.
- **Incomplete decks:**
  - Hidden: arbaeen, al-hujja and jamia-kabira (all end in U+2026) and taqib asr (known stub, explicit list). That is 4 hidden decks.
  - 5 decks with `hidden=no` end in a run of 3 or more dots: morning-evening-duas, tahajjud, taweez-chest-pain, taweez-theft-protection, ziarat-imam-ali-7.
- **Leftover non-Arabic codepoints in `content/decks` after the mapping** (counts and number of decks):
  - U+0672: 1668 / 11
  - U+06C3: 546 / 11
  - U+06C2: 68 / 34
  - U+06D2: 264 / 107
  - U+06BA: 252 / 115
  - U+06D4: 1383 / 346
  - U+067E: 112 / 55
  - U+0686: 68 / 32
  - U+0679: 32 / 16
  - U+06AF: 32 / 16
  - U+0691: 10 / 5
  - U+0688: 2 / 1
  - The order permits only the ھ/ہ→ه mapping, so none of these were changed.
  - U+06C2 is canonically ہ plus hamza, so it sits next to the Arabic U+0647+U+0654 sequences.
- **Mid-text ellipses:** U+2026 appears inside the middle of slides in dua-locations and dua-timings. These were not hidden.

## Assumed or deviations
- **`fold.py` goes beyond the spec** ("no tashkeel, unified alef/ya/ha"). It also folds ؤ→و, ئ→ي, Arabic-Indic and Extended digits to ASCII, Farsi kaf, noon ghunna, and ﷲ/ﷺ via NFKC. Standalone hamza is kept. It is table-driven. `tests/content/fold_vectors.json` (36 hand-written vectors) is meant for the C++ port.
- **No workflow runs these checks.** I added none, since workflows are not in my file list. `validate.py` and `pack.py` need `pip install jsonschema` (installed on this machine). `migrate.py` needs `node`.
- **Pack bytes can differ across zlib implementations.** Determinism was proven only on this machine's zlib. `contentSha256` is the compressor-independent identity.
- **Re-running `migrate.py` overwrites `yeh-review.tsv`,** so a filled `decision` column is lost. This is noted in the README.
- **Not verified:** the C++ side (`qUncompress` of a blob, folding in C++) and any CI or Windows run.

## Open items for the director
1. **Religious review lists produced:** `yeh-review.tsv` (decide ي or ى for the 2739 word-final cases), `digit-waqf-review.tsv` (the 102 moves, the 25 with tail marks, the 4 not moved, the sura-dukhan ayah-ring case), and `incomplete.tsv`.
2. **Decide whether the 5 dot-run decks should be hidden.** They are `hidden=no` for now.
3. **Decide on the leftover Urdu/Persian letters** listed above, especially U+0672 and U+06C3 (11 decks, same files as the Persian letters).
4. **Decide whether to keep the fold extras** (hamza carriers, ASCII digits).
5. **Add a CI step** for validate, unittest and `pack check`.
6. **Push the two local commits** (45407c4, ae119ec). Other workers have since committed on `rebuild` (b35f3fa sits between them in `git log`), so a rebase is likely.