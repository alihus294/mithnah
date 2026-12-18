#!/usr/bin/env python3
"""Deterministic content pack: all decks in one file, an index, lazy per-deck load.

  pack.py pack   content/decks -o content.pack [--no-validate]
  pack.py unpack content.pack  -o outdir
  pack.py list   content.pack
  pack.py check  content/decks           (pack twice, compare SHA-256, unpack, compare bytes)

File layout (little-endian unless noted; zlib = standard RFC 1950 stream):
  0   4  magic "MPCK"
  4   2  format version = 1
  6   2  flags = 0 (reserved; a reader must reject a non-zero value)
  8   4  deck count
  12  4  reserved = 0
  16  8  index offset (absolute)
  24  8  index size   (bytes, whole blob)
  32 ... deck blobs, in ascending deck-id order, back to back
  index blob at the index offset (the file ends with it)
A blob is exactly what Qt's qCompress() writes: 4-byte BIG-endian uncompressed
length, then a zlib stream (level 9). C++ reads one with qUncompress(). The index
blob decompresses to compact UTF-8 JSON:
  {"format":1,"flags":0,"foldVersion":2,
   "contentSha256":hex,"decks":[{"id","category","title","subtitle"?,"titleFolded",
   "slides","hidden","hiddenReason"?,"reviewed","offset","size","rawSize","rawSha256"}, ...]}
Each deck blob decompresses to the deck JSON bytes, verbatim file bytes. No text transform exists.
"hidden" in the index is the EFFECTIVE flag: the file's own hidden:true (hiddenReason "missing-glyph" when the text has a
character the display font cannot draw, phase 4-6 ruling 13, else "incomplete") or the
auto-hide rule of autohide.py (hiddenReason "pending-quran-text-review": a digit directly followed by an Arabic
combining mark or directly before U+06DD). The rule is applied here, at pack time, from the deck text, so a pack
can never offer a matching deck even when it was built with --no-validate. The reader uses the index flag.
contentSha256 = SHA-256 over, per deck in id order, "<id>\\n<rawSha256>\\n": it does not
depend on the compressor. The pack bytes are deterministic for one zlib build (no
timestamps, sorted order); another zlib implementation may produce different
compressed bytes for the same content.
"""
import argparse
import collections
import hashlib
import json
import os
import struct
import sys
import tempfile
import zlib
from pathlib import Path

import autohide
import deckio as D
import fold

MAGIC = b"MPCK"
VERSION = 1
FOLD_VERSION = 2  # 1 -> 2: U+06D4 folds to "." (phase 2 ruling 4)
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


def build_pack(directory):
    """-> bytes of the pack."""
    entries = []
    for p in D.deck_files(directory):
        raw = p.read_bytes()
        deck = json.loads(raw.decode("utf-8"))
        entries.append((deck["id"], deck, raw))
    entries.sort(key=lambda e: e[0])
    for did, _deck, _raw in entries:
        problem = D.deck_id_problem(did)
        if problem:
            raise ValueError("deck %r: %s" % (did, problem))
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
        hidden, reason = autohide.visibility(deck)
        rec.update({
            "titleFolded": fold.fold(deck["title"] + " " + deck.get("subtitle", "")),
            "slides": len(deck["slides"]),
            "hidden": hidden,
        })
        if hidden:
            rec["hiddenReason"] = reason
        rec.update({
            "reviewed": deck["review"]["reviewed"] is True,
            "offset": offset, "size": len(blob), "rawSize": len(raw), "rawSha256": rsha,
        })
        index_decks.append(rec)
        body += blob
        offset += len(blob)
    flags = 0
    index = {"format": VERSION, "flags": flags, "foldVersion": FOLD_VERSION,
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
    if flags != 0:
        raise ValueError("unknown pack flags 0x%04x" % flags)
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


def check(directory):
    """pack twice, compare SHA-256; unpack and compare to the source (byte-exact)."""
    a, b = build_pack(directory), build_pack(directory)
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
        diff = [n for n in src if src[n] != got[n]]
        print("unpack: %d decks, %d differ from source bytes" % (len(got), len(diff)))
        ok = ok and not diff
        hid = collections.Counter(r.get("hiddenReason") for r in index["decks"] if r["hidden"])
        print("index: %d decks, hidden by reason: %s" % (len(index["decks"]), dict(sorted(hid.items())) or "none"))
    print("determinism: %s" % ("PASS" if sa == sb else "FAIL"))
    print("round trip: %s" % ("PASS" if ok else "FAIL"))
    return ok


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("pack")
    p.add_argument("directory")
    p.add_argument("-o", "--output", required=True)
    p.add_argument("--no-validate", action="store_true")
    u = sub.add_parser("unpack")
    u.add_argument("pack")
    u.add_argument("-o", "--output", required=True)
    l = sub.add_parser("list")
    l.add_argument("pack")
    c = sub.add_parser("check")
    c.add_argument("directory", nargs="?", default=str(D.DECKS_DIR))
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
        data = build_pack(a.directory)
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
        print("foldVersion=%s contentSha256=%s" % (index["foldVersion"], index["contentSha256"]))
        for r in index["decks"]:
            print("%-40s %-8s %5d slides %8d bytes %s%s" % (
                r["id"], r["category"], r["slides"], r["size"],
                ("hidden:%s " % r["hiddenReason"]) if r["hidden"] else "",
                "reviewed" if r["reviewed"] else ""))
        return 0
    return 0 if check(a.directory) else 1


if __name__ == "__main__":
    sys.exit(main())
