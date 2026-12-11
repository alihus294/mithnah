import shutil
import unittest

import _path  # noqa: F401
import deckio as D
import migrate


class MigrateTests(unittest.TestCase):
    def test_only_two_heh_letters_mapped(self):
        s = "ھہیۃۂےٲهة"
        self.assertEqual(migrate.map_heh(s), "ههیۃۂےٲهة")

    def test_yeh_untouched_and_counted_in_notes(self):
        src = {"id": "t", "title": "ی", "source": "s", "fiqh": "shia",
               "slides": [{"kind": "title", "ar": "ی"}, {"kind": "text", "ar": "ھیہ"}]}
        ((cat, deck, inc),) = migrate.build([("dua", "t", "x.json", src)])
        self.assertEqual(deck["slides"][1]["ar"], "هیه")
        self.assertEqual(deck["title"], "ی")
        self.assertEqual(list(deck)[-1], "slides")
        self.assertEqual(deck["review"]["reviewed"], False)
        self.assertTrue(any("2 x U+06BE/U+06C1" in n for n in deck["review"]["notes"]))
        self.assertTrue(any("3 occurrences" in n for n in deck["review"]["notes"]))
        self.assertNotIn("hidden", deck)

    def test_incomplete_rules(self):
        def deck(i, last):
            return {"id": i, "title": "t", "source": "s", "fiqh": "shia",
                    "slides": [{"kind": "title", "ar": "t"}, {"kind": "text", "ar": last}]}
        out = migrate.build([("ziyarah", "z", "x", deck("z", "abc…")),
                             ("taqib", "asr", "x", deck("asr", "abc")),
                             ("dua", "d", "x", deck("d", "abc .....")),
                             ("dua", "e", "x", deck("e", "abc."))])
        by = {d["id"]: (d.get("hidden"), inc) for _, d, inc in out}
        self.assertTrue(by["z"][0])
        self.assertTrue(by["asr"][0])
        self.assertIsNone(by["d"][0])          # dot run: flagged for review, not hidden
        self.assertEqual(by["d"][1][0], False)
        self.assertIsNone(by["e"][1])

    def test_waqf_not_applied_by_migration(self):
        src = {"id": "t", "title": "t", "source": "s", "fiqh": "shia",
               "slides": [{"kind": "title", "ar": "t"}, {"kind": "text", "ar": "م١ۚ"}]}
        ((_, deck, _),) = migrate.build([("dua", "t", "x", src)])
        self.assertEqual(deck["slides"][1]["ar"], "م١ۚ")

    def test_committed_decks_equal_fresh_migration(self):
        if shutil.which("node") is None:
            self.skipTest("node not available")
        items = migrate.load_sources()
        self.assertEqual(len(items), 560)
        for _, d, _ in migrate.build(items):
            self.assertEqual((D.DECKS_DIR / (d["id"] + ".json")).read_bytes(), D.dump_deck(d), d["id"])

    def test_histogram_check_passes(self):
        if shutil.which("node") is None:
            self.skipTest("node not available")
        self.assertTrue(migrate.check_histogram(migrate.load_sources(), D.DECKS_DIR))


if __name__ == "__main__":
    unittest.main()
