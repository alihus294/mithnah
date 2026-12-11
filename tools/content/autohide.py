"""Auto-hide rule for decks with unreviewed Quran-text digit sites (phase 2 rulings 1 and 2).

No digit/waqf transform ships. 262 of 264 sites in the corpus follow the convention "digit = IndoPak
verse-number carrier" (the marks that follow the digit belong to the verse number), which is a question
about the Quran text itself, not about layout. Until a religious reviewer decides, every deck that has such
a site is hidden from the reader. The rule is evaluated from the deck text every time (validate.py, pack.py);
the deck file is never edited, so a corrected text un-hides the deck by itself.

A site is
  (a) a digit immediately followed by an Arabic combining mark, or
  (b) a digit immediately before U+06DD ARABIC END OF AYAH.
"Digit" = U+0660..0669, U+06F0..06F9, ASCII 0-9 (deckio.DIGITS). "Arabic combining mark" = general
category Mn or Me inside an Arabic block (U+0600-06FF, 0750-077F, 08A0-08FF, FB50-FDFF, FE70-FEFF):
harakat, shadda, superscript alef, the Quranic waqf and small signs, U+0610-061A. "Immediately" = the
next code point, nothing between (no ZWJ, no space). U+06DD itself is category Cf, hence pattern (b).

Hidden reason string (index of the pack): REASON_QURAN.
"""
import unicodedata

import deckio as D

REASON_QURAN = "pending-quran-text-review"
REASON_INCOMPLETE = "incomplete"
END_OF_AYAH = "۝"

_ARABIC_BLOCKS = ((0x0600, 0x06FF), (0x0750, 0x077F), (0x08A0, 0x08FF), (0xFB50, 0xFDFF), (0xFE70, 0xFEFF))


def is_arabic_combining_mark(ch):
    o = ord(ch)
    return (unicodedata.category(ch) in ("Mn", "Me")
            and any(lo <= o <= hi for lo, hi in _ARABIC_BLOCKS))


def find_sites(text):
    """-> list of dicts {pattern 'a'|'b', start, end, digits, follow} for one string.

    start/end = code point offsets of the digit run (end exclusive); follow = the code points that
    follow the run and made it a site (the combining marks of (a), or U+06DD for (b)).
    """
    out = []
    n = len(text)
    i = 0
    while i < n:
        if text[i] not in D.DIGITS:
            i += 1
            continue
        j = i
        while j < n and text[j] in D.DIGITS:
            j += 1
        if j < n:
            nxt = text[j]
            if nxt == END_OF_AYAH:
                out.append({"pattern": "b", "start": i, "end": j, "digits": text[i:j], "follow": nxt})
            elif is_arabic_combining_mark(nxt):
                k = j
                while k < n and is_arabic_combining_mark(text[k]):
                    k += 1
                out.append({"pattern": "a", "start": i, "end": j, "digits": text[i:j], "follow": text[j:k]})
        i = j
    return out


def deck_sites(deck):
    """-> list of (slide_index, field, site dict) over every text field of the deck (review metadata excluded)."""
    res = []
    for si, field, text in D.iter_text(deck):
        for s in find_sites(text):
            res.append((si, field, s))
    return res


def visibility(deck):
    """-> (hidden: bool, reason: str|None).

    hidden:true in the file (incomplete text, set by migrate.py) -> REASON_INCOMPLETE;
    otherwise any site -> REASON_QURAN; otherwise visible.
    """
    if deck.get("hidden") is True:
        return True, REASON_INCOMPLETE
    if deck_sites(deck):
        return True, REASON_QURAN
    return False, None


def auto_hidden(deck):
    """True when the auto-hide rule (not the file's own hidden flag) applies."""
    return bool(deck_sites(deck))
