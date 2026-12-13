"""Self-test of tools/ci/check_stage.py and tools/ci/licences.py:  python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
A fake staged tree (placeholder programs, the real content/data, content/tz and licence texts) is built the way stage.ps1 builds it; then one
thing at a time is removed or damaged and the checker must name it."""
import contextlib
import hashlib
import io
import json
import os
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import check_stage  # noqa: E402
import licences  # noqa: E402


def quiet(fn, *a, **kw):
    buf = io.StringIO()
    with contextlib.redirect_stdout(buf):
        r = fn(*a, **kw)
    return r, buf.getvalue()


def make_stage(root, tree_manifest=False):
    stage = os.path.join(root, "stage")
    app = os.path.join(stage, "app")
    os.makedirs(os.path.join(app, "platforms"))
    with open(os.path.join(stage, "launcher.exe"), "wb") as f:
        f.write(b"MZ-launcher")
    for rel in ("mithnah.exe", "platforms/qwindows.dll", "Qt5Core.dll", "Qt5Gui.dll", "Qt5Widgets.dll",
                "libgcc_s_dw2-1.dll", "libstdc++-6.dll", "libwinpthread-1.dll"):
        with open(os.path.join(app, *rel.split("/")), "wb") as f:
            f.write(b"MZ-" + rel.encode())
    os.makedirs(os.path.join(app, "content"))
    with open(os.path.join(app, "content", "content.pack"), "wb") as f:
        f.write(b"MPCK" + b"\0" * 64)
    shutil.copytree(os.path.join(REPO, "content", "data"), os.path.join(app, "content", "data"))
    shutil.copytree(os.path.join(REPO, "content", "tz"), os.path.join(app, "content", "tz"))
    rc, _ = quiet(licences.cmd_stage, REPO, os.path.join(app, "licenses"))
    assert rc == 0
    if tree_manifest:
        write_tree_manifest(app)
    return stage


def write_tree_manifest(app):
    rows = []
    for d, _, names in os.walk(app):
        for n in names:
            if n == ".mithnah-tree":
                continue
            p = os.path.join(d, n)
            rel = os.path.relpath(p, app).replace(os.sep, "/")
            with open(p, "rb") as fh:
                data = fh.read()
            rows.append((rel, hashlib.sha512(data).hexdigest(), len(data)))
    rows.sort()
    with open(os.path.join(app, ".mithnah-tree"), "w", newline="\n") as f:
        f.write("mithnah-tree 1\nversion 0.0.1\n")
        for rel, sha, size in rows:
            f.write("file %s %d %s\n" % (sha, size, rel))


def run_check(stage, **kw):
    return quiet(check_stage.run, stage, REPO, kw.get("pack", ""), kw.get("tree", False), os.path.join(CI, "stage-required.txt"))[0]


