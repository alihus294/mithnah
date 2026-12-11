#!/usr/bin/env python3
"""Search folding for Arabic text (stdlib only). The C++ port must reproduce tests/content/fold_vectors.json.

fold(text) =
  1. NFKC (so U+FDF2 -> الله, U+FDFA -> صلى الله عليه وسلم, presentation forms -> base letters)
  2. delete: combining marks (Mn, Me: tashkeel, Quranic small marks, U+0670),
     tatweel U+0640, format characters (Cf: ZWJ/ZWNJ, bidi marks, U+06DD, soft hyphen)
  3. letter unification (table FOLD_MAP below):
       alef forms  U+0622 U+0623 U+0625 U+0671 U+0672 U+0673 U+0675 -> ا U+0627
       hamza carriers  ؤ -> و,  ئ -> ي          (standalone hamza U+0621 is kept)
       ya forms  ى U+0649, Farsi yeh U+06CC, yeh barree U+06D2/U+06D3, U+06D0, U+06CD, U+06CE -> ي U+064A
       ta marbuta U+0629 and heh variants U+06BE U+06C1 U+06C2 U+06C3 U+06D5 U+06C0 -> ه U+0647
       kaf forms U+06A9 U+06AA -> ك U+0643;  noon ghunna U+06BA -> ن U+0646
       Arabic full stop U+06D4 (Urdu) -> '.' U+002E
     (U+0672, U+06D2, U+06BA, U+06D4 and Farsi yeh U+06CC are non-Arabic letters kept untouched in the deck
     source and folded here only: phase 2 ruling 4.)
  4. digits U+0660-0669, U+06F0-06F9 -> ASCII 0-9
  5. casefold (Latin), runs of whitespace -> one space, strip.
Idempotent. Ordinary punctuation is kept.

  fold.py "كُمَيْل"        prints the folded form
"""
import re
import sys
import unicodedata

FOLD_MAP = {}
for _c in (0x0622, 0x0623, 0x0625, 0x0671, 0x0672, 0x0673, 0x0675):
    FOLD_MAP[_c] = 0x0627
FOLD_MAP[0x0624] = 0x0648
FOLD_MAP[0x0626] = 0x064A
for _c in (0x0649, 0x06CC, 0x06D2, 0x06D3, 0x06D0, 0x06CD, 0x06CE):
    FOLD_MAP[_c] = 0x064A
for _c in (0x0629, 0x06BE, 0x06C1, 0x06C2, 0x06C3, 0x06D5, 0x06C0):
    FOLD_MAP[_c] = 0x0647
FOLD_MAP[0x06A9] = 0x0643
FOLD_MAP[0x06AA] = 0x0643
FOLD_MAP[0x06BA] = 0x0646
FOLD_MAP[0x06D4] = 0x002E
for _i in range(10):
    FOLD_MAP[0x0660 + _i] = 0x30 + _i
    FOLD_MAP[0x06F0 + _i] = 0x30 + _i

TATWEEL = 0x0640
_WS = re.compile(r"\s+")
_DELETE_CATEGORIES = ("Mn", "Me", "Cf")


def fold(text):
    out = []
    for ch in unicodedata.normalize("NFKC", text):
        o = ord(ch)
        if o == TATWEEL or unicodedata.category(ch) in _DELETE_CATEGORIES:
            continue
        out.append(chr(FOLD_MAP.get(o, o)))  # NFKC already expanded ligatures, so ى inside U+FDFA is folded too
    return _WS.sub(" ", "".join(out).casefold()).strip()


if __name__ == "__main__":
    for a in sys.argv[1:]:
        print(fold(a))
