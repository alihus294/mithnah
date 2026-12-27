"""The corrections of the prayer texts: every changed character comes from a named book, and nothing else changed."""
import collections
import re
import shutil
import tempfile
import unicodedata
import unittest
from pathlib import Path
from unittest import mock

import _path  # noqa: F401
import autohide
import corrections as C
import letters as shapes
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
            self.assertEqual(int(r["corrected"]), len(self.t.corrections.get(did, [])) + len(self.t.slides.get(did, [])), did)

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

    def test_a_stub_row_takes_away_only_dots_and_words_that_point_elsewhere(self):
        for r in self.rows:
            if r["class"] == "STUB":
                left = re.sub(r"تا آخر|سوره|بقره|آية الكرسي|آيت|\(حاشيه .\)|[.\s]", "", r["before"])
                self.assertEqual(left, "", r)

    def test_a_row_of_one_book_names_the_printing(self):
        for r in self.rows:
            if r["class"] == "ONE_BOOK":
                self.assertIn("مفاتيح الجنان (الأعلمي) ص", r["witnesses"], r)

    def test_every_slide_row_says_why_and_every_new_text_names_its_book(self):
        for r in [r for rs in self.t.slides.values() for r in rs]:
            self.assertTrue(r["reason"], r)
            if r["op"] in ("insert", "replace") and r["deck"] != "warith":
                self.assertRegex(r["witnesses"], r"القرآن الكريم \d+:\d+|الصحيفة السجادية دعاء \d+| ص\d+", r)

    def test_a_split_slide_keeps_its_words(self):
        """Two slides of the ziyarah of Warith held recited words inside an instruction: the words are the same, now on slides of their own."""
        old = {d["id"]: d for _, d, _ in migrate.build(migrate.load_sources(), tables=C.NONE)}["warith"]["slides"]
        for i in (39, 45):
            new = " ".join(r["after"] for r in self.t.slides["warith"] if r["slide"] == i and r["op"] == "insert")
            self.assertTrue(words(new)[:len(words(old[i]["heading"] + " " + old[i]["ar"]))] == words(old[i]["heading"] + " " + old[i]["ar"]), i)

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


# Written out here on its own, not taken from letters.py: the pairs of forms that count as one letter (or mark) in two shapes.
SHAPES = [("\u06cc", "\u064a"), ("\u0649", "\u064a"), ("\u0672", "\u0623"), ("\u06c3", "\u0629"), ("\u06d4", "."), ("\u0656", "\u0650"), ("\u0657", "\u064f"),
        ("\u200f", ""), ("\ufdf2", "\u0627\u0644\u0644\u0647")] + [(chr(0x6F0 + i), str(i)) for i in range(10)] + [(chr(0x660 + i), str(i)) for i in range(10)]


def plain(s):
    s = unicodedata.normalize("NFC", re.sub("\u06cc([\u064b-\u0652]*)\u0654", "\u0626\\1", s))
    for a, b in SHAPES:
        s = s.replace(a, b)
    return s


