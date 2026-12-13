import json
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "check_region_profile.py")
REPO = os.path.join(HERE, "..", "..", "..")
sys.path.insert(0, os.path.join(HERE, ".."))
import check_region_profile as c  # noqa: E402


def run(*a):
    r = subprocess.run([sys.executable, TOOL] + list(a), capture_output=True, text=True, cwd=REPO)
    return r.returncode, r.stdout


class RegionProfile(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        for n in ("ahsa", "najaf"):
            open(os.path.join(self.d, n + ".json"), "w").write("{}")

    def test_an_existing_profile_passes_and_is_printed(self):
        self.assertEqual(run("id", "ahsa", "--profiles-dir", self.d), (0, "ahsa\n"))

    def test_the_real_folder_has_ahsa(self):
        self.assertEqual(run("id", "ahsa")[0], 0)

    def test_an_unknown_profile_is_refused_and_the_known_ones_are_named(self):
        rc, out = run("id", "basra", "--profiles-dir", self.d)
        self.assertEqual(rc, 1)
        self.assertIn("ahsa, najaf", out)

    def test_a_path_or_odd_id_is_refused_even_if_a_file_would_exist(self):
        for bad in ("../profiles/ahsa", "ahsa.json", "Ahsa", "", "ahsa ", "-x", "a/b"):
            self.assertEqual(run("id", bad, "--profiles-dir", self.d)[0], 1, bad)

    def test_the_cache_must_say_the_profile_of_the_notes(self):
        self.assertEqual(c.cache_problems("MITHNAH_REGION_PROFILE:STRING=ahsa\n", "ahsa"), [])
        self.assertTrue(c.cache_problems("MITHNAH_REGION_PROFILE:STRING=najaf\n", "ahsa"))
        self.assertTrue(c.cache_problems("OTHER=1\n", "ahsa"))

    def test_proposed_places_are_named_by_id_and_latin_spelling(self):
        prof = {"places": {"ownCount": 2, "list": [
            {"ar": "\u0627\u0644\u0645\u0628\u0631\u0632", "at": [1, 2], "alt": ["Al Mubarraz"], "geonameId": 7},
            {"ar": "\u0627\u0644\u0642\u0631\u064a\u0646", "at": [1, 2], "alt": ["Al Qurayn"], "proposed": True, "geonameId": 108890},
            {"ar": "\u0627\u0644\u062c\u0628\u064a\u0644", "at": [1, 2], "proposed": True, "cityId": 5}]}}
        got = c.proposed_problems(prof)
        self.assertEqual(len(got), 2)
        self.assertIn("108890 (Al Qurayn)", got[0])
        self.assertIn("place 5 (no Latin name)", got[1])
        for line in got:
            self.assertTrue(line.isascii(), line)       # no Arabic in the message
        self.assertEqual(c.proposed_problems({"places": {"ownCount": 0, "list": [{"ar": "x", "proposed": False}]}}), [])
        self.assertEqual(c.proposed_problems({}), [])

    def test_the_command_refuses_a_profile_with_proposed_places_and_passes_a_clean_one(self):
        with open(os.path.join(self.d, "ahsa.json"), "w") as f:
            json.dump({"places": {"list": [{"alt": ["Al Qurayn"], "proposed": True, "geonameId": 1}]}}, f)
        with open(os.path.join(self.d, "najaf.json"), "w") as f:
            json.dump({"places": {"list": [{"alt": ["x"], "geonameId": 2}]}}, f)
        rc, out = run("proposed", "ahsa", "--profiles-dir", self.d)
        self.assertEqual(rc, 1)
        self.assertIn("1 (Al Qurayn)", out)
        self.assertEqual(run("proposed", "najaf", "--profiles-dir", self.d)[0], 0)
        self.assertEqual(run("proposed", "basra", "--profiles-dir", self.d)[0], 1)     # not a profile at all

    def test_the_committed_profiles_are_read_without_error(self):
        # the real folder: najaf lists none; ahsa may list some until the owner confirms them, but the command must run and exit 0 or 1
        self.assertEqual(run("proposed", "najaf")[0], 0)
        self.assertIn(run("proposed", "ahsa")[0], (0, 1))


if __name__ == "__main__":
    unittest.main()
