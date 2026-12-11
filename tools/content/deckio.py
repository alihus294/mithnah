"""Shared constants and helpers for the Mithnah content pipeline.

Deck files are UTF-8 JSON, LF line endings, 2-space indent, non-ASCII kept
literal, one trailing newline. dump_deck() is the only writer.
"""
import json
import unicodedata
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
SRC_CONTENT = REPO / "src" / "main" / "shia-content"
SRC_DATA = SRC_CONTENT / "data"
DECKS_DIR = REPO / "content" / "decks"
REVIEW_DIR = REPO / "content" / "review"
SCHEMA_PATH = REPO / "content" / "schema" / "deck.schema.json"

# Slide kinds used by the old app (spec-content-slideshow-remote.md).
KINDS = ("title", "text", "section", "context", "note", "opening", "step")
# Deck categories = the old openShia kinds.
CATEGORIES = ("dua", "ziyarah", "taqib")

HEH_MAP = {0x06BE: 0x0647, 0x06C1: 0x0647}  # ھ ہ -> ه  (the ONLY text change)
YEH_FARSI = "ی"
WAQF_MARKS = frozenset(chr(c) for c in range(0x06D6, 0x06DD))  # U+06D6..U+06DC
DIGITS = frozenset(
    [chr(c) for c in range(0x0660, 0x066A)]
    + [chr(c) for c in range(0x06F0, 0x06FA)]
    + list("0123456789")
)


def dump_deck(deck):
    return (json.dumps(deck, indent=2, ensure_ascii=False) + "\n").encode("utf-8")


def load_deck(path):
    return json.loads(Path(path).read_bytes().decode("utf-8"))


def deck_files(directory):
    return sorted(Path(directory).glob("*.json"), key=lambda p: p.name)


def iter_text(deck):
    """Yield (slide_index, field, text) for every string of a deck.

    Deck-level strings use slide_index -1. 'review' metadata is skipped.
    """
    for k, v in deck.items():
        if isinstance(v, str):
            yield -1, k, v
    for i, s in enumerate(deck.get("slides", [])):
        for k, v in s.items():
            if isinstance(v, str):
                yield i, k, v


def is_mark(ch):
    return unicodedata.category(ch) in ("Mn", "Me")


def write_tsv(path, header, rows):
    def cell(x):
        return (str(x).replace("\t", " ").replace("\r", " ").replace("\n", "⏎"))
    lines = ["\t".join(header)]
    lines += ["\t".join(cell(c) for c in r) for r in rows]
    Path(path).write_bytes(("\n".join(lines) + "\n").encode("utf-8"))


def waqf_occurrences(text):
    """Find every NUMBER directly followed by a run of waqf marks.

    Normative definition: spikes/arabic/transform.py (work order 0a-2). A NUMBER
    is a maximal run of digits (U+0660-0669, U+06F0-06F9, 0-9). If one or more
    of U+06D6..U+06DC directly follow it (nothing in between), that run moves,
    in its original order, to just before the NUMBER. Other marks are never
    moved (so '1' + U+06D9 + U+06EC becomes U+06D9 + '1' + U+06EC). Idempotent.

    Returns a list of dicts: start, end (offsets of NUMBER+marks in text),
    digits, moved, tail (the combining marks that follow and stay), replacement.
    """
    out = []
    i, n = 0, len(text)
    while i < n:
        if text[i] not in DIGITS:
            i += 1
            continue
        j = i
        while j < n and text[j] in DIGITS:
            j += 1
        k = j
        while k < n and text[k] in WAQF_MARKS:
            k += 1
        if k > j:
            m = k
            while m < n and is_mark(text[m]):
                m += 1
            out.append({
                "start": i, "end": k, "digits": text[i:j], "moved": text[j:k],
                "tail": text[k:m], "replacement": text[j:k] + text[i:j],
            })
        i = k
    return out


def waqf_transform(text):
    occ = waqf_occurrences(text)
    if not occ:
        return text
    parts, pos = [], 0
    for o in occ:
        parts.append(text[pos:o["start"]])
        parts.append(o["replacement"])
        pos = o["end"]
    parts.append(text[pos:])
    return "".join(parts)


def waqf_skipped(text):
    """Digit runs whose mark cluster contains a waqf mark that does NOT directly follow
    the digits (another mark sits in between). The transform leaves these alone; they are
    listed for review. Returns dicts: start, end, digits, cluster."""
    out = []
    i, n = 0, len(text)
    while i < n:
        if text[i] not in DIGITS:
            i += 1
            continue
        j = i
        while j < n and text[j] in DIGITS:
            j += 1
        k = j
        while k < n and is_mark(text[k]):
            k += 1
        cl = text[j:k]
        if cl and cl[0] not in WAQF_MARKS and any(c in WAQF_MARKS for c in cl):
            out.append({"start": i, "end": k, "digits": text[i:j], "cluster": cl})
        i = max(k, j)
    return out
