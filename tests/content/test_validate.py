import copy
import json
import tempfile
import unittest
from pathlib import Path

import _path  # noqa: F401
import deckio as D
import validate
from test_pack import mk


class ValidateTests(unittest.TestCase):
    def run_decks(self, decks, names=None):
        with tempfile.TemporaryDirectory() as td:
            for i, d in enumerate(decks):
                name = names[i] if names else d.get("id", "x%d" % i)
                (Path(td) / (name + ".json")).write_bytes(D.dump_deck(d))
            return validate.validate_dir(td)

    def test_good(self):
        errors, decks = self.run_decks([mk("a"), mk("b")])
        self.assertEqual((errors, len(decks)), ([], 2))

    def test_bad_kind(self):
        d = mk("a")
        d["slides"][1]["kind"] = "paragraph"
        errors, _ = self.run_decks([d])
        self.assertTrue(any("paragraph" in e for e in errors), errors)

    def test_all_legacy_kinds_accepted(self):
        d = mk("a")
        d["slides"] += [{"kind": k, "ar": "x"} for k in D.KINDS if k != "title"]
        self.assertEqual(self.run_decks([d])[0], [])

    def test_unknown_field_rejected(self):
        d = mk("a")
        d["slides"][1]["colour"] = "red"
        self.assertTrue(self.run_decks([d])[0])

    def test_id_must_match_filename_and_unique(self):
        errors, _ = self.run_decks([mk("a")], names=["zzz"])
        self.assertTrue(any("file name" in e for e in errors))

    def test_forbidden_persian_heh(self):
        errors, _ = self.run_decks([mk("a", "اھ")])
        self.assertTrue(any("U+06BE" in e for e in errors))
        errors, _ = self.run_decks([mk("a", "اہ")])
        self.assertTrue(any("U+06C1" in e for e in errors))

    def test_first_slide_must_be_title(self):
        d = mk("a")
        d["slides"][0]["kind"] = "text"
        self.assertTrue(any("title" in e for e in self.run_decks([d])[0]))

    def test_missing_review(self):
        d = mk("a")
        del d["review"]
        self.assertTrue(self.run_decks([d])[0])

    def test_real_corpus_is_560(self):
        errors, decks = validate.validate_dir(D.DECKS_DIR)
        self.assertEqual(errors, [])
        self.assertEqual(len(decks), 560)
        kinds = {s["kind"] for d in decks for s in d["slides"]}
        self.assertLessEqual(kinds, set(D.KINDS))


class AutoContentTests(unittest.TestCase):
    """Ruling 11: the auto-content tables may only name decks that exist, with the stated category."""
    def decks(self):
        a, b, c = mk("a"), mk("b"), mk("c")
        b["category"] = "ziyarah"
        c["hidden"] = True
        return [a, b, c]

    def data(self, **over):
        d = {"eventToDeck": {"ev": {"kind": "dua", "id": "a"}}, "weekdayFallback": {"0": {"kind": "ziyarah", "id": "b"}},
             "rules": {"ramadan": {"month": 9, "deck": {"kind": "dua", "id": "a"}}}}
        d.update(over)
        return d

    def test_ok(self):
        self.assertEqual(validate.check_auto_content(self.decks(), self.data()), ([], []))

    def test_missing_id_in_each_table(self):
        for sect, val in (("eventToDeck", {"ev": {"kind": "dua", "id": "nope"}}),
                          ("weekdayFallback", {"3": {"kind": "dua", "id": "nope"}})):
            errors, _ = validate.check_auto_content(self.decks(), self.data(**{sect: val}))
            self.assertTrue(any("'nope' does not exist" in e and sect in e for e in errors), errors)
        errors, _ = validate.check_auto_content(self.decks(), self.data(rules={"ramadan": {"month": 9, "deck": {"kind": "dua", "id": "nope"}}}))
        self.assertTrue(any("rules.ramadan.deck" in e for e in errors), errors)

    def test_kind_must_match_category(self):
        errors, _ = validate.check_auto_content(self.decks(), self.data(eventToDeck={"ev": {"kind": "ziyarah", "id": "a"}}))
        self.assertTrue(any("category 'dua'" in e and "'ziyarah'" in e for e in errors), errors)

    def test_hidden_deck_is_a_warning_not_an_error(self):
        errors, warnings = validate.check_auto_content(self.decks(), self.data(eventToDeck={"ev": {"kind": "dua", "id": "c"}}))
        self.assertEqual(errors, [])
        self.assertTrue(any("'c' is hidden" in w for w in warnings), warnings)

    def test_empty_table_is_an_error(self):
        errors, _ = validate.check_auto_content(self.decks(), {})
        self.assertTrue(errors)

    def test_real_corpus(self):
        _, decks = validate.validate_dir(D.DECKS_DIR)
        data = json.loads(validate.AUTO_CONTENT.read_text(encoding="utf-8"))
        errors, warnings = validate.check_auto_content(decks, data)
        self.assertEqual(errors, [])
        self.assertEqual(len(validate.auto_content_refs(data)), 9 + 7 + 1)
        # known and reported: the Mahdi-birth event points at a hidden stub (open item; content/data/auto-content.json is not ours to edit)
        self.assertEqual(len(warnings), 1)
        self.assertIn("al-hujja", warnings[0])


class GlyphTests(unittest.TestCase):
    HAVE = frozenset(range(0x20, 0x7F)) | {0x0627}

    def test_visible_deck_with_a_missing_glyph_fails(self):
        errors = validate.check_glyphs([mk("a", "ا✵")], self.HAVE)
        self.assertEqual(len(errors), 1)
        self.assertIn("U+2735", errors[0])

    def test_hidden_deck_is_exempt(self):
        d = mk("a", "ا✵")
        d["hidden"] = True
        self.assertEqual(validate.check_glyphs([d], self.HAVE), [])

    def test_clean_deck_and_real_corpus_pass(self):
        self.assertEqual(validate.check_glyphs([mk("a", "ا")], self.HAVE), [])
        _, decks = validate.validate_dir(D.DECKS_DIR)
        import glyph_coverage
        self.assertEqual(validate.check_glyphs(decks, glyph_coverage.default_codepoints()), [])


if __name__ == "__main__":
    unittest.main()
