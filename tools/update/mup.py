"""Shared helpers of the update tools: key files, path rules, manifest and .mup (zip) writing/reading.

The package format is defined in core/update/package.h and core/update/manifest.h; this file must stay in step with them. The path and size rules
are docs/rebuild/UPDATE-PACKAGE-RULES.md.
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


# ---- rules (docs/rebuild/UPDATE-PACKAGE-RULES.md) -----------------------------------------------------------------------------------
# One written rule set for the app (core/update/path_rules.cpp, manifest.h), the launcher (launcher/core/formats.cpp) and this file; the ids
# P, S, L and B are its ids. tests/data/update_package_rules.json holds the shared vectors, tests/unit/update/test_update_tools.py runs them here.

_DEVICES = {"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$", "CLOCK$"} | {p + d for p in ("COM", "LPT") for d in "0123456789\u00b9\u00b2\u00b3"}

# P10: the zeros of the decimal digits of the BMP, each the first of ten in a row. A table and not str.isdecimal(): that one follows the
# interpreter's Unicode version and also takes digits above U+FFFF, which the device never sees.
_BMP_DECIMAL_ZEROS = (
    0x0030, 0x0660, 0x06F0, 0x07C0, 0x0966, 0x09E6, 0x0A66, 0x0AE6, 0x0B66, 0x0BE6, 0x0C66, 0x0CE6, 0x0D66, 0x0DE6, 0x0E50, 0x0ED0, 0x0F20, 0x1040,
    0x1090, 0x17E0, 0x1810, 0x1946, 0x19D0, 0x1A80, 0x1A90, 0x1B50, 0x1BB0, 0x1C40, 0x1C50, 0xA620, 0xA8D0, 0xA900, 0xA9D0, 0xA9F0, 0xAA50, 0xABF0,
    0xFF10)

MAX_FILES = 5000                        # L1: core/update/manifest.h kMaxFiles
MAX_FILE_BYTES = 256 * 1024 * 1024      # L2: core/update/manifest.h kMaxFileBytes
MAX_TREE_BYTES = 1024 * 1024 * 1024     # L3: core/update/manifest.h kMaxTreeBytes
MAX_MANIFEST_BYTES = 4 * 1024 * 1024    # L4: core/update/manifest.h kMaxManifestBytes
MAX_PACKAGE_BYTES = 1024 * 1024 * 1024  # L5: core/update/manifest.h kMaxPackageBytes
MAX_ZIP_ENTRIES = 6000                  # L5: core/update/zip_reader.h kMaxZipEntries
MAX_FEED_BYTES = 64 * 1024              # L6: core/update/feed.h kMaxFeedBytes
MAX_FEED_PACKAGES = 16                  # L7: core/update/feed.h kMaxFeedPackages

# name (as in the "limits" of the vectors file) -> (smallest, largest) value that is allowed
LIMITS = {
    "files": (1, MAX_FILES),
    "file_bytes": (0, MAX_FILE_BYTES),
    "tree_bytes": (0, MAX_TREE_BYTES),
    "manifest_bytes": (1, MAX_MANIFEST_BYTES),
    "package_bytes": (1, MAX_PACKAGE_BYTES),
    "zip_entries": (1, MAX_ZIP_ENTRIES),
    "feed_bytes": (1, MAX_FEED_BYTES),
    "feed_packages": (1, MAX_FEED_PACKAGES),
}


def limit_violation(name, value):
    """Why `value` is outside the limit `name` of LIMITS, or None."""
    least, most = LIMITS[name]
    if value < least or value > most:
        return "limit %s: %d is not in %d..%d" % (name, value, least, most)
    return None


def _is_bmp_decimal(ch):
    return any(zero <= ord(ch) < zero + 10 for zero in _BMP_DECIMAL_ZEROS)


def check_path(path):
    """The device's verdict on one path (P1-P11): why it is refused, or None. What we build must also pass build_path_violation()."""
    if any(0xD800 <= ord(ch) <= 0xDFFF for ch in path):
        return "not valid UTF-8"  # os.walk hands undecodable bytes on as lone surrogates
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
        if any(a == "~" and _is_bmp_decimal(b) for a, b in zip(s, s[1:])):
            return "8.3 alias"
        if s.split(".")[0].rstrip(" ").upper() in _DEVICES:
            return "DOS device name"
    return None


# B1. The device accepts 200 bytes (check_path); what we BUILD must also fit the 260-character path limit of Windows on a real PC, because
# neither Qt's staging nor the launcher uses \\?\ paths. A full path has at most 259 UTF-16 units, a directory 247. The longest place a
# file of app\ visits is <install folder>\update\staging.tmp\files\<path> (26 units in between), so 110 leaves 113 units for the install
# folder: C:\Users\<name>\AppData\Local\Programs\Mithnah fits for any user folder name up to 73 characters.
MAX_BUILD_PATH_UNITS = 110


def path_units(path):
    """Length as Windows counts it (UTF-16 code units)."""
    return len(path.encode("utf-16-le")) // 2


