#!/usr/bin/env python3
"""Deterministic content pack: all decks in one file, an index, lazy per-deck load.

  pack.py pack   content/decks -o content.pack [--waqf-transform] [--no-validate]
  pack.py unpack content.pack  -o outdir
  pack.py list   content.pack
  pack.py check  content/decks           (pack twice, compare SHA-256, unpack, compare bytes)

File layout (little-endian unless noted; zlib = standard RFC 1950 stream):
  0   4  magic "MPCK"
  4   2  format version = 1
  6   2  flags: bit0 = pack-time digit+waqf transform applied
  8   4  deck count
  12  4  reserved = 0
  16  8  index offset (absolute)
  24  8  index size   (bytes, whole blob)
  32 ... deck blobs, in ascending deck-id order, back to back
  index blob at the index offset (the file ends with it)
A blob is exactly what Qt's qCompress() writes: 4-byte BIG-endian uncompressed
length, then a zlib stream (level 9). C++ reads one with qUncompress(). The index
blob decompresses to compact UTF-8 JSON:
  {"format":1,"flags":n,"foldVersion":1,"transform":"none"|"digit-waqf",
   "contentSha256":hex,"decks":[{"id","category","title","subtitle"?,"titleFolded",
   "slides","hidden","reviewed","offset","size","rawSize","rawSha256"}, ...]}
Each deck blob decompresses to the deck JSON bytes (verbatim file bytes; with
--waqf-transform, decks whose text changed are re-serialised with deckio.dump_deck).
contentSha256 = SHA-256 over, per deck in id order, "<id>\\n<rawSha256>\\n": it does not
depend on the compressor. The pack bytes are deterministic for one zlib build (no
timestamps, sorted order); another zlib implementation may produce different
compressed bytes for the same content.
"""
import argparse
import hashlib
import json
import os
import struct
import sys
import tempfile
import zlib
from pathlib import Path

import deckio as D
import fold

MAGIC = b"MPCK"
VERSION = 1
FLAG_WAQF = 1
FOLD_VERSION = 1
HEADER = struct.Struct("<4sHHIIQQ")
assert HEADER.size == 32


def qcompress(raw):
    return struct.pack(">I", len(raw)) + zlib.compress(raw, 9)


def quncompress(blob):
    (n,) = struct.unpack(">I", blob[:4])
    raw = zlib.decompress(blob[4:])
    if len(raw) != n:
        raise ValueError("blob length prefix %d != decompressed %d" % (n, len(raw)))
    return raw


def _map_strings(v, fn):
    if isinstance(v, str):
        return fn(v)
    if isinstance(v, list):
        return [_map_strings(x, fn) for x in v]
    if isinstance(v, dict):
        return {k: _map_strings(x, fn) for k, x in v.items()}
    return v


def transform_deck(deck):
    """Apply the digit+waqf transform to every text field (not to id or review)."""
    out = {}
    for k, v in deck.items():
        out[k] = v if k in ("id", "review", "category") else _map_strings(v, D.waqf_transform)
    return out


def build_pack(directory, waqf=False):
    """-> bytes of the pack."""
    entries = []
    for p in D.deck_files(directory):
        raw = p.read_bytes()
        deck = json.loads(raw.decode("utf-8"))
        if waqf:
            t = transform_deck(deck)
            if t != deck:
                raw = D.dump_deck(t)
                deck = t
        entries.append((deck["id"], deck, raw))
    entries.sort(key=lambda e: e[0])
    ids = [e[0] for e in entries]
    if len(set(ids)) != len(ids):
        raise ValueError("duplicate deck ids")

    body = bytearray()
    index_decks = []
    content = hashlib.sha256()
    offset = HEADER.size
    for did, deck, raw in entries:
        blob = qcompress(raw)
        rsha = hashlib.sha256(raw).hexdigest()
        content.update(("%s\n%s\n" % (did, rsha)).encode("utf-8"))
        rec = {"id": did, "category": deck["category"], "title": deck["title"]}
        if "subtitle" in deck:
            rec["subtitle"] = deck["subtitle"]
        rec.update({
            "titleFolded": fold.fold(deck["title"] + " " + deck.get("subtitle", "")),
            "slides": len(deck["slides"]),
            "hidden": deck.get("hidden") is True,
            "reviewed": deck["review"]["reviewed"] is True,
            "offset": offset, "size": len(blob), "rawSize": len(raw), "rawSha256": rsha,
        })
        index_decks.append(rec)
        body += blob
        offset += len(blob)
    flags = FLAG_WAQF if waqf else 0
    index = {"format": VERSION, "flags": flags, "foldVersion": FOLD_VERSION,
             "transform": "digit-waqf" if waqf else "none",
             "contentSha256": content.hexdigest(), "decks": index_decks}
    iblob = qcompress(json.dumps(index, ensure_ascii=False, separators=(",", ":")).encode("utf-8"))
    header = HEADER.pack(MAGIC, VERSION, flags, len(entries), 0, offset, len(iblob))
    return header + bytes(body) + iblob


