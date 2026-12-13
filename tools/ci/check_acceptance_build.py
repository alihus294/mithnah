#!/usr/bin/env python3
"""Ruling 135: the acceptance build and the shipped build are the SAME SHA and differ only in app\\mithnah.exe (the CMake option MITHNAH_ACCEPTANCE_BUILD=ON).

  check_acceptance_build.py compare <shipped stage> <acceptance stage>
      the two staged trees have identical file lists (relative paths, nothing extra on either side) and the ONLY file whose bytes differ is
      app/mithnah.exe, which must differ (an option that changed nothing is a failed option).
  check_acceptance_build.py scan --absent <exe>   [--keys-dir tools/update/test-keys]
      the exe contains none of the four acceptance-only switch names and none of the test public keys (raw 32 bytes, 64 hex characters as ASCII
      or UTF-16): this is the check on the SHIPPED exe in ci.yml and on the release exe in release.yml.
  check_acceptance_build.py scan --present <exe>
      the exe contains all four switch names: the check on the ACCEPTANCE exe (a configure option that compiled nothing in is caught here).
  check_acceptance_build.py cache <CMakeCache.txt>
      release.yml: fails when MITHNAH_ACCEPTANCE_BUILD is ON in the build folder's cache.

The switch names come from tests/acceptance/contract.json (every switch whose build is "acceptance"); the keys from check_release_keys.known_test_keys
(tools/update/test-keys, the RFC 8032 vectors and the keys derived from the committed seeds).
Exit 0 = pass, 1 = a check failed, 2 = bad usage.
"""
import hashlib
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
CONTRACT = os.path.join(REPO, "tests", "acceptance", "contract.json")
MAIN_EXE = "app/mithnah.exe"


def acceptance_switch_names(contract_path=CONTRACT):
    with open(contract_path, encoding="utf-8") as f:
        c = json.load(f)
    return sorted(sw["name"] for sw in c["switches"].values() if sw.get("build") == "acceptance")


def test_keys():
    sys.path.insert(0, HERE)
    import check_release_keys
    return sorted(check_release_keys.known_test_keys())


def needles_for_text(name):
    return [name.encode("ascii"), name.encode("utf-16-le")]


def needles_for_key(hexkey):
    return [bytes.fromhex(hexkey), hexkey.encode("ascii"), hexkey.upper().encode("ascii"), hexkey.encode("utf-16-le"), hexkey.upper().encode("utf-16-le")]


def scan(data, names, keys):
    """-> ({switch name: found}, {key hex: found})"""
    return ({n: any(x in data for x in needles_for_text(n)) for n in names}, {k: any(x in data for x in needles_for_key(k)) for k in keys})


def tree_files(root):
    out = {}
    for dp, _dn, fn in os.walk(root):
        for f in fn:
            full = os.path.join(dp, f)
            out[os.path.relpath(full, root).replace(os.sep, "/")] = full
    return out


def sha(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def diff_summary(pa, pb):
    """Diagnostic only (never changes the verdict): where do two files differ (byte count, first offsets)."""
    with open(pa, "rb") as f:
        x = f.read()
    with open(pb, "rb") as f:
        y = f.read()
    if len(x) != len(y):
        return "sizes %d vs %d" % (len(x), len(y))
    offs = [i for i in range(len(x)) if x[i] != y[i]]
    return "%d bytes differ, first offsets %s" % (len(offs), ", ".join("0x%x" % o for o in offs[:8]))


def compare(shipped, acceptance):
    problems = []
    a, b = tree_files(shipped), tree_files(acceptance)
    only_a, only_b = sorted(set(a) - set(b)), sorted(set(b) - set(a))
    if only_a:
        problems.append("only in the shipped tree: " + ", ".join(only_a[:10]))
    if only_b:
        problems.append("only in the acceptance tree: " + ", ".join(only_b[:10]))
    differ = sorted(f for f in set(a) & set(b) if sha(a[f]) != sha(b[f]))
    if MAIN_EXE not in differ:
        problems.append("%s is identical in both trees: the acceptance option compiled nothing in" % MAIN_EXE)
    extra = [f for f in differ if f != MAIN_EXE]
    if extra:
        problems.append("files other than %s differ: %s" % (MAIN_EXE, ", ".join(extra[:10])))
        for f in extra[:5]:
            problems.append("  %s: %s" % (f, diff_summary(a[f], b[f])))
    return problems, len(set(a) & set(b)), differ


def cache_problems(text):
    m = re.search(r"^MITHNAH_ACCEPTANCE_BUILD(?::[A-Z]+)?=(.*)$", text, re.M)
    if m and m.group(1).strip().upper() in ("ON", "1", "TRUE", "YES", "Y"):
        return ["MITHNAH_ACCEPTANCE_BUILD is %s in the build cache: an acceptance build is never a release (ruling 135)" % m.group(1).strip()]
    return []


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd = argv[1]
    if cmd == "compare" and len(argv) == 4:
        problems, n, differ = compare(argv[2], argv[3])
        for p in problems:
            print("FAIL  " + p)
        print("%s  %d files in both trees, differing: %s" % ("FAIL" if problems else "PASS", n, ", ".join(differ) or "none"))
        return 1 if problems else 0
    if cmd == "scan" and len(argv) == 4 and argv[2] in ("--absent", "--present"):
        with open(argv[3], "rb") as f:
            data = f.read()
        names = acceptance_switch_names()
        found_names, found_keys = scan(data, names, test_keys())
        bad = 0
        if argv[2] == "--absent":
            for n, v in found_names.items():
                print("%s  switch --%s %s" % ("FAIL" if v else "ok  ", n, "IS in the exe" if v else "is not in the exe"))
                bad += v
            hit = [k for k, v in found_keys.items() if v]
            for k in hit:
                print("FAIL  test public key %s... IS in the exe" % k[:16])
            bad += len(hit)
            print("%s  %s holds none of the %d acceptance switches and none of the %d test public keys" % ("FAIL" if bad else "PASS", argv[3], len(names), len(found_keys)))
        else:
            for n, v in found_names.items():
                print("%s  switch --%s %s" % ("ok  " if v else "FAIL", n, "is in the exe" if v else "is MISSING from the exe"))
                bad += (not v)
            print("%s  %s holds all %d acceptance switches" % ("FAIL" if bad else "PASS", argv[3], len(names)))
        return 1 if bad else 0
    if cmd == "cache" and len(argv) == 3:
        with open(argv[2], encoding="utf-8", errors="replace") as f:
            problems = cache_problems(f.read())
        for p in problems:
            print("FAIL  " + p)
        if not problems:
            print("PASS  MITHNAH_ACCEPTANCE_BUILD is not ON in " + argv[2])
        return 1 if problems else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
