"""The corrections of the prayer texts against the printed books: the only hand-decided text changes of the library.

Two tables of content/review, both applied by migrate.py on every rebuild:
  text-corrections.tsv  one row per change: deck, slide, word (index into slide["ar"].split(), counted in the UNCORRECTED text),
                        before, after, class, reason, witnesses (book, page and the words as printed there).
  text-sources.tsv      one row per deck: what the comparison found, and `source`, the citation the deck shows ("" = unchanged).

A row whose `before` is not exactly what stands at its place stops the build: a correction never lands on another text.
The old text is never lost: `before` is in the table and the legacy corpus is frozen in tests/fixtures/legacy-src.
"""
import collections
import re

import deckio as D

CORRECTIONS_FILE = "text-corrections.tsv"
SOURCES_FILE = "text-sources.tsv"
CORRECTIONS_HEADER = ["deck", "slide", "word", "before", "after", "class", "reason", "witnesses"]
SOURCES_HEADER = ["deck", "category", "classes", "title", "printed_heading", "book", "pages", "checked_percent",
                  "corrected", "open", "note", "source"]
CLASSES = ("ERROR", "TYPO", "VOWEL", "INCOMPLETE", "SPACE")
LEGACY_ORIGIN = "src/main/shia-content/"   # the tables speak about the legacy corpus only, not about a deck a test makes up

Tables = collections.namedtuple("Tables", "corrections sources")
NONE = Tables({}, {})


def read_table(name, header):
    lines = (D.REVIEW_DIR / name).read_bytes().decode("utf-8").split("\n")
    if lines[0].split("\t") != header or lines[-1] != "":
        raise SystemExit("%s: unexpected header, or no newline at the end" % name)
    rows = [l.split("\t") for l in lines[1:-1]]
    for i, r in enumerate(rows, 2):
        if len(r) != len(header):
            raise SystemExit("%s line %d: %d fields, expected %d" % (name, i, len(r), len(header)))
    return [collections.OrderedDict(zip(header, r)) for r in rows]


def load():
    """-> Tables({deck: [rows]}, {deck: row})."""
    corr = collections.OrderedDict()
    for r in read_table(CORRECTIONS_FILE, CORRECTIONS_HEADER):
        r["slide"], r["word"] = int(r["slide"]), int(r["word"])
        if r["class"] not in CLASSES:
            raise SystemExit("%s: unknown class %r" % (CORRECTIONS_FILE, r["class"]))
        corr.setdefault(r["deck"], []).append(r)
    return Tables(corr, {r["deck"]: r for r in read_table(SOURCES_FILE, SOURCES_HEADER)})


def correct_text(text, rows):
    """`text` with the rows of one slide applied; everything outside the named words is kept to the character."""
    words = [m.span() for m in re.finditer(r"\S+", text)]
    end = len(words)
    for r in sorted(rows, key=lambda r: -r["word"]):
        a, b = r["word"], r["word"] + len(r["before"].split(" "))
        where = "%s slide %d word %d" % (r["deck"], r["slide"], a)
        if b > end:
            raise SystemExit("text correction overlaps another one or runs past the slide: %s" % where)
        found = " ".join(text[x:y] for x, y in words[a:b])
        if found != r["before"]:
            raise SystemExit("text correction does not match the text: %s has %r, the table says %r" % (where, found, r["before"]))
        text = text[:words[a][0]] + r["after"] + text[words[b - 1][1]:]
        end = a
    return text


def apply(deck, tables):
    """-> (deck with its corrections and its citation, number of corrections)."""
    rows = tables.corrections.get(deck["id"], [])
    src = tables.sources.get(deck["id"], {}).get("source", "")
    if not rows and not src:
        return deck, 0
    res = collections.OrderedDict(deck)
    if src:
        if not src.startswith(deck["source"]):
            raise SystemExit("%s: the citation %r does not extend the deck's own %r" % (deck["id"], src, deck["source"]))
        res["source"] = src
    by = collections.defaultdict(list)
    for r in rows:
        if not 0 < r["slide"] < len(deck["slides"]):
            raise SystemExit("text correction names a slide that is not there: %s slide %d" % (deck["id"], r["slide"]))
        by[r["slide"]].append(r)
    res["slides"] = [collections.OrderedDict(s, ar=correct_text(s["ar"], by[i])) if i in by else s for i, s in enumerate(deck["slides"])]
    return res, len(rows)
