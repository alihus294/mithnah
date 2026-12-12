"""Shared helpers of the update tools: key files, path rules, manifest and .mup (zip) writing/reading.

The package format is defined in core/update/package.h and core/update/manifest.h; this file must stay in step with them.
"""

import hashlib
import json
import os
import re
import sys
import zipfile

import ed25519

MANIFEST_ENTRY = "mithnah-update.json"
SIGNATURE_ENTRY = "mithnah-update.sig"
PAYLOAD_PREFIX = "files/"
PRODUCT = "mithnah"
FIXED_DATE = (1980, 1, 1, 0, 0, 0)

_VERSION_RE = re.compile(r"[0-9]{1,9}\.[0-9]{1,9}\.[0-9]{1,9}")


def fail(msg):
    sys.stderr.write("error: %s\n" % msg)
    sys.exit(2)


def parse_version(text):
    if not _VERSION_RE.fullmatch(text):
        fail("bad version %r (expected N.N.N)" % text)
    return tuple(int(p) for p in text.split("."))


# ---- keys -------------------------------------------------------------------------------------------------------------------------

def read_seed(path):
    """Key file: lines '# comment' and 'seed <64 hex>'."""
    with open(path, "r", encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line.startswith("seed "):
                hexseed = line[5:].strip()
                if not re.match(r"^[0-9a-f]{64}$", hexseed):
                    fail("malformed seed in %s" % path)
                return bytes.fromhex(hexseed)
    fail("no 'seed' line in %s" % path)
    return None


def read_public(path):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read().strip()
    if not re.match(r"^[0-9a-f]{64}$", text):
        fail("public key file %s must hold 64 lowercase hex characters" % path)
    return bytes.fromhex(text)


# ---- paths (mirror of core/update/path_rules.cpp) ---------------------------------------------------------------------------------

_DEVICES = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"} | {p + d for p in ("COM", "LPT") for d in "123456789\u00b9\u00b2\u00b3"}


def check_path(path):
    if not path or len(path.encode("utf-8")) > 200:
        return "empty or too long"
    for ch in path:
        if ord(ch) < 0x20 or ord(ch) == 0x7F:
            return "control character"
        if ch in '\\:<>"|?*':
            return "reserved character %r" % ch
    if path.startswith("/"):
        return "absolute"
    if path.casefold() == ".mithnah-tree":
        return "reserved launcher file name"
    segs = path.split("/")
    if len(segs) > 16:
        return "too deep"
    for s in segs:
        if s in ("", ".", ".."):
            return "empty or dot segment"
        if s.endswith(".") or s.endswith(" "):
            return "segment ends in dot or space"
        if re.search(r"~[0-9]", s):
            return "8.3 alias"
        if s.split(".")[0].rstrip(" ").upper() in _DEVICES:
            return "DOS device name"
    return None


# The device accepts 200 bytes (check_path); what we BUILD must also fit the 260-character path limit of Windows on a real PC, because
# neither Qt's staging nor the launcher uses \\?\ paths. A full path has at most 259 UTF-16 units, a directory 247. The longest place a
# file of app\ visits is <install folder>\update\staging.tmp\files\<path> (26 units in between), so 110 leaves 113 units for the install
# folder: C:\Users\<name>\AppData\Local\Programs\Mithnah fits for any user folder name up to 73 characters.
MAX_BUILD_PATH_UNITS = 110


def path_units(path):
    """Length as Windows counts it (UTF-16 code units)."""
    return len(path.encode("utf-16-le")) // 2


def tree_conflict(paths):
    """Why these paths cannot be one tree on Windows (names are case-insensitive there), or None. Mirror of core/update/manifest.cpp."""
    files = set()
    for p in paths:
        if p.casefold() in files:
            return "two files differ only in case: %r" % p
        files.add(p.casefold())
    dirs = {}
    for p in paths:
        segs = p.split("/")
        for i in range(1, len(segs)):
            exact = "/".join(segs[:i])
            if exact.casefold() in files:
                return "path is both a file and a directory: %r" % exact
            if dirs.setdefault(exact.casefold(), exact) != exact:
                return "two spellings of one directory: %r and %r" % (dirs[exact.casefold()], exact)
    return None


# ---- trees ------------------------------------------------------------------------------------------------------------------------

def sha512_file(path):
    h = hashlib.sha512()
    size = 0
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1 << 16)
            if not chunk:
                break
            h.update(chunk)
            size += len(chunk)
    return h.hexdigest(), size


