"""Review lists derived from the decks (not from the legacy sources).

  content/review/pending-quran-text-review.tsv   every site of the auto-hide rule (autohide.py), one row per site
  content/review/nonarabic-letters-review.tsv    per deck and per letter: where a non-Arabic letter occurs (ruling 4)

Both are generated; `python3 tools/content/validate.py --write-reviews` rewrites them and
`--check-reviews` fails when the committed copies are stale. migrate.py writes them too.

Ruling 4 letters (source text untouched; fold.py folds them for search only):
  U+0672 ٲ alef with wavy hamza above  -> ا      U+06D2 ے yeh barree -> ي      U+06BA ں noon ghunna -> ن
  U+06D4 ۔ Arabic full stop -> '.'              U+06CC ی Farsi yeh -> ي (word-final ones could be U+0649; see yeh-review.tsv)
"""
import unicodedata

import autohide
import deckio as D
import fold

NONARABIC = (0x0672, 0x06D2, 0x06BA, 0x06D4, 0x06CC)
CTX = 12

QURAN_HEADER = ["deck", "category", "slide", "field", "offset", "pattern", "digits", "follow_cp",
                "before", "site", "after", "decision"]
LETTERS_HEADER = ["deck", "category", "deck_state", "codepoint", "name", "count", "folds_to",
                  "in_title_fields", "word_final", "first_site", "first_context", "note"]


def _ctx(text, a, b):
    return text[max(0, a - CTX):a], text[b:b + CTX]


def _word_final(text, i):
    j = i + 1
    while j < len(text) and (D.is_mark(text[j]) or text[j] == "ـ"):
        j += 1
    nxt = text[j] if j < len(text) else ""
    return not (nxt and unicodedata.category(nxt) in ("Lo", "Lm"))


def deck_state(deck):
    hidden, reason = autohide.visibility(deck)
    return reason if hidden else "visible"


def quran_rows(decks):
    rows = []
    for deck in sorted(decks, key=lambda d: d["id"]):
        for si, field, text in D.iter_text(deck):
            for s in autohide.find_sites(text):
                before, after = _ctx(text, s["start"], s["end"] + len(s["follow"]))
                rows.append((deck["id"], deck["category"], si, field, s["start"], s["pattern"], s["digits"],
                             " ".join("%04X" % ord(c) for c in s["follow"]),
                             before, s["digits"] + s["follow"], after, ""))
    return rows


def letter_rows(decks):
    rows = []
    for deck in sorted(decks, key=lambda d: d["id"]):
        state = deck_state(deck)
        stat = {}
        for si, field, text in D.iter_text(deck):
            for i, ch in enumerate(text):
                if ord(ch) not in NONARABIC:
                    continue
                st = stat.setdefault(ch, {"n": 0, "title": 0, "final": 0, "first": None})
                st["n"] += 1
                if si <= 0:  # deck-level fields and the title slide
                    st["title"] += 1
                if ch == D.YEH_FARSI and _word_final(text, i):
                    st["final"] += 1
                if st["first"] is None:
                    b, a = _ctx(text, i, i + 1)
                    st["first"] = ("%d:%s:%d" % (si, field, i), b + ch + a)
        for cp in NONARABIC:
            ch = chr(cp)
            if ch not in stat:
                continue
            st = stat[ch]
            note = "sites listed in yeh-review.tsv" if ch == D.YEH_FARSI else ""
            rows.append((deck["id"], deck["category"], state, "U+%04X" % cp, unicodedata.name(ch), st["n"],
                         fold.fold(ch) or "(deleted)", st["title"],
                         st["final"] if ch == D.YEH_FARSI else "", st["first"][0], st["first"][1], note))
    return rows


def render(decks):
    """-> {file name: bytes} of the two derived review lists."""
    out = {}
    for name, header, rows in (("pending-quran-text-review.tsv", QURAN_HEADER, quran_rows(decks)),
                               ("nonarabic-letters-review.tsv", LETTERS_HEADER, letter_rows(decks))):
        out[name] = D.tsv_bytes(header, rows)
    return out


def write(decks, directory=None):
    directory = directory or D.REVIEW_DIR
    directory.mkdir(parents=True, exist_ok=True)
    out = render(decks)
    for name, data in out.items():
        (directory / name).write_bytes(data)
    return {n: data.count(b"\n") - 1 for n, data in out.items()}


def stale(decks, directory=None):
    """-> names of derived review files that are missing or differ from what the decks produce."""
    directory = directory or D.REVIEW_DIR
    bad = []
    for name, data in render(decks).items():
        p = directory / name
        if not p.exists() or p.read_bytes() != data:
            bad.append(name)
    return bad
