"""Self-test of tools/update (keygen.py, sign.py, mkupdate.py, ed25519.py). Standard library only; run by ctest:

  python3 -I tests/unit/update/test_update_tools.py <repo-root>

Checks: RFC 8032 section 7.1 vectors 1-3; cross-check with `cryptography` when importable; keygen -> sign -> verify round trip;
mkupdate full + delta round trip with sign.py --verify; tamper detection; deterministic output; latest.json + .sig; keygen refuses a
production key inside a git work tree; the package rules (docs/rebuild/UPDATE-PACKAGE-RULES.md): the shared vectors, the limits, the signing
gate. Exit 0 = all passed.
"""

import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(__file__), "..", "..", ".."))
TOOLS = os.path.join(ROOT, "tools", "update")
sys.path.insert(0, TOOLS)
import ed25519  # noqa: E402
import mup  # noqa: E402
import sign  # noqa: E402,F401  (test_signing_that_cannot_finish)

FAILS = []


def check(cond, what):
    print(("PASS " if cond else "FAIL ") + what)
    if not cond:
        FAILS.append(what)


def run(*args, expect=0):
    p = subprocess.run([sys.executable, "-I"] + list(args), stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = p.stdout.decode("utf-8", "replace")
    if p.returncode != expect:
        print(out)
    return p.returncode, out


# RFC 8032 section 7.1, TEST 1..3 (secret key, public key, message, signature).
VECTORS = [
    ("9d61b19deffd5a60ba844af492ec2cc44449c5697b326919703bac031cae7f60",
     "d75a980182b10ab7d54bfed3c964073a0ee172f3daa62325af021a68f707511a", "",
     "e5564300c360ac729086e2cc806e828a84877f1eb8e5d974d873e065224901555fb8821590a33bacc61e39701cf9b46bd25bf5f0595bbe24655141438e7a100b"),
    ("4ccd089b28ff96da9db6c346ec114e0f5b8a319f35aba624da8cf6ed4fb8a6fb",
     "3d4017c3e843895a92b70aa74d1b7ebc9c982ccf2ec4968cc0cd55f12af4660c", "72",
     "92a009a9f0d4cab8720e820b5f642540a2b27b5416503f8fb3762223ebdb69da085ac1e43e15996e458f3613d0f11d8c387b2eaeb4302aeeb00d291612bb0c00"),
    ("c5aa8df43f9f837bedb7442f31dcb7b166d38535076f094b85ce3a2e0b4458f7",
     "fc51cd8e6218a1a38da47ed00230f0580816ed13ba3303ac5deb911548908025", "af82",
     "6291d657deec24024827e69c3abe01a30ce548a284743a445e3680d7db5ac3ac18ff9b538d16f290ae67f760984dc6594a7c15e9716ed28dc027beceea1ec40a"),
]


def test_vectors():
    for i, (sk, pk, msg, sig) in enumerate(VECTORS, 1):
        seed, m = bytes.fromhex(sk), bytes.fromhex(msg)
        check(ed25519.public_key(seed).hex() == pk, "RFC 8032 TEST %d public key" % i)
        check(ed25519.sign(seed, m).hex() == sig, "RFC 8032 TEST %d signature" % i)
        check(ed25519.verify(bytes.fromhex(pk), m, bytes.fromhex(sig)), "RFC 8032 TEST %d verifies" % i)
        bad = bytearray(bytes.fromhex(sig))
        bad[0] ^= 1
        check(not ed25519.verify(bytes.fromhex(pk), m, bytes(bad)), "RFC 8032 TEST %d flipped bit rejected" % i)


def test_cross_check():
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
        from cryptography.hazmat.primitives import serialization
    except ImportError:
        print("SKIP cross-check: `cryptography` not installed")
        return
    ok = True
    for i in range(16):
        seed, m = os.urandom(32), os.urandom(i * 13)
        k = Ed25519PrivateKey.from_private_bytes(seed)
        pub = k.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
        ok = ok and ed25519.public_key(seed) == pub and ed25519.sign(seed, m) == k.sign(m)
    check(ok, "pure-Python Ed25519 equals `cryptography` on 16 random keys/messages")


# ---- the package rules: docs/rebuild/UPDATE-PACKAGE-RULES.md (rulings 446, 447). The launcher runs the same vectors in
# tests/unit/launcher/test_launcher_rules.cpp, the device in tests/unit/update/test_update_rules.cpp. ----

def load_rules():
    with open(os.path.join(ROOT, "tests", "data", "update_package_rules.json"), encoding="ascii") as f:
        return json.load(f)


def row_path(row):
    return row["path"] if "path" in row else bytes.fromhex(row["utf8_hex"]).decode("utf-8", "surrogateescape")  # as os.walk hands them on


def verdict(why):
    return "refuse" if why else "accept"


def is_ascii(path):
    return all(ord(c) < 0x80 for c in path)


def test_vectors_file(v):
    """The file says what the rule document allows it to say: no deviation that is not B1, B2 or D2, and each rule shown from both sides."""
    bad = []
    for row in v["paths"]:
        p, dev, rule = row_path(row), row["device"], row["rule"]
        builder = row.get("builder", dev)
        own = not is_ascii(p) or mup.path_units(p.encode("utf-8", "surrogateescape").decode("utf-8", "replace")) > 110
        if ("path" in row) == ("utf8_hex" in row) or dev not in ("accept", "refuse") or "launcher" in row:
            bad.append(row)
        elif builder != ("refuse" if own else dev):  # B1 and B2 are the only reasons to differ, and they always count
            bad.append(row)
        elif set(row) - {"path", "utf8_hex", "device", "builder", "rule", "why"}:
            bad.append(row)
    check(not bad, "vectors: a path row differs from the device only by B1 or B2 %a" % bad[:3])
    keys = [row_path(r) for r in v["paths"]]
    check(len(set(keys)) == len(keys), "vectors: no path twice")
    for rule in ["P%d" % i for i in range(1, 12)]:
        both = {r["device"] for r in v["paths"] if r["rule"] == rule}
        check(both == {"accept", "refuse"}, "vectors: %s has accepted and refused rows" % rule)
    bad = []
    for row in v["trees"]:
        ascii_only = all(is_ascii(p) for p in row["paths"])
        if row.get("launcher", row["device"]) != row["device"] and (ascii_only or row["device"] != "refuse" or row["rule"] not in ("S1", "S2", "S3") or "D2" not in row["why"]):
            bad.append(row)
        if row.get("builder", row["device"]) != (row["device"] if ascii_only else "refuse"):
            bad.append(row)
    check(not bad, "vectors: a tree row differs only by D2 (launcher) or B2 (builder), and never on ASCII paths %a" % bad[:3])
    for rule in ("S1", "S2", "S3"):
        check({r["device"] for r in v["trees"] if r["rule"] == rule} == {"accept", "refuse"}, "vectors: %s has accepted and refused rows" % rule)


def test_shared_vectors(v):
    wrong = [r for r in v["paths"] if verdict(mup.check_path(row_path(r))) != r["device"]]
    check(not wrong, "check_path equals the device on all %d path vectors %a" % (len(v["paths"]), wrong[:5]))
    wrong = [r for r in v["paths"] if verdict(mup.build_path_violation(row_path(r))) != r.get("builder", r["device"])]
    check(not wrong, "build_path_violation equals the builder column on all %d path vectors %a" % (len(v["paths"]), wrong[:5]))
    wrong = [r for r in v["trees"] if verdict(mup.tree_violation([(p, 1) for p in r["paths"]])) != r.get("builder", r["device"])]
    check(not wrong, "tree_violation equals the builder column on all %d tree vectors %a" % (len(v["trees"]), wrong[:5]))
    released = v["released"]["paths"]
    check(len(released) >= 411 and mup.tree_violation([(p, 1) for p in released]) is None, "the %d released paths are one good tree for the builder" % len(released))
    check(tuple(int(z, 16) for z in v["bmp_decimal_zeros"]) == mup._BMP_DECIMAL_ZEROS, "the table of decimal digits is the one of the vectors")
    digits = {int(z, 16) + i for z in v["bmp_decimal_zeros"] for i in range(10)}
    wrong = [c for c in range(0x80, 0x10000) if not 0xD800 <= c < 0xE000 and (mup.check_path("a~" + chr(c)) is not None) != (c in digits)]
    check(not wrong, "check_path('a~<c>') is right for every code point of the BMP %a" % wrong[:5])


def test_limits(v, tmp):
    import mkupdate
    check({k: hi for k, (_, hi) in mup.LIMITS.items()} == v["limits"], "the builder's limits are the ones of the vectors")
    for name, most in v["limits"].items():
        check(mup.limit_violation(name, most) is None and mup.limit_violation(name, most + 1) is not None, "limit %s: %d accepted, one more refused" % (name, most))
        least = 0 if name in ("file_bytes", "tree_bytes") else 1
        check(mup.limit_violation(name, least) is None and mup.limit_violation(name, least - 1) is not None, "limit %s: %d accepted, one less refused" % (name, least))
    size = v["limits"]["file_bytes"]
    count = v["limits"]["tree_bytes"] // size
    full = [("f%d" % i, size) for i in range(count)]
    check(mup.tree_violation(full) is None and "tree_bytes" in (mup.tree_violation(full + [("last", 1)]) or ""), "tree_violation sums the sizes")

    def mk(*args):
        return run(os.path.join(TOOLS, "mkupdate.py"), *args, expect=2)

    out = os.path.join(tmp, "limit.mup")
    many = os.path.join(tmp, "many")
    os.makedirs(many)
    for i in range(v["limits"]["files"] + 1):
        open(os.path.join(many, "f%d" % i), "wb").close()
    rc, text = mk("full", "--app-dir", many, "--version", "1.0.0", "--out", out)
    check(rc == 2 and "limit files" in text and not os.path.exists(out), "mkupdate refuses 5001 files")
    big = os.path.join(tmp, "big")
    os.makedirs(big)
    with open(os.path.join(big, "big.bin"), "wb") as f:
        f.truncate(size + 1)  # sparse
    rc, text = mk("full", "--app-dir", big, "--version", "1.0.0", "--out", out)
    check(rc == 2 and "limit file_bytes" in text and not os.path.exists(out), "mkupdate refuses a file of 256 MiB + 1")

    # L4, L5 and L6 where they are used, with a smaller limit instead of huge files.
    key = os.path.join(TOOLS, "test-keys", "test-key-a.key")
    small = os.path.join(tmp, "small")
    write(os.path.join(small, "a.txt"), b"a")
    good = os.path.join(tmp, "small.mup")
    mkupdate.main(["full", "--app-dir", small, "--version", "1.0.0", "--out", good, "--key", key])
    pub = mup.read_public(os.path.join(TOOLS, "test-keys", "test-key-a.pub"))
    check(mup.verify_package(good, pub) is None, "the small package verifies")
    feed = os.path.join(tmp, "limit-feed.json")
    latest = ["latest", "--full", good, "--full-url", "https://example.invalid/f", "--out", feed]

    def refused(argv):
        try:
            mkupdate.main(argv)
        except SystemExit as e:
            return e.code == 2
        return False

    for name, most in (("manifest_bytes", 10), ("package_bytes", 10), ("zip_entries", 2)):
        real = mup.LIMITS[name]
        mup.LIMITS[name] = (1, most)
        try:
            check("limit " + name in (mup.verify_package(good, pub) or ""), "verify_package applies the limit %s" % name)
            check(refused(["full", "--app-dir", small, "--version", "1.0.0", "--out", out, "--key", key]) and not os.path.exists(out), "mkupdate full applies the limit %s and leaves no file" % name)
            check(refused(latest) and not os.path.exists(feed), "mkupdate latest applies the limit %s" % name)
        finally:
            mup.LIMITS[name] = real
    real = mup.LIMITS["feed_bytes"]
    mup.LIMITS["feed_bytes"] = (1, 10)
    try:
        check(refused(latest) and not os.path.exists(feed), "mkupdate latest applies the limit feed_bytes")
    finally:
        mup.LIMITS["feed_bytes"] = real
    delta = os.path.join(tmp, "limit-delta.mup")
    older = os.path.join(tmp, "older")
    write(os.path.join(older, "a.txt"), b"older")
    mkupdate.main(["delta", "--app-dir", small, "--base-dir", older, "--base-version", "0.9.0", "--version", "1.0.0", "--out", delta, "--key", key])
    more = ["--delta", delta, "--delta-url", "https://example.invalid/d"]
    check(refused(latest + more * 16) and not os.path.exists(feed), "mkupdate latest refuses 17 packages")
    mkupdate.main(latest + more * 15)
    with open(feed, encoding="utf-8") as f:
        check(len(json.load(f)["packages"]) == 16, "mkupdate latest takes 16 packages")


def test_signing_gate(tmp):
    """sign.py --verify is the owner's last gate: a signed package that a device would refuse, or that breaks B1 or B2, is INVALID there. And
    sign.py signs none of them (ruling 826), so this helper puts the signature in by itself, with the committed test key."""
    key, pub = (os.path.join(TOOLS, "test-keys", "test-key-a" + e) for e in (".key", ".pub"))
    digest = hashlib.sha512(b"a").hexdigest()

    def gate(files):
        manifest = mup.canonical_json({"format": 1, "product": "mithnah", "version": "1.0.0", "kind": "full", "files": files})
        pkg = os.path.join(tmp, "gate.mup")
        payload = [("files/" + f["path"], b"a") for f in files if isinstance(f.get("path"), str)]
        mup.write_zip(pkg, [(mup.MANIFEST_ENTRY, manifest), (mup.SIGNATURE_ENTRY, ed25519.sign(mup.read_seed(key), manifest))] + payload)
        rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", pkg, expect=1)
        why = out[len("INVALID: "):].strip()
        unsigned = [(mup.MANIFEST_ENTRY, manifest)] + payload
        for state, entries in (("unsigned", unsigned), ("signed", unsigned[:1] + [(mup.SIGNATURE_ENTRY, b"s" * 64)] + payload)):
            refuses_to_sign(entries, why, "a package (%s) that --verify refuses: %s" % (state, ascii(why)))
        return rc, out

    def refuses_to_sign(entries, why, what):
        pkg = os.path.join(tmp, "unsignable", "x.mup")
        os.makedirs(os.path.dirname(pkg), exist_ok=True)
        mup.write_zip(pkg, entries)
        with open(pkg, "rb") as f:
            before = f.read()
        rc, out = run(os.path.join(TOOLS, "sign.py"), "--key", key, "--mup", pkg, expect=1)
        with open(pkg, "rb") as f:
            same = f.read() == before
        check(rc == 1 and why and "INVALID: " + why in out and same and os.listdir(os.path.dirname(pkg)) == ["x.mup"], "sign.py leaves as it is " + what)

    def entry(path, size=1):
        return {"path": path, "size": size, "sha512": digest, "source": "package"}

    for path, why in (("x~\u0663.dll", "8.3 alias"), ("CLOCK$", "DOS device"), ("a/COM0.txt", "DOS device"), ("\u062f\u0639\u0627\u0621.json", "not ASCII"),
                      ("a" * 111, "path too long"), ("../x", "dot segment")):
        rc, out = gate([entry(path)])
        check(rc == 1 and "INVALID" in out and why in out, "sign.py --verify refuses a signed package with the path %s (%s)" % (ascii(path), why))
    for size in (-1, 1.5, "1", True, None):
        rc, out = gate([entry("a", size)])
        check(rc == 1 and "INVALID" in out, "sign.py --verify refuses the size %r" % (size,))
    for files in ([], [{"size": 1}], [entry("a", 256 * 1024 * 1024 + 1)]):
        rc, out = gate(files)
        check(rc == 1 and "INVALID" in out, "sign.py --verify refuses a manifest with %d files %r" % (len(files), [sorted(f) for f in files]))

    good = mup.canonical_json({"format": 1, "product": "mithnah", "version": "1.0.0", "kind": "full", "files": [entry("a")]})
    refuses_to_sign([(mup.MANIFEST_ENTRY, good), ("files/a", b"b")], "hash mismatch: a", "a package with a wrong payload")
    refuses_to_sign([(mup.MANIFEST_ENTRY, good)], "payload missing: a", "a package without its payload")
    refuses_to_sign([(mup.MANIFEST_ENTRY, good), ("files/a", b"a"), ("files/b", b"b")], "unexpected entry: files/b", "a package with an unlisted file")
    refuses_to_sign([("files/a", b"a")], "no manifest", "a package without a manifest")


def good_manifest(kind="full"):
    """A manifest that manifest.cpp (core/update/manifest.cpp, parseManifest) accepts: the base of every vector below."""
    f = {"path": "a", "size": 1, "sha512": hashlib.sha512(b"a").hexdigest(), "source": "package"}
    m = {"format": 1, "product": "mithnah", "version": "1.0.1", "kind": kind, "files": [f]}
    if kind == "delta":
        m["baseVersion"] = "1.0.0"
    return m


def test_manifest_header(tmp):
    """The signing gate reads the header of the manifest as the device does (core/update/manifest.cpp, parseManifest): format 9, product "x", an unknown
    key and a version of two parts were signed, and --verify said OK, while every wall refused the package. One vector per refusal; the comment names the
    lines of manifest.cpp that it mirrors (they are asserted below to hold the message text, so a move of the C++ shows here)."""
    cpp = open(os.path.join(ROOT, "core", "update", "manifest.cpp"), encoding="utf-8").read().split("\n")

    def mutated(kind, change):
        m = good_manifest(kind)
        change(m)
        return m

    def drop(key):
        return lambda m: m.pop(key)

    def put(key, value):
        return lambda m: m.__setitem__(key, value)

    def file_put(key, value):
        return lambda m: m["files"][0].__setitem__(key, value)

    def file_drop(key):
        return lambda m: m["files"][0].pop(key)

    big = 256 * 1024 * 1024
    hexd = hashlib.sha512(b"a").hexdigest()
    # (name, kind, change, the refusal, manifest.cpp line that says it)
    refused = [
        ("format 9", "full", put("format", 9), "unsupported manifest format", 68),
        ("format 0", "full", put("format", 0), "unsupported manifest format", 68),
        ("format \"1\"", "full", put("format", "1"), "unsupported manifest format", 68),
        ("format true", "full", put("format", True), "unsupported manifest format", 68),
        ("no format", "full", drop("format"), "unsupported manifest format", 68),
        ("product x", "full", put("product", "x"), "manifest product is not mithnah", 71),
        ("product Mithnah", "full", put("product", "Mithnah"), "manifest product is not mithnah", 71),
        ("product 1", "full", put("product", 1), "manifest product is not mithnah", 71),
        ("no product", "full", drop("product"), "manifest product is not mithnah", 71),
        ("unknown key", "full", put("extra", 1), "unknown manifest key", 66),
        ("version 01.0", "full", put("version", "01.0"), "bad version", 75),
        ("version 1.0", "full", put("version", "1.0"), "bad version", 75),
        ("version 1.0.0.0", "full", put("version", "1.0.0.0"), "bad version", 75),
        ("version 1.0.x", "full", put("version", "1.0.x"), "bad version", 75),
        ("version 1.0.0 with a line end", "full", put("version", "1.0.0\n"), "bad version", 75),
        ("version of ten digits", "full", put("version", "1000000000.0.0"), "bad version", 75),
        ("version -1.0.0", "full", put("version", "-1.0.0"), "bad version", 75),
        ("version as a number", "full", put("version", 1), "bad version", 75),
        ("no version", "full", drop("version"), "bad version", 75),
        ("kind x", "full", put("kind", "x"), "bad kind", 89),
        ("kind FULL", "full", put("kind", "FULL"), "bad kind", 89),
        ("no kind", "full", drop("kind"), "bad kind", 89),
        ("full with baseVersion", "full", put("baseVersion", "0.9.0"), "full package has baseVersion", 81),
        ("delta without baseVersion", "delta", drop("baseVersion"), "delta package without a valid baseVersion", 85),
        ("delta baseVersion 1.0", "delta", put("baseVersion", "1.0"), "delta package without a valid baseVersion", 85),
        ("delta baseVersion a number", "delta", put("baseVersion", 1), "delta package without a valid baseVersion", 85),
        ("delta baseVersion = version", "delta", put("baseVersion", "1.0.1"), "delta baseVersion is not older than version", 86),
        ("delta baseVersion newer", "delta", put("baseVersion", "1.0.2"), "delta baseVersion is not older than version", 86),
        ("delta baseVersion 9.0.0", "delta", put("baseVersion", "9.0.0"), "delta baseVersion is not older than version", 86),
        ("files missing", "full", drop("files"), "files is not an array", 93),
        ("files an object", "full", put("files", {}), "files is not an array", 93),
        ("files a string", "full", put("files", "a"), "files is not an array", 93),
        ("no files", "full", put("files", []), "no files", 95),
        ("a file that is a string", "full", put("files", ["a"]), "file entry is not an object", 101),
        ("unknown file key", "full", file_put("mode", 1), "unknown file key", 103),
        ("path a number", "full", file_put("path", 1), "path is not a string", 104),
        ("no path", "full", file_drop("path"), "path is not a string", 104),
        ("size 1.5", "full", file_put("size", 1.5), "bad size", 113),
        ("size a string", "full", file_put("size", "1"), "bad size", 113),
        ("size true", "full", file_put("size", True), "bad size", 113),
        ("size null", "full", file_put("size", None), "bad size", 113),
        ("size -1", "full", file_put("size", -1), "bad size", 113),
        ("size over 256 MiB", "full", file_put("size", big + 1), "bad size", 113),
        ("no size", "full", file_drop("size"), "bad size", 113),
        ("sha512 in capitals", "full", file_put("sha512", hexd.upper()), "bad sha512", 118),
        ("sha512 of 127 digits", "full", file_put("sha512", hexd[1:]), "bad sha512", 118),
        ("sha512 of 129 digits", "full", file_put("sha512", hexd + "0"), "bad sha512", 118),
        ("sha512 not hex", "full", file_put("sha512", "g" + hexd[1:]), "bad sha512", 118),
        ("sha512 with a line end", "full", file_put("sha512", hexd[1:] + "\n"), "bad sha512", 118),
        ("sha512 a number", "full", file_put("sha512", 1), "bad sha512", 118),
        ("no sha512", "full", file_drop("sha512"), "bad sha512", 118),
        ("source x", "full", file_put("source", "x"), "bad source", 127),
        ("source Package", "full", file_put("source", "Package"), "bad source", 127),
        ("no source", "full", file_drop("source"), "bad source", 127),
        ("a full package that names a base file", "full", file_put("source", "base"), "full package names a base file", 124),
    ]
    accepted = [
        ("a good full manifest", "full", lambda m: None),
        ("a good delta manifest", "delta", lambda m: None),
        ("a delta file taken from the base", "delta", file_put("source", "base")),
        ("format 1.0 (a JSON number, as Qt reads it)", "full", put("format", 1.0)),
        ("version 01.0.0 (leading zeros: parseVersion takes them)", "full", put("version", "01.0.0")),
        ("version of nine digits a part", "full", put("version", "999999999.999999999.999999999")),
        ("delta baseVersion 0.0.0", "delta", put("baseVersion", "0.0.0")),
        ("size 0", "full", file_put("size", 0)),
        ("size 256 MiB", "full", file_put("size", big)),
    ]
    bad = [name for name, kind, change, why, line in refused if why not in (mup.manifest_violation(mutated(kind, change)) or "")]
    check(not bad, "manifest_violation refuses all %d header and key vectors, with the device's words %a" % (len(refused), bad[:5]))
    bad = [name for name, kind, change in accepted if mup.manifest_violation(mutated(kind, change)) is not None]
    check(not bad, "manifest_violation takes the %d valid variants that the device takes %a" % (len(accepted), bad))
    # The C++ lines named above say what the vectors say.
    wrong = [(name, line) for name, kind, change, why, line in refused if why not in cpp[line - 1]]
    check(not wrong, "every vector names the line of core/update/manifest.cpp that holds its refusal %a" % wrong[:5])
    check(mup.manifest_violation([]) == "manifest is not a JSON object" and "manifest is not a JSON object" in cpp[63], "a manifest that is not an object (manifest.cpp:64)")
    for why, line in (("unknown manifest key", 66), ("unknown file key", 103)):
        check(why in cpp[line - 1] and "onlyKeys" in cpp[line - 1], "manifest.cpp:%d is the onlyKeys() line the key sets of mup.py mirror" % line)
    check(tuple(mup._MANIFEST_KEYS) == ("format", "product", "version", "kind", "baseVersion", "files") and all('"%s"' % k in cpp[65] for k in mup._MANIFEST_KEYS),
          "the key set of a manifest is manifest.cpp:66")
    check(tuple(mup._FILE_KEYS) == ("path", "size", "sha512", "source") and all('"%s"' % k in cpp[102] for k in mup._FILE_KEYS), "the key set of a file entry is manifest.cpp:103")
    check(mup.MANIFEST_FORMAT == 1 and "kManifestFormat = 1" in open(os.path.join(ROOT, "core", "update", "manifest.h"), encoding="utf-8").read(), "the format number is manifest.h kManifestFormat")
    check(mup.PRODUCT == "mithnah" and 'kProduct = "mithnah"' in open(os.path.join(ROOT, "core", "update", "manifest.h"), encoding="utf-8").read(), "the product is manifest.h kProduct")

    # End to end, the three that were signed and published as OK: --verify, sign.py and the CI check say INVALID, and sign.py leaves the file as it was.
    key, pub = (os.path.join(TOOLS, "test-keys", "test-key-a" + e) for e in (".key", ".pub"))
    for name, kind, change, why, line in refused:
        if name not in ("format 9", "product x", "version 01.0", "unknown key", "delta baseVersion = version", "no sha512"):
            continue
        manifest = mup.canonical_json(mutated(kind, change))
        pkg = os.path.join(tmp, "header.mup")
        mup.write_zip(pkg, [(mup.MANIFEST_ENTRY, manifest), (mup.SIGNATURE_ENTRY, ed25519.sign(mup.read_seed(key), manifest)), ("files/a", b"a")])
        rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", pkg, expect=1)
        check(rc == 1 and out.startswith("INVALID: " + why), "sign.py --verify: %s is INVALID: %s" % (name, why))
        rc, out = run(os.path.join(ROOT, "tools", "ci", "mup_tool.py"), "rules", pkg, expect=1)
        check(rc == 1 and why in out, "mup_tool rules: %s is INVALID" % name)
        unsigned = os.path.join(tmp, "header-unsigned.mup")
        mup.write_zip(unsigned, [(mup.MANIFEST_ENTRY, manifest), ("files/a", b"a")])
        with open(unsigned, "rb") as f:
            before = f.read()
        rc, out = run(os.path.join(TOOLS, "sign.py"), "--key", key, "--mup", unsigned, expect=1)
        with open(unsigned, "rb") as f:
            check(rc == 1 and "INVALID: " + why in out and f.read() == before, "sign.py does not sign: %s" % name)


def test_unreadable_packages(tmp):
    """A cut zip or a manifest that is not JSON: `INVALID: <why>`, exit 1, no traceback, nothing written (sign.py, mkupdate.py latest, mup_tool.py)."""
    key, pub = (os.path.join(TOOLS, "test-keys", "test-key-a" + e) for e in (".key", ".pub"))
    mup_tool = os.path.join(ROOT, "tools", "ci", "mup_tool.py")
    app = os.path.join(tmp, "unreadable-app")
    write(os.path.join(app, "a"), b"a")
    good = os.path.join(tmp, "unreadable-good.mup")
    check(run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", app, "--version", "1.0.0", "--out", good, "--key", key)[0] == 0, "a good signed package to damage")
    with open(good, "rb") as f:
        data = f.read()
    sig = lambda m: ed25519.sign(mup.read_seed(key), m)  # noqa: E731
    def flipped(blob, name):
        """`blob` with one byte of the data of the zip entry `name` changed: the directory is whole, the entry is not."""
        with zipfile.ZipFile(__import__("io").BytesIO(blob)) as z:
            info = z.getinfo(name)
        at = info.header_offset + 30 + len(info.filename.encode()) + int.from_bytes(blob[info.header_offset + 28:info.header_offset + 30], "little")
        return blob[:at] + bytes([blob[at] ^ 0xFF]) + blob[at + 1:]

    variants = [("cut in the middle", data[:len(data) // 2]), ("cut to 20 bytes", data[:20]), ("empty", b""), ("not a zip", b"MZ" + b"x" * 400),
                ("a payload with a bad CRC", flipped(data, "files/a"))]
    for name, manifest in (("a manifest that is not JSON", b"{not json"), ("a manifest that is not UTF-8", b"\xff\xfe{}"), ("a manifest that is a list", b"[]"),
                           ("a manifest with NaN", b'{"format":NaN}'), ("a manifest with a key twice", b'{"format":1,"format":1}'), ("a manifest of null", b"null"),
                           ("a manifest nested a million deep", b"[" * 1000000)):
        pkg = os.path.join(tmp, "variant.mup")
        mup.write_zip(pkg, [(mup.MANIFEST_ENTRY, manifest), (mup.SIGNATURE_ENTRY, sig(manifest)), ("files/a", b"a")])
        with open(pkg, "rb") as f:
            variants.append((name, f.read()))
    for name, content in variants:
        pkg = os.path.join(tmp, "damaged.mup")
        with open(pkg, "wb") as f:
            f.write(content)
        out_dir, feed = os.path.join(tmp, "damaged-out"), os.path.join(tmp, "damaged-latest.json")
        for path in (out_dir, feed, feed + ".sig"):
            if os.path.isdir(path):
                shutil.rmtree(path)
            elif os.path.exists(path):
                os.remove(path)
        commands = [(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", pkg), (os.path.join(TOOLS, "sign.py"), "--key", key, "--mup", pkg),
                    (mup_tool, "check", pkg, app), (mup_tool, "rules", pkg), (mup_tool, "version", pkg), (mup_tool, "unpack", pkg, out_dir),
                    (os.path.join(TOOLS, "mkupdate.py"), "latest", "--full", pkg, "--full-url", "https://example.invalid/f", "--out", feed, "--key", key)]
        bad = []
        for cmd in commands:
            rc, out = run(*cmd, expect=1)
            if rc != 1 or not out.startswith("INVALID: ") or "Traceback" in out:
                bad.append((os.path.basename(cmd[0]), cmd[1], rc, out.strip()[-120:]))
        with open(pkg, "rb") as f:
            same = f.read() == content
        check(not bad, "%s: INVALID and exit 1 from all %d commands, no traceback %a" % (name, len(commands), bad[:2]))
        check(same and not os.path.exists(out_dir) and not os.path.exists(feed) and not os.path.exists(feed + ".sig") and not os.path.exists(pkg + ".signing"),
              "%s: nothing is written (the package as it was, no unpacked folder, no feed)" % name)
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", os.path.join(tmp, "no-such.mup"), expect=1)
    check(rc == 1 and out.startswith("INVALID: cannot read") and "Traceback" not in out, "a package that is not there is INVALID too")


def test_build_signs_through_the_gate(tmp):
    """mkupdate.py full|delta --key writes the package unsigned and signs it through set_signature(): the one gate. A refusal leaves no package."""
    import mkupdate
    key = os.path.join(TOOLS, "test-keys", "test-key-a.key")
    app = os.path.join(tmp, "gate-app")
    write(os.path.join(app, "a.txt"), b"a")
    out = os.path.join(tmp, "gate.mup")
    seen = []
    real = mup.set_signature

    def spy(path, seed):
        seen.append(os.path.exists(path) and not any(n == mup.SIGNATURE_ENTRY for n, _ in mup.read_zip(path)))
        return real(path, seed)

    mup.set_signature = spy
    try:
        mkupdate.main(["full", "--app-dir", app, "--version", "1.0.0", "--out", out, "--key", key])
    finally:
        mup.set_signature = real
    check(seen == [True], "mkupdate full --key calls set_signature() on the package it wrote unsigned")
    check([n for n, _ in mup.read_zip(out)][:2] == [mup.MANIFEST_ENTRY, mup.SIGNATURE_ENTRY], "the package is signed")
    real_v = mup.manifest_violation
    mup.manifest_violation = lambda manifest: "forced refusal of the gate"
    try:
        for argv in (["full", "--app-dir", app, "--version", "1.0.1", "--out", out + "2", "--key", key],
                     ["delta", "--app-dir", app, "--base-dir", app, "--base-version", "1.0.0", "--version", "1.0.1", "--out", out + "3", "--key", key]):
            try:
                mkupdate.main(argv)
                code = None
            except SystemExit as e:
                code = e.code
            check(code == 2 and not os.path.exists(argv[argv.index("--out") + 1]) and not os.path.exists(argv[argv.index("--out") + 1] + ".tmp"),
                  "mkupdate %s --key: the gate refuses, exit 2, no package and no signature written" % argv[0])
    finally:
        mup.manifest_violation = real_v


def test_signing_that_cannot_finish(tmp):
    """The last step of signing is a replace of the package. When it fails (a virus scanner, an open handle, a full disk) the `.signing` file is removed, the
    package is as it was and the message is plain: no traceback, nothing left next to the package."""
    import io
    import contextlib
    import sign
    key = os.path.join(TOOLS, "test-keys", "test-key-a.key")
    app = os.path.join(tmp, "cant-app")
    write(os.path.join(app, "a.txt"), b"a")
    pkg = os.path.join(tmp, "cant", "x.mup")
    os.makedirs(os.path.dirname(pkg))
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", app, "--version", "1.0.0", "--out", pkg)
    with open(pkg, "rb") as f:
        before = f.read()
    real = os.replace
    for what, fails in (("the final replace", lambda src, dst: dst == pkg), ("the replace inside write_zip", lambda src, dst: src.endswith(".signing.tmp"))):
        def broken(src, dst, _fails=fails):
            if _fails(src, dst):
                raise PermissionError(13, "Permission denied")
            return real(src, dst)

        out = io.StringIO()
        os.replace = broken
        try:
            with contextlib.redirect_stdout(out):
                code = sign.main(["--key", key, "--mup", pkg])
        finally:
            os.replace = real
        with open(pkg, "rb") as f:
            same = f.read() == before
        text = out.getvalue()
        check(code == 1 and text.startswith("INVALID: cannot write the signed package: Permission denied") and text.rstrip().endswith("was not signed"),
              "sign.py, %s refused: INVALID, plain message, exit 1 (%s)" % (what, ascii(text.strip())))
        check(same and sorted(os.listdir(os.path.dirname(pkg))) == ["x.mup"], "sign.py, %s refused: the package is as it was and nothing is left next to it %a" % (what, os.listdir(os.path.dirname(pkg))))
    try:
        mup.set_signature(pkg, mup.read_seed(key))
        signed = True
    except ValueError:
        signed = False
    check(signed and os.listdir(os.path.dirname(pkg)) == ["x.mup"], "and once the replace works the package is signed")


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


def test_round_trip(tmp):
    keys = os.path.join(tmp, "keys")
    rc, _ = run(os.path.join(TOOLS, "keygen.py"), "--out-dir", keys, "--name", "k", "--test")
    check(rc == 0, "keygen --test writes a key pair")
    with open(os.path.join(keys, "k.key"), encoding="utf-8") as f:
        check("TEST KEY" in f.read(), "test key file is marked TEST KEY")
    if os.name == "posix":
        check(oct(os.stat(os.path.join(keys, "k.key")).st_mode & 0o777) == "0o600", "key file is 0600")
    key, pub = os.path.join(keys, "k.key"), os.path.join(keys, "k.pub")
    rc, _ = run(os.path.join(TOOLS, "keygen.py"), "--out-dir", keys, "--name", "k", "--test", expect=2)
    check(rc == 2, "keygen refuses to overwrite a key")

    # Detached signature round trip.
    doc = os.path.join(tmp, "doc.txt")
    write(doc, b"hello")
    check(run(os.path.join(TOOLS, "sign.py"), "--key", key, doc)[0] == 0, "sign.py writes a detached signature")
    check(run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, doc)[0] == 0, "sign.py --verify accepts it")
    write(doc, b"hellp")
    check(run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, doc, expect=1)[0] == 1, "sign.py --verify rejects changed file")

    # Trees: v1 and v2 (one changed, one added, one removed, one unchanged in a subfolder).
    v1, v2 = os.path.join(tmp, "v1"), os.path.join(tmp, "v2")
    write(os.path.join(v1, "mithnah.exe"), b"exe v1")
    write(os.path.join(v1, "fonts", "a.ttf"), b"font" * 100)
    write(os.path.join(v1, "old.dll"), b"old")
    write(os.path.join(v2, "mithnah.exe"), b"exe v2 bigger")
    write(os.path.join(v2, "fonts", "a.ttf"), b"font" * 100)
    write(os.path.join(v2, "content", "dua.json"), "{}".encode("utf-8"))

    full = os.path.join(tmp, "full.mup")
    check(run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", v2, "--version", "1.1.0", "--out", full)[0] == 0, "mkupdate full (unsigned)")
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", full, expect=1)
    check(rc == 1 and "unsigned" in out, "unsigned package is reported unsigned")
    check(run(os.path.join(TOOLS, "sign.py"), "--key", key, "--mup", full)[0] == 0, "sign.py signs the package")
    check(run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", full)[0] == 0, "signed full package verifies")
    names = [n for n, _ in mup.read_zip(full)]
    check(names[:2] == [mup.MANIFEST_ENTRY, mup.SIGNATURE_ENTRY], "manifest and signature come first")
    _, manifest = mup.manifest_of(full)
    check(manifest["kind"] == "full" and all(f["source"] == "package" for f in manifest["files"]), "full manifest lists every file as package")
    check("content/dua.json" in [f["path"] for f in manifest["files"]], "file in a new folder listed")

    full2 = os.path.join(tmp, "full2.mup")
    run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", v2, "--version", "1.1.0", "--out", full2, "--key", key)
    with open(full, "rb") as a, open(full2, "rb") as b:
        check(a.read() == b.read(), "build+sign is deterministic (byte-identical package)")

    delta = os.path.join(tmp, "delta.mup")
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "delta", "--app-dir", v2, "--base-dir", v1, "--base-version", "1.0.0",
                "--version", "1.1.0", "--out", delta, "--key", key)
    check(rc == 0, "mkupdate delta")
    _, dm = mup.manifest_of(delta)
    src = {f["path"]: f["source"] for f in dm["files"]}
    check(src == {"content/dua.json": "package", "fonts/a.ttf": "base", "mithnah.exe": "package"}, "delta sources: changed/new in package, unchanged from base, removed absent")
    check(dm["baseVersion"] == "1.0.0", "delta records baseVersion")
    payload = sorted(n for n, _ in mup.read_zip(delta) if n.startswith("files/"))
    check(payload == ["files/content/dua.json", "files/mithnah.exe"], "delta carries only changed files")
    check(run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", delta)[0] == 0, "signed delta verifies")

    # Tamper: payload byte, manifest byte.
    entries = mup.read_zip(full)
    t1 = os.path.join(tmp, "t1.mup")
    mup.write_zip(t1, [(n, d + b"x" if n == "files/mithnah.exe" else d) for n, d in entries])
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", t1, expect=1)
    check(rc == 1 and "hash mismatch" in out, "tampered payload rejected")
    t2 = os.path.join(tmp, "t2.mup")
    mup.write_zip(t2, [(n, d.replace(b"1.1.0", b"1.1.1") if n == mup.MANIFEST_ENTRY else d) for n, d in entries])
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", t2, expect=1)
    check(rc == 1 and "bad signature" in out, "tampered manifest rejected")
    other = os.path.join(tmp, "keys2")
    run(os.path.join(TOOLS, "keygen.py"), "--out-dir", other, "--name", "o", "--test")
    rc, _ = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", os.path.join(other, "o.pub"), "--mup", full, expect=1)
    check(rc == 1, "package signed by another key rejected")

    # Unsafe source tree names are refused at build time.
    bad = os.path.join(tmp, "bad")
    write(os.path.join(bad, "CON.txt"), b"x")
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", bad, "--version", "1.0.0", "--out", os.path.join(tmp, "bad.mup"), expect=2)
    check(rc == 2, "mkupdate refuses a DOS device name in the tree")

    # One directory spelled two ways, and a file that is also a directory further up (needs a case-sensitive file system to exist at all).
    check(mup.tree_conflict(["Plugins/a.dll", "plugins/b.dll"]) is not None, "two spellings of one directory detected")
    check(mup.tree_conflict(["x/Sub/1/a", "x/sub/2/b"]) is not None, "two spellings of a nested directory detected")
    check(mup.tree_conflict(["lib", "LIB/a/b"]) is not None, "file that is also a directory further up detected")
    check(mup.tree_conflict(["Plugins/a", "Plugins/b", "x/plugins/c"]) is None, "same directory name at different places is fine")
    mixed = os.path.join(tmp, "mixed")
    write(os.path.join(mixed, "Plugins", "a.dll"), b"a")
    write(os.path.join(mixed, "plugins", "b.dll"), b"b")
    if len(os.listdir(mixed)) == 2:
        rc, out = run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", mixed, "--version", "1.0.0", "--out", os.path.join(tmp, "mixed.mup"), expect=2)
        check(rc == 2 and "two spellings" in out, "mkupdate refuses two spellings of one directory")
    else:
        print("SKIP mkupdate on two spellings of one directory: this file system is case-insensitive")
    digest = hashlib.sha512(b"a").hexdigest()
    forged = mup.canonical_json({"format": 1, "product": "mithnah", "version": "1.0.0", "kind": "full",
                                 "files": [{"path": p, "size": 1, "sha512": digest, "source": "package"} for p in ("Plugins/a", "plugins/b")]})
    mixed_mup = os.path.join(tmp, "mixed-signed.mup")
    mup.write_zip(mixed_mup, [(mup.MANIFEST_ENTRY, forged), (mup.SIGNATURE_ENTRY, ed25519.sign(mup.read_seed(key), forged)),
                              ("files/Plugins/a", b"a"), ("files/plugins/b", b"a")])
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", mixed_mup, expect=1)
    check(rc == 1 and "two spellings" in out, "sign.py --verify refuses two spellings of one directory")

    # A path the device's rules accept but a Windows PC could not hold under a user's folder (B1), or that is not ASCII (B2): refused when the
    # package is built. B1 counts UTF-16 units like Windows does, not UTF-8 bytes.
    for units, name, why in ((110, "a", None), (111, "a", "path too long"), (110, "\u0639" * 40, "not ASCII"), (110, "\U0001f54c" * 20, "not ASCII")):
        rel = "d/" + name + ".x"
        rel = rel + "y" * (units - mup.path_units(rel))
        check(mup.path_units(rel) == units and mup.check_path(rel) is None, "test path of %d units is fine for the device rules" % units)
        tree = os.path.join(tmp, "len-%d-%d" % (units, ord(name[0])))
        try:
            write(os.path.join(tree, *rel.split("/")), b"x")
        except OSError as e:
            print("SKIP path length %d: this file system cannot hold it (%s)" % (units, e.strerror))
            continue
        rc, out = run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", tree, "--version", "1.0.0", "--out",
                      os.path.join(tmp, "len.mup"), expect=2 if why else 0)
        check((rc == 2 and why in out) if why else rc == 0, "mkupdate: path of %d units %s" % (units, "refused: " + why if why else "accepted"))

    # Feed.
    feed = os.path.join(tmp, "latest.json")
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "latest", "--full", full, "--full-url", "https://example.invalid/full.mup",
                "--delta", delta, "--delta-url", "https://example.invalid/delta.mup", "--out", feed, "--key", key)
    check(rc == 0, "mkupdate latest")
    with open(feed, "rb") as f:
        fb = f.read()
    fj = json.loads(fb.decode("utf-8"))
    with open(full, "rb") as f:
        fullbytes = f.read()
    check(fj["version"] == "1.1.0" and fj["packages"][0]["sha512"] == hashlib.sha512(fullbytes).hexdigest(), "feed lists full package hash")
    check(fj["packages"][1]["kind"] == "delta" and fj["packages"][1]["baseVersion"] == "1.0.0", "feed lists delta with base")
    check(run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, feed)[0] == 0, "feed signature verifies")
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "latest", "--full", full, "--full-url", "http://example.invalid/x", "--out", feed, expect=2)
    check(rc == 2, "feed refuses a non-https URL")

    # The feed pins the hash of the .mup FILE and signing rewrites that file, so a feed over an unsigned package would go stale the
    # moment the owner signs it (every device: update.download_mismatch). Refused at build time.
    unsigned = os.path.join(tmp, "unsigned.mup")
    run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", v2, "--version", "1.1.0", "--out", unsigned)
    stale = os.path.join(tmp, "stale.json")
    rc, out = run(os.path.join(TOOLS, "mkupdate.py"), "latest", "--full", unsigned, "--full-url", "https://example.invalid/x",
                  "--out", stale, expect=2)
    check(rc == 2 and "not signed" in out and not os.path.exists(stale), "feed refuses an unsigned package")

    # Packages the device would refuse are refused by the tools too.
    t3 = os.path.join(tmp, "t3.mup")
    mup.write_zip(t3, entries + [("files/extra.dll", b"x")])
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", t3, expect=1)
    check(rc == 1 and "unexpected" in out, "package with an unlisted payload file rejected")
    rc, _ = run(os.path.join(TOOLS, "mkupdate.py"), "full", "--app-dir", v2, "--version", "1.1.0\n", "--out", os.path.join(tmp, "nl.mup"), expect=2)
    check(rc == 2, "version with a trailing newline refused")
    check(mup.check_path("CON .txt") and mup.check_path("conin$") and mup.check_path("COM\u00b9.txt"), "device name variants refused")

    # Production key refused inside a git tree.
    gitdir = os.path.join(tmp, "repo")
    os.makedirs(os.path.join(gitdir, ".git"))
    rc, out = run(os.path.join(TOOLS, "keygen.py"), "--out-dir", os.path.join(gitdir, "k"), "--name", "prod", expect=2)
    check(rc == 2 and "ruling 14" in out, "keygen refuses a production key inside a git work tree")

    # Committed test keys load and match.
    for name in ("test-key-a", "test-key-b"):
        seed = mup.read_seed(os.path.join(TOOLS, "test-keys", name + ".key"))
        check(ed25519.public_key(seed) == mup.read_public(os.path.join(TOOLS, "test-keys", name + ".pub")), "%s .key matches .pub" % name)
    with zipfile.ZipFile(full) as z:
        check(all(i.date_time == (1980, 1, 1, 0, 0, 0) for i in z.infolist()), "fixed zip timestamps")


def main():
    test_vectors()
    test_cross_check()
    tmp = tempfile.mkdtemp(prefix="mithnah-update-tools-")
    try:
        rules = load_rules()
        test_vectors_file(rules)
        test_shared_vectors(rules)
        test_limits(rules, tmp)
        test_signing_gate(tmp)
        test_manifest_header(tmp)
        test_unreadable_packages(tmp)
        test_build_signs_through_the_gate(tmp)
        test_signing_that_cannot_finish(tmp)
        test_round_trip(tmp)
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    if FAILS:
        print("%d FAILED" % len(FAILS))
        return 1
    print("all passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
