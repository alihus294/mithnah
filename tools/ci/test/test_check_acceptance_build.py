import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import check_acceptance_build as c  # noqa: E402


def write(root, rel, data):
    p = os.path.join(root, rel)
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "wb") as f:
        f.write(data)


class Scan(unittest.TestCase):
    def test_the_four_switches_come_from_the_contract(self):
        self.assertEqual(c.acceptance_switch_names(), ["test-clock-speed", "test-update-feed", "test-update-pub", "test-usb-dir"])

    def test_test_hooks_is_not_acceptance_only(self):
        self.assertNotIn("test-hooks", c.acceptance_switch_names())

    def test_finds_ascii_utf16_and_every_form_of_a_key(self):
        names, keys = c.acceptance_switch_names(), c.test_keys()
        self.assertGreaterEqual(len(keys), 7)       # RFC 8032 vectors + the committed test keys
        k = keys[0]
        for blob in (c.needles_for_key(k)):
            f, g = c.scan(b"MZ" + b"\0" * 9 + blob + b"tail", names, keys)
            self.assertTrue(g[k], blob[:8])
        for n in names:
            for blob in c.needles_for_text(n):
                f, _ = c.scan(b"x" + blob + b"y", names, keys)
                self.assertTrue(f[n])
        f, g = c.scan(b"--test-hooks only, a shipped exe", names, keys)
        self.assertFalse(any(f.values()) or any(g.values()))

    def test_the_committed_test_keys_are_among_the_needles(self):
        self.assertIn(open(os.path.join(c.REPO, "tools", "update", "test-keys", "test-key-a.pub")).read().strip(), c.test_keys())


class Compare(unittest.TestCase):
    def trees(self, tweak=None):
        d = tempfile.mkdtemp()
        a, b = os.path.join(d, "a"), os.path.join(d, "b")
        for root, exe in ((a, b"shipped"), (b, b"acceptance")):
            write(root, "launcher.exe", b"L")
            write(root, "app/mithnah.exe", exe)
            write(root, "app/Qt5Core.dll", b"core")
            write(root, "app/content/content.pack", b"pack")
        if tweak:
            tweak(a, b)
        return a, b

    def test_only_the_exe_differs_passes(self):
        a, b = self.trees()
        problems, n, differ = c.compare(a, b)
        self.assertEqual(problems, [])
        self.assertEqual(differ, ["app/mithnah.exe"])
        self.assertEqual(n, 4)

    def test_an_extra_file_is_caught_on_either_side(self):
        for side in (0, 1):
            a, b = self.trees(lambda a, b: write((a, b)[side], "app/extra.dll", b"x"))
            problems, _, _ = c.compare(a, b)
            self.assertTrue(any("only in the" in p for p in problems), problems)

    def test_another_file_differing_is_caught(self):
        a, b = self.trees(lambda a, b: write(b, "app/Qt5Core.dll", b"other"))
        problems, _, _ = c.compare(a, b)
        self.assertTrue(any("other than" in p for p in problems), problems)

    def test_an_identical_exe_is_a_failed_option(self):
        a, b = self.trees(lambda a, b: write(b, "app/mithnah.exe", b"shipped"))
        problems, _, _ = c.compare(a, b)
        self.assertTrue(any("compiled nothing" in p for p in problems), problems)


class Cache(unittest.TestCase):
    def test_on_is_refused_off_and_missing_pass(self):
        for text, bad in (("MITHNAH_ACCEPTANCE_BUILD:BOOL=ON\n", True), ("MITHNAH_ACCEPTANCE_BUILD:BOOL=OFF\n", False), ("X:BOOL=ON\n", False),
                          ("MITHNAH_ACCEPTANCE_BUILD=1\n", True), ("//doc\nMITHNAH_ACCEPTANCE_BUILD:BOOL=on\n", True)):
            self.assertEqual(bool(c.cache_problems(text)), bad, text)


if __name__ == "__main__":
    unittest.main()
