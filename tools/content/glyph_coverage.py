#!/usr/bin/env python3
"""Glyph coverage of the display font for every code point that the reader can see (phase 2 ruling 4).

  python3 tools/content/glyph_coverage.py [--decks content/decks] [--font FILE] [--cities FILE|'']
                                          [--hidden] [--report out.tsv]

Reads the cmap of Scheherazade New 4.500 (default app/fonts/data/ScheherazadeNew-Regular.ttf: the file the app embeds, the ONLY copy, SIL OFL 1.1,
upstream https://github.com/silnrsi/font-scheherazade/releases/download/v4.500/ScheherazadeNew-4.500.zip, release
asset SHA-256 49c789c2...dbd9; the TTF itself must hash to FONT_SHA256, which is read from the table of app/fonts/README.md) and checks that every code point of every
VISIBLE deck (not hidden in the file, not auto-hidden by autohide.py) has a glyph. Checked text = every string field of
the deck that is displayed: title, subtitle, occasion, source, and every slide field (ar, heading, subtitle, latin).
Also checked, in a second section, the Arabic names of content/data/cities.json (shown by the UI when present) and, in a third, the country
names of content/data/countries-ar.json.

Exempt, listed separately, never counted as missing: line breaks and other control characters (layout, not drawn) and
default-ignorable format characters (Cf: ZWJ, ZWNJ, LRM, RLM, ...) that shape the neighbours but have no glyph of their
own. Cf characters that ARE drawn (U+0600-0605, U+06DD end of ayah, U+08E2) are checked.

Only the cmap is checked (a glyph exists for the code point). Shaping (GSUB/GPOS), mark stacking and the line box are
proved by the Phase 0a spikes and by the Phase 4 offscreen corpus check, not here.

Engine: fontTools when importable (pip install --user fonttools), otherwise a built-in cmap reader (formats 4 and 12,
the only ones Scheherazade uses). `--engine fonttools|builtin|auto`.

Exit 0 = no missing code point in visible decks (and in city names); 1 = missing; 2 = font hash mismatch / unreadable.
"""
import argparse
import collections
import hashlib
import json
import re
import struct
import sys
import unicodedata
from pathlib import Path

import autohide
import deckio as D

# The font the app ships (app/fonts/fonts.qrc embeds it); the gate reads this file and no spike copy (ruling 441).
DEFAULT_FONT = D.REPO / "app" / "fonts" / "data" / "ScheherazadeNew-Regular.ttf"
FONTS_README = D.REPO / "app" / "fonts" / "README.md"


def _recorded_font_sha256(readme=FONTS_README, name="ScheherazadeNew-Regular.ttf"):
    """The TTF SHA-256 of `name` from the table of app/fonts/README.md: the one place the hash is written for the gate."""
    for line in readme.read_text(encoding="utf-8").splitlines():
        cells = [c.strip() for c in line.strip().strip("|").split("|")]
        if cells and cells[0] == "`data/%s`" % name and len(cells) >= 6:
            m = re.fullmatch(r"`([0-9a-f]{64})`", cells[5])
            if m:
                return m.group(1)
    raise SystemExit("no TTF SHA-256 for %s in the table of %s" % (name, readme))


FONT_SHA256 = _recorded_font_sha256()
CITIES = D.REPO / "content" / "data" / "cities.json"
COUNTRIES = D.REPO / "content" / "data" / "countries-ar.json"
DRAWN_CF = set(range(0x0600, 0x0606)) | {0x06DD, 0x08E2}


