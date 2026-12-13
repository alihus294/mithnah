"""The signed feed document (latest.json + latest.json.sig) for the acceptance build's loopback feed (ruling 135).

tools/update/mkupdate.py `latest` insists on https:// package URLs (right for a release feed). The acceptance build's loopback feed serves the
--test-update-feed folder at http://127.0.0.1/<file> and core/update refuses file:/// URLs, so the acceptance step writes the document itself with the SAME
pieces mkupdate uses (mup.canonical_json, ed25519.sign, the same fields); tools/update stays strict. test_acceptance_lib.py proves this writer and
mkupdate produce byte-identical documents for the same inputs.
"""
import hashlib
import os
import sys

REPO = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "update"))
import ed25519  # noqa: E402
import mup  # noqa: E402

LOOPBACK = "http://127.0.0.1/"


def loopback_url(path):
    return LOOPBACK + os.path.basename(path)


def write_latest(out, full, delta, key, url=loopback_url):
    """Writes `out` and `out`.sig; full/delta are signed .mup files (mkupdate with --key). Returns the document bytes."""
    packages, version = [], None
    for path, kind in ((full, "full"), (delta, "delta")):
        if not path:
            continue
        _, m = mup.manifest_of(path)
        assert m.get("kind") == kind, "%s is a %s package, expected %s" % (path, m.get("kind"), kind)
        version = version or m["version"]
        assert version == m["version"], "all packages must be the same version"
        assert any(name == mup.SIGNATURE_ENTRY for name, _ in mup.read_zip(path)), "%s is not signed" % path
        with open(path, "rb") as f:
            data = f.read()
        entry = {"kind": kind, "url": url(path), "size": len(data), "sha512": hashlib.sha512(data).hexdigest()}
        if kind == "delta":
            entry["baseVersion"] = m["baseVersion"]
        packages.append(entry)
    feed = mup.canonical_json({"format": 1, "product": mup.PRODUCT, "version": version, "packages": packages})
    mup.write_bytes(out, feed)
    mup.write_bytes(out + ".sig", ed25519.sign(mup.read_seed(key), feed))
    return feed
