#!/usr/bin/env python3
"""Turn one region profile (content/profiles/<id>.json) into the header core/config compiles its fresh-install defaults from.

    python3 tools/content/gen_region_profile.py --profile content/profiles/ahsa.json --out build/core/config/generated/region_profile_data.h

Phase 7 rulings 180-181: the profile is chosen at build time (CMake option MITHNAH_REGION_PROFILE), so core/config reads no file and a
first run cannot fail on a missing profile. Deterministic: the same profile gives the same bytes (ASCII only; Arabic text as \\x escapes).
The file is rewritten only when its content changes, so an unchanged profile does not rebuild anything.

This checks the format only (content/profiles/README.md). What needs the bundled data (city row, zone file, region rule, pinned prayer
times, schema validation) is the gate in tests/unit/config/test_config_profiles.cpp.
"""
import argparse
import json
import math
import re
import sys
from pathlib import Path

SCHEMA = "mithnah-region-profile/1"
TOP_KEYS = {"schema", "id", "place", "zone", "method", "methodReason", "calendar", "pinnedChecks"}
RESERVED = {"events", "marjas"}  # ruling 185: reserved for a per-region set, unused in this release
PLACE_KEYS = {"cityId", "nameAr", "lat", "lng", "coordinatesReason"}
CHECK_KEYS = {"date", "prayer", "expected", "source"}
PRAYERS = {"fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha"}
METHODS = {"Jafari", "JafariWide", "QatifShia", "Tehran", "UmmAlQura", "MuslimWorldLeague", "Egyptian", "Karachi", "Dubai", "Qatar",
           "Kuwait", "Singapore", "Turkey", "NorthAmerica", "MoonsightingCommittee"}
CALENDARS = {"jafari", "umm-al-qura", "islamic-civil"}


class ProfileError(Exception):
    pass


def need(cond, what):
    if not cond:
        raise ProfileError(what)


def text(v, what, allow_empty=False):
    need(isinstance(v, str) and (allow_empty or v.strip() == v and v != ""), f"{what}: a non-empty string without outer spaces")
    return v


def number(v, what, lo, hi):
    need(isinstance(v, (int, float)) and not isinstance(v, bool) and math.isfinite(v) and lo <= v <= hi, f"{what}: a number in [{lo}, {hi}]")
    return float(v)


def load(path):
    path = Path(path)
    try:
        d = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as e:
        raise ProfileError(f"not readable JSON: {e}")
    need(isinstance(d, dict), "top level: an object")
    for k in RESERVED:
        need(k not in d, f"{k}: reserved for a later release (ruling 185), not used yet")
    unknown = set(d) - TOP_KEYS
    need(not unknown, f"unknown keys: {sorted(unknown)}")
    need(d.get("schema") == SCHEMA, f"schema: {SCHEMA!r}")
    pid = text(d.get("id"), "id")
    need(re.fullmatch(r"[a-z][a-z0-9_]*", pid) is not None, "id: [a-z][a-z0-9_]*")
    need(path.stem == pid, f"id {pid!r} must equal the file name {path.stem!r}")
    place = d.get("place")
    need(isinstance(place, dict), "place: an object")
    unknown = set(place) - PLACE_KEYS
    need(not unknown, f"place: unknown keys {sorted(unknown)}")
    city = place.get("cityId")
    need(isinstance(city, int) and not isinstance(city, bool) and city > 0, "place.cityId: a positive integer")
    text(place.get("nameAr"), "place.nameAr")
    number(place.get("lat"), "place.lat", -90, 90)
    number(place.get("lng"), "place.lng", -180, 180)
    if "coordinatesReason" in place:
        text(place["coordinatesReason"], "place.coordinatesReason")
    zone = text(d.get("zone"), "zone")
    need(re.fullmatch(r"[A-Za-z0-9_+\-]+(/[A-Za-z0-9_+\-]+)*", zone) is not None, "zone: an IANA name")
    need(d.get("method") in METHODS, f"method: one of {sorted(METHODS)} (explicit, not Auto)")
    if "methodReason" in d:
        text(d["methodReason"], "methodReason")
    need(d.get("calendar") in CALENDARS, f"calendar: one of {sorted(CALENDARS)}")
    checks = d.get("pinnedChecks", [])
    need(isinstance(checks, list), "pinnedChecks: an array")
    for i, c in enumerate(checks):
        need(isinstance(c, dict) and not (set(c) - CHECK_KEYS), f"pinnedChecks[{i}]: an object with {sorted(CHECK_KEYS)}")
        need(isinstance(c.get("date"), str) and re.fullmatch(r"\d{4}-\d{2}-\d{2}", c["date"]) is not None, f"pinnedChecks[{i}].date: YYYY-MM-DD")
        need(c.get("prayer") in PRAYERS, f"pinnedChecks[{i}].prayer: one of {sorted(PRAYERS)}")
        need(isinstance(c.get("expected"), str) and re.fullmatch(r"([01]\d|2[0-3]):[0-5]\d", c["expected"]) is not None,
             f"pinnedChecks[{i}].expected: HH:MM")
        if "source" in c:
            text(c["source"], f"pinnedChecks[{i}].source")
    return d


def c_string(s):
    """A C++ string literal holding the UTF-8 bytes of s, ASCII only. Each escape is closed with "" so a following hex digit cannot join it."""
    out = []
    for b in s.encode("utf-8"):
        if 0x20 <= b < 0x7F and chr(b) not in '"\\?':
            out.append(chr(b))
        else:
            out.append(f'\\x{b:02x}""')
    return '"' + "".join(out) + '"'


def c_double(x):
    r = repr(float(x))
    return r if ("." in r or "e" in r) else r + ".0"


def header(d):
    p = d["place"]
    return "\n".join([
        "// GENERATED by tools/content/gen_region_profile.py from content/profiles/" + d["id"] + ".json. Do not edit; change the profile.",
        "// Included only by core/config/region_profile.cpp: use config::buildRegion() (config/region_profile.h).",
        "#pragma once",
        "",
        "namespace mithnah::config::generated {",
        "",
        "inline constexpr const char kRegionId[] = " + c_string(d["id"]) + ";",
        "inline constexpr int kRegionCityId = " + str(p["cityId"]) + ";",
        "inline constexpr const char kRegionPlaceNameAr[] = " + c_string(p["nameAr"]) + ";  // UTF-8",
        "inline constexpr double kRegionLat = " + c_double(p["lat"]) + ";",
        "inline constexpr double kRegionLng = " + c_double(p["lng"]) + ";",
        "inline constexpr const char kRegionZone[] = " + c_string(d["zone"]) + ";",
        "inline constexpr const char kRegionMethod[] = " + c_string(d["method"]) + ";",
        "inline constexpr const char kRegionCalendar[] = " + c_string(d["calendar"]) + ";",
        "",
        "}  // namespace mithnah::config::generated",
        "",
    ])


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--profile", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    try:
        d = load(a.profile)
    except ProfileError as e:
        print(f"gen_region_profile: {a.profile}: {e}", file=sys.stderr)
        return 1
    out = Path(a.out)
    content = header(d).encode("ascii")
    if not out.exists() or out.read_bytes() != content:
        out.parent.mkdir(parents=True, exist_ok=True)
        out.write_bytes(content)
    return 0


if __name__ == "__main__":
    sys.exit(main())
