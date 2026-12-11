"""Shared constants and helpers for the Mithnah content pipeline.

Deck files are UTF-8 JSON, LF line endings, 2-space indent, non-ASCII kept
literal, one trailing newline. dump_deck() is the only writer.

No text transform exists in this pipeline (director ruling 1, phase 2): the only text change
the migration makes is U+06BE/U+06C1 -> U+0647 (migrate.py).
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


def tsv_bytes(header, rows):
    def cell(x):
        return (str(x).replace("\t", " ").replace("\r", " ").replace("\n", "\u23ce"))
    lines = ["\t".join(header)]
    lines += ["\t".join(cell(c) for c in r) for r in rows]
    return ("\n".join(lines) + "\n").encode("utf-8")


def write_tsv(path, header, rows):
    Path(path).write_bytes(tsv_bytes(header, rows))