class LettersTests(unittest.TestCase):
    def one(self, w, table=None):
        return shapes.word(w, table or {})

    def test_each_rule(self):
        for a, b in (("\u06ccَا", "يَا"), ("ٲَنْتَ", "أَنْتَ"), ("رَحْمَۃِ", "رَحْمَةِ"), ("الْعَظِیْمِ۔", "الْعَظِيْمِ."), ("وَﷲِ", "وَاللهِ"), ("بِهٖ", "بِهِ"), ("لَهٗ", "لَهُ"),
                     ("۱۲", "١٢"), ("﴿12﴾", "﴿١٢﴾"), ("اِلٰهِیْ", "اِلٰهِيْ"), ("عَلَیَّ", "عَلَيَّ"), ("الْخَاطِیُٔ", "الْخَاطِئُ")):
            self.assertEqual(unicodedata.normalize("NFC", self.one(a)), unicodedata.normalize("NFC", b))

    def test_a_last_yeh_becomes_alef_maqsura_only_through_the_table(self):
        self.assertEqual(self.one("مُوْسٰي"), "مُوْسٰي")
        self.assertEqual(self.one("مُوْسٰي،", {"مُوْسٰي": "مُوْسٰى"}), "مُوْسٰى،")
        self.assertEqual(self.one("عَلٰی"), "عَلٰی")   # not decided: stays as typed

    def test_a_table_cannot_change_a_letter(self):
        with self.assertRaises(SystemExit):
            self.one("نَفْسِيْ", {"نَفْسِيْ": "نَفْسِكَ"})

    def test_rows_that_do_not_fit_the_deck_stop_the_build(self):
        deck = {"id": "d", "slides": [{"kind": "title", "ar": "x"}, {"kind": "text", "ar": "عَلَي بِهٖ"}]}
        row = {"deck": "d", "slide": "1", "word": "0", "before": "عَلَي", "after": "عَلَى", "witnesses": "x"}
        keep = {"deck": "d", "slide": "1", "word": "1", "before": "بِهٖ", "after": "بِهَِ", "ref": "1:1"}
        run = lambda sites, quran: shapes.apply(deck, shapes.Letters({}, {"d": sites}, {"d": quran}))["slides"][1]["ar"]
        self.assertEqual(run([row], [keep]), "عَلَى بِهَِ")
        self.assertEqual(run([row], []), "عَلَى بِهِ")
        for s, k in (([dict(row, before="اِلَي")], []), ([dict(row, slide="7")], []), ([dict(row, word="1")], [keep]), ([], [dict(keep, word="0")]),
                     ([], [dict(keep, after="بِكَ")]), ([], [dict(keep, after="بِهِ بِهِ")]), ([], [keep, keep]), ([row, row], [])):
            with self.assertRaises(SystemExit):
                run(s, k)

    def test_a_quotation_has_the_letters_that_stood_there_and_no_pause_mark(self):
        rows = [r for rs in C.load().letters.quran.values() for r in rs]
        self.assertGreater(len(rows), 600)
        for r in rows:
            self.assertRegex(r["ref"], r"^\d+:\d+(-\d+:\d+)?$")
            self.assertEqual([letters(w).replace("ء", "") for w in r["before"].replace("ﷲ", "الله").split()], [letters(w).replace("ء", "") for w in r["after"].split()], r)
            self.assertRegex(r["after"], "^﴿?[\u0621-\u063a\u0641-\u0652\u0670 ]+[.،]?$")

    def test_visible_decks_hold_no_indian_form(self):
        for d in map(D.load_deck, D.deck_files(D.DECKS_DIR)):
            if autohide.visibility(d)[0]:
                continue
            for i, s in enumerate(d["slides"]):
                ws = s["ar"].split()
                self.assertNotRegex(" ".join(ws), "[\u0671-\u06d5\u0656\u0657\ufdf2\u200f\u06f0-\u06f90-9]", (d["id"], i))