class LicenceManifest(unittest.TestCase):
    def test_every_text_is_produced_and_matches_its_hash(self):
        rc, out = quiet(licences.cmd_verify, REPO)
        self.assertEqual(rc, 0, out)

    def test_the_required_licences_are_in_the_manifest(self):
        m = licences.load_manifest(REPO)
        files = {e["file"] for e in m["entries"]}
        # Qt LGPLv3 text + source offer, fonts, GeoNames, every vendored library (PHASE7-ORDERS "Licences are required")
        for want in ("Qt-LGPL-3.0.txt", "Source-offer.txt", "OFL-NotoNaskhArabic.txt", "OFL-ScheherazadeNew.txt", "GeoNames-NOTICE.txt",
                     "CC-BY-4.0.txt", "miniz-LICENSE.txt", "Monocypher-LICENCE.txt", "fdlibm-NOTICE.txt", "qrcodegen-MIT.txt", "Mithnah-MIT.txt"):
            self.assertIn(want, files)

    def test_every_vendored_library_has_an_entry(self):
        m = licences.load_manifest(REPO)
        covered = " ".join(json.dumps(e["origin"]) for e in m["entries"])
        vendored = [os.path.join("core", "third_party", d) for d in os.listdir(os.path.join(REPO, "core", "third_party"))
                    if os.path.isdir(os.path.join(REPO, "core", "third_party", d))]
        vendored += [os.path.join("app", "third_party", d) for d in os.listdir(os.path.join(REPO, "app", "third_party"))
                     if os.path.isdir(os.path.join(REPO, "app", "third_party", d))]
        self.assertGreaterEqual(len(vendored), 4)
        for v in vendored:
            self.assertIn(v.replace(os.sep, "/"), covered, "vendored library %s has no licence entry in packaging/licenses/manifest.json" % v)

    def test_a_changed_licence_text_is_noticed(self):
        m = licences.load_manifest(REPO)
        m["entries"][1]["sha256"] = "0" * 64
        _, problems = licences.render_all(m, REPO)
        self.assertTrue(any("SHA-256" in p and m["entries"][1]["id"] in p for p in problems), problems)

    def test_missing_source_file_is_a_problem(self):
        m = licences.load_manifest(REPO)
        m["entries"][0]["origin"]["path"] = "no/such/LICENSE"
        _, problems = licences.render_all(m, REPO)
        self.assertTrue(any("cannot produce" in p for p in problems), problems)

    def test_crlf_checkout_gives_the_same_hash(self):
        with tempfile.TemporaryDirectory() as t:
            repo = os.path.join(t, "r")
            shutil.copytree(os.path.join(REPO, "packaging"), os.path.join(repo, "packaging"))
            for sub in ("core/third_party", "app/third_party", "app/fonts/data", "tools/content/cldr"):
                shutil.copytree(os.path.join(REPO, *sub.split("/")), os.path.join(repo, *sub.split("/")), ignore=shutil.ignore_patterns("*.ttf"))
            shutil.copy(os.path.join(REPO, "LICENSE"), os.path.join(repo, "LICENSE"))
            for d, _, names in os.walk(repo):
                for n in names:
                    if n.endswith((".txt", ".md", ".c", ".h")) or n in ("LICENSE", "LICENCE.md"):
                        p = os.path.join(d, n)
                        with open(p, "rb") as fh:
                            b = fh.read()
                        with open(p, "wb") as fh:
                            fh.write(b.replace(b"\r\n", b"\n").replace(b"\n", b"\r\n"))
            rc, out = quiet(licences.cmd_verify, repo)
            self.assertEqual(rc, 0, out)

    def test_header_comment_extraction(self):
        text = b"/* @(#)x.c 1.3 */\n/*\n * ====\n * Copyright (C) 1993 Sun.\n *\n * Permission to use it.  \n * ====\n */\nint x;\n"
        self.assertEqual(licences.header_comment(text, "Permission to use"), b"====\nCopyright (C) 1993 Sun.\n\nPermission to use it.\n====\n")
        with self.assertRaises(ValueError):
            licences.header_comment(text, "nothing like this")


