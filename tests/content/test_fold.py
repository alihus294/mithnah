import json
import unittest
from pathlib import Path

import _path  # noqa: F401
import fold
import deckio as D

HERE = Path(__file__).resolve().parent


class FoldTests(unittest.TestCase):
    def test_vectors(self):
        vectors = json.loads((HERE / "fold_vectors.json").read_text(encoding="utf-8"))
        self.assertGreater(len(vectors), 30)
        for v in vectors:
            with self.subTest(note=v["note"], inp=v["in"]):
                self.assertEqual(fold.fold(v["in"]), v["out"])

    def test_kumayl_search(self):
        self.assertIn(fold.fold("كميل"), fold.fold("دعاء كُمَيْل"))

    def test_idempotent_on_vectors_and_corpus(self):
        for v in json.loads((HERE / "fold_vectors.json").read_text(encoding="utf-8")):
            self.assertEqual(fold.fold(fold.fold(v["in"])), fold.fold(v["in"]))
        for p in D.deck_files(D.DECKS_DIR):
            d = D.load_deck(p)
            for _, _, t in D.iter_text(d):
                f = fold.fold(t)
                self.assertEqual(fold.fold(f), f, p.name)

    def test_folded_corpus_has_no_marks_or_variants(self):
        import unicodedata
        bad = set("آأإٱٲىیةھہۃـ")
        for p in D.deck_files(D.DECKS_DIR)[:60]:
            for _, _, t in D.iter_text(D.load_deck(p)):
                f = fold.fold(t)
                self.assertFalse(bad & set(f), p.name)
                self.assertFalse([c for c in f if unicodedata.category(c) in ("Mn", "Me", "Cf")], p.name)


if __name__ == "__main__":
    unittest.main()
