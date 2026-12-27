#!/usr/bin/env python3
"""One-time (but idempotent) migration of the legacy Mithnah decks to content/decks/*.json.

Inputs (never modified; read from the frozen copy tests/fixtures/legacy-src/main/..., NOT from the Electron-era src/ tree; the
paths below are the provenance names recorded in the decks, the tag legacy-electron holds them):
  src/main/shia-content/data/*.json   542 dua decks
  src/main/shia-content/ziyarat.js    12 ziyarah decks   (evaluated with node)
  src/main/shia-content/taqibat.js     6 taqib decks     (evaluated with node)
  (tasbih.js is NOT a deck: phrases and counts, no slides; content/data/tasbih.json is work order 1C.)

Outputs:
  content/decks/<id>.json
  content/review/{yeh-review,incomplete,pending-quran-text-review,nonarabic-letters-review}.tsv

Two text changes are made, and no other: U+06BE and U+06C1 -> U+0647 everywhere, and the corrections of
content/review/text-corrections.tsv and text-slides.tsv (corrections.py: each one with the book and page it was taken from),
the Arabic titles and tabs of deck-titles.tsv, the Arabic letter shapes of letters.py (visible decks only), with the citations of
text-sources.tsv. Everything else (including U+06CC, which is listed for review) is copied untouched. Run with --check to
verify without writing.

Ruling 12 (phase 3): the display font has no fallback, so a character without a glyph can never be shown.
  * A LINE (text between line feeds) that consists only of decorative symbols is dropped (the line feed that
    separated it goes with it); a slide whose `ar` becomes empty is dropped. Every drop is logged in
    content/review/dropped-decorative-lines.tsv (always written, header only when nothing was dropped).
    Decorative = no letter, number or mark; every non-space character is a Unicode symbol (S*) outside the Arabic
    blocks, or one of DECORATIVE_PUNCT. The first slide of a deck is never touched.
  * A deck with a character that has no glyph in Scheherazade New 4.500 inside real text (an inline symbol) is hidden
    (`hidden: true`, a note in review.notes) and listed in content/review/missing-glyph-review.tsv.
    Nothing is edited out of such a deck: a reviewer decides, or the font changes, and the next run un-hides it.
"""
import argparse
import collections
import json
import subprocess
import sys
import unicodedata

import autohide
import corrections
import letters
import deckio as D
import glyph_coverage as G
import reviews

# Decks known to be unfinished by the owner/director although their text may not
# end in an ellipsis. Keyed by (category, id).
KNOWN_STUBS = {
    ("ziyarah", "arbaeen"): "known stub (director verdict)",
    ("ziyarah", "al-hujja"): "known stub (director verdict)",
    ("ziyarah", "jamia-kabira"): "known stub (director verdict)",
    ("taqib", "asr"): "known stub: only the istighfar step, no content after it",
}

# Ruling 12: punctuation that is used as ornament when a line has nothing else on it (S* symbols are decorative by category).
DECORATIVE_PUNCT = frozenset("*\u2022\u00b7\u2027\u2219\u2042\u2055_=~-\u2013\u2014\u2015")
_ARABIC_BLOCKS = ((0x0600, 0x06FF), (0x0750, 0x077F), (0x08A0, 0x08FF), (0xFB50, 0xFDFF), (0xFE70, 0xFEFF))
DROPPED_HEADER = ["deck", "category", "slide", "field", "line", "codepoints", "text", "slide_dropped"]
GLYPH_HEADER = ["deck", "category", "slide", "field", "offset", "codepoint", "name", "before", "after"]
DROPPED_FILE = "dropped-decorative-lines.tsv"
GLYPH_FILE = "missing-glyph-review.tsv"

JS_DUMP = (
    "const z=require('./ziyarat').ALL,t=require('./taqibat').ALL;"
    "process.stdout.write(JSON.stringify({ziyarah:z,taqib:t}));"
)

