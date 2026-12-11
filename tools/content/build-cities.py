#!/usr/bin/env python3
"""Build content/data/cities.json from the GeoNames gazetteer dumps (CC BY 4.0).

    python3 tools/content/build-cities.py --dir <folder with the pinned zips>   # cities15000 (default)
    python3 tools/content/build-cities.py --dir <folder> --download             # fetch missing files from download.geonames.org
    python3 tools/content/build-cities.py --variant cities5000 --out /tmp/c5000.json --review ''   # size comparison only

Inputs (all official GeoNames files, SHA-256 pinned in tools/content/geonames-sources.json):
  cities15000.zip (or cities5000.zip)  the city list: id, ascii name, lat, lng, country, population, IANA zone
  alternateNamesV2.zip                 Arabic names (isolanguage 'ar')
  IQ.zip SY.zip BH.zip                 three places the city dumps lack (Kadhimiya, Sayyidah Zaynab, Diraz)
  tools/content/legacy-places.json     old place data (extract-legacy.mjs): Arabic spellings of the 126 old cities,
                                       the 16 UI presets, the timezone -> representative-city table
  tools/content/legacy-geoname-map.json  hand-reviewed old name -> GeoNames id (never by old coordinates)

Arabic name rule ("ar"):
  1. the old app's curated spelling (honorifics such as النجف الأشرف kept) for every place the old app knew;
  2. else the GeoNames alternate name with isolanguage 'ar' written in Arabic script, not historic, not colloquial,
     vowel marks (tashkeel) removed, ranked: no Persian-only letters (ک ی ھ ...) first, then isPreferredName, then
     not isShortName, then lowest alternateNameId (oldest entry);
  3. else null (the UI shows the ASCII name: ruling 9, Arabic name if present else English).
Candidate filter (before ranking): NFKC (presentation forms -> letters), bidi marks and stray commas removed, then every
character must be Arabic-script (U+0600-06FF, 0750-077F, 08A0-08FF), space, ZWNJ or one of ( ) . ' -; a name holding Latin,
Cyrillic, Thai, Bengali or Devanagari text is rejected (GeoNames data errors) and the next candidate is tried.
Output rows: [id, name(ascii), ar|null, cc, lat, lng, zoneIndex, population], sorted by population desc then id.
"""
import argparse, csv, hashlib, io, json, os, re, sys, unicodedata, urllib.request, zipfile
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HERE = REPO / "tools" / "content"
PERSIAN_ONLY = re.compile(r"[\u06A9\u06AF\u067E\u0686\u0698\u06CC\u06BE\u06C1\u06C0\u06D5]")  # ک گ پ چ ژ ی ھ ہ ۀ ە: not Arabic letters
TASHKEEL = re.compile(r"[\u064B-\u065F\u0670\u06D6-\u06ED\u0640]")  # harakat, superscript alef, Quranic marks, tatweel
ARABIC = re.compile(r"[؀-ۿݐ-ݿࢠ-ࣿﭐ-﷿ﹰ-﻿]")
# Every character of an accepted GeoNames Arabic name: Arabic-script letters/marks/digits, space, ZWNJ and a few
# punctuation marks. GeoNames 'ar' rows sometimes hold Latin/Cyrillic/Thai/Bengali/Devanagari text or presentation
# forms (U+FE70..FEFF); those would draw as missing glyphs in Scheherazade New (glyph_coverage.py).
ALLOWED_AR = re.compile(r"^[\u0600-\u06FF\u0750-\u077F\u08A0-\u08FF \u200c().'\-]+$")
BIDI_MARKS = re.compile("[\u200e\u200f\u061c]")
COLUMNS = ["id", "name", "ar", "cc", "lat", "lng", "zone", "pop"]


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for c in iter(lambda: f.read(1 << 20), b""):
            h.update(c)
    return h.hexdigest()


def ensure(dirp, name, spec, download, verify):
    p = dirp / name
    if not p.exists():
        if not download:
            sys.exit(f"missing {p} (use --download to fetch {spec['url']})")
        print("download", spec["url"], flush=True)
        req = urllib.request.Request(spec["url"], headers={"User-Agent": "mithnah-build-cities"})
        with urllib.request.urlopen(req, timeout=120) as r, open(p, "wb") as f:
            while True:
                b = r.read(1 << 20)
                if not b:
                    break
                f.write(b)
    if verify:
        got = sha256_file(p)
        if got != spec["sha256"]:
            sys.exit(f"SHA-256 mismatch for {name}: got {got}, pinned {spec['sha256']} (GeoNames dumps change daily; "
                     f"use --update-pins only after reviewing the new snapshot)")
    return p


