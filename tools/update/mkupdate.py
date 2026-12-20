#!/usr/bin/env python3
"""Build Mithnah update packages (.mup) and the online feed (latest.json). Format: core/update/package.h, manifest.h, feed.h.

  mkupdate.py full  --app-dir APP --version 1.4.0 --out mithnah-1.4.0-full.mup [--key K.key]
  mkupdate.py delta --app-dir APP --base-dir OLDAPP --base-version 1.3.2 --version 1.4.0 --out d.mup [--key K.key]
  mkupdate.py latest --full F.mup --full-url https://... [--delta D.mup --delta-url https://...]... --out latest.json [--key K.key]

APP is the complete app\\ tree of the new version (what the launcher must end up with). A delta carries only files whose bytes
changed or are new; unchanged files are listed with "source":"base" and copied by the launcher from the installed app\\ after their
hash is checked; files absent from APP disappear. Without --key the output is UNSIGNED (CI, ruling 14): the device rejects it until
the owner runs sign.py. `latest` accepts signed packages only: it records the hash of each .mup file, and signing rewrites the file.
Output is deterministic (fixed zip dates, sorted entries, canonical JSON).
"""

import argparse
import hashlib
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ed25519  # noqa: E402
import mup  # noqa: E402


def build(app_dir, version, out, key, base_dir=None, base_version=None):
    mup.parse_version(version)
    new = mup.scan_tree(app_dir)
    base = None
    if base_dir is not None:
        if mup.parse_version(base_version) >= mup.parse_version(version):
            mup.fail("base version must be older than version")
        base = mup.scan_tree(base_dir)
    files = []
    payload = []
    for rel in sorted(new, key=lambda r: r.encode("utf-8")):
        digest, size, full = new[rel]
        source = "package"
        if base is not None and rel in base and base[rel][0] == digest and base[rel][1] == size:
            source = "base"
        files.append({"path": rel, "size": size, "sha512": digest, "source": source})
        if source == "package":
            payload.append((mup.PAYLOAD_PREFIX + rel, full))
    manifest = {"format": 1, "product": mup.PRODUCT, "version": version, "kind": "full" if base is None else "delta", "files": files}
    if base is not None:
        manifest["baseVersion"] = base_version
    manifest_bytes = mup.canonical_json(manifest)
    why = mup.limit_violation("manifest_bytes", len(manifest_bytes))
    if why:
        mup.fail(why)
    seed = mup.read_seed(key) if key else None  # a bad key file stops here, before anything is written
    # Written UNSIGNED first, then through the signing gate like every other package (sign.py does the same): the signature goes in only
    # after set_signature() has looked at the whole package, and a refusal leaves no package at all.
    mup.write_zip(out, [(mup.MANIFEST_ENTRY, manifest_bytes)] + payload)
    try:
        if seed is not None:
            mup.set_signature(out, seed)
        else:
            why = mup.unsigned_violation(out)
            if why:
                raise ValueError(why)
    except ValueError as e:
        os.remove(out)
        mup.fail(str(e))
    changed = len(payload)
    print("wrote %s (%s, %d files, %d in package, %s)" % (out, manifest["kind"], len(files), changed, "signed" if key else "UNSIGNED"))


def latest(args):
    packages = []
    version = None

    def add(path, url, kind):
        nonlocal version
        _, m = mup.manifest_of(path)
        why = mup.manifest_header_violation(m)
        if why:
            raise mup.PackageError("%s: %s" % (path, why))
        if m.get("kind") != kind:
            mup.fail("%s is a %s package, expected %s" % (path, m.get("kind"), kind))
        if version is None:
            version = m["version"]
        elif version != m["version"]:
            mup.fail("all packages must be the same version (%s vs %s)" % (version, m["version"]))
        if not any(name == mup.SIGNATURE_ENTRY for name, _ in mup.read_zip(path)):
            mup.fail("%s is not signed: the feed pins the hash of the file and signing changes it; run sign.py --mup first" % path)
        if not url.startswith("https://"):
            mup.fail("package URLs must be https: %s" % url)
        why = mup.package_violation(path)
        if why:
            mup.fail("%s: %s" % (path, why))
        with open(path, "rb") as f:
            data = f.read()
        entry = {"kind": kind, "url": url, "size": len(data), "sha512": hashlib.sha512(data).hexdigest()}
        if kind == "delta":
            entry["baseVersion"] = m["baseVersion"]
        packages.append(entry)

    add(args.full, args.full_url, "full")
    deltas = args.delta or []
    urls = args.delta_url or []
    if len(deltas) != len(urls):
        mup.fail("every --delta needs a --delta-url")
    for d, u in zip(deltas, urls):
        add(d, u, "delta")
    why = mup.limit_violation("feed_packages", len(packages))
    if why:
        mup.fail(why)
    feed = mup.canonical_json({"format": 1, "product": mup.PRODUCT, "version": version, "packages": packages})
    why = mup.limit_violation("feed_bytes", len(feed))
    if why:
        mup.fail(why)
    mup.write_bytes(args.out, feed)
    if args.key:
        mup.write_bytes(args.out + ".sig", ed25519.sign(mup.read_seed(args.key), feed))
    print("wrote %s%s" % (args.out, " and .sig" if args.key else " (UNSIGNED)"))


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    f = sub.add_parser("full")
    f.add_argument("--app-dir", required=True)
    f.add_argument("--version", required=True)
    f.add_argument("--out", required=True)
    f.add_argument("--key")
    d = sub.add_parser("delta")
    d.add_argument("--app-dir", required=True)
    d.add_argument("--base-dir", required=True)
    d.add_argument("--base-version", required=True)
    d.add_argument("--version", required=True)
    d.add_argument("--out", required=True)
    d.add_argument("--key")
    lt = sub.add_parser("latest")
    lt.add_argument("--full", required=True)
    lt.add_argument("--full-url", required=True)
    lt.add_argument("--delta", action="append")
    lt.add_argument("--delta-url", action="append")
    lt.add_argument("--out", required=True)
    lt.add_argument("--key")
    args = ap.parse_args(argv)
    try:
        if args.cmd == "full":
            build(args.app_dir, args.version, args.out, args.key)
        elif args.cmd == "delta":
            build(args.app_dir, args.version, args.out, args.key, args.base_dir, args.base_version)
        else:
            latest(args)
    except mup.PackageError as e:  # a package that is cut or has a malformed manifest: said, not a traceback, and nothing written (`latest` writes last)
        print("INVALID: %s" % e)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
