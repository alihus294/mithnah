"""Self-test of tools/update (keygen.py, sign.py, mkupdate.py, ed25519.py). Standard library only; run by ctest:

  python3 -I tests/unit/update/test_update_tools.py <repo-root>

Checks: RFC 8032 section 7.1 vectors 1-3; cross-check with `cryptography` when importable; keygen -> sign -> verify round trip;
mkupdate full + delta round trip with sign.py --verify; tamper detection; deterministic output; latest.json + .sig; keygen refuses a
production key inside a git work tree. Exit 0 = all passed.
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

    # Trees: v1 and v2 (one changed, one added, one removed, one unchanged in a subfolder, one Arabic name).
    v1, v2 = os.path.join(tmp, "v1"), os.path.join(tmp, "v2")
    write(os.path.join(v1, "mithnah.exe"), b"exe v1")
    write(os.path.join(v1, "fonts", "a.ttf"), b"font" * 100)
    write(os.path.join(v1, "old.dll"), b"old")
    write(os.path.join(v2, "mithnah.exe"), b"exe v2 bigger")
    write(os.path.join(v2, "fonts", "a.ttf"), b"font" * 100)
    write(os.path.join(v2, "content", "دعاء.json"), "{}".encode("utf-8"))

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
    check("content/دعاء.json" in [f["path"] for f in manifest["files"]], "Arabic file name kept as UTF-8")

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
    check(src == {"content/دعاء.json": "package", "fonts/a.ttf": "base", "mithnah.exe": "package"}, "delta sources: changed/new in package, unchanged from base, removed absent")
    check(dm["baseVersion"] == "1.0.0", "delta records baseVersion")
    payload = sorted(n for n, _ in mup.read_zip(delta) if n.startswith("files/"))
    check(payload == ["files/content/دعاء.json", "files/mithnah.exe"], "delta carries only changed files")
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
    forged = mup.canonical_json({"files": [{"path": p, "size": 1, "sha512": digest, "source": "package"} for p in ("Plugins/a", "plugins/b")]})
    mixed_mup = os.path.join(tmp, "mixed-signed.mup")
    mup.write_zip(mixed_mup, [(mup.MANIFEST_ENTRY, forged), (mup.SIGNATURE_ENTRY, ed25519.sign(mup.read_seed(key), forged)),
                              ("files/Plugins/a", b"a"), ("files/plugins/b", b"a")])
    rc, out = run(os.path.join(TOOLS, "sign.py"), "--verify", "--pub", pub, "--mup", mixed_mup, expect=1)
    check(rc == 1 and "two spellings" in out, "sign.py --verify refuses two spellings of one directory")

    # A path the device's rules accept but a Windows PC could not hold under a user's folder: refused when the package is built. The limit
    # counts UTF-16 units like Windows does, not UTF-8 bytes.
    for units, name, ok in ((110, "a", True), (111, "a", False), (110, "\u0639" * 40, True), (111, "\u0639" * 40, False),
                            (110, "\U0001f54c" * 20, True), (111, "\U0001f54c" * 20, False)):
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
                      os.path.join(tmp, "len.mup"), expect=0 if ok else 2)
        check((rc == 0) if ok else (rc == 2 and "path too long" in out), "mkupdate: path of %d units %s" % (units, "accepted" if ok else "refused"))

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