class CommittedDecksTests(unittest.TestCase):
    def undo(self, text, rows, old):
        """The corrected text of a slide with its rows taken back; spaces are compared too unless a row takes words away."""
        for r in sorted(rows, key=lambda r: r["word"]):
            at = [m.span() for m in re.finditer(r"\S+", text)] + [(len(text), len(text))]
            first, n = r["word"], len(r["after"].split())
            x, y = at[first][0], at[first + n - 1][1] if n else at[first][0]
            self.assertEqual(text[x:y], r["after"], r)
            text = text[:x] + (r["before"] if n else " " + r["before"] + " ") + text[y:]
            # the next index counts words of the uncorrected text, which now stand before it
        if any(not r["after"] for r in rows):
            self.assertEqual(text.split(), old.split())
            return old
        return text

    def only_letter_shapes_changed(self, typed, new, tables):
        hidden = autohide.visibility(typed)[0]
        self.assertEqual({k: v for k, v in new.items() if k not in ("slides", "review")}, {k: v for k, v in typed.items() if k not in ("slides", "review")})
        self.assertEqual(len(new["slides"]), len(typed["slides"]))
        for a, b in zip(typed["slides"], new["slides"]):
            self.assertEqual(dict(a, ar=""), dict(b, ar=""))
            if hidden:
                self.assertEqual(a["ar"], b["ar"], typed["id"])
        old, now = ([s["ar"].split() for s in d["slides"]] for d in (typed, new))
        for r in tables.quran.get(typed["id"], []):
            i, w, n = int(r["slide"]), int(r["word"]), len(r["before"].split())
            self.assertEqual((old[i][w:w + n], now[i][w:w + n]), (r["before"].split(), r["after"].split()), r)
            now[i][w:w + n] = old[i][w:w + n]
        for a, b in zip(old, now):
            self.assertEqual(plain(" ".join(a)), plain(" ".join(b)), typed["id"])

    def test_nothing_changed_but_the_rows_of_the_table(self):
        """Read the other way round: undo the table on the committed decks and the uncorrected library must come out."""
        self.assertIsNotNone(shutil.which("node"), "node is required to read the frozen legacy corpus")
        t = C.load()
        typed = {d["id"]: d for _, d, _ in migrate.build(migrate.load_sources(), tables=t._replace(letters=None))}   # before the letter shapes
        for _, old, _ in migrate.build(migrate.load_sources(), tables=C.NONE):
            new = D.load_deck(D.DECKS_DIR / (old["id"] + ".json"))
            self.assertIs(new["review"]["reviewed"], False)
            self.only_letter_shapes_changed(typed[old["id"]], new, t.letters)
            new = typed[old["id"]]
            by = collections.defaultdict(list)
            for r in t.corrections.get(old["id"], []):
                by[r["slide"]].append(r)
            srows = collections.defaultdict(list)
            for r in t.slides.get(old["id"], []):
                srows[r["slide"]].append(r)
            title = t.titles.get(old["id"], {"before": old["title"], "after": old["title"], "category": old["category"]})
            self.assertEqual((new["title"], new["category"], old["title"]), (title["after"], title["category"], title["before"]))
            left = list(new["slides"])
            if old["id"] in t.titles:
                self.assertEqual(left[0]["ar"], title["after"])
                self.assertNotIn("latin", left[0])
                left[0] = {k: v for k, v in {**left[0], "ar": old["slides"][0]["ar"], "latin": old["slides"][0].get("latin")}.items() if v is not None}
            for i, b in enumerate(old["slides"]):
                ops = {r["op"]: r for r in srows[i] if r["op"] != "insert"}
                if "drop" not in ops:
                    a = left.pop(0)
                    if "replace" in ops:
                        self.assertEqual((a["kind"], a["ar"]), (ops["replace"]["kind"], ops["replace"]["after"]))
                        a = dict(a, kind=b["kind"], ar=b["ar"])
                    if "heading" in ops:
                        self.assertEqual(a["heading"], ops["heading"]["after"])
                        a = dict(a, heading=b["heading"])
                    self.assertEqual(dict(a, ar=self.undo(a["ar"], by[i], b["ar"])), dict(b), (old["id"], i))
                for r in srows[i]:
                    if r["op"] == "insert":
                        self.assertEqual(left.pop(0), {"kind": r["kind"], "ar": r["after"]}, (old["id"], i))
            self.assertEqual(left, [], old["id"])
            for k in ("id", "fiqh"):
                self.assertEqual(new[k], old[k])
            self.assertEqual(new["source"], t.sources[old["id"]]["source"] or old["source"])
            self.assertEqual(new.get("hidden"), old.get("hidden") or (True if old["id"] in t.hidden else None), old["id"])


class HiddenDecksTests(unittest.TestCase):
    def test_the_audit_hides_its_decks_and_no_other(self):
        t = C.load()
        self.assertEqual(len(t.hidden), 60)
        for _, d, _ in migrate.build(migrate.load_sources(), tables=C.NONE):
            new = D.load_deck(D.DECKS_DIR / (d["id"] + ".json"))
            self.assertEqual(new.get("hidden", False), d["id"] in t.hidden or d.get("hidden", False), d["id"])
            if d["id"] in t.hidden:
                self.assertTrue(any(t.hidden[d["id"]]["reason"] in n for n in new["review"]["notes"]), d["id"])

    def test_decks_that_wait_for_the_owner_stay_visible(self):
        for did in ("eidfitr-khutba1", "eidfitr-khutba2", "safar-day3", "ramadan-night19", "toilet-adaab"):
            self.assertNotIn("hidden", D.load_deck(D.DECKS_DIR / (did + ".json")), did)


