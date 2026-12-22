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
    "tests/e2e/unit/core.test.mjs",                        # the phone page's core.js, and its dayCountText (G48, section dayCount)
    "tests/e2e/unit/mock-wall.test.mjs",                   # the strict mock wall
    "tools/protocol/validate.mjs",                         # ajv on the schema
    "tests/unit/integration/test_int_remote.cpp",          # the wall that builds the dashboard (supportContact)
    "tests/unit/app_shell/test_app_error_toast.cpp",       # the wall's error toast: the reading-time rule the phone follows (UX-C12)
    "tests/unit/common/test_common_count_text.cpp",        # the wall's day-count formatter (G48, section dayCount)
    "tests/unit/wall/test_wall_format.cpp",                # the wall's own label for it (daysLabel)
    "tests/unit/prayer/test_prayer_names.cpp",             # the one table of prayer names (core/prayer/prayer_names.h, section prayerNames)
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
            for key in ("vectors", "dashboard", "lines"):   # the lists of a section (supportContact has three)
                if key in section:
                    names = [v["name"] for v in section[key]]
                    self.assertEqual(len(names), len(set(names)), name + "." + key + ": vector names must be unique")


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


class Coordinates(unittest.TestCase):
    """X2: only the exact point (0, 0) is refused (core/config validLatLng), by the schema, with the field `lng`."""

    def test_rule(self):
        section = load()["coordinates"]
        refused = 0
        for v in section["vectors"]:
            null_island = v["lat"] == 0 and v["lng"] == 0   # -0.0 == 0 in Python as in the config's C++ comparison
            self.assertEqual(v["schemaAccepts"], not null_island, v["name"])
            self.assertEqual(v["reply"], "invalid_payload" if null_island else "ack", v["name"])
            self.assertEqual(v.get("field"), "lng" if null_island else None, v["name"])
            self.assertTrue(-90 <= v["lat"] <= 90 and -180 <= v["lng"] <= 180, v["name"])
            refused += null_island
        self.assertGreaterEqual(refused, 2)                      # (0, 0) and negative zero
        self.assertTrue(any(v["lat"] == 0 and v["lng"] != 0 for v in section["vectors"]))
        self.assertTrue(any(v["lng"] == 0 and v["lat"] != 0 for v in section["vectors"]))

    def test_the_schema_carries_the_rule(self):
        with open(SCHEMA, encoding="utf-8") as f:
            payload = json.load(f)["$defs"]["ClientPayload.location.setCoords"]
        self.assertEqual(payload["if"]["properties"]["lat"], {"const": 0})
        self.assertEqual(payload["then"]["properties"]["lng"], {"not": {"const": 0}})


class ErrorToast(unittest.TestCase):
    """UX-C12: the phone's reading time is the wall's rule; this holds the file to the constants of app/shell/error_presenter.h."""

    def test_rule_and_rows(self):
        s = load()["errorToast"]
        with open(os.path.join(ROOT, "app", "shell", "error_presenter.h"), encoding="utf-8") as f:
            header = f.read()
        for key, const in (("baseMs", "kReadBaseMs"), ("perWordMs", "kReadPerWordMs"), ("minMs", "kReadMinMs"), ("maxMs", "kReadMaxMs")):
            self.assertRegex(header, const + r" = " + str(s[key]) + r";", key)
        for row in s["rows"]:
            self.assertEqual(row["ms"], max(s["minMs"], min(s["maxMs"], s["baseMs"] + s["perWordMs"] * row["words"])), row)
        self.assertTrue(any(r["ms"] == s["minMs"] for r in s["rows"]) and any(r["ms"] == s["maxMs"] for r in s["rows"]))


