#!/usr/bin/env python3
"""Build content/data/countries-ar.json: the Arabic names of the countries, from Unicode CLDR (ruling 152).

    python3 tools/content/build-countries.py --dir <folder with the pinned files>
    python3 tools/content/build-countries.py --dir <folder> --download     # fetch missing files from the pinned unicode-org URLs
    python3 tools/content/build-countries.py --dir <folder> --check        # compare with the committed file, write nothing

Input (official CLDR files, URL and SHA-256 pinned in tools/content/cldr-sources.json; any other bytes are refused):
  territories.json   cldr-json 46.0.0, cldr-localenames-full/main/ar: the territory display names in Arabic
The licence text (Unicode License V3) is kept verbatim in tools/content/cldr/LICENSE.

Rules:
  - a key is a country when it is exactly two capital letters (ISO 3166-1 alpha-2, plus CLDR's exceptional codes); numeric regions (continents),
    "-alt-" variants and the pseudo-territories ZZ XA XB QO EU UN EZ are left out;
  - the plain (default) name is used, never an "alt" form;
  - every name must be Arabic script, spaces, and ( ) - ' (the bundled font draws it: glyph_coverage.py checks the file too);
  - every country code used by content/data/cities.json must have a name, or the build fails (so the app never prints a code).
The app reads this file at run time (shell::place::countryNameAr); an unknown code gives an empty name and the caller hides the country line.
"""
import argparse, hashlib, json, os, re, sys, urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
HERE = REPO / "tools" / "content"
PSEUDO = {"ZZ", "XA", "XB", "QO", "EU", "UN", "EZ"}
ARABIC_NAME = re.compile(r"^[؀-ۿݐ-ݿࢠ-ࣿ ‌().'\-]+$")
CODE = re.compile(r"^[A-Z]{2}$")


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def fetch(dirp, name, spec, download):
    p = dirp / name
    if not p.exists():
        if not download:
            sys.exit(f"missing {p} (use --download to fetch {spec['url']})")
        print("download", spec["url"], flush=True)
        req = urllib.request.Request(spec["url"], headers={"User-Agent": "mithnah-build-countries"})
        with urllib.request.urlopen(req, timeout=60) as r:
            p.write_bytes(r.read())
    got = sha256_bytes(p.read_bytes())
    if got != spec["sha256"]:
        sys.exit(f"SHA-256 mismatch for {name}: got {got}, pinned {spec['sha256']}")
    return p


def build(territories_path):
    doc = json.loads(territories_path.read_text(encoding="utf-8"))
    terr = doc["main"]["ar"]["localeDisplayNames"]["territories"]
    names = {}
    for k, v in terr.items():
        if not CODE.match(k) or k in PSEUDO:
            continue
        v = v.strip()
        if not ARABIC_NAME.match(v):
            sys.exit(f"{k}: name {v!r} is not Arabic script")
        names[k] = v
    return dict(sorted(names.items()))


def cities_countries():
    doc = json.loads((REPO / "content/data/cities.json").read_text(encoding="utf-8"))
    col = doc["columns"].index("cc")
    return {row[col] for row in doc["cities"]}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--dir", default=os.environ.get("MITHNAH_CLDR_DIR", str(Path.home() / ".cache" / "mithnah" / "cldr")))
    ap.add_argument("--download", action="store_true")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--out", default=str(REPO / "content/data/countries-ar.json"))
    a = ap.parse_args()

    src = json.loads((HERE / "cldr-sources.json").read_text(encoding="utf-8"))
    d = Path(a.dir)
    d.mkdir(parents=True, exist_ok=True)
    tpath = fetch(d, "territories.json", src["files"]["territories.json"], a.download)
    lic = fetch(d, "LICENSE", src["files"]["LICENSE"], a.download)
    if lic.read_bytes() != (HERE / "cldr" / "LICENSE").read_bytes():
        sys.exit("tools/content/cldr/LICENSE differs from the pinned upstream licence text")

    names = build(tpath)
    missing = sorted(c for c in cities_countries() if c not in names)
    if missing:
        sys.exit("country codes of cities.json without an Arabic name: " + " ".join(missing))

    out = {
        "schema": "mithnah-data-countries/1",
        "generator": "tools/content/build-countries.py",
        "source": {
            "name": "Unicode CLDR 46.0, cldr-localenames-full/main/ar/territories.json",
            "url": src["files"]["territories.json"]["url"],
            "sha256": src["files"]["territories.json"]["sha256"],
        },
        "licence": {
            "name": src["licence"]["name"],
            "text": "tools/content/cldr/LICENSE",
            "sha256": src["licence"]["sha256"],
            "attribution": src["licence"]["attribution"],
        },
        "note": "ISO 3166-1 alpha-2 code -> Arabic name. A code that is not here has no name: the UI hides the country line, it never shows the code.",
        "count": len(names),
        "names": names,
    }
    text = json.dumps(out, indent=1, ensure_ascii=False) + "\n"
    outp = Path(a.out)
    if a.check:
        if not outp.exists() or outp.read_text(encoding="utf-8") != text:
            sys.exit(f"{outp} is not what the generator produces")
        print("countries-ar.json is up to date")
        return
    outp.write_text(text, encoding="utf-8")
    print(f"wrote {outp} ({len(names)} countries)")


if __name__ == "__main__":
    main()
