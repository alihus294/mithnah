#!/usr/bin/env python3
"""Ruling 186: the release records which region profile it was built with, and refuses one that is not a file in content/profiles.

  check_region_profile.py id <profile-id> [--profiles-dir content/profiles]
      the id is [a-z][a-z0-9_]* (no path, no dots) AND content/profiles/<id>.json exists; prints the id, exit 1 otherwise.
  check_region_profile.py cache <CMakeCache.txt> <profile-id>
      the build cache says MITHNAH_REGION_PROFILE=<profile-id> (the profile the notes record is the profile that was built).
  check_region_profile.py proposed <profile-id> [--profiles-dir content/profiles]
      no place of the profile is marked "proposed": true (a village name the owner has not confirmed): release.yml refuses to ship such a profile.
      The message names each place by its GeoNames id and its Latin spelling, never by the Arabic name. A normal CI build does not run this.
Exit codes: 0 ok, 1 refused, 2 usage.
"""
import json
import os
import re
import sys
import unicodedata

ID = re.compile(r"^[a-z][a-z0-9_]*$")


def id_problems(pid, profiles_dir):
    if not ID.match(pid or ""):
        return ["region profile id %r is not [a-z][a-z0-9_]*" % (pid,)]
    path = os.path.join(profiles_dir, pid + ".json")
    if not os.path.isfile(path):
        have = sorted(f[:-5] for f in os.listdir(profiles_dir) if f.endswith(".json")) if os.path.isdir(profiles_dir) else []
        return ["region profile %r is not a file in %s (have: %s)" % (pid, profiles_dir, ", ".join(have) or "none")]
    return []


def proposed_problems(profile):
    out = []
    for e in (profile.get("places") or {}).get("list", []):
        if e.get("proposed") is True:
            latin = [a for a in e.get("alt", []) if a.isascii() or any(ch.isascii() and ch.isalpha() for ch in a)]
            name = unicodedata.normalize("NFKD", latin[0]).encode("ascii", "ignore").decode() if latin else ""   # plain ASCII: any console prints it
            out.append("place %s (%s) is still marked proposed: its Arabic name is not confirmed" % (
                e.get("geonameId", e.get("cityId", "?")), name or "no Latin name"))
    return out


def cache_problems(text, pid):
    m = re.search(r"^MITHNAH_REGION_PROFILE(?::[A-Z]+)?=(.*)$", text, re.M)
    if not m:
        return ["MITHNAH_REGION_PROFILE is not in the build cache"]
    if m.group(1).strip() != pid:
        return ["the build cache says MITHNAH_REGION_PROFILE=%s, the release notes would say %s" % (m.group(1).strip(), pid)]
    return []


def main(argv):
    if len(argv) >= 3 and argv[1] == "id":
        d = "content/profiles"
        if "--profiles-dir" in argv:
            d = argv[argv.index("--profiles-dir") + 1]
        problems = id_problems(argv[2], d)
        for p in problems:
            print("FAIL  " + p)
        if not problems:
            print(argv[2])
        return 1 if problems else 0
    if len(argv) >= 3 and argv[1] == "proposed":
        d = "content/profiles"
        if "--profiles-dir" in argv:
            d = argv[argv.index("--profiles-dir") + 1]
        problems = id_problems(argv[2], d)
        if not problems:
            with open(os.path.join(d, argv[2] + ".json"), encoding="utf-8") as f:
                problems = proposed_problems(json.load(f))
        for p in problems:
            print("FAIL  " + p)
        if problems:
            print("FAIL  %d problem(s): a release needs every place name of the profile confirmed (remove \"proposed\" from the profile after the owner confirms)" % len(problems))
        else:
            print("PASS  no place of profile %s is marked proposed" % argv[2])
        return 1 if problems else 0
    if len(argv) == 4 and argv[1] == "cache":
        with open(argv[2], encoding="utf-8", errors="replace") as f:
            problems = cache_problems(f.read(), argv[3])
        for p in problems:
            print("FAIL  " + p)
        if not problems:
            print("PASS  the build cache says MITHNAH_REGION_PROFILE=%s" % argv[3])
        return 1 if problems else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
