import json
import re
import tempfile
import unittest
from pathlib import Path

import _path  # noqa: F401
import autohide
import corrections
import deckio as D
import pack
import validate
from test_pack import mk

D1, D2 = "١", "٢"          # ARABIC-INDIC DIGIT ONE, TWO
EP = "۝"                         # END OF AYAH

# Independent definition (explicit code point ranges, regular expressions) used to cross-check the real corpus:
DIG = "0-9٠-٩۰-۹"
MARKS = "ؐ-ًؚ-ٰٟۖ-ۜ۟-۪ۤۧۨ-ۭ"
PAT_A = re.compile("[%s][%s]" % (DIG, MARKS))
PAT_B = re.compile("[%s]۝" % DIG)

EXPECTED_HIDDEN = [
    "ayat-kursi", "sura-aala", "sura-ankaboot", "sura-dukhan", "sura-juma", "sura-mulk", "sura-naas",
    "sura-naba", "sura-nasr", "sura-qadr", "sura-rahman", "sura-room", "sura-shams", "sura-tawhid",
    "sura-waqia", "sura-yaseen", "sura-zilzal"]


def regex_sites(text):
    return len(PAT_A.findall(text)) + len(PAT_B.findall(text))


class SitePatternTests(unittest.TestCase):
    def kinds(self, text):
        return [(s["pattern"], s["digits"], s["follow"]) for s in autohide.find_sites(text)]

    def test_pattern_a_marks(self):
        self.assertEqual(self.kinds("م" + D1 + "ۚ"), [("a", D1, "ۚ")])          # waqf
        self.assertEqual(self.kinds("م" + D1 + "ّ"), [("a", D1, "ّ")])          # shadda
        self.assertEqual(self.kinds("a1َ"), [("a", "1", "َ")])                        # ASCII digit, fatha
        self.assertEqual(self.kinds("۵ٰ"), [("a", "۵", "ٰ")])               # extended digit, superscript alef
        self.assertEqual(self.kinds(D1 + "ؕ"), [("a", D1, "ؕ")])                      # U+0615 small high tah
        self.assertEqual(self.kinds(D1 + "ۚ۬"), [("a", D1, "ۚ۬")])          # run of marks = one site

    def test_pattern_b(self):
        self.assertEqual(self.kinds("م" + D1 + EP), [("b", D1, EP)])
        self.assertEqual(self.kinds(D1 + D2 + EP + D1 + D2), [("b", D1 + D2, EP)])               # only the run before the sign

    def test_multi_digit_run_is_one_site(self):
        self.assertEqual(self.kinds(D1 + D2 + "ۚ"), [("a", D1 + D2, "ۚ")])

    def test_two_sites(self):
        self.assertEqual(len(autohide.find_sites("x" + D1 + "ۚ y" + D2 + EP)), 2)

    def test_not_sites(self):
        for t in (D1, D1 + " ۚ", D1 + "‍ۚ", "ۚ" + D1, "مۚ", EP + D1,
                  D1 + "́",            # Latin combining acute: Mn but not Arabic
                  D1 + "ـ",            # tatweel is a letter, not a mark
                  D1 + "۞",            # start of rub el hizb: So, not a mark
                  D1 + "؀",            # number sign: Cf, not a mark
                  D1 + " " + EP, "", "مَ"):
            with self.subTest(text=t):
                self.assertEqual(autohide.find_sites(t), [], repr(t))

    def test_offsets(self):
        (s,) = autohide.find_sites("ab" + D1 + D2 + "ۚ cd")
        self.assertEqual((s["start"], s["end"]), (2, 4))