def cmap_builtin(data):
    """code point set of the best Unicode cmap subtable (format 12 preferred, else format 4)."""
    num_tables = struct.unpack(">H", data[4:6])[0]
    cmap_off = None
    for i in range(num_tables):
        tag, _cs, off, _ln = struct.unpack(">4sIII", data[12 + 16 * i:28 + 16 * i])
        if tag == b"cmap":
            cmap_off = off
    if cmap_off is None:
        raise ValueError("no cmap table")
    n = struct.unpack(">H", data[cmap_off + 2:cmap_off + 4])[0]
    best = None
    for i in range(n):
        pid, eid, off = struct.unpack(">HHI", data[cmap_off + 4 + 8 * i:cmap_off + 12 + 8 * i])
        fmt = struct.unpack(">H", data[cmap_off + off:cmap_off + off + 2])[0]
        rank = {(3, 10, 12): 3, (0, 4, 12): 3, (3, 1, 4): 2, (0, 3, 4): 2}.get((pid, eid, fmt))
        if rank and (best is None or rank > best[0]):
            best = (rank, cmap_off + off, fmt)
    if best is None:
        raise ValueError("no usable Unicode cmap subtable")
    _, off, fmt = best
    cps = set()
    if fmt == 12:
        ngroups = struct.unpack(">I", data[off + 12:off + 16])[0]
        for g in range(ngroups):
            s, e, gid = struct.unpack(">III", data[off + 16 + 12 * g:off + 28 + 12 * g])
            if gid:
                cps.update(range(s, e + 1))
        return cps
    segx2 = struct.unpack(">H", data[off + 6:off + 8])[0]
    seg = segx2 // 2
    ends = struct.unpack(">%dH" % seg, data[off + 14:off + 14 + segx2])
    starts = struct.unpack(">%dH" % seg, data[off + 16 + segx2:off + 16 + 2 * segx2])
    deltas = struct.unpack(">%dh" % seg, data[off + 16 + 2 * segx2:off + 16 + 3 * segx2])
    ro_pos = off + 16 + 3 * segx2
    ranges = struct.unpack(">%dH" % seg, data[ro_pos:ro_pos + segx2])
    for k in range(seg):
        for c in range(starts[k], ends[k] + 1):
            if c == 0xFFFF:
                continue
            if ranges[k] == 0:
                gid = (c + deltas[k]) & 0xFFFF
            else:
                p = ro_pos + 2 * k + ranges[k] + 2 * (c - starts[k])
                gid = struct.unpack(">H", data[p:p + 2])[0]
                if gid:
                    gid = (gid + deltas[k]) & 0xFFFF
            if gid:
                cps.add(c)
    return cps


def font_codepoints(path, engine="auto"):
    """-> (set of code points, engine used)"""
    data = Path(path).read_bytes()
    if engine in ("auto", "fonttools"):
        try:
            from fontTools.ttLib import TTFont
            f = TTFont(str(path), lazy=True)
            return {c for c, g in f.getBestCmap().items() if g != ".notdef"}, "fonttools " + _ft_version()
        except ImportError:
            if engine == "fonttools":
                raise
    return cmap_builtin(data), "builtin"


def _ft_version():
    import fontTools
    return fontTools.version


def exempt(cp):
    ch = chr(cp)
    cat = unicodedata.category(ch)
    if cat == "Cc":
        return "control"
    if cat == "Cf" and cp not in DRAWN_CF:
        return "format (no glyph of its own)"
    return None


def is_visible(deck):
    return not autohide.visibility(deck)[0]


_DEFAULT_CMAP = None


def default_codepoints():
    """Code points of the shipped display font (hash-checked, built-in reader: no fontTools needed). Cached.

    Raises ValueError when the font file is not the recorded Scheherazade New 4.500."""
    global _DEFAULT_CMAP
    if _DEFAULT_CMAP is None:
        data = DEFAULT_FONT.read_bytes()
        sha = hashlib.sha256(data).hexdigest()
        if sha != FONT_SHA256:
            raise ValueError("font %s has SHA-256 %s, expected %s" % (DEFAULT_FONT, sha, FONT_SHA256))
        _DEFAULT_CMAP = frozenset(cmap_builtin(data))
    return _DEFAULT_CMAP


def missing_sites(text, have):
    """-> list of (offset, code point) of the characters of one string that need a glyph and have none.

    No system-font fallback exists (ruling 12), so any such character would be drawn as a box (or from another font)."""
    return [(i, ord(ch)) for i, ch in enumerate(text) if ord(ch) not in have and not exempt(ord(ch))]


def collect(decks):
    """-> Counter cp -> count, dict cp -> set of deck ids"""
    cnt, where = collections.Counter(), collections.defaultdict(set)
    for d in decks:
        for _, _, t in D.iter_text(d):
            for ch in t:
                cnt[ord(ch)] += 1
                where[ord(ch)].add(d["id"])
    return cnt, where


def check(cnt, where, have):
    missing, exempted = {}, {}
    for cp in cnt:
        if cp in have:
            continue
        why = exempt(cp)
        (exempted if why else missing)[cp] = why
    return missing, exempted