class CheckStage(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="check-stage-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.stage = make_stage(self.tmp, tree_manifest=True)
        self.app = os.path.join(self.stage, "app")

    def problems(self, **kw):
        return run_check(self.stage, **kw)

    def assertFails(self, needle, **kw):
        p = self.problems(**kw)
        self.assertTrue(any(needle in x for x in p), "expected a problem mentioning %r, got %r" % (needle, p))

    def test_a_complete_tree_passes(self):
        pack = os.path.join(self.app, "content", "content.pack")
        self.assertEqual(self.problems(pack=pack, tree=True), [])

    def test_missing_data_file_fails(self):
        os.remove(os.path.join(self.app, "content", "data", "regions.json"))
        self.assertFails("regions.json")

    def test_missing_tasbih_fails_by_name(self):
        os.remove(os.path.join(self.app, "content", "data", "tasbih.json"))
        self.assertFails("required file missing: app/content/data/tasbih.json")

    def test_missing_tz_dir_fails(self):
        shutil.rmtree(os.path.join(self.app, "content", "tz"))
        self.assertFails("app/content/tz does not exist")

    def test_missing_zone_file_fails(self):
        os.remove(os.path.join(self.app, "content", "tz", "Asia", "Baghdad"))
        self.assertFails("Asia/Baghdad")

    def test_damaged_zone_file_fails(self):
        with open(os.path.join(self.app, "content", "tz", "Asia", "Baghdad"), "ab") as f:
            f.write(b"x")
        self.assertFails("Asia/Baghdad differs")

    def test_extra_staged_data_file_fails(self):
        with open(os.path.join(self.app, "content", "data", "stray.json"), "w") as f:
            f.write("{}")
        self.assertFails("stray.json is staged but not in the source tree")

    def test_missing_pack_fails(self):
        os.remove(os.path.join(self.app, "content", "content.pack"))
        self.assertFails("content.pack")

    def test_pack_with_bad_magic_fails(self):
        with open(os.path.join(self.app, "content", "content.pack"), "wb") as f:
            f.write(b"NOPE" + b"\0" * 64)
        self.assertFails("pack magic")

    def test_pack_that_is_not_the_one_given_fails(self):
        other = os.path.join(self.tmp, "other.pack")
        with open(other, "wb") as f:
            f.write(b"MPCK" + b"\1" * 64)
        self.assertFails("differs from", pack=other)

    def test_missing_qt_platform_plugin_fails(self):
        os.remove(os.path.join(self.app, "platforms", "qwindows.dll"))
        self.assertFails("app/platforms/qwindows.dll")

    def test_missing_launcher_fails(self):
        os.remove(os.path.join(self.stage, "launcher.exe"))
        self.assertFails("launcher.exe")

    def test_missing_licence_text_fails(self):
        os.remove(os.path.join(self.app, "licenses", "Qt-LGPL-3.0.txt"))
        self.assertFails("Qt-LGPL-3.0.txt")

    def test_whole_licence_folder_missing_fails(self):
        shutil.rmtree(os.path.join(self.app, "licenses"))
        p = self.problems()
        self.assertTrue(any("Source-offer.txt" in x for x in p) and any("NOTICES.txt" in x for x in p), p)

    def test_altered_licence_text_fails(self):
        with open(os.path.join(self.app, "licenses", "miniz-LICENSE.txt"), "ab") as f:
            f.write(b"extra")
        self.assertFails("miniz-LICENSE.txt")

    def test_empty_required_file_fails(self):
        open(os.path.join(self.app, "Qt5Core.dll"), "wb").close()
        self.assertFails("empty: app/Qt5Core.dll")

    def test_tree_manifest_must_list_content_and_licences(self):
        os.remove(os.path.join(self.app, ".mithnah-tree"))
        write_tree_manifest(self.app)
        self.assertEqual(self.problems(tree=True), [])
        # a file added after the manifest was written, in each of the three new areas
        for rel in ("licenses/late.txt", "content/data/late.json", "content/tz/Late"):
            p = os.path.join(self.app, *rel.split("/"))
            with open(p, "w") as f:
                f.write("x")
            self.assertTrue(any("not listed" in x and rel in x for x in self.problems(tree=True)), rel)
            os.remove(p)

    def test_tree_manifest_missing_fails(self):
        os.remove(os.path.join(self.app, ".mithnah-tree"))
        self.assertFails("does not exist", tree=True)

    def test_tree_manifest_hash_mismatch_fails(self):
        with open(os.path.join(self.app, "licenses", "NOTICES.txt"), "ab") as f:
            f.write(b"x")
        self.assertFails("NOTICES.txt does not match", tree=True)

    def test_command_line_exit_codes(self):
        rc, out = quiet(check_stage.main, [self.stage, "--repo", REPO])
        self.assertEqual(rc, 0, out)
        os.remove(os.path.join(self.app, "content", "data", "events.json"))
        rc, out = quiet(check_stage.main, [self.stage, "--repo", REPO])
        self.assertEqual(rc, 1)
        self.assertIn("events.json", out)


class ImportClosure(unittest.TestCase):
    """--pe-imports: a Qt/MinGW DLL that a shipped PE imports must be shipped; Network/WebSockets become required exactly when the exe imports them."""

    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="check-imports-")
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.stage = make_stage(self.tmp)
        self.app = os.path.join(self.stage, "app")
        self.imports = {"mithnah.exe": ["kernel32.dll", "qt5core.dll", "qt5gui.dll", "qt5widgets.dll", "libstdc++-6.dll", "msvcrt.dll"]}

    def run_check(self):
        fn = lambda path: self.imports.get(os.path.basename(path).lower(), ["kernel32.dll"])  # noqa: E731
        return quiet(check_stage.run, self.stage, REPO, "", False, os.path.join(CI, "stage-required.txt"), fn)[0]

    def test_todays_import_set_passes_without_network_dlls(self):
        self.assertEqual(self.run_check(), [])

    def test_exe_importing_qt5network_needs_it_staged(self):
        self.imports["mithnah.exe"] += ["qt5network.dll", "qt5websockets.dll"]
        p = self.run_check()
        self.assertTrue(any("qt5network.dll" in x for x in p) and any("qt5websockets.dll" in x for x in p), p)
        for n in ("Qt5Network.dll", "Qt5WebSockets.dll"):
            with open(os.path.join(self.app, n), "wb") as f:
                f.write(b"MZ")
        self.assertEqual(self.run_check(), [])

    def test_a_plugin_importing_a_missing_runtime_dll_fails(self):
        self.imports["qwindows.dll"] = ["qt5gui.dll", "libwinpthread-1.dll", "libfoo-1.dll"]
        self.assertTrue(any("qwindows.dll" in x and "libfoo-1.dll" in x for x in self.run_check()))

    def test_an_unparsable_pe_is_a_problem(self):
        def boom(path):
            raise ValueError("not a PE file")
        p = quiet(check_stage.run, self.stage, REPO, "", False, os.path.join(CI, "stage-required.txt"), boom)[0]
        self.assertTrue(any("import check" in x and "not a PE" in x for x in p), p)

    def test_the_command_line_flag_needs_pefile_or_fails(self):
        try:
            import pefile  # noqa: F401
            self.skipTest("pefile is installed here; the failure path is the ValueError test above")
        except ImportError:
            pass
        rc, out = quiet(check_stage.main, [self.stage, "--repo", REPO, "--pe-imports"])
        self.assertEqual(rc, 1)
        self.assertIn("pefile", out)


