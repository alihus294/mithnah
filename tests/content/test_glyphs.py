import hashlib
import json
import os
import unittest
from pathlib import Path

import _path  # noqa: F401
import autohide
import deckio as D
import glyph_coverage as G

# Ruling 12: no font fallback. U+2735 EIGHT POINTED PINWHEEL STAR (2 x in deck "samat", inline before the last line) has no glyph in
# Scheherazade New, so migrate.py hides samat (hidden:true + content/review/missing-glyph-review.tsv). The ONLY missing code point of
# the whole corpus lives in that hidden deck; no visible deck may have any.
HIDDEN_BY_GLYPH = {"samat": {0x2735}}


class FontTests(unittest.TestCase):
    def test_font_is_the_recorded_scheherazade(self):
        """The gate reads the font the app ships (app/fonts/data), whose hash is the one in app/fonts/README.md and in test_app_fonts.cpp."""
        self.assertEqual(G.DEFAULT_FONT, D.REPO / "app" / "fonts" / "data" / "ScheherazadeNew-Regular.ttf")
        self.assertTrue(G.DEFAULT_FONT.exists())
        sha = hashlib.sha256(G.DEFAULT_FONT.read_bytes()).hexdigest()
        self.assertEqual(sha, G.FONT_SHA256)
        cpp = (D.REPO / "tests" / "unit" / "app_shell" / "test_app_fonts.cpp").read_text(encoding="utf-8")
        self.assertIn(sha, cpp, "the hash in test_app_fonts.cpp no longer matches the font the gate reads")
        self.assertNotIn("spikes", G.DEFAULT_FONT.parts, "the gate must not read a spike copy")

    def test_the_gate_reads_the_hash_from_the_readme_table(self):
        import tempfile
        with tempfile.TemporaryDirectory() as td:
            readme = Path(td) / "README.md"
            readme.write_text("| `data/ScheherazadeNew-Regular.ttf` | r | 4.500 | https://x | `" + "a" * 64 + "` (c) | `" + "b" * 64 + "` | `l` |\n", encoding="utf-8")
            self.assertEqual(G._recorded_font_sha256(readme), "b" * 64)
            readme.write_text("| other |\n", encoding="utf-8")
            with self.assertRaises(SystemExit):
                G._recorded_font_sha256(readme)

    def test_builtin_cmap_reader_sanity_and_agrees_with_fonttools(self):
        have = G.cmap_builtin(G.DEFAULT_FONT.read_bytes())
        for cp in (0x20, 0x627, 0x6CC, 0x6D2, 0x6BA, 0x672, 0x6D4, 0x6DD, 0x6DA, 0x670, 0x64E):
            self.assertIn(cp, have, hex(cp))
        self.assertNotIn(0x2735, have)
        try:
            import fontTools  # noqa: F401
        except ImportError:
            if os.environ.get("CI"):
                self.fail("fontTools is not installed in CI (tools/content/requirements.txt pins it): the cross-check of the two cmap readers must run")
            self.skipTest("fontTools not installed (pip install --user fonttools); builtin reader sanity-checked only")
        ft, engine = G.font_codepoints(G.DEFAULT_FONT, "fonttools")
        self.assertTrue(engine.startswith("fonttools"))
        self.assertEqual(have, ft)


class CoverageTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        files = D.deck_files(D.DECKS_DIR)
        if len(files) < 560:
            raise AssertionError("content/decks is missing or short (560 decks expected): a missing corpus fails, it never skips")
        cls.have = G.cmap_builtin(G.DEFAULT_FONT.read_bytes())
        cls.decks = [D.load_deck(p) for p in files]

    def test_ruling4_letters_have_glyphs(self):
        for cp in (0x0672, 0x06D2, 0x06BA, 0x06D4, 0x06CC):
            self.assertIn(cp, self.have, "U+%04X" % cp)

    def test_visible_decks_have_no_missing_glyph(self):
        visible = [d for d in self.decks if G.is_visible(d)]
        self.assertEqual(len(visible), 538)
        cnt, where = G.collect(visible)
        missing, exempted = G.check(cnt, where, self.have)
        self.assertEqual(missing, {}, "a visible deck would show a box or a fallback font (ruling 12)")
        self.assertEqual(set(exempted), {0x0A}, "only the line feed is exempt")

    def test_only_the_known_decks_are_hidden_for_a_missing_glyph(self):
        hidden = [d for d in self.decks if not G.is_visible(d)]
        cnt, where = G.collect(hidden)
        missing, _ = G.check(cnt, where, self.have)
        self.assertEqual(set(missing), {0x2735})
        self.assertEqual(where[0x2735], {"samat"})
        for did, cps in HIDDEN_BY_GLYPH.items():
            d = next(x for x in self.decks if x["id"] == did)
            self.assertIs(d.get("hidden"), True)
            self.assertTrue(any("missing glyph" in n for n in d["review"]["notes"]))

    def test_default_codepoints_is_hash_checked_and_matches_the_builtin_reader(self):
        self.assertEqual(G.default_codepoints(), frozenset(self.have))

    def test_missing_sites(self):
        self.assertEqual(G.missing_sites("ab\u2735c\n\u200c", self.have), [(2, 0x2735)])   # LF and ZWNJ are exempt
        self.assertEqual(G.missing_sites("", self.have), [])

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