class PrayerUnavailable(unittest.TestCase):
    """Ruling 624: the sentence the home tab shows when the wall's time is not known; the page and the wall's panel read the same rows."""

    def test_rows_and_sentence(self):
        s = load()["prayerUnavailable"]
        for r in s["rows"]:
            self.assertIn(r["status"], ("ok", "unavailable"), r["name"])
            self.assertIn(r["clockWarning"], ("none", "tz_mismatch", "clock_behind"), r["name"])   # the schema's enum
            # 1.0.4 (ruling 854 D7): `reason` decides where the wall sends it (required while unavailable, absent while ok); without it, the pair (1.0.3 and older)
            if "reason" in r:
                self.assertEqual(r["status"], "unavailable", r["name"])
                self.assertIn(r["reason"], ("clock_unset", "not_here", "no_data"), r["name"])   # the schema's enum
                unset = r["reason"] == "clock_unset"
                if unset:
                    self.assertEqual(r["clockWarning"], "clock_behind", r["name"])   # only an Unset wall says clock_unset, and Unset is a clock_behind
            else:
                unset = (r["status"], r["clockWarning"]) == ("unavailable", "clock_behind")
            self.assertEqual(r["notice"], "unset" if unset else ("none" if r["status"] == "ok" else "generic"), r["name"])
            # Ruling 681: the wall empties today's events and the upcoming ones only under Unset (l103-phase2); the same pair from a far-north mosque in Doubt (ruling 695) leaves them
            # as sent. The page's effects (Hijri hidden and disabled, the sentence) hang on the pair alone, never on the arrays (ruling 695: no meaning on an empty `upcoming`).
            if unset:
                self.assertIn(r["cause"], ("unset", "doubt"), r["name"])
            self.assertEqual(r["eventsToday"], "empty" if unset and r["cause"] == "unset" else "as sent", r["name"])
            if r.get("reason") == "clock_unset":
                self.assertEqual(r["cause"], "unset", r["name"])
            self.assertEqual(r["upcoming"], r["eventsToday"], r["name"])
            self.assertEqual((r["hijriDate"], r["hijriCorrection"]), ("hidden", "disabled") if unset else ("shown", "enabled"), r["name"])
        self.assertFalse(re.search(r"[0-9\u0660-\u0669]", s["unset"]), "no digits in the sentence")
        self.assertIn("وقت الشاشة", s["unset"])           # G30's word for the wall; ruling 683: «أوقات», not the retired «مواقيت» (G46)
        self.assertIn("فاضبطه", s["unset"])
        self.assertNotIn("مواقيت", s["unset"])


class ClockDoubt(unittest.TestCase):
    """Rulings 696, 697: the countdown, the highlight and the banner while the wall's time is in doubt."""

    def test_rows(self):
        s = load()["clockDoubt"]
        for r in s["rows"]:
            self.assertIn(r["clockWarning"], ("none", "tz_mismatch", "clock_behind"), r["name"])
            # 1.0.4 (ruling 854 D7, item 70): the wall's countdown field decides where it is sent; without it, every value of the warning (ruling 709)
            if "countdownField" in r:
                self.assertIsInstance(r["countdownField"], bool, r["name"])
                doubt = not r["countdownField"]
                if r["clockWarning"] == "clock_behind":
                    self.assertTrue(doubt, r["name"])   # countsDown is never true in Doubt or Unset
            else:
                doubt = r["clockWarning"] != "none"
            self.assertEqual((r["countdown"], r["highlight"]), ("uncertain", "none") if doubt else ("ticking", "next"), r["name"])
            self.assertEqual(r["banner"], {"none": "hidden", "clock_behind": "doubt", "tz_mismatch": "zone"}[r["clockWarning"]], r["name"])
        self.assertEqual({r["clockWarning"] for r in s["rows"]}, {"none", "tz_mismatch", "clock_behind"})
        # item 70: both answers under a zone warning are rows, and both forms of every warning (with and without the field)
        self.assertEqual({r.get("countdownField") for r in s["rows"] if r["clockWarning"] == "tz_mismatch"}, {None, True, False})
        self.assertNotIn("متأخرة", s["banner"])                    # ruling 697: the direction is not claimed
        self.assertNotIn("حاسوب", s["banner"])
        self.assertIn("«" + s["bannerTarget"] + "»", s["banner"])   # ruling 801: the banner names the card a tap opens
        self.assertNotIn("لاقتراح", s["banner"])                    # and promises no proposal: the tap sends none

    def test_the_wall_and_the_schema_name_the_same_fields(self):
        with open(SCHEMA, encoding="utf-8") as f:
            dash = json.load(f)["$defs"]["Dashboard"]
        self.assertEqual(dash["properties"]["countdown"], {"type": "boolean"})
        self.assertIn("countdown", dash["required"])
        reason = dash["properties"]["prayer"]["properties"]["reason"]
        self.assertEqual(reason["enum"], ["clock_unset", "not_here", "no_data"])
        reasons = {r["reason"] for r in load()["prayerUnavailable"]["rows"] if "reason" in r}
        self.assertEqual(reasons, set(reason["enum"]))


