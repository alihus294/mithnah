#!/usr/bin/env python3
"""Fill a region profile's own places (content/profiles/<id>.json, "places") from a GeoNames country file (phase 7 rulings 191, 195.1).

    python3 -I tools/content/build-region-places.py --profile content/profiles/ahsa.json \
        --box 24.9 25.8 49.3 50.0 --names tools/content/region-places-names.json

The pinned zip is committed at tools/content/geonames/SA.zip (CC BY 4.0, 1.2 MB; GeoNames replaces the file at that URL daily, so the list
stays rebuildable from this copy). --zip names another copy (checked against the same pin); --geonames, when given, must be its SA.txt.

What it does
  1. Refuses to run unless the SHA-256 of the zip is the pinned one (PINS below) and SA.txt is the file inside it.
  2. Takes every populated place (feature class P) of the file inside the box and within the profile's radiusKm of its point.
  3. Arabic name: the first alternate name in Arabic script (Arabic letters only, no Latin), as GeoNames gives it; otherwise the
     proposal in --names (a transliteration, marked "proposed": true for the owner to confirm); a place with neither is refused.
     Alternative spellings: the GeoNames name, its other Arabic names, and --names "_alt" (e.g. the region's name for its city).
     --names "_confirmed" lists proposals the owner confirmed (no "proposed" mark); "_omit" lists places the owner left out.
  4. Two places closer than 500 m (ruling 198): nothing is dropped. Both are kept only when --names "_distinct" lists both (they are
     marked "distinct": true, which the profile gate accepts); otherwise the run fails and names the pair.
  5. Order (ruling 197): the region's point's own city first, then by GeoNames population (descending), then by distance from the
     point; the list is emitted in that order, so the screen shows it as it stands.
  6. Writes the result as the profile's first places.ownCount entries; entries after them (other shortcuts) are kept as they are.
     placesSource records the file, its URL and hash, the licence and the date.

Deterministic: the same inputs give the same bytes. The download itself is not done here (the owner approved it); the pin makes a
different file fail loudly. The zip is a source for this tool only: it is never staged into the app (tools/ci/stage.ps1 copies named
folders, none of them under tools/).
"""
import argparse
import hashlib
import json
import math
import sys
import zipfile
from pathlib import Path

DEFAULT_ZIP = "tools/content/geonames/SA.zip"   # relative to the repository root
PINS = {
    # zip name: (url, sha256, retrieved)
    "SA.zip": ("https://download.geonames.org/export/dump/SA.zip",
               "ba2761603c244c65715b030af324696cc5617ff73fc8d90a1fcdbeeaaa7ff28d", "2026-12-13"),
}
LICENCE = "Creative Commons Attribution 4.0 International (CC BY 4.0), GeoNames (https://www.geonames.org/)"
MIN_GAP_KM = 0.5
REPO = Path(__file__).resolve().parents[2]


def km(lat1, lng1, lat2, lng2):
    """Great-circle distance, the same formula and radius as core (legacy_import/city_index.cpp, geo/nearest_place.cpp)."""
    r = math.radians
    a = math.sin(r(lat2 - lat1) / 2) ** 2 + math.cos(r(lat1)) * math.cos(r(lat2)) * math.sin(r(lng2 - lng1) / 2) ** 2
    return 2 * 6371.0 * math.asin(math.sqrt(min(1.0, a)))


