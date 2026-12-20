"""Ruling 769: the note on the pairing screen, the guide and the README say what the person sees (the code and the picture change every two minutes), and promise nothing about
how long a scanned picture still works (that is between two and four minutes since ruling 726 and nobody's business at the wall). One sentence in the three places; the old promise is
gone from all of them.
    python3 -m unittest discover -s tools/ci/test"""
import os
import unittest

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))


def read(*parts):
    with open(os.path.join(REPO, *parts), encoding="utf-8") as f:
        return f.read()


class PairingNote(unittest.TestCase):
    def test_wall_string_and_guide(self):
        self.assertIn("يتغيّر الرمز والصورة كل دقيقتين. تُغلق هذه الشاشة بعد عشر دقائق", read("app", "pairing", "strings_ar.cpp"))
        guide = read("docs", "FOR-MOSQUE-OPERATORS.md")
        self.assertIn("- يتغيّر الرمز والصورة **كل دقيقتين**.", guide)
        self.assertIn("تُغلق الشاشة وحدها بعد **عشر دقائق**", guide)

    def test_the_old_promise_is_gone_everywhere_it_was_quoted(self):
        for rel in (("app", "pairing", "strings_ar.cpp"), ("docs", "FOR-MOSQUE-OPERATORS.md"), ("README.md",), ("docs", "CARD-AR.md"), ("docs", "card", "card-ar.html")):
            text = read(*rel)
            self.assertNotIn("صالحان", text, rel)
            self.assertNotIn("دقيقتين فقط", text, rel)
            self.assertNotIn("يتجددان", text, rel)
            self.assertNotIn("valid for two minutes", text, rel)
        self.assertIn("change every two minutes", read("README.md"))


if __name__ == "__main__":
    unittest.main()
