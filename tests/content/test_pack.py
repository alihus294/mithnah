import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import _path  # noqa: F401
import deckio as D
import pack


def mk(did, text="مِن", category="dua", **extra):
    d = {"id": did, "title": "T " + did, "source": "s", "fiqh": "shia", "category": category,
         "review": {"reviewed": False, "source": "x", "notes": []},
         "slides": [{"kind": "title", "ar": "T " + did}, {"kind": "text", "ar": text}]}
    d.update(extra)
    return d


class PackTests(unittest.TestCase):
    def setUp(self):
        self.td = tempfile.TemporaryDirectory()
        self.addCleanup(self.td.cleanup)
        self.src = Path(self.td.name) / "decks"
        self.src.mkdir()
        # b is out of alphabetical order on purpose; text has a digit+waqf sequence
        for d in (mk("b", "م١ۚ"), mk("a", hidden=True), mk("c", category="taqib")):
            (self.src / (d["id"] + ".json")).write_bytes(D.dump_deck(d))

    def test_roundtrip_and_determinism(self):
        p1, p2 = pack.build_pack(self.src), pack.build_pack(self.src)
        self.assertEqual(hashlib.sha256(p1).digest(), hashlib.sha256(p2).digest())
        pk = Path(self.td.name) / "x.pack"
        pk.write_bytes(p1)
        out = Path(self.td.name) / "out"
        pack.unpack(pk, out)
        for f in D.deck_files(self.src):
            self.assertEqual((out / f.name).read_bytes(), f.read_bytes())

    def test_transform_off_by_default_and_on_by_option(self):
        pk = Path(self.td.name) / "x.pack"
        pk.write_bytes(pack.build_pack(self.src))
        with open(pk, "rb") as fh:
            idx = pack.read_index(fh)
            self.assertEqual(idx["transform"], "none")
            rec = next(r for r in idx["decks"] if r["id"] == "b")
            self.assertIn("١ۚ", pack.read_deck_bytes(fh, rec).decode("utf-8"))
        pk.write_bytes(pack.build_pack(self.src, waqf=True))
        with open(pk, "rb") as fh:
            idx = pack.read_index(fh)
            self.assertEqual((idx["flags"], idx["transform"]), (1, "digit-waqf"))
            deck = json.loads(pack.read_deck_bytes(fh, next(r for r in idx["decks"] if r["id"] == "b")))
            self.assertEqual(deck["slides"][1]["ar"], "مۚ١")
            # unchanged decks stay byte-identical
            a = pack.read_deck_bytes(fh, next(r for r in idx["decks"] if r["id"] == "a"))
            self.assertEqual(a, (self.src / "a.json").read_bytes())

    def test_index_and_lazy_load(self):
        pk = Path(self.td.name) / "x.pack"
        pk.write_bytes(pack.build_pack(self.src))
        with open(pk, "rb") as fh:
            idx = pack.read_index(fh)
            self.assertEqual([r["id"] for r in idx["decks"]], ["a", "b", "c"])
            ra = idx["decks"][0]
            self.assertTrue(ra["hidden"])
            self.assertFalse(ra["reviewed"])
            self.assertEqual(ra["slides"], 2)
            raw = pack.read_deck_bytes(fh, idx["decks"][2])
            self.assertEqual(json.loads(raw)["id"], "c")

    def test_corruption_detected(self):
        data = bytearray(pack.build_pack(self.src))
        pk = Path(self.td.name) / "x.pack"
        pk.write_bytes(bytes(data))
        with open(pk, "rb") as fh:
            rec = pack.read_index(fh)["decks"][1]
        data[rec["offset"] + 10] ^= 0xFF
        pk.write_bytes(bytes(data))
        with open(pk, "rb") as fh:
            idx = pack.read_index(fh)
            with self.assertRaises(Exception):
                pack.read_deck_bytes(fh, rec)
        bad = Path(self.td.name) / "bad.pack"
        bad.write_bytes(b"XXXX" + bytes(data[4:]))
        with open(bad, "rb") as fh, self.assertRaises(ValueError):
            pack.read_index(fh)

    def test_blob_is_qcompress_compatible(self):
        blob = pack.qcompress(b"hello")
        self.assertEqual(blob[:4], b"\x00\x00\x00\x05")
        self.assertEqual(pack.quncompress(blob), b"hello")

    def test_real_corpus(self):
        if len(D.deck_files(D.DECKS_DIR)) < 560:
            self.skipTest("content/decks not migrated")
        self.assertTrue(pack.check(D.DECKS_DIR))


if __name__ == "__main__":
    unittest.main()
