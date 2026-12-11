#!/usr/bin/env python3
"""Pack reproducibility check (Phase 2 work order F-A): a fresh Windows clone must reproduce the pack that Linux builds.

  pack_report.py report  <decks-dir> <report.json>      pack the decks with tools/content/pack.py, write sha256/size/contentSha256 + zlib version
  pack_report.py compare <a.json> <b.json>              exit 1 unless both packs have the same contentSha256 AND the same pack SHA-256

contentSha256 (hash of every deck's bytes, independent of the compressor) differing means the checkout bytes differ (line endings: see
.gitattributes). Pack SHA-256 differing while contentSha256 matches means a different zlib produced different compressed bytes; the
report names both zlib versions so the cause is visible. Python stdlib only, no third-party imports.
"""
import hashlib
import json
import os
import platform
import re
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
PACK = os.path.join(ROOT, "tools", "content", "pack.py")


def run(args):
    r = subprocess.run([sys.executable, PACK] + args, stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
    if r.returncode != 0:
        sys.stderr.write(r.stdout + r.stderr)
        sys.exit("pack.py %s failed with exit code %d" % (args[0], r.returncode))
    return r.stdout


def report(decks, out):
    with tempfile.TemporaryDirectory() as tmp:
        pack = os.path.join(tmp, "content.pack")
        run(["pack", decks, "-o", pack])
        data = open(pack, "rb").read()
        m = re.search(r"contentSha256=([0-9a-f]{64})", run(["list", pack]))
        if not m:
            sys.exit("cannot read contentSha256 from pack.py list")
        rep = {
            "pack_sha256": hashlib.sha256(data).hexdigest(),
            "pack_bytes": len(data),
            "content_sha256": m.group(1),
            "zlib_compile_version": zlib.ZLIB_VERSION,
            "zlib_runtime_version": getattr(zlib, "ZLIB_RUNTIME_VERSION", "n/a"),
            "python": platform.python_version(),
            "platform": platform.platform(),
        }
    with open(out, "w") as f:
        json.dump(rep, f, indent=2, sort_keys=True)
    print(json.dumps(rep, indent=2, sort_keys=True))


def compare(a_path, b_path):
    a = json.load(open(a_path))
    b = json.load(open(b_path))
    print("A (%s): pack %s  content %s  zlib %s" % (a["platform"], a["pack_sha256"], a["content_sha256"], a["zlib_runtime_version"]))
    print("B (%s): pack %s  content %s  zlib %s" % (b["platform"], b["pack_sha256"], b["content_sha256"], b["zlib_runtime_version"]))
    if a["content_sha256"] != b["content_sha256"]:
        print("FAIL: contentSha256 differs: the deck bytes of the two checkouts differ (line endings? see .gitattributes)")
        return 1
    if a["pack_sha256"] != b["pack_sha256"]:
        print("FAIL: same deck bytes but different pack bytes: the compressors differ (zlib %s vs %s)" % (a["zlib_runtime_version"], b["zlib_runtime_version"]))
        return 1
    print("PASS: identical deck bytes and identical pack SHA-256 %s (%d bytes)" % (a["pack_sha256"], a["pack_bytes"]))
    return 0


if __name__ == "__main__":
    if len(sys.argv) == 4 and sys.argv[1] == "report":
        report(sys.argv[2], sys.argv[3])
    elif len(sys.argv) == 4 and sys.argv[1] == "compare":
        sys.exit(compare(sys.argv[2], sys.argv[3]))
    else:
        sys.exit(__doc__)