class DayCount(unittest.TestCase):
    """G48 (rulings 458, 466): the day-count line is one rule for the wall (common::dayCountText) and the phone page; this recomputes every row."""

    @staticmethod
    def text(n):
        if n <= 0:
            return "اليوم"
        if n == 1:
            return "غداً"
        if n == 2:
            return "بعد يومين"
        r = n % 100 if n >= 100 else n
        word = "يوم" if r <= 2 else ("أيام" if r <= 10 else "يوماً")
        return "بعد " + str(n).translate(str.maketrans("0123456789", "٠١٢٣٤٥٦٧٨٩")) + " " + word

    def test_rows(self):
        rows = load()["dayCount"]["vectors"]
        for v in rows:
            self.assertEqual(v["text"], self.text(v["n"]), v["name"])
        ns = {v["n"] for v in rows}
        # every branch of the rule, both sides of every edge (GLOSSARY.md lists the same rows)
        self.assertTrue({-1, 0, 1, 2, 3, 10, 11, 99, 100, 101, 102, 103, 110, 111, 199, 200, 202, 354} <= ns)
        for v in rows:
            self.assertNotRegex(v["text"], r"[0-9]", v["name"])         # Eastern Arabic digits only
            self.assertNotIn("يومًا", v["text"], v["name"])            # R-TAN: the tanween on the alef, never the phone's old order
            self.assertNotIn("غدًا", v["text"], v["name"])


class CountedUnit(unittest.TestCase):
    """Ruling 865 U3: hours, minutes and seconds agree with their number, one rule for the wall, the settings and the phone page."""

    FORMS = {"hour": ("ساعة", "ساعتين", "ساعات"), "minute": ("دقيقة", "دقيقتين", "دقائق"), "second": ("ثانية", "ثانيتين", "ثوانٍ")}

    def test_rows(self):
        rows = load()["countedUnit"]["vectors"]
        for v in rows:
            one, two, few = self.FORMS[v["unit"]]
            n = v["n"]
            digits = str(n).translate(str.maketrans("0123456789", "٠١٢٣٤٥٦٧٨٩"))
            expected = one if n == 1 else two if n == 2 else digits + " " + (few if 3 <= n % 100 <= 10 else one)
            self.assertEqual(v["text"], expected, v)
        for unit in self.FORMS:
            self.assertTrue({1, 2, 3, 10, 11} <= {v["n"] for v in rows if v["unit"] == unit}, unit)


class PrayerNames(unittest.TestCase):
    """Row 74 (ruling 854 D9): one table of prayer names in core, equal to the rows the page's own tables are held to."""

    HEADER = os.path.join(ROOT, "core", "prayer", "prayer_names.h")
    TABLE_READERS = ["app/wall/wall_strings.cpp", "app/settings/strings_ar.cpp", "app/place_confirm/strings_ar.cpp", "app/tracker/strings_ar.cpp",
                     "core/config/diff.cpp"]

    def test_rows(self):
        # the words, written out once more: a rewrite of the file and of the table together is still seen
        self.assertEqual([(v["name"], v["text"], v.get("short")) for v in load()["prayerNames"]["vectors"]], [
            ("fajr", "الفجر", None), ("sunrise", "الشروق", None), ("dhuhr", "الظهر", None), ("asr", "العصر", None), ("maghrib", "المغرب", None),
            ("isha", "العشاء", None), ("midnight", "منتصف الليل", "الليل"), ("jumuah", "الجمعة", None)])

    def test_the_table_equals_the_rows(self):
        with open(self.HEADER, encoding="utf-8") as f:
            entries = re.findall(r'constexpr Name k(\w+)\{"(\w+)", "([^"]+)", (?:"([^"]+)"|nullptr)\};', f.read())
        self.assertEqual([(key, ar, short or None) for _, key, ar, short in entries],
                         [(v["name"], v["text"], v.get("short")) for v in load()["prayerNames"]["vectors"]])
        for const, key, _, _ in entries:
            self.assertEqual(const.lower(), key)

    def test_the_readers_hold_no_name_of_their_own(self):
        words = {w for v in load()["prayerNames"]["vectors"] for w in (v["text"], v.get("short")) if w}
        words.discard("الجمعة")   # also a weekday, which stays in the wall's and the settings' lists of weekdays
        for path in self.TABLE_READERS:
            with open(os.path.join(ROOT, *path.split("/")), encoding="utf-8") as f:
                text = f.read()
            self.assertIn('#include "prayer/prayer_names.h"', text, path)
            self.assertEqual(words & set(re.findall(r'"([^"\n]*)"', text)), set(), path)


class SchemaAnnotation(unittest.TestCase):
    """Ruling 558, P1: the announcement bound is annotated in the schema ($comment, enforced by nothing) and the annotation names real vector rows."""

    def test_comment_names_vector_rows(self):
        with open(SCHEMA, encoding="utf-8") as f:
            comment = json.load(f)["$defs"]["ClientPayload.announcement.set"]["properties"]["text"]["$comment"]
        rows = re.findall(r"'([^']+)'", comment)
        self.assertGreaterEqual(len(rows), 4)
        names = [v["name"] for v in load()["announcement"]["vectors"]]
        for row in rows:
            self.assertTrue(any(n == row or n.startswith(row) for n in names), "the schema names a vector row that does not exist: " + row)


