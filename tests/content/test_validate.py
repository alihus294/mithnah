import copy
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


if __name__ == "__main__":
    unittest.main()
