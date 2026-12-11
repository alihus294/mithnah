#!/usr/bin/env python3
"""Validate content/decks against content/schema/deck.schema.json plus semantic rules.

  python3 tools/content/validate.py content/decks [--expect N]

Needs the 'jsonschema' package (pip install jsonschema). Exit 0 = all valid.
Semantic rules beyond the schema: file name == id, unique ids, first slide is the
only 'title' slide, U+06BE/U+06C1 must not occur, hidden decks counted separately.
"""
import argparse
import collections
import json
import sys
from pathlib import Path

import deckio as D

try:
    import jsonschema
except ImportError:  # pragma: no cover
    sys.exit("validate.py needs the 'jsonschema' package: pip install jsonschema")


def validate_dir(directory, schema_path=D.SCHEMA_PATH):
    """-> (errors: list[str], decks: list[dict])"""
    schema = json.loads(Path(schema_path).read_text(encoding="utf-8"))
    jsonschema.Draft7Validator.check_schema(schema)
    validator = jsonschema.Draft7Validator(schema)
    errors, decks = [], []
    seen = {}
    files = D.deck_files(directory)
    for p in files:
        try:
            deck = json.loads(p.read_bytes().decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as e:
            errors.append("%s: unreadable: %s" % (p.name, e))
            continue
        for e in sorted(validator.iter_errors(deck), key=lambda e: list(e.absolute_path)):
            loc = "/".join(str(x) for x in e.absolute_path) or "(root)"
            errors.append("%s: %s: %s" % (p.name, loc, e.message[:160]))
        if not isinstance(deck, dict):
            continue
        did = deck.get("id")
        if did != p.stem:
            errors.append("%s: id %r does not match file name" % (p.name, did))
        if did in seen:
            errors.append("%s: duplicate id also in %s" % (p.name, seen[did]))
        seen[did] = p.name
        slides = deck.get("slides") if isinstance(deck.get("slides"), list) else []
        if slides and isinstance(slides[0], dict) and slides[0].get("kind") != "title":
            errors.append("%s: first slide is not a title slide" % p.name)
        extra = [i for i, s in enumerate(slides[1:], 1) if isinstance(s, dict) and s.get("kind") == "title"]
        if extra:
            errors.append("%s: extra title slides at %s" % (p.name, extra[:5]))
        for si, field, text in D.iter_text(deck):
            for cp in D.HEH_MAP:
                if chr(cp) in text:
                    errors.append("%s: slide %d %s contains U+%04X (must be mapped to U+0647)" % (p.name, si, field, cp))
                    break
        decks.append(deck)
    return errors, decks


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("directory", nargs="?", default=str(D.DECKS_DIR))
    ap.add_argument("--schema", default=str(D.SCHEMA_PATH))
    ap.add_argument("--expect", type=int, help="fail unless exactly this many decks")
    args = ap.parse_args(argv)

    errors, decks = validate_dir(args.directory, args.schema)
    if args.expect is not None and len(decks) != args.expect:
        errors.append("expected %d decks, found %d" % (args.expect, len(decks)))
    for e in errors[:50]:
        print("ERROR", e)
    if len(errors) > 50:
        print("... %d more errors" % (len(errors) - 50))
    kinds = collections.Counter(s.get("kind") for d in decks for s in d.get("slides", []) if isinstance(s, dict))
    cats = collections.Counter(d.get("category") for d in decks)
    hidden = sum(1 for d in decks if d.get("hidden") is True)
    reviewed = sum(1 for d in decks if isinstance(d.get("review"), dict) and d["review"].get("reviewed") is True)
    unknown = sorted(k for k in kinds if k not in D.KINDS)
    print("%d decks (%s), %d slides, %d hidden, %d reviewed" % (
        len(decks), ", ".join("%s %d" % kv for kv in sorted(cats.items(), key=lambda kv: str(kv[0]))),
        sum(kinds.values()), hidden, reviewed))
    print("slide kinds observed: %s" % ", ".join("%s %d" % kv for kv in sorted(kinds.items(), key=lambda kv: str(kv[0]))))
    print("slide kinds in schema, none observed: %s" % (", ".join(k for k in D.KINDS if k not in kinds) or "-"))
    if unknown:
        print("kinds outside the legacy set: %s" % unknown)
    print("%s" % ("FAIL: %d errors" % len(errors) if errors else "OK"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