def scan_tree(root):
    """{relative path: (sha512 hex, size, absolute path)} of every regular file under root."""
    out = {}
    for dirpath, dirnames, filenames in os.walk(root, followlinks=False):
        dirnames.sort()
        for name in sorted(filenames):
            full = os.path.join(dirpath, name)
            if os.path.islink(full) or not os.path.isfile(full):
                fail("not a regular file: %s" % full)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            why = check_path(rel)
            if why:
                fail("unsafe path %r: %s" % (rel, why))
            digest, size = sha512_file(full)
            out[rel] = (digest, size, full)
    why = tree_conflict(sorted(out))
    if why:
        fail(why)
    if not out:
        fail("no files under %s" % root)
    return out


def canonical_json(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


# ---- zip --------------------------------------------------------------------------------------------------------------------------

def _info(name):
    zi = zipfile.ZipInfo(name, date_time=FIXED_DATE)
    zi.compress_type = zipfile.ZIP_DEFLATED
    zi.create_system = 0
    zi.external_attr = 0
    return zi


def write_zip(out_path, entries):
    """entries: list of (name, bytes or path). Deterministic: fixed dates, given order."""
    tmp = out_path + ".tmp"
    with zipfile.ZipFile(tmp, "w") as z:
        for name, data in entries:
            if isinstance(data, (bytes, bytearray)):
                z.writestr(_info(name), bytes(data))
            else:
                with open(data, "rb") as f:
                    z.writestr(_info(name), f.read())
    os.replace(tmp, out_path)


def read_zip(path):
    """[(name, bytes)] in archive order."""
    with zipfile.ZipFile(path, "r") as z:
        return [(i.filename, z.read(i)) for i in z.infolist()]


def manifest_of(path):
    for name, data in read_zip(path):
        if name == MANIFEST_ENTRY:
            return data, json.loads(data.decode("utf-8"))
    fail("%s has no %s" % (path, MANIFEST_ENTRY))
    return None, None


def set_signature(mup_path, seed):
    """Rewrite the package with a fresh signature entry (any previous one replaced): manifest, signature, then the payload."""
    entries = [(n, d) for n, d in read_zip(mup_path) if n != SIGNATURE_ENTRY]
    manifest = [d for n, d in entries if n == MANIFEST_ENTRY]
    if len(manifest) != 1:
        fail("%s must hold exactly one manifest" % mup_path)
    sig = ed25519.sign(seed, manifest[0])
    rest = [(n, d) for n, d in entries if n != MANIFEST_ENTRY]
    write_zip(mup_path, [(MANIFEST_ENTRY, manifest[0]), (SIGNATURE_ENTRY, sig)] + rest)
    return sig


def verify_package(mup_path, public):
    pairs = read_zip(mup_path)
    entries = dict(pairs)
    if len(entries) != len(pairs):
        return "duplicate zip entry"
    if MANIFEST_ENTRY not in entries:
        return "no manifest"
    if SIGNATURE_ENTRY not in entries:
        return "unsigned"
    if not ed25519.verify(public, entries[MANIFEST_ENTRY], entries[SIGNATURE_ENTRY]):
        return "bad signature"
    manifest = json.loads(entries[MANIFEST_ENTRY].decode("utf-8"))
    why = tree_conflict([f["path"] for f in manifest["files"]])
    if why:
        return why
    for f in manifest["files"]:
        if f["source"] != "package":
            continue
        data = entries.get(PAYLOAD_PREFIX + f["path"])
        if data is None:
            return "payload missing: %s" % f["path"]
        if len(data) != f["size"] or hashlib.sha512(data).hexdigest() != f["sha512"]:
            return "hash mismatch: %s" % f["path"]
    listed = {PAYLOAD_PREFIX + f["path"] for f in manifest["files"] if f["source"] == "package"}
    for name in entries:
        if name not in listed and name not in (MANIFEST_ENTRY, SIGNATURE_ENTRY):
            return "unexpected entry: %s" % name
    return None


def write_bytes(path, data):
    with open(path, "wb") as f:
        f.write(data)
