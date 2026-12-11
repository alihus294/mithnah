import hashlib
import json
import unittest

import _path  # noqa: F401
import autohide
import deckio as D
import glyph_coverage as G

# Known gap, reported to the director (open item): U+2735 EIGHT POINTED PINWHEEL STAR, 2 x in deck "samat"
# ("✵✵ ..." before the last line). Scheherazade New has no glyph for it. The test pins this exact set, so any NEW
# missing code point in a visible deck fails the test; remove the entry when the deck text or the font policy is decided.
KNOWN_MISSING_IN_VISIBLE_DECKS = {0x2735}


class FontTests(unittest.TestCase):
    def test_font_is_the_recorded_scheherazade(self):
        self.assertTrue(G.DEFAULT_FONT.exists())
        sha = hashlib.sha256(G.DEFAULT_FONT.read_bytes()).hexdigest()
        self.assertEqual(sha, G.FONT_SHA256)
        sums = (G.DEFAULT_FONT.parent / "SHA256SUMS").read_text()
        self.assertIn(sha + "  ScheherazadeNew-Regular.ttf", sums)

    def test_builtin_cmap_reader_sanity_and_agrees_with_fonttools(self):
        have = G.cmap_builtin(G.DEFAULT_FONT.read_bytes())
        for cp in (0x20, 0x627, 0x6CC, 0x6D2, 0x6BA, 0x672, 0x6D4, 0x6DD, 0x6DA, 0x670, 0x64E):
            self.assertIn(cp, have, hex(cp))
        self.assertNotIn(0x2735, have)
        try:
            import fontTools  # noqa: F401
        except ImportError:
            self.skipTest("fontTools not installed (pip install --user fonttools); builtin reader sanity-checked only")
        ft, engine = G.font_codepoints(G.DEFAULT_FONT, "fonttools")
        self.assertTrue(engine.startswith("fonttools"))
        self.assertEqual(have, ft)


class CoverageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        files = D.deck_files(D.DECKS_DIR)
        if len(files) < 560:
            raise unittest.SkipTest("content/decks not migrated")
        cls.have = G.cmap_builtin(G.DEFAULT_FONT.read_bytes())
        cls.decks = [D.load_deck(p) for p in files]

    def test_ruling4_letters_have_glyphs(self):
        for cp in (0x0672, 0x06D2, 0x06BA, 0x06D4, 0x06CC):
            self.assertIn(cp, self.have, "U+%04X" % cp)

    def test_visible_decks_have_no_missing_glyph_beyond_the_known_gap(self):
        visible = [d for d in self.decks if G.is_visible(d)]
        self.assertEqual(len(visible), 539)
        cnt, where = G.collect(visible)
        missing, exempted = G.check(cnt, where, self.have)
        self.assertEqual(set(missing), KNOWN_MISSING_IN_VISIBLE_DECKS)
        self.assertEqual(where[0x2735], {"samat"})
        self.assertEqual(set(exempted), {0x0A}, "only the line feed is exempt")

    def test_hidden_decks_have_no_missing_glyph(self):
        hidden = [d for d in self.decks if not G.is_visible(d)]
        cnt, where = G.collect(hidden)
        missing, _ = G.check(cnt, where, self.have)
        self.assertEqual(missing, {})

    def test_auto_hidden_decks_are_not_in_the_visible_set(self):
        for d in self.decks:
            if autohide.auto_hidden(d):
                self.assertFalse(G.is_visible(d), d["id"])

    def test_city_arabic_names_have_no_missing_glyph(self):
        cj = json.loads(G.CITIES.read_text(encoding="utf-8"))
        cnt, where = {}, {}
        import collections
        cnt, where = collections.Counter(), collections.defaultdict(set)
        for r in cj["cities"]:
            for ch in (r[2] or ""):
                cnt[ord(ch)] += 1
                where[ord(ch)].add(r[0])
        for s in cj["shortcuts"]:
            for ch in s["ar"]:
                cnt[ord(ch)] += 1
                where[ord(ch)].add(s["id"])
        missing, _ = G.check(cnt, where, self.have)
        self.assertEqual({"U+%04X" % c: sorted(where[c], key=str)[:3] for c in missing}, {})

    def test_exemption_rules(self):
        self.assertEqual(G.exempt(0x0A), "control")
        self.assertIsNotNone(G.exempt(0x200C))
        self.assertIsNotNone(G.exempt(0x200E))
        self.assertIsNone(G.exempt(0x06DD))    # end of ayah is drawn
        self.assertIsNone(G.exempt(0x0600))
        self.assertIsNone(G.exempt(0x2735))


if __name__ == "__main__":
    unittest.main()
