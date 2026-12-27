"""The corrections of the prayer texts against the printed books: the only hand-decided text changes of the library.

Tables of content/review (and those of letters.py), all applied by migrate.py on every rebuild:
  text-corrections.tsv  one row per change: deck, slide, word (index into slide["ar"].split(), counted in the UNCORRECTED text),
                        before, after, class, reason, witnesses (book, page and the words as printed there).
  text-slides.tsv       one row per whole slide: deck, slide (index in the UNCORRECTED deck), op, kind, before, after, reason, witnesses.
                        op `drop` leaves the slide out; `insert` puts a new slide of this kind after it (several rows: in the order of the
                        table; the slide itself may have word corrections); `replace` gives it another text and kind; `heading` another
                        heading. `before` is the whole uncorrected text (or heading) of the slide, a line feed written as U+23CE.
  hidden-decks.tsv      one row per deck that is not offered to the reader: deck, title, reason (plain Arabic, for the owner).
  deck-titles.tsv       one row per deck: deck, category (the tab it is on), before (the legacy title), after (the Arabic title, shown in the
                        list and on the first slide), kind (`printed` = as the book prints it, `composed` = worded by us).
  text-sources.tsv      one row per deck: what the comparison found, and `source`, the citation the deck shows ("" = unchanged).

An empty `after` in text-corrections.tsv takes the words away with the space beside them.
A row whose `before` is not exactly what stands at its place stops the build: a correction never lands on another text.
The old text is never lost: `before` is in the table and the legacy corpus is frozen in tests/fixtures/legacy-src.
"""
import collections
import re

import deckio as D
import letters

CORRECTIONS_FILE = "text-corrections.tsv"
SOURCES_FILE = "text-sources.tsv"
CORRECTIONS_HEADER = ["deck", "slide", "word", "before", "after", "class", "reason", "witnesses"]
SLIDES_FILE = "text-slides.tsv"
SLIDES_HEADER = ["deck", "slide", "op", "kind", "before", "after", "reason", "witnesses"]
HIDDEN_FILE = "hidden-decks.tsv"
HIDDEN_HEADER = ["deck", "title", "reason"]
TITLES_FILE = "deck-titles.tsv"
TITLES_HEADER = ["deck", "category", "before", "after", "kind"]
SOURCES_HEADER = ["deck", "category", "classes", "title", "printed_heading", "book", "pages", "checked_percent",
                  "corrected", "open", "note", "source"]
# ONE_BOOK = a change that only Mafatih al-Jinan supports, accepted by the audit of 2026-12-27 and by its independent review;
# STUB = dots or «تا آخر» («to the end») in place of the text; EXTRA = words that no book has at this place, taken away.
CLASSES = ("ERROR", "TYPO", "VOWEL", "INCOMPLETE", "SPACE", "ONE_BOOK", "STUB", "EXTRA")
OPS = ("drop", "insert", "replace", "heading")
# Every table of content/review that names decks: those a person fills in are checked against the corpus, the build writes the others itself.
DECK_TABLES = (CORRECTIONS_FILE, SLIDES_FILE, HIDDEN_FILE, TITLES_FILE, SOURCES_FILE, "visible-titles.tsv", "text-open.tsv",
               "letters-sites.tsv", "letters-quran.tsv", "letters-open.tsv")
DERIVED_TABLES = ("yeh-review.tsv", "incomplete.tsv", "pending-quran-text-review.tsv", "nonarabic-letters-review.tsv", "dropped-decorative-lines.tsv",
                  "missing-glyph-review.tsv")
LEGACY_CORPUS = "/shia-content/"   # the tables speak about the legacy corpus only, not about a deck a test makes up

Tables = collections.namedtuple("Tables", "corrections sources slides hidden titles letters", defaults=({}, {}, {}, None))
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


def by_deck(name, header):
    rows = read_table(name, header)
    res = collections.OrderedDict((r["deck"], r) for r in rows)
    if len(res) != len(rows) or not all(all(r.values()) for r in rows if header is not SOURCES_HEADER):
        raise SystemExit("%s: a deck has two rows, or a field is empty" % name)
    return res