def build_path_violation(path):
    """The builder's verdict on one path: the device's rules, then the two that only the builder and the signing gate have (B2, B1)."""
    why = check_path(path)
    if why:
        return why
    if any(ord(ch) > 0x7E for ch in path):
        return "not ASCII (package paths are ASCII only)"
    if path_units(path) > MAX_BUILD_PATH_UNITS:
        return "path too long (%d characters, at most %d): it would not fit the Windows path limit in a user's folder" % (path_units(path), MAX_BUILD_PATH_UNITS)
    return None


def tree_conflict(paths):
    """Why these paths cannot be one tree on Windows (names are case-insensitive there; S1-S3), or None. Mirror of core/update/manifest.cpp for
    the ASCII paths that build_path_violation() lets through."""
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


def tree_violation(sizes):
    """The one gate of the builder: why a package may not hold this tree, or None. sizes: [(path, size)], with repeats if there are any."""
    why = limit_violation("files", len(sizes))
    if why:
        return why
    for path, size in sizes:
        why = build_path_violation(path)
        if why:
            return "unsafe path %a: %s" % (path, why)  # %a: the console may not be able to print the name
        why = limit_violation("file_bytes", size)
        if why:
            return "%a: %s" % (path, why)
    return limit_violation("tree_bytes", sum(size for _, size in sizes)) or tree_conflict([path for path, _ in sizes])


def manifest_violation(manifest):
    """tree_violation() of a parsed manifest: for verify_package() and tools/ci/mup_tool.py."""
    files = manifest.get("files") if isinstance(manifest, dict) else None
    if not isinstance(files, list):
        return "the manifest has no list of files"
    for f in files:
        if not isinstance(f, dict) or not isinstance(f.get("path"), str) or type(f.get("size")) is not int:
            return "a file of the manifest has no path or no whole size"
    return tree_violation([(f["path"], f["size"]) for f in files])


def package_violation(mup_path):
    """The limits of the .mup file itself (L4, L5), read from its directory, before anything is unpacked."""
    why = limit_violation("package_bytes", os.path.getsize(mup_path))
    if why:
        return why
    with zipfile.ZipFile(mup_path, "r") as z:
        infos = z.infolist()
    why = limit_violation("zip_entries", len(infos))
    for i in infos:
        if i.filename == MANIFEST_ENTRY:
            why = why or limit_violation("manifest_bytes", i.file_size)
    return why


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
    """{relative path: (sha512 hex, size, absolute path)} of every regular file under root. Every rule is checked before a file is read."""
    found = []
    for dirpath, dirnames, filenames in os.walk(root, followlinks=False):
        dirnames.sort()
        for name in sorted(filenames):
            full = os.path.join(dirpath, name)
            if os.path.islink(full) or not os.path.isfile(full):
                fail("not a regular file: %s" % full)
            rel = os.path.relpath(full, root).replace(os.sep, "/")
            found.append((rel, os.path.getsize(full), full))
    if not found:
        fail("no files under %s" % root)
    found.sort(key=lambda f: f[0])
    why = tree_violation([(rel, size) for rel, size, _ in found])
    if why:
        fail(why)
    out = {}
    for rel, size, full in found:
        digest, read = sha512_file(full)
        if read != size:
            fail("the file changed while it was read: %r" % rel)
        out[rel] = (digest, size, full)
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
    """Rewrite the package with a fresh signature entry (any previous one replaced): manifest, signature, then the payload. Raises ValueError,
    and leaves the file as it is, if the package breaks a rule of the signing gate: what --verify would refuse is never signed (ruling 826)."""
    why = _package_fault(mup_path, None, signature=False)
    if why:
        raise ValueError(why)
    entries = [(n, d) for n, d in read_zip(mup_path) if n != SIGNATURE_ENTRY]
    manifest = [d for n, d in entries if n == MANIFEST_ENTRY]
    if len(manifest) != 1:
        fail("%s must hold exactly one manifest" % mup_path)
    sig = ed25519.sign(seed, manifest[0])
    rest = [(n, d) for n, d in entries if n != MANIFEST_ENTRY]
    write_zip(mup_path, [(MANIFEST_ENTRY, manifest[0]), (SIGNATURE_ENTRY, sig)] + rest)
    return sig


def verify_package(mup_path, public):
    """The signing gate (sign.py --verify): why this package must not be published, or None. Signature, the full rule set, every payload hash."""
    return _package_fault(mup_path, public)


def _package_fault(mup_path, public, signature=True):
    """The one gate before and after signing: everything verify_package() promises; only before signing is the signature not looked at."""
    why = package_violation(mup_path)
    if why:
        return why
    pairs = read_zip(mup_path)
    entries = dict(pairs)
    if len(entries) != len(pairs):
        return "duplicate zip entry"
    if MANIFEST_ENTRY not in entries:
        return "no manifest"
    if signature:
        if SIGNATURE_ENTRY not in entries:
            return "unsigned"
        if not ed25519.verify(public, entries[MANIFEST_ENTRY], entries[SIGNATURE_ENTRY]):
            return "bad signature"
    manifest = json.loads(entries[MANIFEST_ENTRY].decode("utf-8"))
    why = manifest_violation(manifest)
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