class DeckRuleTests(unittest.TestCase):
    def test_visibility(self):
        self.assertEqual(autohide.visibility(mk("a")), (False, None))
        self.assertEqual(autohide.visibility(mk("a", "م" + D1 + "ۚ")), (True, "pending-quran-text-review"))
        self.assertEqual(autohide.visibility(mk("a", hidden=True)), (True, "incomplete"))
        self.assertEqual(autohide.visibility(mk("a", "م" + D1 + "ۚ", hidden=True)), (True, "incomplete"))
        # Phase 4-6 ruling 13: hidden in the file AND a character without a glyph (U+2735, as in samat) -> missing-glyph.
        self.assertEqual(autohide.visibility(mk("a", "\u2735 وَأَنْتَ", hidden=True)), (True, "missing-glyph"))
        # A missing glyph alone does not hide a deck here (validate.py's ruling-12 gate refuses such a visible deck instead).
        self.assertEqual(autohide.visibility(mk("a", "\u2735 x")), (False, None))
        # Exempt characters (line feed, ZWJ) are not missing glyphs.
        self.assertEqual(autohide.visibility(mk("a", "م\n\u200dم", hidden=True)), (True, "incomplete"))

    def test_deck_level_fields_and_other_slide_fields_count(self):
        d = mk("a")
        d["subtitle"] = "x" + D1 + EP
        self.assertEqual(len(autohide.deck_sites(d)), 1)
        d = mk("a")
        d["slides"][1]["heading"] = "x" + D1 + "ۚ"
        ((si, field, _),) = autohide.deck_sites(d)
        self.assertEqual((si, field), (1, "heading"))

    def test_review_metadata_is_not_scanned(self):
        d = mk("a")
        d["review"]["notes"] = ["x" + D1 + "ۚ"]
        self.assertEqual(autohide.deck_sites(d), [])

    def test_pack_index_applies_rule_even_without_validation(self):
        with tempfile.TemporaryDirectory() as td:
            src = Path(td) / "decks"
            src.mkdir()
            decks = [mk("a"), mk("b", "م" + D1 + "ۚ"), mk("c", "م" + D1 + EP), mk("d", hidden=True)]
            for d in decks:
                (src / (d["id"] + ".json")).write_bytes(D.dump_deck(d))
            pk = Path(td) / "x.pack"
            pk.write_bytes(pack.build_pack(src))
            with open(pk, "rb") as fh:
                idx = pack.read_index(fh)
                by = {r["id"]: r for r in idx["decks"]}
                self.assertEqual(idx["flags"], 0)
                self.assertNotIn("transform", idx)
                self.assertFalse(by["a"]["hidden"])
                self.assertNotIn("hiddenReason", by["a"])
                self.assertEqual((by["b"]["hidden"], by["b"]["hiddenReason"]), (True, "pending-quran-text-review"))
                self.assertEqual((by["c"]["hidden"], by["c"]["hiddenReason"]), (True, "pending-quran-text-review"))
                self.assertEqual((by["d"]["hidden"], by["d"]["hiddenReason"]), (True, "incomplete"))
                # the deck bytes are never changed by hiding
                self.assertEqual(pack.read_deck_bytes(fh, by["b"]), (src / "b.json").read_bytes())

    def test_validate_reports_auto_hide_and_exits_zero(self):
        import contextlib
        import io
        with tempfile.TemporaryDirectory() as td:
            for d in (mk("a"), mk("b", "م" + D1 + "ۚ")):
                (Path(td) / (d["id"] + ".json")).write_bytes(D.dump_deck(d))
            buf = io.StringIO()
            with contextlib.redirect_stdout(buf):
                rc = validate.main([td, "--expect", "2"])
            out = buf.getvalue()
        self.assertEqual(rc, 0)
        self.assertIn("auto-hidden, reason pending-quran-text-review: 1 decks, 1 sites", out)
        self.assertIn("  b ", out)
        self.assertIn("visible decks: 1", out)


class RealCorpusTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        files = D.deck_files(D.DECKS_DIR)
        if len(files) < 560:
            raise AssertionError("content/decks is missing or short (560 decks expected): a missing corpus fails, it never skips")
        cls.decks = [D.load_deck(p) for p in files]
        with tempfile.TemporaryDirectory() as td:
            pk = Path(td) / "c.pack"
            pk.write_bytes(pack.build_pack(D.DECKS_DIR))
            with open(pk, "rb") as fh:
                cls.index = pack.read_index(fh)

    def test_expected_decks_are_auto_hidden(self):
        got = sorted(d["id"] for d in self.decks if autohide.auto_hidden(d))
        self.assertEqual(got, EXPECTED_HIDDEN)
        self.assertEqual(sum(len(autohide.deck_sites(d)) for d in self.decks), 264)

    def test_no_visible_deck_matches_either_pattern(self):
        """The shipped index decides visibility; the check uses an independent regex definition of both patterns."""
        by_id = {d["id"]: d for d in self.decks}
        visible = [r["id"] for r in self.index["decks"] if not r["hidden"]]
        self.assertEqual(len(visible), 478)
        for did in visible:
            for si, field, text in D.iter_text(by_id[did]):
                self.assertEqual(regex_sites(text), 0, "%s slide %d %s" % (did, si, field))
                self.assertEqual(PAT_A.findall(text), [])
                self.assertEqual(PAT_B.findall(text), [])

    def test_regex_definition_agrees_with_the_tool_on_every_deck(self):
        for d in self.decks:
            rx = sum(regex_sites(t) for _, _, t in D.iter_text(d))
            self.assertEqual(rx, len(autohide.deck_sites(d)), d["id"])

    def test_index_reasons(self):
        hid = {r["id"]: r["hiddenReason"] for r in self.index["decks"] if r["hidden"]}
        quran = sorted(k for k, v in hid.items() if v == "pending-quran-text-review")
        self.assertEqual(quran, EXPECTED_HIDDEN)
        self.assertEqual(sorted(k for k, v in hid.items() if v == "incomplete"),
                         sorted(["al-hujja", "arbaeen", "asr", "jamia-kabira"] + list(corrections.load().hidden)))   # 60 by the audit of the library
        # Phase 4-6 ruling 13: samat (hidden:true by migrate.py for U+2735, ruling 12) ships with its own reason.
        self.assertEqual(sorted(k for k, v in hid.items() if v == "missing-glyph"), ["samat"])
        self.assertEqual(len(hid), 82)

    def test_validate_exits_zero_on_the_corpus(self):
        errors, decks = validate.validate_dir(D.DECKS_DIR)
        self.assertEqual((errors, len(decks)), ([], 560))


if __name__ == "__main__":
    unittest.main()
