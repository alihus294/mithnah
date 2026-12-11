import importlib.util
import unittest

import _path  # noqa: F401
import deckio as D

D1, D2, D4 = "١", "٢", "٤"
# Normative cases of spikes/arabic/transform.py (work order 0a-2), copied here so the
# tests do not depend on a spike directory.
CASES = [
    ("single mark after a digit", "ض" + D1 + "ۚ", "ضۚ" + D1),
    ("two marks keep their order", "ن" + D1 + "ۖۗ", "نۖۗ" + D1),
    ("three marks then an ayah sign", "م" + D4 + "ۖۛۚ۝۴۴",
     "مۖۛۚ" + D4 + "۝۴۴"),
    ("multi digit number moves as a unit", "م" + D1 + D2 + "ۚ", "مۚ" + D1 + D2),
    ("mark after a non-final digit", "م" + D1 + "ۚ" + D2, "مۚ" + D1 + D2),
    ("mark before the digit untouched", "مۚ" + D1, "مۚ" + D1),
    ("ASCII digit", "a1ۗ", "aۗ1"),
    ("extended digit", "م۵ۘ", "مۘ۵"),
    ("U+0615 not waqf", "م" + D1 + "ؕ", "م" + D1 + "ؕ"),
    ("U+06EB not waqf", "م" + D1 + "۫", "م" + D1 + "۫"),
    ("only the leading waqf run moves", "م" + D1 + "ۙ۬", "مۙ" + D1 + "۬"),
    ("non-waqf mark first: nothing moves", "م" + D1 + "۬ۚ", "م" + D1 + "۬ۚ"),
    ("two numbers", "أ" + D1 + "ۚ ب" + D2 + "ۖ", "أۚ" + D1 + " بۖ" + D2),
    ("range end U+06DC", "م" + D1 + "ۜ", "مۜ" + D1),
    ("U+06DD is not a mark", "م" + D1 + "۝", "م" + D1 + "۝"),
    ("no digit", "بِسْمِۚ", "بِسْمِۚ"),
    ("empty", "", ""),
    ("only a number", D1, D1),
]


class WaqfTests(unittest.TestCase):
    def test_cases(self):
        for name, src, want in CASES:
            with self.subTest(name):
                got = D.waqf_transform(src)
                self.assertEqual(got, want)
                self.assertEqual(D.waqf_transform(got), got, "idempotent")
                self.assertEqual(sorted(got), sorted(src), "code point multiset unchanged")

    def test_occurrences_offsets(self):
        t = "م" + D1 + "ۙ۬ x"
        (o,) = D.waqf_occurrences(t)
        self.assertEqual((o["start"], o["end"], o["digits"], o["moved"], o["tail"]),
                         (1, 3, D1, "ۙ", "۬"))

    def test_matches_spike_when_present(self):
        spec = D.REPO / "spikes" / "arabic" / "transform.py"
        if not spec.exists():
            self.skipTest("spikes/arabic/transform.py not present")
        s = importlib.util.spec_from_file_location("spike_transform", str(spec))
        m = importlib.util.module_from_spec(s)
        s.loader.exec_module(m)
        n = 0
        for p in D.deck_files(D.DECKS_DIR):
            for _, _, t in D.iter_text(D.load_deck(p)):
                self.assertEqual(D.waqf_transform(t), m.transform(t), p.name)
                n += 1
        self.assertGreater(n, 20000)


if __name__ == "__main__":
    unittest.main()
