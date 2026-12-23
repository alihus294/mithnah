"""Shared constants and helpers for the Mithnah content pipeline.

Deck files are UTF-8 JSON, LF line endings, 2-space indent, non-ASCII kept
literal, one trailing newline. dump_deck() is the only writer.

No text transform exists in this pipeline (director ruling 1, phase 2): the only text changes the migration makes are
U+06BE/U+06C1 -> U+0647 (migrate.py) and the listed word corrections of content/review/text-corrections.tsv (corrections.py).
"""
import json
import unicodedata
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
# The old Electron app's content, frozen in tests/fixtures/legacy-src (a byte-for-byte copy, hashed in its MANIFEST.sha256; see its README.md).
# The rebuild never reads the Electron-era src/ tree: deleting it must not change anything here.
LEGACY_SRC = REPO / "tests" / "fixtures" / "legacy-src"
SRC_CONTENT = LEGACY_SRC / "main" / "shia-content"
SRC_DATA = SRC_CONTENT / "data"
LEGACY_DECK_COUNT = 542   # data/*.json; the 12 ziyarah + 6 taqib decks come from ziyarat.js / taqibat.js


def require_legacy_fixture():
    """A missing or short fixture FAILS (never a skip, never an empty corpus that happens to pass)."""
    n = len(list(SRC_DATA.glob("*.json"))) if SRC_DATA.is_dir() else 0
    if n != LEGACY_DECK_COUNT:
        raise SystemExit("legacy fixture incomplete: %s holds %d decks, expected %d (tests/fixtures/legacy-src/README.md)"
                         % (SRC_DATA, n, LEGACY_DECK_COUNT))
    for js in ("ziyarat.js", "taqibat.js"):
        if not (SRC_CONTENT / js).is_file():
            raise SystemExit("legacy fixture incomplete: %s is missing" % (SRC_CONTENT / js))
DECKS_DIR = REPO / "content" / "decks"
REVIEW_DIR = REPO / "content" / "review"
SCHEMA_PATH = REPO / "content" / "schema" / "deck.schema.json"

# Slide kinds used by the old app (spec-content-slideshow-remote.md).
KINDS = ("title", "text", "section", "context", "note", "opening", "step")
# Deck categories = the old openShia kinds.
CATEGORIES = ("dua", "ziyarah", "taqib")

HEH_MAP = {0x06BE: 0x0647, 0x06C1: 0x0647}  # ھ ہ -> ه  (the only change made by rule; word corrections are listed one by one, corrections.py)
YEH_FARSI = "ی"
DIGITS = frozenset(
    [chr(c) for c in range(0x0660, 0x066A)]
    + [chr(c) for c in range(0x06F0, 0x06FA)]
    + list("0123456789")
)


MAX_DECK_ID = 80
CUSTOM_PREFIX = "custom-"   # reserved by the phone protocol for operator-added custom decks (remote-protocol.schema.json DeckKindIdRule)


def deck_id_problem(did):
    """-> None when `did` is acceptable, else why not. At least as strict as the device's reader (core/content/pack_reader.cpp validId: at most
    80 characters, [A-Za-z0-9-], no leading or trailing '-': ONE bad record fails the open of the WHOLE pack) and the protocol's DeckId, plus the
    'custom-' prefix the protocol reserves. content/schema/deck.schema.json carries the same rule (lowercase subset); tests/content keep them equal."""
    if not isinstance(did, str) or not did:
        return "id is not a non-empty string"
    if len(did) > MAX_DECK_ID:
        return "id has %d characters, at most %d (the pack reader refuses the whole pack)" % (len(did), MAX_DECK_ID)
    if not all(c.isascii() and (c.isalnum() or c == "-") for c in did):
        return "id has a character outside [A-Za-z0-9-] (the pack reader refuses the whole pack)"
    if did[0] == "-" or did[-1] == "-":
        return "id starts or ends with '-' (the pack reader refuses the whole pack)"
    if did.startswith(CUSTOM_PREFIX):
        return "id starts with '%s', reserved for custom decks by the phone protocol" % CUSTOM_PREFIX
    return None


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
