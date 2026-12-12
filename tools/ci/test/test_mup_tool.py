"""Self-test of tools/ci/mup_tool.py against packages built by tools/update/mkupdate.py:  python3 -m unittest discover -s tools/ci/test -p 'test_*.py'"""
import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "mup_tool.py")
MK = os.path.join(HERE, "..", "..", "update", "mkupdate.py")


def run(*args):
    p = subprocess.run([sys.executable, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True)
    return p.returncode, p.stdout


def put(root, rel, data):
    path = os.path.join(root, *rel.split("/"))
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(data)


class MupToolTest(unittest.TestCase):
    def setUp(self):
        self.t = tempfile.TemporaryDirectory()
        self.addCleanup(self.t.cleanup)
        r = self.t.name
        self.v1, self.v2 = os.path.join(r, "v1"), os.path.join(r, "v2")
        for root, ver in ((self.v1, b"one"), (self.v2, b"two")):
            put(root, "mithnah.exe", b"exe-" + ver)
            put(root, "Qt5Core.dll", b"same" * 1000)
            put(root, "platforms/qwindows.dll", b"plat")
        put(self.v2, "new.dll", b"added")
        self.full1 = os.path.join(r, "1.full.mup")
        self.full2 = os.path.join(r, "2.full.mup")
        self.delta = os.path.join(r, "2.delta.mup")
        self.assertEqual(run(MK, "full", "--app-dir", self.v1, "--version", "1.0.0", "--out", self.full1)[0], 0)
        self.assertEqual(run(MK, "full", "--app-dir", self.v2, "--version", "1.1.0", "--out", self.full2)[0], 0)

    def test_version_and_unpack_roundtrip(self):
        rc, out = run(TOOL, "version", self.full1)
        self.assertEqual((rc, out.strip()), (0, "1.0.0"))
        base = os.path.join(self.t.name, "base")
        rc, out = run(TOOL, "unpack", self.full1, base)
        self.assertEqual(rc, 0, out)
        self.assertEqual(run(TOOL, "check", self.full1, base)[0], 0)

    def test_full_matches_its_tree_and_only_that_tree(self):
        self.assertEqual(run(TOOL, "check", self.full2, self.v2)[0], 0)
        rc, out = run(TOOL, "check", self.full2, self.v1)
        self.assertEqual(rc, 1, out)
        self.assertIn("INVALID", out)

    def test_delta_against_unpacked_previous_full(self):
        base = os.path.join(self.t.name, "base")
        self.assertEqual(run(TOOL, "unpack", self.full1, base)[0], 0)
        rc, out = run(MK, "delta", "--app-dir", self.v2, "--base-dir", base, "--base-version", "1.0.0", "--version", "1.1.0", "--out", self.delta)
        self.assertEqual(rc, 0, out)
        self.assertLess(os.path.getsize(self.delta), os.path.getsize(self.full2))
        rc, out = run(TOOL, "check", self.delta, self.v2, "--base-dir", base)
        self.assertEqual(rc, 0, out)
        # a base that lost an unchanged file cannot rebuild the tree
        os.remove(os.path.join(base, "Qt5Core.dll"))
        rc, out = run(TOOL, "check", self.delta, self.v2, "--base-dir", base)
        self.assertEqual(rc, 1, out)

    def test_unpack_refuses_a_delta(self):
        base = os.path.join(self.t.name, "base")
        run(TOOL, "unpack", self.full1, base)
        run(MK, "delta", "--app-dir", self.v2, "--base-dir", base, "--base-version", "1.0.0", "--version", "1.1.0", "--out", self.delta)
        rc, out = run(TOOL, "unpack", self.delta, os.path.join(self.t.name, "x"))
        self.assertEqual(rc, 2, out)

    def test_tampered_payload_is_refused(self):
        sys.path.insert(0, os.path.join(HERE, "..", "..", "update"))
        import mup
        pairs = mup.read_zip(self.full1)
        pairs = [(n, (b"tampered" if n == "files/mithnah.exe" else d)) for n, d in pairs]
        bad = os.path.join(self.t.name, "bad.mup")
        mup.write_zip(bad, pairs)
        rc, out = run(TOOL, "unpack", bad, os.path.join(self.t.name, "y"))
        self.assertEqual(rc, 1, out)


if __name__ == "__main__":
    unittest.main()