def read_rows(zpath, member):
    with zipfile.ZipFile(zpath) as z, z.open(member) as f:
        for line in io.TextIOWrapper(f, encoding="utf-8", newline=""):
            p = line.rstrip("\n").split("\t")
            if len(p) != 19:
                sys.exit(f"{member}: expected 19 columns, got {len(p)}")
            yield p


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", default=os.environ.get("MITHNAH_GEONAMES_DIR", str(Path.home() / ".cache" / "mithnah" / "geonames")))
    ap.add_argument("--variant", default="cities15000", choices=["cities15000", "cities5000"])
    ap.add_argument("--download", action="store_true")
    ap.add_argument("--update-pins", action="store_true")
    ap.add_argument("--out", default=str(REPO / "content/data/cities.json"))
    ap.add_argument("--review", default=str(REPO / "content/review/cities-ar-review.tsv"), help="'' to skip")
    a = ap.parse_args()

    src = json.loads((HERE / "geonames-sources.json").read_text())
    d = Path(a.dir)
    d.mkdir(parents=True, exist_ok=True)
    need = [f"{a.variant}.zip", "alternateNamesV2.zip", "IQ.zip", "SY.zip", "BH.zip"]
    paths = {}
    for n in need:
        spec = src["files"][n]
        paths[n] = ensure(d, n, spec, a.download, not a.update_pins)
        if a.update_pins:
            spec["sha256"], spec["bytes"] = sha256_file(paths[n]), paths[n].stat().st_size
    if a.update_pins:
        (HERE / "geonames-sources.json").write_text(json.dumps(src, indent=1, ensure_ascii=False) + "\n")

    places = json.loads((HERE / "legacy-places.json").read_text())
    gmap = json.loads((HERE / "legacy-geoname-map.json").read_text())

    # ---- base rows
    rows = {}
    for p in read_rows(paths[f"{a.variant}.zip"], f"{a.variant}.txt"):
        rows[int(p[0])] = p
    base_count = len(rows)
    for sup in gmap["supplements"]:
        found = False
        for p in read_rows(paths[f"{sup['country']}.zip"], f"{sup['country']}.txt"):
            if int(p[0]) == sup["id"]:
                rows[sup["id"]] = p
                found = True
                break
        if not found:
            sys.exit(f"supplement {sup['id']} not found in {sup['country']}.txt")

    # ---- old curated Arabic spellings by GeoNames id
    legacy_ar = {}  # id -> (old name, ar)
    old = {}
    for c in places["cities"]:
        old.setdefault(c["name"], c["nameAr"])
    for z, c in places["timezoneTable"].items():
        old.setdefault(c["name"], c["nameAr"])
    old.setdefault(places["globalFallback"]["name"], places["globalFallback"]["nameAr"])
    for name, gid in gmap["names"].items():
        if gid not in rows:
            sys.exit(f"mapped id {gid} ({name}) not in the city file")
        legacy_ar.setdefault(gid, (name, old[name]))
    # the old city list has priority over the timezone-table spelling (النجف الأشرف vs النجف) when both name one place
    for c in places["cities"]:
        gid = gmap["names"][c["name"]]
        legacy_ar[gid] = (c["name"], c["nameAr"])

    # ---- GeoNames Arabic alternates
    want = set(rows)
    best = {}  # id -> (rank tuple, name)
    n_alt = 0
    n_rejected = 0
    with zipfile.ZipFile(paths["alternateNamesV2.zip"]) as z, z.open("alternateNamesV2.txt") as f:
        for line in io.TextIOWrapper(f, encoding="utf-8", newline=""):
            p = line.rstrip("\n").split("\t")
            if len(p) < 8 or p[2] != "ar":
                continue
            gid = int(p[1])
            if gid not in want or p[6] == "1" or p[7] == "1" or not ARABIC.search(p[3]):
                continue
            n_alt += 1
            nm = unicodedata.normalize("NFKC", p[3])  # presentation forms (U+FE70..FEFF) -> base letters
            nm = BIDI_MARKS.sub("", nm)
            nm = TASHKEEL.sub("", nm).strip(" ,\u060c")  # place names are shown without vowel marks; no stray commas
            if not nm or not ALLOWED_AR.match(nm) or not ARABIC.search(nm):
                n_rejected += 1
                continue
            rank = (1 if PERSIAN_ONLY.search(nm) else 0, 0 if p[4] == "1" else 1, 1 if p[5] == "1" else 0, int(p[0]))
            if gid not in best or rank < best[gid][0]:
                best[gid] = (rank, nm)

    # ---- assemble
    zones = sorted({p[17] for p in rows.values()})
    zidx = {z: i for i, z in enumerate(zones)}
    out_rows, review = [], []
    ar_src = {"legacy": 0, "geonames": 0, "none": 0, "geonamesWithPersianLetters": 0}
    for gid, p in rows.items():
        gn_ar = best.get(gid, (None, None))[1]
        if gid in legacy_ar:
            ar = legacy_ar[gid][1]
            ar_src["legacy"] += 1
            if gn_ar != ar:
                review.append((gid, p[2], legacy_ar[gid][0], ar, gn_ar or ""))
        elif gn_ar:
            ar = gn_ar
            ar_src["geonames"] += 1
            if PERSIAN_ONLY.search(ar):
                ar_src["geonamesWithPersianLetters"] += 1
        else:
            ar = None
            ar_src["none"] += 1
        out_rows.append([gid, p[2], ar, p[8], float(p[4]), float(p[5]), zidx[p[17]], int(p[14] or 0)])
    out_rows.sort(key=lambda r: (-r[7], r[0]))

    ids = {r[0] for r in out_rows}
    shortcuts = []
    for pr in places["presets"]:
        if pr["id"] == "custom":
            continue  # the "enter coordinates" entry is a UI action, not a place
        gid = gmap["presets"][pr["id"]]
        if gid not in ids:
            sys.exit(f"preset {pr['id']} -> {gid} missing")
        shortcuts.append({"id": pr["id"], "ar": pr["nameAr"], "city": gid})
    zone_defaults = {}
    for z, c in places["timezoneTable"].items():
        zone_defaults[z] = gmap["names"][c["name"]]
    fb = gmap["names"][places["globalFallback"]["name"]]

    meta = {
        "schema": "mithnah-cities/1",
        "generator": "tools/content/build-cities.py",
        "source": {
            "name": "GeoNames",
            "dump": a.variant,
            "retrieved": src["retrieved"],
            "files": {n: {k: src["files"][n][k] for k in ("url", "sha256", "bytes", "lastModified")} for n in need},
            "supplements": gmap["supplements"],
        },
        "licence": src["licence"],
        "arabicNameRule": "legacy curated spelling for places the old app knew; else GeoNames alternate name isolanguage=ar (Arabic script, not historic/colloquial, tashkeel removed; names without Persian-only letters first, then preferred, then not short, then oldest); else null. Only Arabic-script names are accepted (NFKC, bidi marks removed; Latin/Cyrillic/Thai/Bengali/Devanagari text rejected)",
        "displayRule": "UI shows ar when it is not null, else name (phase 2 ruling 9); reference implementation tools/content/cityname.py",
        "searchRule": "a query matches a city when each query token is a substring of the folded Arabic name, the folded English name, or the folded Arabic label of a shortcut that points at the city (fold.py + cityname.py); reference vectors tests/data/city_search_vectors.json",
        "columns": COLUMNS,
        "columnNotes": {"name": "GeoNames asciiname", "zone": "index into zones", "pop": "GeoNames population (0 = unknown)", "lat/lng": "decimal degrees, as in GeoNames"},
        "count": len(out_rows),
        "arabicNameSources": ar_src,
        "zones": zones,
        "shortcuts": shortcuts,
        "zoneDefaults": {"note": "old timezone-table.js: IANA zone -> representative city id (used when only the zone is known)", "fallback": fb, "zones": dict(sorted(zone_defaults.items()))},
    }
    head = json.dumps(meta, ensure_ascii=False, indent=1)
    assert head.endswith("\n}")
    text = head[:-2] + ',\n "cities": [\n' + ",\n".join(json.dumps(r, ensure_ascii=False, separators=(",", ":")) for r in out_rows) + "\n ]\n}\n"
    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_text(text, encoding="utf-8")
    print(f"{a.variant}: base {base_count} + {len(gmap['supplements'])} supplements -> {len(out_rows)} cities, {len(zones)} zones, "
          f"{len(text.encode('utf-8'))} bytes; arabic: {ar_src}; arabic alt rows used {n_alt}, rejected (mixed script / not Arabic): {n_rejected}")
    if a.review:
        Path(a.review).parent.mkdir(parents=True, exist_ok=True)
        with open(a.review, "w", encoding="utf-8", newline="") as f:
            w = csv.writer(f, delimiter="\t", lineterminator="\n")
            w.writerow(["geonameId", "geonamesAscii", "oldName", "arabicUsed(old)", "geonamesArabic"])
            for r in sorted(review, key=lambda r: r[0]):
                w.writerow(r)
        print(f"wrote {a.review} ({len(review)} places where the old spelling differs from GeoNames or GeoNames has none)")


if __name__ == "__main__":
    main()
