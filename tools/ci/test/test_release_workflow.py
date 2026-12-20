"""release.yml, run for real where it can be: the step that chooses the base of the delta, and the notes that tell the owner how to sign.

The step "Previous published release (base of the delta)" is cut out of the workflow file and run with bash (-e -o pipefail, as GitHub runs `shell: bash`)
against a fake `gh`. What it must never do is turn a failed GitHub call into "this release has no such asset", because that picks an older base for the
delta, or none, without a word (review of l103-pkg, m3). The notes step is run too: after the signing lines come one `sign.py --verify --pub prod.pub --mup`
line per package, so a package signed with the wrong key is found before it is published (m5).

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
RELEASE_YML = os.path.join(REPO, ".github", "workflows", "release.yml")
MKUPDATE = os.path.join(REPO, "tools", "update", "mkupdate.py")
BASH = shutil.which("bash")

FAKE_GH = r'''#!/usr/bin/env python3
# A fake `gh`: the scenario is a JSON file named by FAKE_GH. Every call is appended to FAKE_GH.calls.
import json, os, shutil, sys
sc = json.load(open(os.environ["FAKE_GH"]))
args = sys.argv[1:]
open(os.environ["FAKE_GH"] + ".calls", "a").write(" ".join(args) + "\n")
def opt(name):
    return args[args.index(name) + 1]
def answer(spec, default_out=""):
    if spec.get("rc", 0):
        sys.stderr.write(spec.get("err", "HTTP 502: Bad Gateway (https://api.github.com/)") + "\n")
        sys.exit(spec["rc"])
    sys.stdout.write(spec.get("out", default_out))
    sys.exit(0)
if args[:2] == ["release", "list"]:
    answer(sc["list"], "")
if args[:2] == ["release", "view"]:
    tag = args[2]
    spec = sc["view"].get(tag, {"rc": 1, "err": "release not found"})
    answer(spec, "".join(n + "\n" for n in spec.get("assets", [])))
if args[:2] == ["release", "download"]:
    tag = args[2]
    spec = sc["download"].get(tag, {})
    if spec.get("rc", 0):
        answer(spec)
    shutil.copy(sc["packages"][tag], os.path.join(opt("--dir"), opt("--pattern")))
    sys.exit(0)
sys.stderr.write("fake gh: unexpected " + " ".join(args) + "\n")
sys.exit(97)
'''


def read(path):
    if not os.path.exists(path):
        return ""
    with open(path, encoding="utf-8") as f:
        return f.read()


def step_script(step_id=None, name=None):
    """The `run: |` text of one step of release.yml, as the shell gets it."""
    with open(RELEASE_YML, encoding="utf-8") as f:
        lines = f.read().split("\n")
    start = None
    for i, line in enumerate(lines):
        if (step_id and line.strip() == "id: %s" % step_id) or (name and line.strip().startswith("- name: " + name)):
            start = i
            break
    assert start is not None, "no such step in release.yml: %s" % (step_id or name)
    run = next(i for i in range(start, len(lines)) if lines[i].strip() == "run: |")
    indent = len(lines[run]) - len(lines[run].lstrip()) + 2
    body = []
    for line in lines[run + 1:]:
        if line.strip() and len(line) - len(line.lstrip()) < indent:
            break
        body.append(line[indent:] if line.strip() else "")
    return "\n".join(body) + "\n"


@unittest.skipUnless(BASH, "needs bash")
class PreviousRelease(unittest.TestCase):
    """prev.outputs.prev is the base of the delta: the highest earlier published release that carries its Mithnah-<ver>-full.mup."""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="mithnah-release-yml-")
        app = os.path.join(cls.tmp, "app")
        os.makedirs(app)
        with open(os.path.join(app, "a.txt"), "wb") as f:
            f.write(b"a")
        cls.packages = {}
        for v in ("1.0.0", "1.0.1", "1.0.2"):
            out = os.path.join(cls.tmp, "Mithnah-%s-full.mup" % v)
            subprocess.run([sys.executable, MKUPDATE, "full", "--app-dir", app, "--version", v, "--out", out], check=True, capture_output=True)
            cls.packages["v" + v] = out
        cls.script = step_script(step_id="prev")
        cls.bin = os.path.join(cls.tmp, "bin")
        os.makedirs(cls.bin)
        for name, text in (("gh", FAKE_GH), ("python", '#!/bin/sh\nexec "%s" "$@"\n' % sys.executable)):
            path = os.path.join(cls.bin, name)
            with open(path, "w") as f:
                f.write(text if name == "python" else text.replace("#!/usr/bin/env python3", "#!%s" % sys.executable, 1))
            os.chmod(path, 0o755)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def run_step(self, scenario, version="1.0.3"):
        work = tempfile.mkdtemp(dir=self.tmp)
        os.symlink(os.path.join(REPO, "tools"), os.path.join(work, "tools"))
        sc = os.path.join(work, "scenario.json")
        scenario.setdefault("packages", self.packages)
        scenario.setdefault("download", {})
        with open(sc, "w") as f:
            json.dump(scenario, f)
        output = os.path.join(work, "github-output")
        env = dict(os.environ, PATH=self.bin + os.pathsep + os.environ["PATH"], FAKE_GH=sc, GITHUB_REPOSITORY="o/r", VERSION=version, GH_TOKEN="x", GITHUB_OUTPUT=output)
        p = subprocess.run([BASH, "-e", "-o", "pipefail", "-c", self.script], cwd=work, env=env, capture_output=True, text=True, timeout=120)
        out = read(output)
        calls = read(sc + ".calls").split("\n")
        return p.returncode, p.stdout + p.stderr, out, calls

    @staticmethod
    def listing(*tags):
        return {"rc": 0, "out": "".join(t + "\n" for t in tags)}

    def test_the_highest_earlier_release_with_its_full_package_is_the_base(self):
        rc, text, out, _ = self.run_step({"list": self.listing("v1.0.1", "v1.0.4", "v1.0.2", "v0.6.0", "v1.0.3"),
                                          "view": {"v1.0.2": {"assets": ["SHA256SUMS", "Mithnah-1.0.2-full.mup"]}, "v1.0.1": {"assets": ["Mithnah-1.0.1-full.mup"]}}})
        self.assertEqual(rc, 0, text)
        self.assertIn("prev=1.0.2\n", out)

    def test_a_release_without_the_asset_is_skipped_and_only_an_exact_name_counts(self):
        rc, text, out, calls = self.run_step({"list": self.listing("v1.0.2", "v1.0.1"),
                                              "view": {"v1.0.2": {"assets": ["Mithnah-1.0.2-setup.exe", "xMithnah-1.0.2-full.mup", "Mithnah-1.0.2-full.mup.sig"]},
                                                       "v1.0.1": {"assets": ["Mithnah-1.0.1-full.mup"]}}})
        self.assertEqual(rc, 0, text)
        self.assertIn("prev=1.0.1\n", out)
        self.assertFalse([c for c in calls if c.startswith("release download v1.0.2")], calls)

    def test_no_release_with_the_asset_means_no_delta_and_says_so(self):
        rc, text, out, _ = self.run_step({"list": self.listing("v0.6.0", "v1.0.2"), "view": {"v0.6.0": {"assets": []}, "v1.0.2": {"assets": ["SHA256SUMS"]}}})
        self.assertEqual(rc, 0, text)
        self.assertIn("prev=\n", out)
        self.assertIn("only the full package is produced", text)

    def test_a_failed_download_of_a_listed_asset_fails_the_job_and_no_older_base_is_taken(self):
        rc, text, out, calls = self.run_step({"list": self.listing("v1.0.2", "v1.0.1"),
                                              "view": {"v1.0.2": {"assets": ["Mithnah-1.0.2-full.mup"]}, "v1.0.1": {"assets": ["Mithnah-1.0.1-full.mup"]}},
                                              "download": {"v1.0.2": {"rc": 1, "err": "HTTP 503: Service Unavailable"}}})
        self.assertNotEqual(rc, 0, "a GitHub error was taken for 'no such asset'; output:\n" + text)
        self.assertNotIn("prev=", out)
        self.assertIn("HTTP 503", text)                    # the error of GitHub is in the log, not thrown away
        self.assertFalse([c for c in calls if "v1.0.1" in c], calls)

    def test_a_failed_listing_of_the_assets_fails_the_job(self):
        rc, text, out, _ = self.run_step({"list": self.listing("v1.0.2", "v1.0.1"), "view": {"v1.0.2": {"rc": 1}, "v1.0.1": {"assets": ["Mithnah-1.0.1-full.mup"]}}})
        self.assertNotEqual(rc, 0, text)
        self.assertNotIn("prev=", out)

    def test_a_failed_list_of_the_releases_fails_the_job_and_does_not_mean_no_release(self):
        rc, text, out, _ = self.run_step({"list": {"rc": 1, "err": "HTTP 401: Bad credentials"}, "view": {}})
        self.assertNotEqual(rc, 0, "a GitHub error was taken for 'no earlier release'; output:\n" + text)
        self.assertNotIn("prev=", out)

    def test_a_package_that_says_another_version_stops_the_job(self):
        wrong = dict(self.packages, **{"v1.0.2": self.packages["v1.0.1"]})
        rc, text, out, _ = self.run_step({"list": self.listing("v1.0.2"), "view": {"v1.0.2": {"assets": ["Mithnah-1.0.2-full.mup"]}}, "packages": wrong})
        self.assertNotEqual(rc, 0, text)
        self.assertIn("says version 1.0.1", text)


CI_YML = os.path.join(REPO, ".github", "workflows", "ci.yml")
VECTORS = os.path.join(REPO, "tests", "data", "update_package_rules.json")
# The SHA-256 of the three published full packages, from each release's own SHA256SUMS and from the digest GitHub gives the asset (they agree).
PUBLISHED = {"1.0.0": "b3b89a45ce66e23d04fe149c281a12ef7c17ce1a59f70a23b4a81ae2492b6686",
             "1.0.1": "224e66c5a6aa4589694f53e8115471cbe12934c6cd0f5e9c591f4c698d6d5682",
             "1.0.2": "96b2575223b9fff5a413e8a9090a9d23434ddeb3e9c9ef7f2762969b3bf0910c"}


def ci_step_script():
    with open(CI_YML, encoding="utf-8") as f:
        lines = f.read().split("\n")
    start = next(i for i, l in enumerate(lines) if l.strip().startswith("- name: 'Package rules - the published packages"))
    run = next(i for i in range(start, len(lines)) if lines[i].strip() == "run: |")
    indent = len(lines[run]) - len(lines[run].lstrip()) + 2
    body = []
    for line in lines[run + 1:]:
        if line.strip() and len(line) - len(line.lstrip()) < indent:
            break
        body.append(line[indent:] if line.strip() else "")
    return start, lines[start], "\n".join(body) + "\n"


@unittest.skipUnless(BASH, "needs bash")
class PublishedPackages(unittest.TestCase):
    """The ci.yml step that reads the three published packages: pinned, bounded in time, and strict about the vectors (m4)."""

    def test_the_pins_are_the_published_hashes_and_the_vectors_note_agrees(self):
        _, title, script = ci_step_script()
        for v, sha in PUBLISHED.items():
            self.assertIn("%s) echo %s ;;" % (v, sha), script, v)
        with open(VECTORS, encoding="utf-8") as f:
            note = json.load(f)["released"]["note"]
        for v in ("1.0.1", "1.0.2"):
            self.assertIn("Mithnah-%s-full.mup sha256 %s" % (v, PUBLISHED[v]), note)

    def run_step(self, package_for, keep_pins=True):
        """The step against a fake `gh` that serves `package_for[version]`, with `timeout` and `sleep` that only say they were called."""
        _, _, script = ci_step_script()
        with tempfile.TemporaryDirectory() as tmp:
            bin_dir = os.path.join(tmp, "bin")
            os.makedirs(bin_dir)
            log = os.path.join(tmp, "calls")
            with open(os.path.join(bin_dir, "gh"), "w") as f:
                f.write(FAKE_GH.replace("#!/usr/bin/env python3", "#!%s" % sys.executable, 1))
            with open(os.path.join(bin_dir, "timeout"), "w") as f:
                f.write('#!/bin/sh\necho "timeout $*" >> "%s"\nshift\nexec "$@"\n' % log)
            with open(os.path.join(bin_dir, "sleep"), "w") as f:
                f.write("#!/bin/sh\nexit 0\n")
            for n in ("gh", "timeout", "sleep"):
                os.chmod(os.path.join(bin_dir, n), 0o755)
            scenario = os.path.join(tmp, "scenario.json")
            with open(scenario, "w") as f:
                json.dump({"packages": {"v" + v: p for v, p in package_for.items()}, "download": {}}, f)
            if not keep_pins:
                for v, p in package_for.items():  # the pins of the fake files, so that only the rest of the step is looked at
                    with open(p, "rb") as f:
                        script = script.replace(PUBLISHED[v], __import__("hashlib").sha256(f.read()).hexdigest())
            env = dict(os.environ, PATH=bin_dir + os.pathsep + os.environ["PATH"], FAKE_GH=scenario, GITHUB_REPOSITORY="o/r", GH_TOKEN="x")
            p = subprocess.run([BASH, "-e", "-o", "pipefail", "-c", script], cwd=REPO, env=env, capture_output=True, text=True, timeout=120)
            return p.returncode, p.stdout + p.stderr, read(log).strip().split("\n")

    @classmethod
    def fake_packages(cls, tmp):
        app = os.path.join(tmp, "app")
        os.makedirs(app)
        with open(os.path.join(app, "not-in-the-vectors.txt"), "wb") as f:
            f.write(b"a")
        out = {}
        for v in PUBLISHED:
            out[v] = os.path.join(tmp, "Mithnah-%s-full.mup" % v)
            subprocess.run([sys.executable, MKUPDATE, "full", "--app-dir", app, "--version", v, "--out", out[v]], check=True, capture_output=True)
        return out

    def test_a_file_that_is_not_the_published_one_fails_on_its_hash(self):
        with tempfile.TemporaryDirectory() as tmp:
            rc, text, calls = self.run_step(self.fake_packages(tmp))
        self.assertNotEqual(rc, 0, text)
        self.assertIn("FAILED", text)
        self.assertIn("not the file that was published", text)
        self.assertNotIn("keeps the package rules", text)       # it never reached the rules

    def test_every_download_is_bounded_by_timeout_120(self):
        with tempfile.TemporaryDirectory() as tmp:
            rc, text, calls = self.run_step(self.fake_packages(tmp))
        self.assertTrue(calls and all(c.startswith("timeout 120 gh release download ") for c in calls), calls)

    def test_a_path_that_is_not_in_the_vectors_fails_the_step(self):
        with tempfile.TemporaryDirectory() as tmp:
            rc, text, _ = self.run_step(self.fake_packages(tmp), keep_pins=False)    # the hash passes, the rules pass, the path is not in the vectors
        self.assertNotEqual(rc, 0, text)
        self.assertIn("keeps the package rules", text)
        self.assertIn("not-in-the-vectors.txt", text)
        self.assertIn("are not in the released group", text)

    def test_the_title_says_what_the_step_checks(self):
        _, title, script = ci_step_script()
        self.assertIn("pinned by SHA-256", title)
        self.assertIn("every path they hold is in the shared vectors", title)
        self.assertIn("--strict", script)
        self.assertIn("sha256sum -c", script)


@unittest.skipUnless(BASH, "needs bash")
class SigningNotes(unittest.TestCase):
    """The notes of the draft are the owner's commands (docs/RELEASE.md, docs/KEYS-PROCEDURE.md say the same)."""

    def notes(self, prev):
        script = step_script(name="Release notes")
        with tempfile.TemporaryDirectory() as work:
            os.makedirs(os.path.join(work, "release"))
            env = dict(os.environ, VERSION="1.0.3", PREV=prev, GITHUB_REPOSITORY="o/r", GITHUB_SHA="0" * 40, REGION_PROFILE="ahsa", FEED_URL_SET="")
            p = subprocess.run([BASH, "-e", "-o", "pipefail", "-c", script], cwd=work, env=env, capture_output=True, text=True, timeout=60)
            self.assertEqual(p.returncode, 0, p.stderr)
            with open(os.path.join(work, "release", "notes.md"), encoding="utf-8") as f:
                return f.read()

    def commands(self, notes):
        block = notes.split("```")[1]
        return [l for l in block.split("\n") if l.strip()]

    def test_every_signed_package_is_verified_with_the_public_key_before_the_feed(self):
        for prev, packages in (("1.0.2", ["Mithnah-1.0.3-full.mup", "Mithnah-1.0.2-to-1.0.3-delta.mup"]), ("", ["Mithnah-1.0.3-full.mup"])):
            cmds = self.commands(self.notes(prev))
            signing = ["python tools/update/sign.py --key prod.key --mup %s" % p for p in packages]
            verifying = ["python tools/update/sign.py --verify --pub prod.pub --mup %s" % p for p in packages]
            for line in signing + verifying:
                self.assertIn(line, cmds, prev)
            feed = next(i for i, l in enumerate(cmds) if "mkupdate.py latest" in l)
            self.assertEqual(cmds[:len(signing)], signing, "the signing lines are as they were")
            self.assertEqual(cmds[len(signing):len(signing) + len(verifying)], verifying, "the --verify lines follow the signing lines at once")
            self.assertLess(max(cmds.index(v) for v in verifying), feed)
            self.assertEqual(len([l for l in cmds if "--verify" in l and "--mup" in l]), len(packages))

    def test_a_sentence_under_the_block_says_to_stop_at_an_invalid_line(self):
        for prev in ("1.0.2", ""):
            notes = self.notes(prev)
            under = notes.split("```")[2]                       # what follows the block of commands
            first = [l for l in under.split("\n") if l.strip()][0]
            self.assertIn("`INVALID`", first)
            self.assertRegex(first, r"stop at that line")
            self.assertIn("run nothing after it and publish nothing", first)

    def test_the_two_documents_say_the_same(self):
        for rel, key in (("docs/RELEASE.md", "key-a.pub"), ("docs/KEYS-PROCEDURE.md", "key-a.pub"), ("tools/update/README.md", "prod.pub")):  # OWNER-HANDOVER has it in Arabic
            with open(os.path.join(REPO, *rel.split("/")), encoding="utf-8") as f:
                text = f.read()
            self.assertTrue(re.search(r"sign\.py --verify --pub %s --mup" % re.escape(key), text), "%s has no `sign.py --verify --pub %s --mup` line" % (rel, key))


if __name__ == "__main__":
    unittest.main()
