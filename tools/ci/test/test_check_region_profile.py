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


if __name__ == "__main__":
    unittest.main()
