#!/usr/bin/env python3
"""Release-side checks and helpers for .mup update packages (work order 6C; standard library + tools/update only).

  mup_tool.py version PKG.mup                       print the manifest version
  mup_tool.py unpack  FULL.mup OUTDIR               extract a FULL package into OUTDIR (every file hash-checked); refuses a delta, and a package that names
                                                    a path a device would refuse: then nothing is written (ruling 827)
  mup_tool.py check   PKG.mup APPDIR [--base-dir B] rebuild the tree the package describes (payload + unchanged files taken from B for a
                                                    delta) and require it to be EXACTLY APPDIR: same files, same sizes, same SHA-512.
                                                    First the package rules (docs/rebuild/UPDATE-PACKAGE-RULES.md), the builder's two included
  mup_tool.py rules   PKG.mup [--released V.json [--strict]]
                                                    only the package rules, for a package that is published already; with the shared vectors file
                                                    it also lists the paths that are not in its "released" group, and with --strict exits 1 when
                                                    there is one
Used by .github/workflows/release.yml: the previous release's full package is unpacked to be the base of the delta, and both new packages
are checked against the staged tree they were built from. `rules` runs in ci.yml over the published packages (ruling 447, Q4). Exit 0 = ok, 1 = a check failed, 2 = bad usage/input.
"""

import argparse
import hashlib
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "update"))
import mup  # noqa: E402


def _sha(data):
    return hashlib.sha512(data).hexdigest()


def _load(path):
    """(manifest, {entry name: bytes}) of a package, or mup.PackageError (main() prints it as INVALID, exit 1): a cut zip, a manifest that is not JSON, a
    manifest that has no list of files. What a device would refuse in a well-formed manifest is rule_violation()'s."""
    pairs = mup.read_zip(path)
    entries = dict(pairs)
    if len(entries) != len(pairs):
        raise mup.PackageError("%s has a duplicate entry" % path)
    if mup.MANIFEST_ENTRY not in entries:
        raise mup.PackageError("%s has no manifest" % path)
    manifest = mup.parse_manifest(entries[mup.MANIFEST_ENTRY])
    if not isinstance(manifest, dict) or not isinstance(manifest.get("files"), list) or not all(isinstance(f, dict) and isinstance(f.get("path"), str) for f in manifest["files"]):
        raise mup.PackageError("%s: the manifest has no list of files with paths" % path)
    return manifest, entries


def _tree_of(root):
    out = {}
    for d, _, fs in os.walk(root):
        for f in fs:
            full = os.path.join(d, f)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            with open(full, "rb") as fh:
                data = fh.read()
            out[rel] = (_sha(data), len(data))
    return out


def rule_violation(pkg):
    """Why the package breaks the package rules, or None: the same gate as mkupdate.py and sign.py --verify (tools/update/mup.py)."""
    return mup.package_violation(pkg) or mup.manifest_violation(_load(pkg)[0])


def path_violation(pkg):
    """Why a device would refuse a path the package names, in the manifest or as a zip entry, or None. Not the builder's own two rules: a package
    that is published must stay unpackable."""
    manifest, entries = _load(pkg)
    listed = [f["path"] for f in manifest["files"]]
    for p in listed + [n[len(mup.PAYLOAD_PREFIX):] if n.startswith(mup.PAYLOAD_PREFIX) else n for n in entries]:
        why = mup.check_path(p)
        if why:
            return "unsafe path %a: %s" % (p, why)
    return mup.tree_conflict(listed)


def rebuild(pkg, base_dir=None):
    """-> {path: bytes} of the tree the package describes; raises ValueError naming the first problem."""
    manifest, entries = _load(pkg)
    out = {}
    base = _tree_of(base_dir) if base_dir else {}
    for f in manifest["files"]:
        p = f["path"]
        if type(f.get("size")) is not int or not isinstance(f.get("sha512"), str):
            raise ValueError("a file of the manifest has no whole size or no sha512: %a" % p)
        if f.get("source") == "package":
            data = entries.get(mup.PAYLOAD_PREFIX + p)
            if data is None:
                raise ValueError("payload missing: %s" % p)
        elif f["source"] == "base":
            if not base_dir:
                raise ValueError("file %s is taken from the base, and there is none" % p)
            if p not in base or base[p] != (f["sha512"], f["size"]):
                raise ValueError("file %s is taken from the base but the base does not hold it unchanged" % p)
            with open(os.path.join(base_dir, *p.split("/")), "rb") as fh:
                data = fh.read()
        else:
            raise ValueError("unknown source %r for %s" % (f.get("source"), p))
        if len(data) != f["size"] or _sha(data) != f["sha512"]:
            raise ValueError("hash mismatch: %s" % p)
        out[p] = data
    return manifest, out


