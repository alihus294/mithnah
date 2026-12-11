#!/usr/bin/env python3
"""Compile the bundled TZif files (content/tz/) from official IANA tzdata with zic.

    python3 tools/content/build-tz.py                       # tzdata 2026e (the version the golden fixtures use)
    python3 tools/content/build-tz.py --version 2026f --out /tmp/tz-2026f
    python3 tools/content/build-tz.py --check               # rebuild into a temp dir, compare with content/tz/, exit 1 on a difference

What it does
  1. Fetches tzdata<ver>.tar.gz and tzcode<ver>.tar.gz from https://data.iana.org/time-zones/releases/ (or uses the
     cache dir) and refuses to continue unless both SHA-256 match the pins in PINS below.
  2. Builds zic from that tzcode inside a docker image (default: mithnah-qt, which has gcc + make) and compiles
     africa antarctica asia australasia europe northamerica southamerica etcetera backward with
     `zic -b fat -L /dev/null`. (fat: the table lists every transition up to 2037, so a reader that has not
     implemented the POSIX footer still gets 2026..2037 right; the footer is present as well.)
  3. Copies as REAL FILES (no symlinks) every zone needed: all zones used by content/data/cities.json, every zone in
     tests/golden/tz-offsets.json, every zone key of the old timezone-table.js (tools/content/legacy-places.json) and UTC.
  4. Writes content/tz/manifest.json (tzdata version, tarball hashes, zic version, flags, per-file SHA-256 and size).

Only official upstream data is used. The only network access is the two tarball downloads (skipped when cached).
"""
import argparse, hashlib, json, os, shutil, subprocess, sys, tarfile, tempfile, urllib.request
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
BASE_URL = "https://data.iana.org/time-zones/releases/"
PINS = {
    # version: (tzdata sha256, tzcode sha256) -- recorded when first downloaded, 2026-12-11
    "2026e": ("b26882805f26aac59d5b222978e6580484b834ccdc98be89df2f05a6dc53a652",
              "cc3d27ca2a0d8399504551b920970d80af83bfb9c216e8082a15491921935d54"),
    "2026f": ("01b4a91cec5167ed48c11e8ab78f2048cead78ce94b0cafcad0ae8c5a3044d3d",
              "5a18da01393679ef2559214dc687563f7f3d05691f6f58b7fbc0166f3e796cd6"),
}
SOURCES = "africa antarctica asia australasia europe northamerica southamerica etcetera backward".split()
ZIC_FLAGS = ["-b", "fat", "-L", "/dev/null"]