def load_js_decks():
    r = subprocess.run(["node", "-e", JS_DUMP], cwd=str(D.SRC_CONTENT),
                       capture_output=True, check=True)
    return json.loads(r.stdout.decode("utf-8"))


def load_sources():
    """-> list of (category, id, origin_path, deck dict), sorted by (category order, id)."""
    D.require_legacy_fixture()
    items = []
    for p in D.deck_files(D.SRC_DATA):
        deck = D.load_deck(p)
        if deck["id"] != p.stem:
            raise SystemExit("id/filename mismatch: %s" % p)
        items.append(("dua", deck["id"], "src/main/shia-content/data/%s" % p.name, deck))
    js = load_js_decks()
    for cat, origin in (("ziyarah", "src/main/shia-content/ziyarat.js"),
                        ("taqib", "src/main/shia-content/taqibat.js")):
        for deck in js[cat]:
            items.append((cat, deck["id"], origin, deck))
    ids = collections.Counter(i[1] for i in items)
    dup = [k for k, v in ids.items() if v > 1]
    if dup:
        raise SystemExit("duplicate deck ids across sources: %s" % dup)
    return items


def map_heh(s):
    return s.translate(D.HEH_MAP)


def convert_value(v, counter):
    if isinstance(v, str):
        counter[0] += sum(v.count(chr(c)) for c in D.HEH_MAP)
        return map_heh(v)
    if isinstance(v, list):
        return [convert_value(x, counter) for x in v]
    if isinstance(v, dict):
        return {k: convert_value(x, counter) for k, x in v.items()}
    return v


def _in_arabic_block(ch):
    o = ord(ch)
    return any(lo <= o <= hi for lo, hi in _ARABIC_BLOCKS)


def is_decorative_line(line):
    """True for a non-blank line made only of decorative symbols (ruling 12). Blank lines and lines with any letter,
    number, mark, ordinary punctuation or Arabic-block symbol (U+FDFD, U+06DE ...) are NOT decorative."""
    chars = [c for c in line if not (c.isspace() or unicodedata.category(c) in ("Zs", "Cf"))]
    if not chars:
        return False
    return all((unicodedata.category(c)[0] == "S" and not _in_arabic_block(c)) or c in DECORATIVE_PUNCT for c in chars)


def _slide_counter(slide):
    c = collections.Counter()
    for v in slide.values():
        if isinstance(v, str):
            c.update(v)
    return c


def drop_decorative(deck, cat, log):
    """-> deck with decorative-only lines (and emptied slides) removed. Appends rows to log['dropped'] and the removed
    characters to log['removed'] (a Counter, used by check_histogram so that exactly the logged drops are allowed)."""
    new_slides = []
    for si, slide in enumerate(deck["slides"]):
        if si == 0:
            new_slides.append(slide)
            continue
        out = collections.OrderedDict()
        rows = []
        for k, v in slide.items():
            if k == "kind" or not isinstance(v, str):
                out[k] = v
                continue
            lines = v.split("\n")
            keep = []
            for li, line in enumerate(lines):
                if is_decorative_line(line):
                    rows.append([deck["id"], cat, si, k, li,
                                 " ".join("U+%04X" % ord(c) for c in line if not c.isspace()), line, "no"])
                else:
                    keep.append(line)
            out[k] = "\n".join(keep) if len(keep) != len(lines) else v
        if not rows:
            new_slides.append(slide)
            continue
        if not out.get("ar", "").strip():
            for r in rows:
                r[7] = "yes"
            log["removed"].update(_slide_counter(slide))
            log["dropped"].extend(rows)
            continue
        log["removed"].update(_slide_counter(slide))
        log["removed"].subtract(_slide_counter(out))
        log["dropped"].extend(rows)
        new_slides.append(out)
    if len(new_slides) == len(deck["slides"]) and all(a is b for a, b in zip(new_slides, deck["slides"])):
        return deck
    res = collections.OrderedDict(deck)
    res["slides"] = new_slides
    return res


