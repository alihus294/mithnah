"""The corrections of the prayer texts: every changed character comes from a named book, and nothing else changed."""
import collections
import re
import shutil
import unicodedata
import unittest

import _path  # noqa: F401
import corrections as C
import deckio as D
import migrate

SAME = {"أ": "ا", "إ": "ا", "آ": "ا", "ٱ": "ا", "ٲ": "ا", "ی": "ي", "ى": "ي", "ے": "ي", "ۃ": "ه", "ة": "ه", "ۂ": "ه", "ک": "ك", "ؤ": "و", "ئ": "ي"}


def letters(s):
    """Letters only, one shape per letter: marks, tatweel, stops and the seat of a hamza do not count."""
    return "".join(SAME.get(c, c) for c in unicodedata.normalize("NFC", s) if unicodedata.category(c) == "Lo")


def words(s):
    return [w for w in (letters(x) for x in s.split()) if w]


def quotes(row):
    return re.findall("«([^»]*)»", row["witnesses"])


class CorrectionTableTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.t = C.load()
        cls.rows = [r for rs in cls.t.corrections.values() for r in rs]

    def test_every_deck_has_a_source_row(self):
        self.assertEqual(sorted(self.t.sources), sorted(p.stem for p in D.deck_files(D.DECKS_DIR)))
        self.assertLessEqual(set(self.t.corrections), set(self.t.sources))
        for did, r in self.t.sources.items():
            self.assertEqual(int(r["corrected"]), len(self.t.corrections.get(did, [])), did)

    def test_new_letters_are_the_letters_of_a_named_book(self):
        for r in self.rows:
            if r["class"] == "SPACE":
                continue
            old = collections.Counter(words(r["before"]))
            old.update([letters(r["before"])])   # a word printed in two parts
            new = [w for w in words(r["after"]) if not old[w]]
            seen = [letters(q) for q in quotes(r)]
            for w in new:
                self.assertTrue(any(w in q for q in seen), (r["deck"], r["slide"], w, seen))

    def test_a_vowel_row_changes_no_letter(self):
        for r in self.rows:
            if r["class"] == "VOWEL":
                self.assertEqual(letters(r["before"]), letters(r["after"]), r)
                self.assertNotEqual(r["before"], r["after"])

    def test_a_space_row_moves_only_spaces(self):
        for r in self.rows:
            if r["class"] == "SPACE":
                self.assertEqual("".join(r["before"].split()), "".join(r["after"].split()), r)

    def test_a_restored_phrase_keeps_what_was_there(self):
        for r in self.rows:
            if r["class"] == "INCOMPLETE":
                self.assertEqual(words(r["after"])[:len(words(r["before"]))], words(r["before"]), r)

    def test_a_changed_word_has_two_witnesses_or_the_quran(self):
        for r in self.rows:
            if r["class"] in ("ERROR", "INCOMPLETE"):
                # the two printings of Mafatih are one text, so an older book must stand beside them
                books = {w.split(" ص")[0].split(" ج")[0].split(" (")[0] for w in r["witnesses"].split(" | ")}
                self.assertTrue(len(books) >= 2 or "القرآن الكريم" in r["witnesses"], r)

    def test_no_code_point_the_library_did_not_have(self):
        self.assertIsNotNone(shutil.which("node"), "node is required to read the frozen legacy corpus")
        have = set()
        for _, d, _ in migrate.build(migrate.load_sources(), tables=C.NONE):
            for _, _, t in D.iter_text(d):
                have.update(t)
        for r in self.rows:
            self.assertLessEqual(set(r["after"]), have, r)


class CommittedDecksTests(unittest.TestCase):
    def test_nothing_changed_but_the_rows_of_the_table(self):
        """Read the other way round: undo the table on the committed decks and the uncorrected library must come out."""
        self.assertIsNotNone(shutil.which("node"), "node is required to read the frozen legacy corpus")
        t = C.load()
        for _, old, _ in migrate.build(migrate.load_sources(), tables=C.NONE):
            new = D.load_deck(D.DECKS_DIR / (old["id"] + ".json"))
            self.assertEqual(len(new["slides"]), len(old["slides"]), old["id"])
            self.assertIs(new["review"]["reviewed"], False)
            by = collections.defaultdict(list)
            for r in t.corrections.get(old["id"], []):
                by[r["slide"]].append(r)
            for i, (a, b) in enumerate(zip(new["slides"], old["slides"])):
                text = a["ar"]
                for r in sorted(by[i], key=lambda r: r["word"]):
                    at = [m.span() for m in re.finditer(r"\S+", text)]
                    first, n = r["word"], len(r["after"].split())
                    x, y = at[first][0], at[first + n - 1][1]
                    self.assertEqual(text[x:y], r["after"], (old["id"], i))
                    text = text[:x] + r["before"] + text[y:]
                    # the next index counts words of the uncorrected text, which now stand before it
                self.assertEqual(dict(a, ar=text), dict(b), (old["id"], i))
            for k in ("id", "title", "category", "fiqh"):
                self.assertEqual(new[k], old[k])
            self.assertEqual(new["source"], t.sources[old["id"]]["source"] or old["source"])
            self.assertEqual(new.get("hidden"), old.get("hidden"), old["id"])


class ApplyTests(unittest.TestCase):
    ROW = {"deck": "d", "slide": 1, "word": 1, "before": "ب ج", "after": "ث"}

    def test_replaces_only_its_words_and_keeps_line_feeds(self):
        self.assertEqual(C.correct_text("ا\nب ج\n\nد  ه", [self.ROW]), "ا\nث\n\nد  ه")

    def test_another_text_at_the_place_stops_the_build(self):
        with self.assertRaises(SystemExit):
            C.correct_text("ا ب د", [self.ROW])
        with self.assertRaises(SystemExit):
            C.correct_text("ا ب", [self.ROW])

    def test_overlapping_rows_stop_the_build(self):
        with self.assertRaises(SystemExit):
            C.correct_text("ا ب ج د", [self.ROW, dict(self.ROW, word=2, before="ج", after="خ")])

    def test_a_made_up_deck_is_never_corrected(self):
        did = next(iter(C.load().corrections))
        src = {"id": did, "title": "t", "source": "s", "fiqh": "shia", "slides": [{"kind": "title", "ar": "t"}, {"kind": "text", "ar": "ا"}]}
        ((_, deck, _),) = migrate.build([("dua", did, "x.json", src)])
        self.assertEqual((deck["source"], deck["slides"][1]["ar"]), ("s", "ا"))

    def test_a_citation_that_replaces_the_book_stops_the_build(self):
        with self.assertRaises(SystemExit):
            C.apply({"id": "d", "source": "كتاب", "slides": []}, C.Tables({}, {"d": {"source": "غيره"}}))


if __name__ == "__main__":
    unittest.main()
