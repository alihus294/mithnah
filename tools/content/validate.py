#!/usr/bin/env python3
"""Validate content/decks against content/schema/deck.schema.json plus semantic rules.

  python3 tools/content/validate.py content/decks [--expect N]

Needs the 'jsonschema' package (pip install jsonschema). Exit 0 = all valid.
Semantic rules beyond the schema: file name == id, unique ids, first slide is the
only 'title' slide, U+06BE/U+06C1 must not occur, hidden decks counted separately.

Auto-hide (rulings 1-2): a deck with a digit directly followed by an Arabic combining mark, or directly
before U+06DD, is hidden with reason pending-quran-text-review (autohide.py). That is not an error: the
summary lists every such deck with its number of sites; the sites are in
content/review/pending-quran-text-review.tsv.

  --write-reviews   rewrite the derived review lists (pending-quran-text-review.tsv, nonarabic-letters-review.tsv)
  --check-reviews   fail when the committed copies of those lists do not match the decks
"""
import argparse
import collections
import json
import sys
from pathlib import Path

import autohide
import deckio as D
import reviews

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
    ap.add_argument("--sites", action="store_true", help="also print every auto-hide site (slide:field:offset, digits, following marks)")
    ap.add_argument("--write-reviews", action="store_true", help="rewrite the derived review lists in content/review")
    ap.add_argument("--check-reviews", action="store_true", help="fail if the derived review lists are stale")
    args = ap.parse_args(argv)

    errors, decks = validate_dir(args.directory, args.schema)
    if args.write_reviews and not errors:
        for name, n in sorted(reviews.write(decks).items()):
            print("wrote content/review/%s (%d rows)" % (name, n))
    elif args.check_reviews:
        errors += ["review list %s is stale (run validate.py --write-reviews)" % n for n in reviews.stale(decks)]
    if args.expect is not None and len(decks) != args.expect:
        errors.append("expected %d decks, found %d" % (args.expect, len(decks)))
    for e in errors[:50]:
        print("ERROR", e)
    if len(errors) > 50:
        print("... %d more errors" % (len(errors) - 50))
    kinds = collections.Counter(s.get("kind") for d in decks for s in d.get("slides", []) if isinstance(s, dict))
    cats = collections.Counter(d.get("category") for d in decks)
    hidden = sum(1 for d in decks if d.get("hidden") is True)
    auto = []  # (deck, sites)
    for d in decks:
        if isinstance(d.get("slides"), list) and all(isinstance(s, dict) for s in d["slides"]):
            sites = autohide.deck_sites(d)
            if sites:
                auto.append((d, sites))
    both = sum(1 for d, _ in auto if d.get("hidden") is True)
    visible = len(decks) - hidden - len(auto) + both
    reviewed = sum(1 for d in decks if isinstance(d.get("review"), dict) and d["review"].get("reviewed") is True)
    unknown = sorted(k for k in kinds if k not in D.KINDS)
    print("%d decks (%s), %d slides, %d hidden, %d reviewed" % (
        len(decks), ", ".join("%s %d" % kv for kv in sorted(cats.items(), key=lambda kv: str(kv[0]))),
        sum(kinds.values()), hidden, reviewed))
    print("slide kinds observed: %s" % ", ".join("%s %d" % kv for kv in sorted(kinds.items(), key=lambda kv: str(kv[0]))))
    print("slide kinds in schema, none observed: %s" % (", ".join(k for k in D.KINDS if k not in kinds) or "-"))
    if unknown:
        print("kinds outside the legacy set: %s" % unknown)
    print("%d decks hidden in the file (incomplete text)" % hidden)
    nsites = sum(len(s) for _, s in auto)
    print("auto-hidden, reason %s: %d decks, %d sites (a: digit + combining mark, b: digit + U+06DD)" % (
        autohide.REASON_QURAN, len(auto), nsites))
    for d, sites in auto:
        pa = sum(1 for _, _, s in sites if s["pattern"] == "a")
        print("  %-28s %-8s %3d sites (a %d, b %d)%s" % (
            d["id"], d.get("category"), len(sites), pa, len(sites) - pa,
            "  [also hidden in the file]" if d.get("hidden") is True else ""))
        if args.sites:
            for si, field, s in sites:
                print("      %d:%s:%d  pattern %s  digits %s  follow %s" % (
                    si, field, s["start"], s["pattern"], s["digits"], " ".join("U+%04X" % ord(c) for c in s["follow"])))
    print("visible decks: %d  (sites in the review list: content/review/pending-quran-text-review.tsv)" % visible)
    print("%s" % ("FAIL: %d errors" % len(errors) if errors else "OK"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