def glyph_sites(deck, have):
    """-> list of (slide, field, offset, cp, before, after) for characters without a glyph (exempt controls/format excluded)."""
    out = []
    for si, field, text in D.iter_text(deck):
        for i, cp in G.missing_sites(text, have):
            out.append((si, field, i, cp, text[max(0, i - 12):i], text[i + 1:i + 13]))
    return out


def last_text(deck):
    for s in reversed(deck["slides"]):
        t = s.get("ar", "")
        if t.strip():
            return t.rstrip()
    return ""


def trailing_dots(text):
    t = text.rstrip()
    n = 0
    while t and t[-1] in ".…":
        n += 1
        t = t[:-1]
    return n


def incomplete_info(cat, deck):
    """-> (hidden: bool, reason) or None."""
    reasons = []
    if last_text(deck).endswith("…"):
        reasons.append("text ends in U+2026")
    stub = KNOWN_STUBS.get((cat, deck["id"]))
    if stub:
        reasons.append(stub)
    if reasons:
        return True, "; ".join(reasons)
    if trailing_dots(last_text(deck)) >= 3:
        return False, "last slide ends in a run of dots (review; NOT hidden)"
    return None


def new_log():
    return {"dropped": [], "glyph": [], "removed": collections.Counter(), "corrected": collections.Counter()}


def build(items, log=None, have=None, tables=None):
    """-> list of (category, output deck dict, stats).

    log (new_log()) collects the ruling-12 review rows; have = code points of the display font (default: Scheherazade New 4.500);
    tables = corrections.Tables (default: the committed ones; they touch only decks of the legacy corpus).
    log["corrected"] gets the characters the corrections add (+) and take away (-)."""
    out = []
    if log is None:
        log = new_log()
    if have is None:
        have = G.default_codepoints()
    if tables is None:
        tables = corrections.load()
    for cat, did, origin, deck in items:
        cnt = [0]
        conv = convert_value(deck, cnt)
        conv = drop_decorative(conv, cat, log)
        ncorr, hide, tab = 0, None, cat
        if corrections.LEGACY_CORPUS in origin:
            hide = tables.hidden.get(did)
            tab = tables.titles[did]["category"] if did in tables.titles else cat
            fixed, ncorr = corrections.apply(conv, tables)
            if tables.letters and not (hide or (incomplete_info(cat, fixed) or [0])[0] or glyph_sites(fixed, have) or autohide.visibility(fixed)[0]):
                fixed = letters.apply(fixed, tables.letters)
            log["corrected"].update(histogram(t for _, _, t in D.iter_text(fixed)))
            log["corrected"].subtract(histogram(t for _, _, t in D.iter_text(conv)))
            conv = fixed
        yeh = sum(t.count(D.YEH_FARSI) for _, _, t in D.iter_text(conv))
        notes = []
        if cnt[0]:
            notes.append("migrate.py: %d x U+06BE/U+06C1 mapped to U+0647" % cnt[0])
        if yeh:
            notes.append("U+06CC left untouched: %d occurrences, see content/review/yeh-review.tsv" % yeh)
        inc = incomplete_info(cat, conv)
        if inc:
            notes.append("incomplete: %s" % inc[1])
        dropped = [r for r in log["dropped"] if r[0] == did]
        if dropped:
            notes.append("migrate.py: %d decorative-symbol line(s) dropped (ruling 12), see content/review/%s" % (len(dropped), DROPPED_FILE))
        if ncorr:
            notes.append("migrate.py: %d correction(s) against the printed books, see content/review/%s%s" % (
                ncorr, corrections.CORRECTIONS_FILE, " and " + corrections.SLIDES_FILE if did in tables.slides else ""))
        if hide:
            notes.append("hidden after the audit of the library: %s; see content/review/%s" % (hide["reason"], corrections.HIDDEN_FILE))
        gsites = glyph_sites(conv, have)
        if gsites:
            cps = collections.Counter(cp for _, _, _, cp, _, _ in gsites)
            notes.append("missing glyph, deck hidden (ruling 12, no font fallback): %s; see content/review/%s" % (
                ", ".join("U+%04X x%d" % (cp, n) for cp, n in sorted(cps.items())), GLYPH_FILE))
            for si, field, off, cp, b, a in gsites:
                log["glyph"].append([did, cat, si, field, off, "U+%04X" % cp, unicodedata.name(chr(cp), "<unnamed>"), b, a])
        new = collections.OrderedDict()
        for k, v in conv.items():
            if k == "slides":
                new["category"] = tab
                if (inc and inc[0]) or gsites or hide:
                    new["hidden"] = True
                new["review"] = collections.OrderedDict(
                    [("reviewed", False), ("source", origin), ("notes", notes)])
            new[k] = v
        out.append((tab, new, inc))
    return out


