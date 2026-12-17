"""The printable Arabic card (docs/card/card-ar.html, ruling 367) is attached to every release by release.yml, which stops when it is missing.
This checks the file itself, offline: it exists, is not empty, and loads nothing from anywhere (the card is printed and handed out, often with no network).
    python3 -m unittest discover -s tools/ci/test"""
import os
import re
import unittest

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
CARD = os.path.join(REPO, "docs", "card", "card-ar.html")

# anything that makes a browser fetch or run something: URLs, src=, <link>, <script>, CSS url()/@import
EXTERNAL = [
    ("http(s) URL", re.compile(r"https?:", re.I)),
    ("protocol-relative URL", re.compile(r"""(?:["'(=\s])//[A-Za-z0-9.-]+\.[A-Za-z]""")),
    ("src attribute", re.compile(r"\bsrc\s*=", re.I)),
    ("<link>", re.compile(r"<link\b", re.I)),
    ("<script>", re.compile(r"<script\b", re.I)),
    ("CSS url()", re.compile(r"\burl\s*\(", re.I)),
    ("CSS @import", re.compile(r"@import\b", re.I)),
]


class Card(unittest.TestCase):
    def test_the_card_exists_and_is_not_empty(self):
        self.assertTrue(os.path.isfile(CARD), CARD)
        self.assertGreater(os.path.getsize(CARD), 0, "docs/card/card-ar.html is empty")

    def test_the_card_is_a_standalone_utf8_page_that_loads_nothing(self):
        with open(CARD, "rb") as f:
            raw = f.read()
        text = raw.decode("utf-8")           # a bad encoding fails here
        self.assertTrue(text.strip(), "docs/card/card-ar.html is blank")
        for name, rx in EXTERNAL:
            m = rx.search(text)
            self.assertIsNone(m, "card-ar.html has a %s: %r" % (name, text[max(0, m.start() - 20):m.end() + 40] if m else ""))

    def test_the_checks_have_teeth(self):
        bad = {
            "http(s) URL": '<a href="https://example.org">x</a>',
            "src attribute": '<img src="a.png">',
            "<link>": '<link rel="stylesheet" href="a.css">',
            "<script>": "<script>1</script>",
            "CSS url()": "<style>a{background:url(a.png)}</style>",
            "CSS @import": "<style>@import 'a.css';</style>",
            "protocol-relative URL": '<img data-x="//cdn.example.org/a">',
        }
        for name, sample in bad.items():
            self.assertTrue(any(n == name and rx.search(sample) for n, rx in EXTERNAL), name)
        self.assertFalse(any(rx.search("<p dir='rtl'>بطاقة</p><style>p{color:#000}</style>") for _, rx in EXTERNAL))


if __name__ == "__main__":
    unittest.main()