def describe(cp):
    return "U+%04X %s" % (cp, unicodedata.name(chr(cp), "<unnamed>"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--decks", default=str(D.DECKS_DIR))
    ap.add_argument("--font", default=str(DEFAULT_FONT))
    ap.add_argument("--cities", default=str(CITIES), help="cities.json (Arabic names also checked); '' to skip")
    ap.add_argument("--countries", default=str(COUNTRIES), help="countries-ar.json (Arabic country names also checked); '' to skip")
    ap.add_argument("--hidden", action="store_true", help="also report the hidden decks (informational, never fails)")
    ap.add_argument("--engine", choices=("auto", "fonttools", "builtin"), default="auto")
    ap.add_argument("--report", help="write a TSV with every code point, its count and its status")
    ap.add_argument("--no-font-hash", action="store_true", help="skip the font SHA-256 check (other fonts)")
    a = ap.parse_args(argv)

    font = Path(a.font)
    sha = hashlib.sha256(font.read_bytes()).hexdigest()
    if not a.no_font_hash and sha != FONT_SHA256:
        print("font %s has SHA-256 %s, expected %s (Scheherazade New 4.500)" % (font, sha, FONT_SHA256), file=sys.stderr)
        return 2
    try:
        have, engine = font_codepoints(font, a.engine)
    except Exception as e:  # unreadable font: not a coverage result
        print("cannot read the font cmap: %s" % e, file=sys.stderr)
        return 2
    print("font %s sha256 %s" % (font.name, sha))
    print("cmap: %d code points (engine: %s)" % (len(have), engine))

    all_decks = [D.load_deck(p) for p in D.deck_files(a.decks)]
    visible = [d for d in all_decks if is_visible(d)]
    hidden = [d for d in all_decks if not is_visible(d)]
    cnt, where = collect(visible)
    missing, exempted = check(cnt, where, have)
    total = sum(cnt.values())
    print("visible decks: %d of %d; %d distinct code points, %d characters" % (len(visible), len(all_decks), len(cnt), total))
    print("missing glyphs in visible decks: %d" % len(missing))
    for cp in sorted(missing):
        print("  MISSING %s  x%d  in %d decks (e.g. %s)" % (describe(cp), cnt[cp], len(where[cp]), sorted(where[cp])[0]))
    print("exempt (no glyph needed): %s" % (
        ", ".join("%s x%d" % (describe(cp), cnt[cp]) for cp in sorted(exempted)) or "none"))
    ok = not missing

    if a.hidden:
        hc, hw = collect(hidden)
        hm, _ = check(hc, hw, have)
        print("hidden decks (informational): %d decks, %d distinct code points, missing %d" % (len(hidden), len(hc), len(hm)))
        for cp in sorted(hm):
            print("  (hidden) MISSING %s  x%d  e.g. %s" % (describe(cp), hc[cp], sorted(hw[cp])[0]))

    if a.cities:
        cj = json.loads(Path(a.cities).read_text(encoding="utf-8"))
        cc = collections.Counter()
        cw = collections.defaultdict(set)
        for r in cj["cities"]:
            if r[2]:
                for ch in r[2]:
                    cc[ord(ch)] += 1
                    cw[ord(ch)].add(r[0])
        for s in cj.get("shortcuts", []):
            for ch in s["ar"]:
                cc[ord(ch)] += 1
                cw[ord(ch)].add("shortcut:" + s["id"])
        cm, ce = check(cc, cw, have)
        print("city Arabic names: %d distinct code points, missing %d" % (len(cc), len(cm)))
        for cp in sorted(cm):
            print("  MISSING %s  x%d  in %d names (e.g. geoname id %s)" % (describe(cp), cc[cp], len(cw[cp]), sorted(cw[cp], key=str)[0]))
        ok = ok and not cm

    if a.countries:
        kj = json.loads(Path(a.countries).read_text(encoding="utf-8"))
        kc = collections.Counter()
        kw = collections.defaultdict(set)
        for code, name in kj["names"].items():
            for ch in name:
                kc[ord(ch)] += 1
                kw[ord(ch)].add(code)
        km, _ = check(kc, kw, have)
        print("country Arabic names: %d distinct code points, missing %d" % (len(kc), len(km)))
        for cp in sorted(km):
            print("  MISSING %s  x%d  in %d names (e.g. %s)" % (describe(cp), kc[cp], len(kw[cp]), sorted(kw[cp])[0]))
        ok = ok and not km

    if a.report:
        rows = []
        for cp in sorted(cnt):
            rows.append(("U+%04X" % cp, unicodedata.name(chr(cp), ""), cnt[cp], len(where[cp]),
                         "ok" if cp in have else ("exempt: " + exempted[cp] if cp in exempted else "MISSING")))
        D.write_tsv(a.report, ["codepoint", "name", "count", "decks", "status"], rows)
        print("wrote %s" % a.report)
    print("glyph coverage: %s" % ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
