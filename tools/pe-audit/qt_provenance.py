#!/usr/bin/env python3
"""W1: prove every shipped Qt / MinGW file is byte-identical to a file in an archive that download.qt.io PUBLISHES a hash for.

Chain of evidence, all checked here:
  1. Download each archive listed in qt-5.15.2-win32_mingw81.pins.json (official download.qt.io URL; the server
     redirects to a mirror, so the bytes are NOT trusted until step 2).
  2. SHA-256 and SHA-1 of the downloaded bytes must equal BOTH the value published next to the archive on download.qt.io
     (<archive>.sha256 and <archive>.sha1, fetched fresh from download.qt.io, not from the mirror) AND the value pinned in the
     pins file in this repository (so a silent re-publish upstream is noticed).
  3. Extract the verified archives (7z) and index every file by SHA-256.
  4. Every file in the deployed tree must be either a declared own build (--own, a glob on the relative path) or have a SHA-256
     AND a base name equal to a file inside a verified archive. Anything else fails.

The file -> archive mapping is derived from the extraction, never hard-coded.
Exit 0 only if every check passes. Needs: python3.8+, 7z on PATH (7z.exe on the Windows runners, p7zip-full on Linux).
Usage: qt_provenance.py <deployed dir> [--own GLOB ...] [--work DIR] [--report FILE] [--pins FILE]
"""
import argparse
import fnmatch
import hashlib
import json
import os
import shutil
import subprocess
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def fetch(url, retries=4):
    last = None
    for i in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": "mithnah-ci-provenance/1"})
            with urllib.request.urlopen(req, timeout=120) as r:
                return r.read()
        except Exception as e:  # network flake: retry with backoff
            last = e
            time.sleep(2 * (i + 1))
    raise RuntimeError("download failed: %s (%s)" % (url, last))


def hashes(data):
    return hashlib.sha256(data).hexdigest(), hashlib.sha1(data).hexdigest()


def file_sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for blk in iter(lambda: f.read(1 << 20), b""):
            h.update(blk)
    return h.hexdigest()


def published(url, kind):
    txt = fetch(url + "." + kind).decode("ascii", "replace").strip()
    return txt.split()[0].lower()  # ".sha256" has "<hash>  <name>", ".sha1" has the bare hash


def find_7z():
    for c in ("7z", "7za", "7zr", r"C:\Program Files\7-Zip\7z.exe", r"C:\Program Files (x86)\7-Zip\7z.exe"):
        p = shutil.which(c) or (c if os.path.exists(c) else None)
        if p:
            return p
    raise RuntimeError("7z not found")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("deployed")
    ap.add_argument("--own", action="append", default=[], help="glob (relative path, / separators) of files built by us")
    ap.add_argument("--work", default="qt-archives")
    ap.add_argument("--report")
    ap.add_argument("--pins", default=os.path.join(HERE, "qt-5.15.2-win32_mingw81.pins.json"))
    ap.add_argument("--offline-pins-only", action="store_true", help="skip the fresh fetch of published hashes (debug only)")
    a = ap.parse_args()

    pins = json.load(open(a.pins, encoding="utf-8"))
    os.makedirs(a.work, exist_ok=True)
    seven = find_7z()
    errors = []
    index = {}  # sha256 -> list of (archive, relpath inside archive)
    arch_rows = []
    for ar in pins["archives"]:
        name = ar["file"]
        dest = os.path.join(a.work, name)
        if not os.path.exists(dest):
            print("downloading", ar["url"])
            with open(dest, "wb") as f:
                f.write(fetch(ar["url"]))
        data = open(dest, "rb").read()
        s256, s1 = hashes(data)
        pub256 = pub1 = None
        if not a.offline_pins_only:
            pub256, pub1 = published(ar["url"], "sha256"), published(ar["url"], "sha1")
        row = {"file": name, "url": ar["url"], "bytes": len(data), "sha256": s256, "sha1": s1,
               "published_sha256": pub256, "published_sha1": pub1, "pinned_sha256": ar["sha256"], "pinned_sha1": ar["sha1"]}
        ok = s256 == ar["sha256"] and s1 == ar["sha1"] and (a.offline_pins_only or (s256 == pub256 and s1 == pub1))
        row["ok"] = ok
        arch_rows.append(row)
        print("%s %s sha256=%s sha1=%s" % ("OK  " if ok else "FAIL", name, s256, s1))
        if not ok:
            errors.append("archive hash mismatch: %s (computed %s/%s published %s/%s pinned %s/%s)" % (
                name, s256, s1, pub256, pub1, ar["sha256"], ar["sha1"]))
            continue
        xdir = os.path.join(a.work, "x", name)
        if os.path.isdir(xdir):
            shutil.rmtree(xdir)
        r = subprocess.run([seven, "x", "-y", "-o" + xdir, dest], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if r.returncode != 0:
            errors.append("7z failed on %s: %s" % (name, r.stdout.decode("utf-8", "replace")[-300:]))
            continue
        for root, _, files in os.walk(xdir):
            for fn in files:
                p = os.path.join(root, fn)
                index.setdefault(file_sha256(p), []).append((name, os.path.relpath(p, xdir).replace(os.sep, "/")))

    rows = []
    base = os.path.abspath(a.deployed)
    for root, _, files in os.walk(base):
        for fn in sorted(files):
            p = os.path.join(root, fn)
            rel = os.path.relpath(p, base).replace(os.sep, "/")
            h = file_sha256(p)
            row = {"path": rel, "sha256": h}
            if any(fnmatch.fnmatch(rel, g) for g in a.own):
                row.update(origin="own-build", match=True)
            else:
                hits = [x for x in index.get(h, []) if os.path.basename(x[1]).lower() == fn.lower()]
                if hits:
                    row.update(origin="qt-published-archive", match=True,
                               archives=sorted({x[0] for x in hits}), archive_paths=sorted({x[1] for x in hits}))
                else:
                    row.update(origin="UNKNOWN", match=False)
                    errors.append("not byte-identical to any file in a hash-verified archive: " + rel)
            rows.append(row)
    rows.sort(key=lambda r: r["path"])
    for r in rows:
        print("%-5s %-28s %s %s" % ("OK" if r["match"] else "FAIL", r["path"], r["sha256"][:16], r.get("archives", r["origin"])))
    report = {"pins": os.path.basename(a.pins), "archives": arch_rows, "files": rows, "errors": errors, "pass": not errors}
    if a.report:
        with open(a.report, "w", encoding="utf-8") as f:
            json.dump(report, f, indent=1)
    if errors:
        print("W1 FAIL:\n  " + "\n  ".join(errors))
        return 1
    print("W1 PASS: %d archives match the hashes published on download.qt.io; %d files, %d byte-identical to archive contents, %d own builds"
          % (len(arch_rows), len(rows), sum(1 for r in rows if r["origin"] != "own-build"), sum(1 for r in rows if r["origin"] == "own-build")))
    return 0


if __name__ == "__main__":
    sys.exit(main())
