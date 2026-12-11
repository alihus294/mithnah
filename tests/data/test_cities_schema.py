"""Schema + provenance + sanity tests for content/data/cities.json (offline; reads only committed files).

Run:  python3 -m unittest discover -s tests/data -p 'test_*.py' -v
"""
import json
import math
import re
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
C = json.loads((REPO / "content/data/cities.json").read_text(encoding="utf-8"))
MAN = json.loads((REPO / "content/tz/manifest.json").read_text())
PLACES = json.loads((REPO / "tools/content/legacy-places.json").read_text(encoding="utf-8"))
GMAP = json.loads((REPO / "tools/content/legacy-geoname-map.json").read_text(encoding="utf-8"))
ARABIC = re.compile(r"[؀-ۿݐ-ݿࢠ-ࣿﭐ-﷿ﹰ-﻿]")
TASHKEEL = re.compile(r"[ً-ٰٟۖ-ۭـ]")
BY_ID = {r[0]: r for r in C["cities"]}


def km(a, b):
    la1, lo1, la2, lo2 = a[0], a[1], b[0], b[1]
    return math.hypot((la2 - la1) * 111, (lo2 - lo1) * 111 * math.cos(math.radians((la1 + la2) / 2)))


class CitiesSchema(unittest.TestCase):
    def test_header(self):
        self.assertEqual(C["schema"], "mithnah-cities/1")
        self.assertEqual(C["columns"], ["id", "name", "ar", "cc", "lat", "lng", "zone", "pop"])
        self.assertEqual(C["count"], len(C["cities"]))
        self.assertGreater(C["count"], 30000)
        self.assertEqual(C["zones"], sorted(set(C["zones"])), "zones sorted and unique")
        self.assertIn("CC BY 4.0", C["licence"]["name"])
        self.assertIn("GeoNames", C["licence"]["attribution"])
        self.assertTrue(C["licence"]["url"].startswith("https://creativecommons.org/licenses/by/4.0"))
        for n, f in C["source"]["files"].items():
            self.assertRegex(f["sha256"], r"^[0-9a-f]{64}$", n)
            self.assertTrue(f["url"].startswith("https://download.geonames.org/export/dump/"), n)
            self.assertGreater(f["bytes"], 0)
        self.assertEqual(C["source"]["dump"], "cities15000")

    def test_rows(self):
        seen = set()
        last = None
        nz = len(C["zones"])
        for r in C["cities"]:
            self.assertEqual(len(r), 8, r)
            i, name, ar, cc, lat, lng, z, pop = r
            self.assertIs(type(i), int)
            self.assertNotIn(i, seen)
            seen.add(i)
            self.assertTrue(isinstance(name, str) and name.strip() == name and name, r)
            if ar is not None:
                self.assertTrue(isinstance(ar, str) and ar.strip() == ar and ARABIC.search(ar), r)
            self.assertRegex(cc, r"^[A-Z]{2}$", r)
            self.assertTrue(isinstance(lat, (int, float)) and -90 <= lat <= 90, r)
            self.assertTrue(isinstance(lng, (int, float)) and -180 <= lng <= 180, r)
            self.assertIs(type(z), int)
            self.assertTrue(0 <= z < nz, r)
            self.assertTrue(type(pop) is int and pop >= 0, r)
            key = (-pop, i)
            if last is not None:
                self.assertLessEqual(last, key, "sorted by population desc, id asc")
            last = key

    def test_geonames_arabic_has_no_vowel_marks(self):
        legacy_ids = set(GMAP["names"].values())
        for r in C["cities"]:
            if r[2] is not None and r[0] not in legacy_ids:
                self.assertIsNone(TASHKEEL.search(r[2]), r)

    def test_arabic_coverage_counts(self):
        s = C["arabicNameSources"]
        self.assertEqual(s["legacy"] + s["geonames"] + s["none"], C["count"])
        self.assertEqual(sum(1 for r in C["cities"] if r[2] is None), s["none"])
        self.assertGreater(s["legacy"], 120)

    def test_every_zone_has_a_tzif_file(self):
        for z in C["zones"]:
            self.assertIn(z, MAN["zones"], z)
            self.assertTrue((REPO / "content/tz" / z).is_file(), z)
        used = {r[6] for r in C["cities"]}
        self.assertEqual(used, set(range(len(C["zones"]))), "no unused zone in the table")

    def test_shortcuts(self):
        self.assertEqual(len(C["shortcuts"]), 16)
        for s in C["shortcuts"]:
            self.assertEqual(set(s), {"id", "ar", "city"})
            self.assertIn(s["city"], BY_ID, s)
        self.assertEqual([s["ar"] for s in C["shortcuts"]][:3], ["النجف", "كربلاء", "الكاظمية"])
        # the shortcut must point at (nearly) the place the old preset named
        olds = {p["id"]: p for p in PLACES["presets"] if p["id"] != "custom"}
        for s in C["shortcuts"]:
            row = BY_ID[s["city"]]
            self.assertLess(km((olds[s["id"]]["lat"], olds[s["id"]]["lng"]), (row[4], row[5])), 40, s["id"])

    def test_zone_defaults(self):
        zd = C["zoneDefaults"]
        self.assertIn(zd["fallback"], BY_ID)
        self.assertEqual(BY_ID[zd["fallback"]][1], "Najaf")
        self.assertEqual(len(zd["zones"]), 55)
        for z, cid in zd["zones"].items():
            self.assertIn(cid, BY_ID, z)
            self.assertIn(z, MAN["zones"], z)

    def test_old_wrong_coordinates_come_from_geonames(self):
        want = {  # old name -> (expected GeoNames ascii name, rough true position, old coordinates)
            "Karaj": ("Karaj", (35.83, 50.99)),
            "Tyre (Sour)": ("Tyre", (33.27, 35.19)),
            "Hail": ("Ha'il", (27.52, 41.69)),
            "Kerman": ("Kerman", (30.28, 57.08)),
            "Ahvaz": ("Ahvaz", (31.32, 48.68)),
        }
        old = {c["name"]: c for c in PLACES["cities"]}
        ids = set()
        for oname, (gname, truth) in want.items():
            row = BY_ID[GMAP["names"][oname]]
            ids.add(row[0])
            self.assertEqual(row[1], gname)
            self.assertLess(km(truth, (row[4], row[5])), 5, oname)
            self.assertGreater(km((old[oname]["lat"], old[oname]["lng"]), (row[4], row[5])), 25, f"{oname}: new coordinates must differ from the old wrong ones")
        self.assertEqual(len(ids), 5, "five distinct places")
        # Karaj must not be Tehran, Hail must not be Tabuk
        self.assertNotEqual(GMAP["names"]["Karaj"], GMAP["names"]["Tehran"])
        self.assertNotEqual(GMAP["names"]["Hail"], GMAP["names"]["Tabuk"])

    def test_legacy_names_kept(self):
        for c in PLACES["cities"]:
            row = BY_ID[GMAP["names"][c["name"]]]
            self.assertEqual(row[2], c["nameAr"], c["name"])
            self.assertEqual(row[3], {"PS": "IL"}.get(c["country"], c["country"]) if c["name"] == "Al-Quds" else c["country"], c["name"])

    def test_known_places(self):
        najaf = BY_ID[98860]
        self.assertEqual((najaf[1], najaf[3], C["zones"][najaf[6]]), ("Najaf", "IQ", "Asia/Baghdad"))
        self.assertEqual(C["zones"][BY_ID[99172][6]], "Asia/Baghdad")  # Kadhimiya supplement
        self.assertEqual(C["zones"][BY_ID[290385][6]], "Asia/Bahrain")  # Diraz supplement

    def test_size_budget(self):
        size = (REPO / "content/data/cities.json").stat().st_size
        self.assertLess(size, 3_000_000, size)


if __name__ == "__main__":
    unittest.main()