def arabic_only(s):
    return any("ء" <= ch <= "ي" for ch in s) and not any(ch.isascii() and ch.isalpha() for ch in s)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def one_line_entries(profile, places):
    """The profile as JSON, two-space indent, with each place on one line (the review reads them as a table)."""
    marker = "@@PLACES@@"
    shell = dict(profile)
    shell["places"] = marker
    lines = ",\n      ".join(json.dumps(e, ensure_ascii=False) for e in places["list"])
    block = '{\n    "ownCount": %d,\n    "list": [\n      %s\n    ]\n  }' % (places["ownCount"], lines)
    return json.dumps(shell, ensure_ascii=False, indent=2).replace('"%s"' % marker, block) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--geonames", default=None, help="the country file (e.g. SA.txt) extracted from --zip; default: read from the zip")
    ap.add_argument("--zip", default=str(REPO / DEFAULT_ZIP), help="the GeoNames zip (default: the committed copy), checked against PINS")
    ap.add_argument("--profile", required=True)
    ap.add_argument("--box", nargs=4, type=float, required=True, metavar=("LAT_MIN", "LAT_MAX", "LNG_MIN", "LNG_MAX"))
    ap.add_argument("--names", required=True,
                    help="JSON {geonameid: proposed Arabic name} for places GeoNames names in no Arabic, plus \"_alt\": {geonameid: [spellings]}")
    a = ap.parse_args(argv)

    zname = Path(a.zip).name
    if zname not in PINS:
        sys.exit(f"build-region-places: {zname} has no pin")
    url, pin, retrieved = PINS[zname]
    got = sha256(a.zip)
    if got != pin:
        sys.exit(f"build-region-places: {zname} SHA-256 {got} is not the pinned {pin}")
    inner = Path(a.geonames).name if a.geonames else Path(zname).stem + ".txt"
    with zipfile.ZipFile(a.zip) as z:
        raw = z.read(inner)
    if a.geonames and raw != Path(a.geonames).read_bytes():
        sys.exit(f"build-region-places: {a.geonames} is not the {inner} inside {zname}")

    profile = json.loads(Path(a.profile).read_text(encoding="utf-8"))
    names = json.loads(Path(a.names).read_text(encoding="utf-8"))
    extra_alt = names.pop("_alt", {})  # {geonameid: [other spellings a search should find]}
    distinct = {int(x) for x in names.pop("_distinct", [])}  # geonameids confirmed as separate places though closer than 500 m
    confirmed = {int(x) for x in names.pop("_confirmed", [])}  # proposed names the owner confirmed: no "proposed" mark
    omitted = {int(x) for x in names.pop("_omit", [])}  # places the owner left out of the list (not offered on the screen)
    names = {k: v for k, v in names.items() if not k.startswith("_")}
    cities = json.loads((REPO / "content/data/cities.json").read_text(encoding="utf-8"))
    city_rows = {r[0]: r for r in cities["cities"]}
    p = profile["place"]
    radius = profile["radiusKm"]
    lat_min, lat_max, lng_min, lng_max = a.box

    found = []
    for line in raw.decode("utf-8").splitlines():
        f = line.split("\t")
        if len(f) < 19 or f[6] != "P":
            continue
        gid, name, lat, lng, pop = int(f[0]), f[1], float(f[4]), float(f[5]), int(f[14] or 0)
        if not (lat_min <= lat <= lat_max and lng_min <= lng <= lng_max) or km(p["lat"], p["lng"], lat, lng) > radius:
            continue
        if gid in omitted:
            continue
        arabic = [x for x in f[3].split(",") if x and arabic_only(x)]
        if arabic:
            ar, proposed = arabic[0], False
        elif str(gid) in names:
            ar, proposed = names[str(gid)], gid not in confirmed
        else:
            sys.exit(f"build-region-places: {gid} {name} has no Arabic name; add a proposal to {a.names}")
        alt = [name] + [x for x in arabic[1:] if x != ar] + [x for x in extra_alt.get(str(gid), []) if x != ar]
        e = {}
        row = city_rows.get(gid)
        if row and row[4] == lat and row[5] == lng:
            e["cityId"] = gid
        e["ar"] = ar
        e["at"] = [lat, lng]
        e["alt"] = alt
        if proposed:
            e["proposed"] = True
        e["geonameId"] = gid
        found.append((gid, pop, bool(arabic), km(p["lat"], p["lng"], lat, lng), e))

    # Closer than 500 m: kept side by side only when both are confirmed distinct (ruling 198), never dropped.
    kept = sorted(found, key=lambda t: t[0])
    for i, t in enumerate(kept):
        for u in kept[:i]:
            if km(u[4]["at"][0], u[4]["at"][1], t[4]["at"][0], t[4]["at"][1]) < MIN_GAP_KM:
                if u[0] in distinct and t[0] in distinct:
                    u[4]["distinct"] = True
                    t[4]["distinct"] = True
                else:
                    sys.exit(f"build-region-places: {u[0]} {u[4]['alt'][0]} and {t[0]} {t[4]['alt'][0]} are closer than 500 m; "
                             f"list both under \"_distinct\" in {a.names} if they are separate places")
    kept.sort(key=lambda t: (t[0] != p["cityId"], -t[1], round(t[3], 3), t[0]))

    old = profile.get("places", {"ownCount": 0, "list": []})
    tail = old["list"][old["ownCount"]:]
    own = [t[4] for t in kept]
    profile["places"] = {"ownCount": len(own), "list": own + tail}
    profile["placesSource"] = {
        "name": "GeoNames " + inner, "url": url, "sha256": pin, "retrieved": retrieved, "licence": LICENCE,
        "generator": "tools/content/build-region-places.py", "box": [lat_min, lat_max, lng_min, lng_max],
        "proposedNames": Path(a.names).resolve().relative_to(REPO).as_posix(),
    }
    Path(a.profile).write_text(one_line_entries(profile, profile["places"]), encoding="utf-8")
    print(f"{len(own)} own places ({sum(1 for e in own if e.get('proposed'))} proposed names, "
          f"{sum(1 for e in own if e.get('distinct'))} marked distinct), {len(tail)} kept after them")
    return 0


if __name__ == "__main__":
    sys.exit(main())