PHONE_VECTORS = os.path.join(ROOT, "tests", "data", "phone_number_vectors.json")   # the wall's rows of the telephone-number rule (rulings 629, 630, 653)


class SupportContact(unittest.TestCase):
    """UX-C11: who to call travels in the dashboard; the page's line is the wall's D3 wording."""

    def test_lines_follow_the_wall_wording(self):
        s = load()["supportContact"]
        with open(os.path.join(ROOT, "app", "shell", "strings_ar.cpp"), encoding="utf-8") as f:
            strings = f.read()
        self.assertIn("للمساعدة اتصل بالدعم: ", strings)           # the wall's own line (D3); the page repeats its first half
        eastern = str.maketrans("0123456789", "٠١٢٣٤٥٦٧٨٩")
        self.assertEqual(s["noneLine"], "اتصل بمن ثبّت جهاز الشاشة.")   # the card's sentence (ruling 559, CARD-AR.md) with the page's word for the wall's PC (glossary G30)
        with open(os.path.join(ROOT, "docs", "CARD-AR.md"), encoding="utf-8") as f:
            self.assertIn("ثبّت", f.read())
        for v in s["lines"]:
            if v["contact"] is None:                      # not known (before the dashboard): the first line only, no promise of a contact
                self.assertEqual(v["line"], s["noneLine"], v["name"])
                continue
            c = v["contact"].strip()
            if c:
                with open(PHONE_VECTORS, encoding="utf-8") as pf:
                    ascii_digits = str.maketrans("٠١٢٣٤٥٦٧٨٩", "0123456789")
                    rows = {r["input"].translate(ascii_digits): r["output"] for r in json.load(pf)["contact"]}
                if c.translate(ascii_digits) in rows:                                  # a row of the wall's file: the page's line is the prefix and that output, no outer isolate
                    self.assertEqual(v["line"], "للمساعدة اتصل بالدعم: " + rows[c.translate(ascii_digits)], v["name"])
                self.assertNotIn("\u2066", v["line"], v["name"])
            else:
                self.assertEqual(v["line"], s["noneLine"] + "\n" + s["noneDetail"], v["name"])
        self.assertTrue(any(v["contact"] == "" for v in s["lines"]))
        self.assertTrue(any(v["contact"] is None for v in s["lines"]))
        self.assertTrue(any(v["contact"] and v["contact"].strip() == "" for v in s["lines"]))   # whitespace only counts as none

    def test_dashboard_cases(self):
        s = load()["supportContact"]
        for v in s["dashboard"]:
            config = expand(v["parts"]) if "parts" in v else v["config"]
            wire = v["dashboard"]
            wire = expand(wire["parts"]) if isinstance(wire, dict) else wire
            self.assertEqual(wire, config.strip()[:200], v["name"])
            self.assertLessEqual(utf16_units(wire), 200, v["name"])

    def test_codes_are_catalogue_messages_that_say_support(self):
        s = load()["supportContact"]
        with open(os.path.join(ROOT, "remote", "server", "protocol.cpp"), encoding="utf-8") as f:
            source = f.read()
        found = sorted(re.findall(r'\{ErrorCode::\w+, "(\w+)", "[^"]*الدعم[^"]*"\}', source))
        self.assertEqual(found, sorted(s["codesThatPointToSupport"]))

    def test_every_dashboard_example_has_the_field(self):
        for sub in ("valid", "invalid"):
            folder = os.path.join(ROOT, "remote", "protocol", "examples", sub)
            for name in os.listdir(folder):
                with open(os.path.join(folder, name), encoding="utf-8") as f:
                    text = f.read()
                if '"eventsToday"' in text and name != "server-dashboard-no-support-contact.json":
                    self.assertIn('"supportContact"', text, name)


class PhoneNumberVectors(unittest.TestCase):
    """Rulings 629, 630, 653: the page reads the wall's file; both sides are held to the same rows."""

    def test_the_file_and_its_readers(self):
        with open(PHONE_VECTORS, encoding="utf-8") as f:
            d = json.load(f)
        self.assertGreaterEqual(len(d["freeText"]), 43)
        self.assertGreaterEqual(len(d["contact"]), 25)
        for r in d["freeText"] + d["contact"]:
            self.assertEqual(r["output"].count("\u202d"), r["output"].count("\u202c"), r["name"])
            self.assertNotIn("\u2066", r["output"], r["name"])                                    # no outer isolate any more
        for rel in ("tests/e2e/unit/core.test.mjs", "tests/e2e/specs/settings.spec.mjs"):
            with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
                self.assertIn("phone_number_vectors.json", f.read(), rel + " no longer reads the wall's phone number rows")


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
