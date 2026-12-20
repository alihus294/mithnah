import csv
import io
import unittest

import _path  # noqa: F401
import autohide
import deckio as D
import reviews
from test_pack import mk


def rows(data):
    return list(csv.reader(io.StringIO(data.decode("utf-8")), delimiter="\t", quotechar=None))


class ReviewListTests(unittest.TestCase):
    def test_quran_rows_list_every_site(self):
        d = mk("a", "م١ۚ ن٢۝")
        (r1, r2) = reviews.quran_rows([d])
        self.assertEqual((r1[0], r1[2], r1[3], r1[4], r1[5]), ("a", 1, "ar", 1, "a"))
        self.assertEqual((r2[5], r2[7]), ("b", "06DD"))
        self.assertEqual(len(reviews.quran_rows([mk("b")])), 0)

    def test_letter_rows_per_deck_and_letter(self):
        d = mk("a", "ٲٲ ے یی")
        d["title"] = "۔"
        out = reviews.letter_rows([d, mk("b")])
        by = {r[3]: r for r in out}
        self.assertEqual(set(by), {"U+0672", "U+06D2", "U+06D4", "U+06CC"})
        self.assertEqual(by["U+0672"][5], 2)
        self.assertEqual(by["U+06D4"][6], ".")
        self.assertEqual(by["U+06D4"][7], 1)       # the deck-level title field counts as a title field
        self.assertEqual(by["U+06CC"][8], 1)     
        self.assertTrue(all(r[0] == "a" for r in out))

    def test_deck_state_column(self):
        d = mk("a", "ٲ١ۚ")
        (r,) = reviews.letter_rows([d])
        self.assertEqual(r[2], "pending-quran-text-review")

    def test_committed_lists_are_current(self):
        files = D.deck_files(D.DECKS_DIR)
        if len(files) < 560:
            self.fail("content/decks is missing or short (560 decks expected): a missing corpus fails, it never skips")
        decks = [D.load_deck(p) for p in files]
        self.assertEqual(reviews.stale(decks), [], "run: python3 tools/content/validate.py --write-reviews")

    def test_corpus_lists_cover_everything(self):
        files = D.deck_files(D.DECKS_DIR)
        if len(files) < 560:
            self.fail("content/decks is missing or short (560 decks expected): a missing corpus fails, it never skips")
        decks = [D.load_deck(p) for p in files]
        q = rows((D.REVIEW_DIR / "pending-quran-text-review.tsv").read_bytes())
        self.assertEqual(q[0], reviews.QURAN_HEADER)
        self.assertEqual(len(q) - 1, 264)
        self.assertEqual({r[0] for r in q[1:]}, {d["id"] for d in decks if autohide.auto_hidden(d)})
        n = rows((D.REVIEW_DIR / "nonarabic-letters-review.tsv").read_bytes())
        self.assertEqual(n[0], reviews.LETTERS_HEADER)
        # per letter, the counts in the list add up to the corpus counts
        total = {}
        for r in n[1:]:
            total[r[3]] = total.get(r[3], 0) + int(r[5])
        for cp in reviews.NONARABIC:
            want = sum(t.count(chr(cp)) for d in decks for _, _, t in D.iter_text(d))
            self.assertEqual(total.get("U+%04X" % cp, 0), want, "U+%04X" % cp)
        # every deck that contains one of the letters is listed (no deck is missed)
        listed = {r[0] for r in n[1:]}
        have = {d["id"] for d in decks if any(ord(c) in reviews.NONARABIC for _, _, t in D.iter_text(d) for c in t)}
        self.assertEqual(listed, have)

    def test_no_waqf_remains(self):
        self.assertFalse((D.REVIEW_DIR / "digit-waqf-review.tsv").exists())
        self.assertFalse(hasattr(D, "waqf_transform"))
        import pack
        self.assertFalse(hasattr(pack, "transform_deck"))
        self.assertFalse(hasattr(pack, "FLAG_WAQF"))
        self.assertFalse((D.REPO / "tests" / "content" / "test_waqf.py").exists())


if __name__ == "__main__":
    unittest.main()