def read_index(fh):
    """Read header + index from an open binary file (no deck is loaded)."""
    fh.seek(0)
    magic, ver, flags, count, _res, ioff, isize = HEADER.unpack(fh.read(HEADER.size))
    if magic != MAGIC or ver != VERSION:
        raise ValueError("not a Mithnah pack (magic %r, version %d)" % (magic, ver))
    fh.seek(ioff)
    blob = fh.read(isize)
    if len(blob) != isize:
        raise ValueError("truncated index")
    index = json.loads(quncompress(blob).decode("utf-8"))
    if len(index["decks"]) != count or index["flags"] != flags:
        raise ValueError("header/index mismatch")
    return index


def read_deck_bytes(fh, rec):
    """Lazy load of one deck: seek, read, inflate, verify SHA-256."""
    fh.seek(rec["offset"])
    raw = quncompress(fh.read(rec["size"]))
    if hashlib.sha256(raw).hexdigest() != rec["rawSha256"] or len(raw) != rec["rawSize"]:
        raise ValueError("deck %s failed its checksum" % rec["id"])
    return raw


def unpack(pack_path, outdir):
    outdir = Path(outdir)
    outdir.mkdir(parents=True, exist_ok=True)
    with open(pack_path, "rb") as fh:
        index = read_index(fh)
        for rec in index["decks"]:
            (outdir / (rec["id"] + ".json")).write_bytes(read_deck_bytes(fh, rec))
    return index


def write_atomic(path, data):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp = tempfile.mkstemp(dir=str(path.parent), prefix=path.name + ".")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.chmod(tmp, 0o644)
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def check(directory, waqf=False):
    """pack twice, compare SHA-256; unpack and compare to the source (byte-exact unless waqf)."""
    a, b = build_pack(directory, waqf), build_pack(directory, waqf)
    sa, sb = hashlib.sha256(a).hexdigest(), hashlib.sha256(b).hexdigest()
    print("pack run 1 sha256 %s (%d bytes)" % (sa, len(a)))
    print("pack run 2 sha256 %s" % sb)
    ok = sa == sb
    with tempfile.TemporaryDirectory() as td:
        pk = Path(td) / "x.pack"
        pk.write_bytes(a)
        out = Path(td) / "out"
        index = unpack(pk, out)
        src = {p.name: p.read_bytes() for p in D.deck_files(directory)}
        got = {p.name: p.read_bytes() for p in D.deck_files(out)}
        if set(src) != set(got):
            print("FAIL: file sets differ")
            return False
        if waqf:
            diff = sum(1 for n in src if src[n] != got[n])
            print("unpack: %d decks, %d differ from source (expected: waqf transform)" % (len(got), diff))
        else:
            diff = [n for n in src if src[n] != got[n]]
            print("unpack: %d decks, %d differ from source bytes" % (len(got), len(diff)))
            ok = ok and not diff
    print("determinism: %s" % ("PASS" if sa == sb else "FAIL"))
    print("round trip: %s" % ("PASS" if ok else "FAIL"))
    return ok


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack")
    p.add_argument("directory")
    p.add_argument("-o", "--output", required=True)
    p.add_argument("--waqf-transform", action="store_true",
                   help="move waqf marks U+06D6..U+06DC that follow a digit to before it (default OFF)")
    p.add_argument("--no-validate", action="store_true")
    u = sub.add_parser("unpack")
    u.add_argument("pack")
    u.add_argument("-o", "--output", required=True)
    l = sub.add_parser("list")
    l.add_argument("pack")
    c = sub.add_parser("check")
    c.add_argument("directory", nargs="?", default=str(D.DECKS_DIR))
    c.add_argument("--waqf-transform", action="store_true")
    a = ap.parse_args(argv)

    if a.cmd == "pack":
        if not a.no_validate:
            import validate
            errors, decks = validate.validate_dir(a.directory)
            if errors:
                for e in errors[:20]:
                    print("ERROR", e, file=sys.stderr)
                print("refusing to pack: %d validation errors" % len(errors), file=sys.stderr)
                return 1
        data = build_pack(a.directory, a.waqf_transform)
        write_atomic(a.output, data)
        print("%s: %d bytes, sha256 %s" % (a.output, len(data), hashlib.sha256(data).hexdigest()))
        return 0
    if a.cmd == "unpack":
        index = unpack(a.pack, a.output)
        print("unpacked %d decks to %s" % (len(index["decks"]), a.output))
        return 0
    if a.cmd == "list":
        with open(a.pack, "rb") as fh:
            index = read_index(fh)
        print("transform=%s contentSha256=%s" % (index["transform"], index["contentSha256"]))
        for r in index["decks"]:
            print("%-40s %-8s %5d slides %8d bytes %s%s" % (
                r["id"], r["category"], r["slides"], r["size"], "hidden " if r["hidden"] else "",
                "reviewed" if r["reviewed"] else ""))
        return 0
    return 0 if check(a.directory, a.waqf_transform) else 1


if __name__ == "__main__":
    sys.exit(main())