def yeh_word_final(text, i):
    """'yes' if no Arabic letter follows text[i] (skipping combining marks and tatweel).

    A review hint only: a word-final U+06CC is the one that can be U+064A or U+0649;
    a non-final one can only be U+064A.
    """
    j = i + 1
    while j < len(text) and (D.is_mark(text[j]) or text[j] == "\u0640"):
        j += 1
    nxt = text[j] if j < len(text) else ""
    return "no" if (nxt and unicodedata.category(nxt) in ("Lo", "Lm")) else "yes"


def ctx(text, a, b, w=12):
    return text[max(0, a - w):a], text[b:b + w]


def ruling12_files(log):
    """-> {file name: bytes} of the two ruling-12 review lists (always both, header only when empty)."""
    return {DROPPED_FILE: D.tsv_bytes(DROPPED_HEADER, log["dropped"]), GLYPH_FILE: D.tsv_bytes(GLYPH_HEADER, log["glyph"])}


def write_reviews(decks, log=None):
    yeh_rows, inc_rows = [], []
    for cat, deck, inc in decks:
        did = deck["id"]
        for si, field, text in D.iter_text(deck):
            for i, ch in enumerate(text):
                if ch == D.YEH_FARSI:
                    b, a = ctx(text, i, i + 1)
                    yeh_rows.append((did, si, field, i, yeh_word_final(text, i), b, a, ""))
        if inc:
            lt = last_text(deck)
            inc_rows.append((did, cat, "yes" if inc[0] else "no", inc[1],
                             len(deck["slides"]), lt[-40:]))
    D.write_tsv(D.REVIEW_DIR / "yeh-review.tsv",
                ["deck", "slide", "field", "offset", "word_final", "before", "after", "decision"], yeh_rows)
    D.write_tsv(D.REVIEW_DIR / "incomplete.tsv",
                ["deck", "category", "hidden", "reason", "slides", "last_text_tail"], inc_rows)
    derived = reviews.write([d for _, d, _ in decks])
    for name, data in ruling12_files(log or new_log()).items():
        (D.REVIEW_DIR / name).write_bytes(data)
        derived[name] = data.count(b"\n") - 1
    return len(yeh_rows), len(inc_rows), derived


def histogram(texts):
    c = collections.Counter()
    for t in texts:
        c.update(t)
    return c


def original_texts(items):
    for _, _, _, deck in items:
        for _, _, t in D.iter_text(deck):
            yield t


