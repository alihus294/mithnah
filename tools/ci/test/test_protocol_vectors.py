"""remote/protocol/vectors.json: the shared example data of the remote protocol (ruling 404, lane P of 1.0.3).

This is the Python reader of the file. It recomputes every number with its own code (UTF-16 by encoding, not by the JavaScript or Qt counting
the other readers use), checks the rule each section states, and holds the other readers to the file: a reader that stops naming it fails here.
"""
import json
import os
import re
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
VECTORS = os.path.join(ROOT, "remote", "protocol", "vectors.json")
SCHEMA = os.path.join(ROOT, "remote", "protocol", "remote-protocol.schema.json")

# every file that must read the vectors (each one is a different side of the contract)
READERS = [
    "tests/integration/remote/test_remote_protocol.cpp",   # the C++ validator
    "tests/integration/remote/test_remote_server.cpp",     # the real server
    "tests/e2e/unit/core.test.mjs",                        # the phone page's core.js
    "tests/e2e/unit/mock-wall.test.mjs",                   # the strict mock wall
    "tools/protocol/validate.mjs",                         # ajv on the schema
]


def load():
    with open(VECTORS, encoding="utf-8") as f:
        return json.load(f)


def expand(parts):
    return "".join(text * count for text, count in parts)


def utf16_units(s):
    return len(s.encode("utf-16-le", "surrogatepass")) // 2


def clip_utf16(s, limit):
    """What the page's clip does: at most `limit` units, a surrogate pair kept whole or dropped."""
    units = s.encode("utf-16-le", "surrogatepass")
    if len(units) // 2 <= limit:
        return s
    kept = units[: limit * 2].decode("utf-16-le", "surrogatepass")
    if kept and 0xD800 <= ord(kept[-1]) <= 0xDBFF:
        kept = kept[:-1]
    return kept


class Shape(unittest.TestCase):
    def test_sections_and_names(self):
        doc = load()
        self.assertEqual(doc["schema"], "mithnah-protocol-vectors/1")
        for name, section in doc.items():
            if name in ("schema", "note"):
                continue
            self.assertTrue(section["rule"].strip(), name)
            names = [v["name"] for v in section["vectors"]]
            self.assertEqual(len(names), len(set(names)), name + ": vector names must be unique")


class Announcement(unittest.TestCase):
    """X1: the wall's bound is 240 UTF-16 units; the schema counts code points; the page counts as the wall does."""

    def test_numbers_and_replies(self):
        section = load()["announcement"]
        limit = section["maxUtf16Units"]
        self.assertEqual(limit, 240)
        kinds = set()
        for v in section["vectors"]:
            text = expand(v["parts"])
            self.assertEqual(utf16_units(text), v["utf16Units"], v["name"])
            self.assertEqual(len(text), v["codePoints"], v["name"])      # Python counts code points
            self.assertEqual(utf16_units(clip_utf16(text, limit)), v["pageClipUnits"], v["name"])
            self.assertEqual(v["schemaAccepts"], v["codePoints"] <= 240, v["name"])
            self.assertEqual(v["reply"], "ack" if v["utf16Units"] <= limit else "invalid_payload", v["name"])
            if v["reply"] == "ack":
                self.assertTrue(v["schemaAccepts"], v["name"])   # the wall never takes what the schema refuses
            kinds.add((v["schemaAccepts"], v["reply"]))
        # the case the defect lives in must stay in the file: schema accepts, wall refuses
        self.assertIn((True, "invalid_payload"), kinds)
        self.assertIn((True, "ack"), kinds)
        self.assertIn((False, "invalid_payload"), kinds)

    def test_the_schema_still_counts_code_points_at_240(self):
        with open(SCHEMA, encoding="utf-8") as f:
            schema = json.load(f)
        self.assertEqual(schema["$defs"]["ClientPayload.announcement.set"]["properties"]["text"]["maxLength"], 240)


class Readers(unittest.TestCase):
    def test_every_reader_names_the_file(self):
        for rel in READERS:
            with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
                self.assertIn("vectors.json", f.read(), rel + " no longer reads remote/protocol/vectors.json")

    def test_the_readme_names_the_file(self):
        with open(os.path.join(ROOT, "remote", "protocol", "README.md"), encoding="utf-8") as f:
            self.assertIn("vectors.json", f.read())


if __name__ == "__main__":
    unittest.main()
