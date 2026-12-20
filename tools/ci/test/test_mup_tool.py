"""Self-test of tools/ci/mup_tool.py against packages built by tools/update/mkupdate.py:  python3 -m unittest discover -s tools/ci/test -p 'test_*.py'"""
import hashlib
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

    def forged(self, path, data=b"x"):
        """A package mkupdate would never build: one file under any name, its payload and hashes right."""
        sys.path.insert(0, os.path.join(HERE, "..", "..", "update"))
        import mup
        manifest = mup.canonical_json({"format": 1, "product": "mithnah", "version": "1.1.0", "kind": "full",
                                       "files": [{"path": path, "size": len(data), "sha512": hashlib.sha512(data).hexdigest(), "source": "package"}]})
        pkg = os.path.join(self.t.name, "forged.mup")
        mup.write_zip(pkg, [(mup.MANIFEST_ENTRY, manifest), (mup.PAYLOAD_PREFIX + path, data)])
        return pkg

    def test_unpack_refuses_a_path_outside_its_folder_and_writes_nothing(self):
        sys.path.insert(0, os.path.join(HERE, "..", "..", "update"))
        import mup
        room = os.path.join(self.t.name, "room")
        target = os.path.join(room, "target")
        put(target, "kept.txt", b"kept")
        outside = os.path.join(room, "evil.dll")
        for path in ("../evil.dll", "a/../../evil.dll", outside.replace(os.sep, "/"), "/evil.dll", "C:/evil.dll", "C:evil.dll", "..\\evil.dll", "COM0.txt"):
            data = b"x"
            files = [{"path": p, "size": 1, "sha512": hashlib.sha512(data).hexdigest(), "source": "package"} for p in ("good.dll", path)]
            listed = {"format": 1, "product": "mithnah", "version": "1.1.0", "kind": "full", "files": files}
            unlisted = dict(listed, files=files[:1])  # the path stands only as a zip entry
            for manifest in (listed, unlisted):
                pkg = os.path.join(self.t.name, "outside.mup")
                mup.write_zip(pkg, [(mup.MANIFEST_ENTRY, mup.canonical_json(manifest)), ("files/good.dll", data), ("files/" + path, data)])
                for out_dir in (target, os.path.join(room, "new")):
                    rc, out = run(TOOL, "unpack", pkg, out_dir)
                    found = sorted(os.path.relpath(os.path.join(d, f), room) for d, _, fs in os.walk(room) for f in fs)
                    self.assertEqual((os.listdir(room), found), (["target"], [os.path.join("target", "kept.txt")]), path)
                    self.assertEqual(rc, 1, out)
                    self.assertIn("INVALID: unsafe path", out)

    def test_unpack_takes_what_only_the_builder_refuses(self):
        long = "b" * 111  # B1: a package that is published must stay unpackable
        rc, out = run(TOOL, "unpack", self.forged(long), os.path.join(self.t.name, "long"))
        self.assertEqual(rc, 0, out)
        self.assertEqual(os.listdir(os.path.join(self.t.name, "long")), [long])

    def test_check_and_rules_refuse_a_path_that_breaks_the_package_rules(self):
        # The tree next to the package holds the very same file, so only the rules can refuse it.
        for path, why in (("COM0.txt", "DOS device"), ("\u0623.json", "not ASCII"), ("b" * 111, "path too long"), ("PROGRA~1.dll", "8.3 alias")):
            tree = os.path.join(self.t.name, "tree-%d" % ord(path[0]))
            put(tree, path, b"x")
            pkg = self.forged(path)
            for args in (("check", pkg, tree), ("rules", pkg)):
                rc, out = run(TOOL, *args)
                self.assertEqual(rc, 1, out)
                self.assertIn("INVALID", out)
                self.assertIn(why, out)

    def test_rules_passes_a_good_package_and_lists_the_paths_the_vectors_do_not_know(self):
        rc, out = run(TOOL, "rules", self.full2)
        self.assertEqual(rc, 0, out)
        self.assertIn("4 files", out)
        rc, out = run(TOOL, "rules", self.full2, "--released", os.path.join(HERE, "..", "..", "..", "tests", "data", "update_package_rules.json"))
        self.assertEqual(rc, 0, out)
        self.assertEqual(out.splitlines()[1:], ["1 paths are not in the released group of update_package_rules.json:", "  'new.dll'"])

    def test_release_yml_checks_every_package_it_builds(self):
        with open(os.path.join(HERE, "..", "..", "..", ".github", "workflows", "release.yml"), encoding="utf-8") as f:
            lines = [line.strip() for line in f if not line.strip().startswith("#")]
        built = [i for i, line in enumerate(lines) if line.startswith("python tools/update/mkupdate.py ")]
        self.assertEqual([lines[i].split()[2] for i in built], ["full", "delta"])
        for i in built:
            out = lines[i].split("--out ")[1].split()[0]
            self.assertTrue(lines[i + 1].startswith("python tools/ci/mup_tool.py check %s stage/app" % out), lines[i + 1])


    def test_rules_strict_fails_on_a_path_that_the_vectors_do_not_know(self):
        import json
        vectors = os.path.join(self.t.name, "vectors.json")
        for known, expect in ((["mithnah.exe", "Qt5Core.dll", "platforms/qwindows.dll", "new.dll"], 0), (["mithnah.exe", "Qt5Core.dll"], 1)):
            with open(vectors, "w") as f:
                json.dump({"released": {"paths": known}}, f)
            rc, out = run(TOOL, "rules", self.full2, "--released", vectors, "--strict")
            self.assertEqual(rc, expect, out)
            if expect:
                self.assertIn("INVALID: 2 paths of", out)
                self.assertIn("'new.dll'", out)
            rc, out = run(TOOL, "rules", self.full2, "--released", vectors)       # without --strict it only lists, as before
            self.assertEqual(rc, 0, out)
        rc, out = run(TOOL, "rules", self.full2, "--strict")
        self.assertEqual(rc, 2, out)
        self.assertIn("--strict needs --released", out)

    def test_a_cut_or_malformed_package_is_invalid_not_a_traceback(self):
        cut = os.path.join(self.t.name, "cut.mup")
        with open(self.full1, "rb") as f, open(cut, "wb") as g:
            g.write(f.read()[:200])
        for args in (("version", cut), ("rules", cut), ("check", cut, self.v1), ("unpack", cut, os.path.join(self.t.name, "never"))):
            rc, out = run(TOOL, *args)
            self.assertEqual(rc, 1, out)
            self.assertTrue(out.startswith("INVALID: "), out)
            self.assertNotIn("Traceback", out)
        self.assertFalse(os.path.exists(os.path.join(self.t.name, "never")))


if __name__ == "__main__":
    unittest.main()