def main(argv=None):
    try:
        return _main(argv)
    except mup.PackageError as e:  # a package that is cut or malformed is said so, never a traceback; nothing was written yet when this is raised
        print("INVALID: %s" % e)
        return 1


def _main(argv):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    v = sub.add_parser("version"); v.add_argument("pkg")
    u = sub.add_parser("unpack"); u.add_argument("pkg"); u.add_argument("outdir")
    c = sub.add_parser("check"); c.add_argument("pkg"); c.add_argument("appdir"); c.add_argument("--base-dir")
    r = sub.add_parser("rules"); r.add_argument("pkg"); r.add_argument("--released"); r.add_argument("--strict", action="store_true")
    a = ap.parse_args(argv)
    if a.cmd == "rules" and a.strict and not a.released:
        mup.fail("--strict needs --released")
    if a.cmd == "version":
        version = _load(a.pkg)[0].get("version")
        if not mup._is_version(version):
            print("INVALID: bad version")
            return 1
        print(version)
        return 0
    if a.cmd == "unpack":
        manifest, _ = _load(a.pkg)
        if manifest.get("kind") != "full":
            mup.fail("%s is not a full package (kind=%s)" % (a.pkg, manifest.get("kind")))
        why = path_violation(a.pkg)
        if why:
            print("INVALID: %s; nothing was unpacked" % why)
            return 1
        try:
            _, tree = rebuild(a.pkg)
        except ValueError as e:
            print("INVALID: %s" % e)
            return 1
        for p, data in tree.items():
            dest = os.path.join(a.outdir, *p.split("/"))
            os.makedirs(os.path.dirname(dest), exist_ok=True)
            with open(dest, "wb") as fh:
                fh.write(data)
        print("unpacked %d files of version %s into %s" % (len(tree), manifest["version"], a.outdir))
        return 0
    why = rule_violation(a.pkg)
    if why:
        print("INVALID: %s" % why)
        return 1
    if a.cmd == "rules":
        manifest, _ = _load(a.pkg)
        paths = [f["path"] for f in manifest["files"]]
        print("OK: %s (version %s) keeps the package rules: %d files, %d bytes" % (a.pkg, manifest["version"], len(paths), sum(f["size"] for f in manifest["files"])))
        if a.released:
            import json
            with open(a.released, encoding="utf-8") as fh:
                known = set(json.load(fh)["released"]["paths"])
            new = sorted(set(paths) - known)
            print("%d paths are not in the released group of %s%s" % (len(new), os.path.basename(a.released), ":" if new else ""))
            for p in new:
                print("  %a" % p)
            if new and a.strict:
                print("INVALID: %d paths of %s are not in the released group of %s" % (len(new), a.pkg, os.path.basename(a.released)))
                return 1
        return 0
    manifest, _ = _load(a.pkg)
    if (manifest.get("kind") == "delta") != bool(a.base_dir):
        mup.fail("a delta package needs --base-dir, a full package must not get one")
    try:
        _, tree = rebuild(a.pkg, a.base_dir)
    except ValueError as e:
        print("INVALID: %s" % e)
        return 1
    want = _tree_of(a.appdir)
    got = {p: (_sha(d), len(d)) for p, d in tree.items()}
    if got != want:
        extra = sorted(set(got) - set(want)); missing = sorted(set(want) - set(got))
        differ = sorted(p for p in set(got) & set(want) if got[p] != want[p])
        print("INVALID: package tree differs from %s (only in package: %s; only in tree: %s; differ: %s)" % (a.appdir, extra, missing, differ))
        return 1
    print("OK: %s (%s, version %s) rebuilds exactly the %d files of %s" % (a.pkg, manifest["kind"], manifest["version"], len(want), a.appdir))
    return 0


if __name__ == "__main__":
    sys.exit(main())
