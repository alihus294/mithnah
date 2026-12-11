"""Phase 2 ruling 9 tests: display name, search keys, merge of the old Arabic names, packed size.

Run:  python3 -m unittest discover -s tests/data -p 'test_*.py' -v
"""
import json
import sys
import unittest
from pathlib import Path

REPO = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(REPO / "tools" / "content"))
import cityname  # noqa: E402
import cities_size  # noqa: E402

C = json.loads((REPO / "content/data/cities.json").read_text(encoding="utf-8"))
PLACES = json.loads((REPO / "tools/content/legacy-places.json").read_text(encoding="utf-8"))
GMAP = json.loads((REPO / "tools/content/legacy-geoname-map.json").read_text(encoding="utf-8"))
VEC = json.loads((Path(__file__).resolve().parent / "city_search_vectors.json").read_text(encoding="utf-8"))
BY_ID = {r[0]: r for r in C["cities"]}
LABELS = cityname.shortcut_labels(C)
KEYS = {r[0]: cityname.search_keys(r, LABELS.get(r[0], ())) for r in C["cities"]}


def find(query):
    toks = cityname.query_tokens(query)
    return {i for i, k in KEYS.items() if cityname.matches_tokens(toks, k)}


class DisplayAndSearch(unittest.TestCase):
    def test_vectors(self):
        for v in VEC["rows"]:
            with self.subTest(row=v["row"][1]):
                self.assertEqual(cityname.display_name(v["row"]), v["display"])
                self.assertEqual(cityname.search_keys(v["row"], v["labels"]), v["keys"])
        for q in VEC["queries"]:
            with self.subTest(q=q["q"]):
                got = sorted(v["row"][0] for v in VEC["rows"]
                             if cityname.matches(q["q"], cityname.search_keys(v["row"], v["labels"])))
                self.assertEqual(got, sorted(q["ids"]))

    def test_display_is_arabic_when_present_else_english(self):
        n_ar = 0
        for r in C["cities"]:
            d = cityname.display_name(r)
            self.assertTrue(d and d.strip() == d, r)
            self.assertEqual(d, r[2] if r[2] else r[1])
            n_ar += bool(r[2])
        self.assertEqual(n_ar, C["count"] - C["arabicNameSources"]["none"])

    def test_both_languages_search_every_city(self):
        for r in C["cities"][:250]:   # the most populous 250: the exact name finds the city
            self.assertIn(r[0], find(r[1]), r)
            if r[2]:
                self.assertIn(r[0], find(r[2]), r)

    def test_known_searches(self):
        self.assertIn(98860, find("najaf"))
        self.assertIn(98860, find("النجف"))
        self.assertIn(98860, find("نجف"))
        self.assertIn(109571, find("الأحساء"), "shortcut label finds Al Hufuf")
        self.assertIn(109571, find("الاحساء"))
        self.assertIn(109571, find("hufuf"))
        self.assertIn(94824, find("karbala"))
        self.assertIn(94824, find("كربلاء"))


class OldNamesMerged(unittest.TestCase):
    """The Arabic names of the three old sources are in the new table: src/main/location/cities.js,
    timezone-table.js and the SettingsOverlay presets (all extracted into tools/content/legacy-places.json)."""

    def test_cities_js_spellings_are_the_row_names(self):
        for c in PLACES["cities"]:
            row = BY_ID[GMAP["names"][c["name"]]]
            self.assertEqual(row[2], c["nameAr"], c["name"])

    def test_timezone_table_spellings(self):
        city_list_names = {c["name"] for c in PLACES["cities"]}
        superseded = []
        for z, c in PLACES["timezoneTable"].items():
            row = BY_ID[GMAP["names"][c["name"]]]
            if row[2] != c["nameAr"]:
                superseded.append((z, c["name"]))
                self.assertIn(c["name"], city_list_names, "only a city-list spelling may supersede")
            # either way the old spelling still finds the city
            self.assertIn(row[0], find(c["nameAr"]), (z, c["name"]))
        self.assertEqual(superseded, [("Asia/Baghdad", "Najaf")])   # النجف vs النجف الأشرف: the city list wins

    def test_presets_are_shortcut_labels_and_findable(self):
        olds = {p["id"]: p for p in PLACES["presets"] if p["id"] != "custom"}
        self.assertEqual(len(olds), 16)
        got = {s["id"]: s for s in C["shortcuts"]}
        self.assertEqual(set(got), set(olds))
        for pid, p in olds.items():
            self.assertEqual(got[pid]["ar"], p["nameAr"], pid)
            self.assertEqual(got[pid]["city"], GMAP["presets"][pid])
            self.assertIn(got[pid]["city"], find(p["nameAr"]), pid)

    def test_every_old_arabic_name_finds_its_city(self):
        n = 0
        for c in PLACES["cities"]:
            self.assertIn(GMAP["names"][c["name"]], find(c["nameAr"]), c["name"])
            n += 1
        self.assertEqual(n, 126)

    def test_global_fallback(self):
        fb = PLACES["globalFallback"]
        self.assertEqual(GMAP["names"][fb["name"]], C["zoneDefaults"]["fallback"])


class NameHygiene(unittest.TestCase):
    ALLOWED = set(" ‌().'-")

    def test_arabic_names_are_arabic_script_only(self):
        legacy = set(GMAP["names"].values())
        bad = []
        for r in C["cities"]:
            if not r[2] or r[0] in legacy:
                continue
            for ch in r[2]:
                o = ord(ch)
                if not (0x0600 <= o <= 0x06FF or 0x0750 <= o <= 0x077F or 0x08A0 <= o <= 0x08FF or ch in self.ALLOWED):
                    bad.append((r[0], r[2], hex(o)))
                    break
        self.assertEqual(bad, [])

    def test_no_bidi_marks_or_stray_commas(self):
        for r in C["cities"]:
            if r[2]:
                self.assertFalse(set(r[2]) & set("‎‏؜"), r)
                self.assertEqual(r[2].strip(" ,،"), r[2], r)


class PackedSize(unittest.TestCase):
    def test_packed_city_data_within_limit(self):
        m = cities_size.measure(REPO / "content/data/cities.json")
        print("cities packed size: %s (limit %d)" % (m, cities_size.LIMIT))
        self.assertLessEqual(m["packed"], cities_size.LIMIT)


if __name__ == "__main__":
    unittest.main()