# The letters of Arabic, its marks, digits and punctuation, and the ligature of the blessing. No Persian or Urdu letter, no Latin one.
ARABIC_ONLY = re.compile("[\u0621-\u063A\u0641-\u0652\u0670\u0660-\u0669\uFDFA0-9 \n.:()\u060C\u061B\u061F\u00AB\u00BB\u2014!-]*")


class TitlesTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.t = C.load()
        cls.visible = [d for d in map(D.load_deck, D.deck_files(D.DECKS_DIR)) if not autohide.visibility(d)[0]]

    def test_every_visible_title_is_the_reviewed_one(self):
        """content/review/visible-titles.tsv is the list a person read; a title that changes without that list fails here."""
        listed = C.read_table("visible-titles.tsv", ["deck", "title"])
        self.assertEqual([(r["deck"], r["title"]) for r in listed], sorted((d["id"], d["title"]) for d in self.visible))
        self.assertEqual({d["id"] for d in self.visible} - set(self.t.titles), set())
        for d in self.visible:
            self.assertEqual(d["slides"][0]["ar"], d["title"])

    def test_no_two_visible_decks_have_one_title(self):
        self.assertEqual(len({d["title"] for d in self.visible}), len(self.visible))

    def test_titles_and_section_headings_hold_only_arabic_letters(self):
        seen = 0
        for d in self.visible:
            texts = [d["title"], d.get("subtitle", ""), d.get("occasion", "")]
            for s in d["slides"]:
                texts += [s.get("heading", ""), s.get("subtitle", ""), s.get("latin", "")] + ([s["ar"]] if s["kind"] in ("title", "section") else [])
            for x in texts:
                seen += 1
                self.assertRegex(x, "^(?:%s)$" % ARABIC_ONLY.pattern, d["id"])
        self.assertGreater(seen, 1000)

    def test_the_check_of_letters_refuses_persian_urdu_and_latin(self):
        for x in ("دعای کمیل", "نماز ظہر", "ٹ", "Ziyarat", "گ"):
            self.assertIsNone(ARABIC_ONLY.fullmatch(x), x)


class TableGuardTests(unittest.TestCase):
    """A row that no deck would ever read, or that silently wins over another one, stops the build."""

    def setUp(self):
        td = tempfile.TemporaryDirectory()
        self.addCleanup(td.cleanup)
        self.dir = Path(td.name) / "review"
        shutil.copytree(D.REVIEW_DIR, self.dir)
        p = mock.patch.object(D, "REVIEW_DIR", self.dir)
        p.start()
        self.addCleanup(p.stop)
        self.ids = {p.stem for p in D.deck_files(D.DECKS_DIR)}

    def add(self, name, change=lambda cells: cells):
        """Append a changed copy of the last row of the table."""
        text = (self.dir / name).read_text(encoding="utf-8")
        row = change(text.rstrip("\n").split("\n")[-1].split("\t"))
        (self.dir / name).write_bytes((text + "\t".join(row) + "\n").encode("utf-8"))

    def test_the_committed_tables_pass(self):
        C.load()
        C.check_decks(self.ids)

    def test_an_unknown_deck_in_any_table_stops_the_build(self):
        self.assertGreaterEqual(len(C.DECK_TABLES), 10)
        for name in C.DECK_TABLES:
            whole = (self.dir / name).read_bytes()
            self.add(name, lambda cells: ["no-such-deck"] + cells[1:])
            with self.assertRaisesRegex(SystemExit, "%s.*no-such-deck" % re.escape(name)):
                C.check_decks(self.ids)
            (self.dir / name).write_bytes(whole)
        C.check_decks(self.ids)

    def test_every_table_with_a_deck_column_is_checked_or_written_by_the_build(self):
        have = {p.name for p in self.dir.glob("*.tsv") if p.read_text(encoding="utf-8").startswith("deck\t")}
        self.assertEqual(have, set(C.DECK_TABLES) | set(C.DERIVED_TABLES))

    def test_the_build_itself_runs_the_check(self):
        self.add("letters-sites.tsv", lambda cells: ["no-such-deck"] + cells[1:])
        with self.assertRaisesRegex(SystemExit, "no-such-deck"):
            migrate.main(["--check"])

    def test_a_second_row_for_one_place_stops_the_build(self):
        for name in ("letters-sites.tsv", "letters-yeh.tsv"):
            whole = (self.dir / name).read_bytes()
            self.add(name)
            with self.assertRaisesRegex(SystemExit, name):
                C.load()
            (self.dir / name).write_bytes(whole)