def sha256_file(p):
    h = hashlib.sha256()
    with open(p, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fetch(name, want, cache):
    cache.mkdir(parents=True, exist_ok=True)
    dest = cache / name
    if not dest.exists():
        url = BASE_URL + name
        print(f"download {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "mithnah-build-tz"})
        with urllib.request.urlopen(req, timeout=60) as r, open(dest, "wb") as f:
            shutil.copyfileobj(r, f)
    got = sha256_file(dest)
    if got != want:
        sys.exit(f"SHA-256 mismatch for {name}: got {got}, pinned {want}")
    return dest


def needed_zones(cities_path, golden_path, places_path):
    zones = {"UTC"}
    src = {}
    if golden_path.exists():
        for z in json.loads(golden_path.read_text())["zones"]:
            zones.add(z["zone"]); src.setdefault(z["zone"], set()).add("golden")
    if places_path.exists():
        for z in json.loads(places_path.read_text())["timezoneTable"]:
            zones.add(z); src.setdefault(z, set()).add("legacy-table")
    if cities_path and cities_path.exists():
        c = json.loads(cities_path.read_text())
        for z in c["zones"]:
            zones.add(z); src.setdefault(z, set()).add("cities")
    return sorted(zones), src


def build(version, cache, image, workdir):
    tzdata = fetch(f"tzdata{version}.tar.gz", PINS[version][0], cache)
    tzcode = fetch(f"tzcode{version}.tar.gz", PINS[version][1], cache)
    for name, tb in (("data", tzdata), ("code", tzcode)):
        d = workdir / name
        d.mkdir()
        with tarfile.open(tb) as t:
            for m in t.getmembers():  # refuse path tricks
                if m.name.startswith("/") or ".." in Path(m.name).parts or not (m.isfile() or m.isdir()):
                    sys.exit(f"unsafe member in {tb.name}: {m.name}")
            t.extractall(d)
    out = workdir / "out"
    out.mkdir()
    script = (
        "set -e; cd /w/code && make -o version zic >/dev/null && ./zic --version && "
        f"cd /w/data && /w/code/zic {' '.join(ZIC_FLAGS)} -d /w/out {' '.join(SOURCES)}"
    )
    cmd = ["docker", "run", "--rm", "--user", f"{os.getuid()}:{os.getgid()}", "-v", f"{workdir}:/w", image, "sh", "-c", script]
    r = subprocess.run(cmd, capture_output=True, text=True)
    sys.stdout.write(r.stdout[-2000:]); sys.stderr.write(r.stderr[-4000:])
    if r.returncode:
        sys.exit("zic build failed")
    zic_version = r.stdout.strip().splitlines()[0]
    return out, zic_version, sha256_file(tzdata), sha256_file(tzcode)


def collect(out_dir, zones):
    files, missing = {}, []
    for z in zones:
        p = out_dir / z
        if not p.is_file():
            missing.append(z); continue
        files[z] = p.read_bytes()  # follows links: real bytes
        if files[z][:4] != b"TZif":
            sys.exit(f"{z}: not TZif")
    if missing:
        sys.exit("zones missing from tzdata build: " + ", ".join(missing))
    return files


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", default="2026e")
    ap.add_argument("--cache", default=os.environ.get("MITHNAH_TZ_CACHE", str(Path.home() / ".cache" / "mithnah" / "tz")))
    ap.add_argument("--image", default="mithnah-qt")
    ap.add_argument("--cities", default=str(REPO / "content/data/cities.json"))
    ap.add_argument("--golden", default=str(REPO / "tests/golden/tz-offsets.json"))
    ap.add_argument("--places", default=str(REPO / "tools/content/legacy-places.json"))
    ap.add_argument("--out", default=str(REPO / "content/tz"))
    ap.add_argument("--check", action="store_true", help="rebuild and compare with --out, write nothing")
    a = ap.parse_args()
    if a.version not in PINS:
        sys.exit(f"no pinned hashes for {a.version}; add them to PINS after verifying the download")

    zones, why = needed_zones(Path(a.cities), Path(a.golden), Path(a.places))
    with tempfile.TemporaryDirectory(prefix="mithnah-tz-") as td:
        work = Path(td)
        out_dir, zic_version, h_data, h_code = build(a.version, Path(a.cache), a.image, work)
        files = collect(out_dir, zones)

    manifest = {
        "schema": "mithnah-tz-manifest/1",
        "generator": "tools/content/build-tz.py",
        "tzdata": {"version": a.version, "url": f"{BASE_URL}tzdata{a.version}.tar.gz", "sha256": h_data},
        "tzcode": {"version": a.version, "url": f"{BASE_URL}tzcode{a.version}.tar.gz", "sha256": h_code},
        "zic": {"version": zic_version, "flags": ZIC_FLAGS, "sources": SOURCES, "image": a.image},
        "format": "TZif v2+ (RFC 8536), 'fat' (explicit transitions to 2037) plus the POSIX TZ footer",
        "zoneCount": len(files),
        "totalBytes": sum(len(b) for b in files.values()),
        "zones": {z: {"sha256": hashlib.sha256(b).hexdigest(), "bytes": len(b)} for z, b in files.items()},
    }
    mtext = json.dumps(manifest, indent=1, sort_keys=False) + "\n"
    out = Path(a.out)
    if a.check:
        bad = 0
        if not (out / "manifest.json").exists() or (out / "manifest.json").read_text() != mtext:
            print("DIFF manifest.json"); bad += 1
        for z, b in files.items():
            if not (out / z).exists() or (out / z).read_bytes() != b:
                print("DIFF", z); bad += 1
        sys.exit(1 if bad else 0)
    # replace the previous set of zone files, never touch anything else
    if (out / "manifest.json").exists():
        for z in json.loads((out / "manifest.json").read_text()).get("zones", {}):
            p = out / z
            if p.exists():
                p.unlink()
    for z, b in files.items():
        p = out / z
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_bytes(b)
    (out / "manifest.json").write_text(mtext)
    print(f"wrote {len(files)} zones, {manifest['totalBytes']} bytes, tzdata {a.version}, {zic_version}")


if __name__ == "__main__":
    main()