def load():
    """-> Tables: corrections and slides are {deck: [rows]}, the others {deck: row}."""
    corr = collections.OrderedDict()
    for r in read_table(CORRECTIONS_FILE, CORRECTIONS_HEADER):
        r["slide"], r["word"] = int(r["slide"]), int(r["word"])
        if r["class"] not in CLASSES:
            raise SystemExit("%s: unknown class %r" % (CORRECTIONS_FILE, r["class"]))
        corr.setdefault(r["deck"], []).append(r)
    slides = collections.OrderedDict()
    for r in read_table(SLIDES_FILE, SLIDES_HEADER):
        r["slide"] = int(r["slide"])
        for k in ("before", "after"):
            r[k] = r[k].replace("\u23ce", "\n")
        if r["op"] not in OPS or (r["op"] in ("insert", "replace")) != (r["kind"] in D.KINDS[1:]) or (r["op"] == "drop") != (r["after"] == ""):
            raise SystemExit("%s: %s slide %d: unknown op, or a kind or text that does not go with it" % (SLIDES_FILE, r["deck"], r["slide"]))
        slides.setdefault(r["deck"], []).append(r)
    return Tables(corr, by_deck(SOURCES_FILE, SOURCES_HEADER), slides, by_deck(HIDDEN_FILE, HIDDEN_HEADER), by_deck(TITLES_FILE, TITLES_HEADER), load_letters())


def check_decks(ids):
    """A row for a deck that does not exist would be read by nobody: it stops the build. `ids` = the ids of the whole corpus."""
    for name in DECK_TABLES:
        for i, line in enumerate((D.REVIEW_DIR / name).read_bytes().decode("utf-8").split("\n")[1:-1], 2):
            did = line.split("\t")[0]
            if did not in ids:
                raise SystemExit("%s line %d: no deck has the id %r" % (name, i, did))


def load_letters():
    def once(rows, name, key):
        for k, n in collections.Counter(tuple(r[c] for c in key) for r in rows).items():
            if n > 1:
                raise SystemExit("%s: %d rows for %s" % (name, n, " ".join(k)))
        return rows

    def places(name, header):
        out = collections.OrderedDict()
        for r in once(read_table(name, header), name, ("deck", "slide", "word")):
            out.setdefault(r["deck"], []).append(r)
        return out
    return letters.Letters({r["before"]: r["after"] for r in once(read_table("letters-yeh.tsv", letters.YEH_HEADER), "letters-yeh.tsv", ("before",))},
                           places("letters-sites.tsv", letters.SITES_HEADER), places("letters-quran.tsv", letters.QURAN_HEADER))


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
        x, y = words[a][0], words[b - 1][1]
        if not r["after"]:
            if b < len(words):
                y = words[b][0]
            else:
                x, y = (words[a - 1][1] if a else 0), len(text)
        text = text[:x] + r["after"] + text[y:]
        end = a
    return text


def edit_slides(deck, slides, rows):
    """`slides` (the slides of `deck`, already with their word corrections) with the whole-slide rows of the deck applied."""
    by = collections.defaultdict(list)
    for r in rows:
        where = "%s slide %d" % (deck["id"], r["slide"])
        if not 0 < r["slide"] < len(slides):
            raise SystemExit("slide row names a slide that is not there: %s" % where)
        old = deck["slides"][r["slide"]]
        if old.get("heading" if r["op"] == "heading" else "ar") != r["before"]:
            raise SystemExit("slide row does not match the text: %s does not hold %r" % (where, r["before"]))
        by[r["slide"]].append(r)
    out = []
    for i, s in enumerate(slides):
        ops = [r["op"] for r in by[i]]
        if ("drop" in ops or "replace" in ops) and (s is not deck["slides"][i] or len([o for o in ops if o != "insert"]) > 1):
            raise SystemExit("a slide that is left out or replaced has other corrections too: %s slide %d" % (deck["id"], i))
        for r in by[i]:
            if r["op"] == "replace":
                s = collections.OrderedDict(s, kind=r["kind"], ar=r["after"])
            elif r["op"] == "heading":
                s = collections.OrderedDict(s, heading=r["after"])
        if "drop" not in ops:
            out.append(s)
        out += [collections.OrderedDict([("kind", r["kind"]), ("ar", r["after"])]) for r in by[i] if r["op"] == "insert"]
    return out


def apply(deck, tables):
    """-> (deck with its corrections and its citation, number of corrections)."""
    rows, srows = tables.corrections.get(deck["id"], []), tables.slides.get(deck["id"], [])
    src = tables.sources.get(deck["id"], {}).get("source", "")
    title = tables.titles.get(deck["id"])
    if not rows and not srows and not src and not title:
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
    if srows:
        res["slides"] = edit_slides(deck, res["slides"], srows)
    if title:
        if title["before"] != deck["title"]:
            raise SystemExit("title row does not match the deck: %s has %r, the table says %r" % (deck["id"], deck["title"], title["before"]))
        res["title"] = title["after"]
        first = collections.OrderedDict(res["slides"][0], ar=title["after"])
        first.pop("latin", None)   # the title in Latin letters: the library shows Arabic only
        res["slides"] = [first] + res["slides"][1:]
    return res, len(rows) + len(srows)