class ApplyTests(unittest.TestCase):
    ROW = {"deck": "d", "slide": 1, "word": 1, "before": "ب ج", "after": "ث"}

    def test_replaces_only_its_words_and_keeps_line_feeds(self):
        self.assertEqual(C.correct_text("ا\nب ج\n\nد  ه", [self.ROW]), "ا\nث\n\nد  ه")

    def test_another_text_at_the_place_stops_the_build(self):
        with self.assertRaises(SystemExit):
            C.correct_text("ا ب د", [self.ROW])
        with self.assertRaises(SystemExit):
            C.correct_text("ا ب", [self.ROW])

    def test_an_empty_after_takes_the_words_and_one_space(self):
        gone = dict(self.ROW, after="")
        self.assertEqual(C.correct_text("ا ب ج د", [gone]), "ا د")
        self.assertEqual(C.correct_text("ا ب ج", [gone]), "ا")
        self.assertEqual(C.correct_text("ب ج\nد", [dict(gone, word=0)]), "د")

    def slides(self, *rows, corrections={}):
        deck = {"id": "d", "source": "s", "slides": [{"kind": "title", "ar": "t"}, {"kind": "step", "heading": "h", "ar": "ا ب ج"}, {"kind": "text", "ar": "د\nه"}]}
        res, n = C.apply(deck, C.Tables(corrections, {}, {"d": [dict(zip(C.SLIDES_HEADER, ("d",) + r + ("", ""))) for r in rows]}))
        self.assertEqual(len(deck["slides"]), 3)          # the input deck is never edited
        return [dict(s) for s in res["slides"][1:]], n

    def test_slides_are_dropped_inserted_replaced_and_renamed(self):
        a, b = {"kind": "step", "heading": "h", "ar": "ا ب ج"}, {"kind": "text", "ar": "د\nه"}
        self.assertEqual(self.slides((1, "drop", "", "ا ب ج", "")), ([b], 1))
        self.assertEqual(self.slides((2, "drop", "", "د\nه", "")), ([a], 1))
        new = [(1, "insert", "text", "ا ب ج", "و"), (1, "insert", "note", "ا ب ج", "ز")]
        self.assertEqual(self.slides(*new), ([a, {"kind": "text", "ar": "و"}, {"kind": "note", "ar": "ز"}, b], 2))
        self.assertEqual(self.slides(*new, corrections={"d": [self.ROW]})[0][:2], [dict(a, ar="ا ث"), {"kind": "text", "ar": "و"}])
        self.assertEqual(self.slides((1, "replace", "text", "ا ب ج", "ح")), ([dict(a, kind="text", ar="ح"), b], 1))
        self.assertEqual(self.slides((1, "heading", "", "h", "ط")), ([dict(a, heading="ط"), b], 1))

    def test_a_slide_row_for_another_text_stops_the_build(self):
        for r in ((1, "drop", "", "ا ب", ""), (2, "insert", "text", "ا ب ج", "و"), (3, "drop", "", "x", ""), (0, "drop", "", "t", ""),
                  (2, "heading", "", "h", "ط"), (1, "replace", "text", "ا ب ج ", "ح")):
            with self.assertRaises(SystemExit, msg=r):
                self.slides(r)
        with self.assertRaises(SystemExit):
            self.slides((1, "drop", "", "ا ب ج", ""), corrections={"d": [self.ROW]})
        with self.assertRaises(SystemExit):
            self.slides((1, "drop", "", "ا ب ج", ""), (1, "replace", "text", "ا ب ج", "ح"))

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
