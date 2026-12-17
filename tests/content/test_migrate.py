import collections
import json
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
        self.assertIsNotNone(shutil.which("node"), "node is required to read the frozen legacy corpus (ziyarat.js, taqibat.js); a missing node fails, it never skips")
        items = migrate.load_sources()
        self.assertEqual(len(items), 560)
        for _, d, _ in migrate.build(items):
            self.assertEqual((D.DECKS_DIR / (d["id"] + ".json")).read_bytes(), D.dump_deck(d), d["id"])

    def test_histogram_check_passes(self):
        self.assertIsNotNone(shutil.which("node"), "node is required to read the frozen legacy corpus (ziyarat.js, taqibat.js); a missing node fails, it never skips")
        self.assertTrue(migrate.check_histogram(migrate.load_sources(), D.DECKS_DIR))


def src_deck(did, slides):
    return {"id": did, "title": "t", "source": "s", "fiqh": "shia", "slides": [{"kind": "title", "ar": "t"}] + slides}


class Ruling12Tests(unittest.TestCase):
    """Ruling 12: decorative-only lines are dropped and logged; an inline symbol without a glyph hides the deck."""
    HAVE = frozenset(range(0x20, 0x7F)) | set(range(0x0620, 0x0650))

    def build(self, decks, have=None):
        log = migrate.new_log()
        out = migrate.build([("dua", d["id"], "x.json", d) for d in decks], log, have or self.HAVE)
        return out, log

    def test_decorative_line_classification(self):
        for line in ("\u2735\u2735", "* * *", "\u2014", "\u2756 \u2756", "\u2735\u200d\u2735", "~~~", "\u2022", "+", "\u00a9"):
            self.assertTrue(migrate.is_decorative_line(line), repr(line))
        for line in ("", "   ", "\u2735 \u0627", "...", "\u06dd", "\ufdfd", "\u0663", "\u0627", "(", "\u060c", "\u06de", "a-b", "\u0627\u064e"):
            self.assertFalse(migrate.is_decorative_line(line), repr(line))

    def test_line_is_dropped_with_its_separator_and_logged(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u0627\u0628\n\u2735\u2735\u2735\n\u062c\u062f"}])
        ((_, deck, _),), log = self.build([d])
        self.assertEqual(deck["slides"][1]["ar"], "\u0627\u0628\n\u062c\u062f")
        self.assertEqual(len(log["dropped"]), 1)
        row = log["dropped"][0]
        self.assertEqual((row[0], row[1], row[2], row[3], row[4], row[5], row[6], row[7]),
                         ("a", "dua", 1, "ar", 1, "U+2735 U+2735 U+2735", "\u2735\u2735\u2735", "no"))
        self.assertEqual(+log["removed"], collections.Counter({"\u2735": 3, "\n": 1}))
        self.assertTrue(any("1 decorative-symbol line" in n for n in deck["review"]["notes"]))
        self.assertNotIn("hidden", deck)

    def test_first_and_last_line_and_two_in_a_row(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u2735\n\u0627\n* *\n\u2735"}])
        ((_, deck, _),), log = self.build([d])
        self.assertEqual(deck["slides"][1]["ar"], "\u0627")
        self.assertEqual(len(log["dropped"]), 3)
        self.assertEqual(+log["removed"], collections.Counter({"\u2735": 2, "*": 2, " ": 1, "\n": 3}))

    def test_slide_with_nothing_left_is_dropped(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u0627"}, {"kind": "section", "ar": "\u2735 \u2735", "heading": "h"}, {"kind": "text", "ar": "\u0628"}])
        ((_, deck, _),), log = self.build([d])
        self.assertEqual([s["ar"] for s in deck["slides"]], ["t", "\u0627", "\u0628"])
        self.assertEqual(log["dropped"][0][7], "yes")
        self.assertEqual(log["removed"]["h"], 1)           # the heading went with the slide, so the histogram check must allow it
        self.assertEqual(log["removed"]["\u2735"], 2)

    def test_title_slide_is_never_touched_and_clean_decks_are_unchanged(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u0627"}])
        d["slides"][0]["ar"] = "\u2735\u2735"
        ((_, deck, _),), log = self.build([d])
        self.assertEqual(deck["slides"][0]["ar"], "\u2735\u2735")
        self.assertEqual(log["dropped"], [])

    def test_inline_symbol_without_glyph_hides_the_deck(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u2735\u2735 \u0627\u0628"}, {"kind": "text", "ar": "\u0627"}])
        ((_, deck, inc),), log = self.build([d])
        self.assertIs(deck["hidden"], True)
        self.assertIsNone(inc)                                   # not an "incomplete" deck: its own reason
        self.assertEqual(deck["slides"][1]["ar"], "\u2735\u2735 \u0627\u0628")   # text never edited
        self.assertTrue(any("missing glyph" in n and "U+2735 x2" in n for n in deck["review"]["notes"]))
        self.assertEqual([(r[2], r[3], r[4], r[5]) for r in log["glyph"]], [(1, "ar", 0, "U+2735"), (1, "ar", 1, "U+2735")])

    def test_decorative_only_line_is_dropped_not_hidden_and_exempt_characters_do_not_hide(self):
        d = src_deck("a", [{"kind": "text", "ar": "\u0627\n\u2735\u2735\n\u0628\u200c"}])
        ((_, deck, _),), log = self.build([d])
        self.assertNotIn("hidden", deck)
        self.assertEqual(log["glyph"], [])

    def test_review_files_exist_even_when_empty(self):
        files = migrate.ruling12_files(migrate.new_log())
        self.assertEqual(set(files), {migrate.DROPPED_FILE, migrate.GLYPH_FILE})
        self.assertEqual(files[migrate.DROPPED_FILE].decode().count("\n"), 1)     # header only
        self.assertEqual((D.REVIEW_DIR / migrate.DROPPED_FILE).read_bytes(), files[migrate.DROPPED_FILE])   # nothing is dropped in the real corpus

    def test_samat_is_hidden_in_the_real_corpus(self):
        deck = D.load_deck(D.DECKS_DIR / "samat.json")
        self.assertIs(deck["hidden"], True)
        rows = (D.REVIEW_DIR / migrate.GLYPH_FILE).read_text(encoding="utf-8").splitlines()
        self.assertEqual(len(rows), 3)
        self.assertTrue(all(r.startswith("samat\tdua\t107\tar\t") and "U+2735" in r for r in rows[1:]))


if __name__ == "__main__":
    unittest.main()