class RequiredListTracksTheApp(unittest.TestCase):
    """The source tree's own readers decide what the app needs: a content/data file that app/, core/ or remote/ mention by name must be in
    tools/ci/stage-required.txt, so a new reader can never be shipped without its file being checked."""

    def test_every_data_file_the_code_names_is_required(self):
        required = set(check_stage.read_required(os.path.join(CI, "stage-required.txt")))
        data_files = sorted(os.listdir(os.path.join(REPO, "content", "data")))
        mentioned = {}
        for top in ("app", "core", "remote"):
            for d, dirs, names in os.walk(os.path.join(REPO, top)):
                dirs[:] = [x for x in dirs if x not in ("third_party", "testhost", "node_modules")]
                for n in names:
                    if not n.endswith((".cpp", ".h")) or n.startswith("test_"):
                        continue
                    with open(os.path.join(d, n), encoding="utf-8", errors="replace") as fh:
                        text = fh.read()
                    # code lines only: comments and doc strings name files too (they do not read them)
                    code = "\n".join(l for l in text.split("\n") if not l.lstrip().startswith(("//", "*", "/*")))
                    for f in data_files:
                        if re.search(r'"[^"\n]*' + re.escape(f) + r'"', code):
                            mentioned.setdefault(f, os.path.relpath(os.path.join(d, n), REPO))
        self.assertGreaterEqual(len(mentioned), 6, "the scan found %s: it is broken" % sorted(mentioned))
        for f, where in mentioned.items():
            self.assertIn("app/content/data/" + f, required, "%s reads content/data/%s, which stage-required.txt does not list" % (where, f))

    def test_every_listed_data_file_exists_in_the_source(self):
        for rel in check_stage.read_required(os.path.join(CI, "stage-required.txt")):
            if rel.startswith("app/content/data/") or rel.startswith("app/content/tz/"):
                self.assertTrue(os.path.isfile(os.path.join(REPO, "content", rel[len("app/content/"):])), rel)


if __name__ == "__main__":
    unittest.main()