def check_histogram(items, directory, removed=None, corrected=None):
    """Codepoint histogram of all original string fields vs the written decks.

    removed = the characters of the logged ruling-12 drops (log["removed"]): exactly these may be missing from the output.
    corrected = the characters the tables of corrections.py add and take away (log["corrected"]; worked out here when not given)."""
    if corrected is None:
        log = new_log()
        build(items, log)
        corrected = log["corrected"]
    before = histogram(original_texts(items))
    if removed:
        before.subtract(removed)
    before.update(corrected)
    before = collections.Counter({k: v for k, v in before.items() if v})
    after = collections.Counter()
    for p in D.deck_files(directory):
        d = D.load_deck(p)
        for k in ("review", "category", "hidden"):
            d.pop(k, None)
        for _, _, t in D.iter_text(d):
            after.update(t)
    diff = {}
    for cp in set(before) | set(after):
        if before[cp] != after[cp]:
            diff[cp] = (before[cp], after[cp])
    allowed = {"ھ", "ہ", "ه"}
    print("codepoint histogram, before (legacy + corrections table) vs after (content/decks), differing codepoints only:")
    print("  %-8s %-34s %10s %10s %8s" % ("cp", "name", "before", "after", "delta"))
    for cp in sorted(diff):
        b, a = diff[cp]
        print("  U+%04X   %-34s %10d %10d %+8d" % (ord(cp), unicodedata.name(cp, "?"), b, a, a - b))
    total_b, total_a = sum(before.values()), sum(after.values())
    print("  total codepoints: before %d, after %d" % (total_b, total_a))
    ok = set(diff) <= allowed and total_b == total_a
    exp = before["ه"] + before["ھ"] + before["ہ"]
    ok = ok and after["ه"] == exp and after["ھ"] == 0 and after["ہ"] == 0
    print("  histogram check: %s" % ("PASS (differs only in U+06BE U+06C1 U+0647%s)" % (
        "; %d characters removed by the logged ruling-12 drops" % sum(removed.values()) if removed else "") if ok else "FAIL"))
    return ok


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--check", action="store_true", help="do not write; verify content/decks matches what would be written")
    ap.add_argument("--force", action="store_true", help="overwrite decks even if some are marked reviewed:true")
    args = ap.parse_args(argv)

    items = load_sources()
    corrections.check_decks({did for _, did, _, _ in items})
    log = new_log()
    decks = build(items, log)
    wanted = {d["id"] + ".json": D.dump_deck(d) for _, d, _ in decks}

    D.DECKS_DIR.mkdir(parents=True, exist_ok=True)
    existing = {p.name: p for p in D.deck_files(D.DECKS_DIR)}
    stale = sorted(set(existing) - set(wanted))
    if stale:
        print("ERROR: content/decks has files with no legacy source: %s" % stale[:10], file=sys.stderr)
        return 1
    if args.check:
        bad = [n for n, b in wanted.items() if n not in existing or existing[n].read_bytes() != b]
        badrev = [n for n, b in ruling12_files(log).items()
                  if not (D.REVIEW_DIR / n).exists() or (D.REVIEW_DIR / n).read_bytes() != b]
        print("check: %d decks, %d differ from content/decks; ruling-12 review lists out of date: %s" % (
            len(wanted), len(bad), badrev or "none"))
        return 1 if (bad or badrev) else 0

    if not args.force:
        reviewed = [n for n, p in existing.items()
                    if D.load_deck(p).get("review", {}).get("reviewed") is True]
        if reviewed:
            print("ERROR: %d decks are marked reviewed:true (first: %s); refusing to overwrite. "
                  "Use --force to discard review work." % (len(reviewed), reviewed[0]), file=sys.stderr)
            return 1
    changed = 0
    for n, b in wanted.items():
        p = D.DECKS_DIR / n
        if not p.exists() or p.read_bytes() != b:
            p.write_bytes(b)
            changed += 1
    D.REVIEW_DIR.mkdir(parents=True, exist_ok=True)
    ny, ni, derived = write_reviews(decks, log)
    by_cat = collections.Counter(c for c, _, _ in decks)
    print("migrated %d decks (%s); %d files written/changed" % (
        len(decks), ", ".join("%s %d" % kv for kv in sorted(by_cat.items())), changed))
    print("review lists: yeh-review %d rows, incomplete %d rows, %s" % (
        ny, ni, ", ".join("%s %d rows" % (n[:-4], c) for n, c in sorted(derived.items()))))
    ok = check_histogram(items, D.DECKS_DIR, log["removed"], log["corrected"])
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
