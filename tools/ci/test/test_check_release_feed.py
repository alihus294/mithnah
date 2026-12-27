"""Self-test of tools/ci/check_release_feed.py and of the release.yml wiring of the update feed (ruling 253), and of the single version line (ruling 254):
python3 -m unittest discover -s tools/ci/test"""
import contextlib
import hashlib
import io
import json
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import check_release_feed as crf  # noqa: E402

R = "alihus294/mithnah"
URL = "https://github.com/alihus294/mithnah/releases/latest/download/latest.json"


def feed(version="1.0.1", names=("Mithnah-1.0.1-full.mup",), tag="v1.0.1", kinds=None):
    pk = []
    for i, n in enumerate(names):
        kind = (kinds or ["full", "delta"])[i]
        pk.append({"kind": kind, "url": "https://github.com/%s/releases/download/%s/%s" % (R, tag, n), "size": 1000, "sha512": hashlib.sha512(n.encode()).hexdigest()})
        if kind == "delta":
            pk[-1]["baseVersion"] = "1.0.0"
    return {"format": 1, "product": "mithnah", "version": version, "packages": pk}


class FeedUrl(unittest.TestCase):
    def test_the_one_feed_url_passes(self):
        self.assertIsNone(crf.check_url(URL, R))
        self.assertEqual(crf.feed_url_for(R), URL)

    def test_anything_else_is_refused(self):
        for bad in (URL.replace("https", "http"), URL.replace("latest/download", "download/v1.0.0"), URL + ".sig", URL.replace("latest.json", "feed.json"),
                    "https://example.com/latest.json", "", URL.replace("alihus294", "someone"), URL + "?x=1"):
            self.assertIsNotNone(crf.check_url(bad, R), bad)
        self.assertIsNotNone(crf.check_url(URL, "no-slash"))


class FeedFile(unittest.TestCase):
    def test_a_feed_with_versioned_package_urls_passes(self):
        self.assertEqual(crf.check_feed(feed(), R, "v1.0.1", ["Mithnah-1.0.1-full.mup"]), [])
        two = feed(names=("Mithnah-1.0.1-full.mup", "Mithnah-1.0.0-to-1.0.1-delta.mup"))
        self.assertEqual(crf.check_feed(two, R, "v1.0.1", ["Mithnah-1.0.1-full.mup", "Mithnah-1.0.0-to-1.0.1-delta.mup", "x"]), [])

    def test_a_package_url_at_latest_is_refused(self):
        f = feed()
        f["packages"][0]["url"] = "https://github.com/%s/releases/latest/download/Mithnah-1.0.1-full.mup" % R
        why = crf.check_feed(f, R, "v1.0.1")
        self.assertTrue(any("latest" in w for w in why), why)

    def test_other_tag_other_repo_other_host_and_a_nested_path_are_refused(self):
        for url in ("https://github.com/%s/releases/download/v1.0.0/Mithnah-1.0.1-full.mup" % R, "https://github.com/x/y/releases/download/v1.0.1/Mithnah-1.0.1-full.mup",
                    "https://example.com/releases/download/v1.0.1/Mithnah-1.0.1-full.mup", "https://github.com/%s/releases/download/v1.0.1/a/Mithnah-1.0.1-full.mup" % R,
                    "http://github.com/%s/releases/download/v1.0.1/Mithnah-1.0.1-full.mup" % R):
            f = feed()
            f["packages"][0]["url"] = url
            self.assertTrue(crf.check_feed(f, R, "v1.0.1"), url)

    def test_version_tag_assets_and_pins(self):
        self.assertTrue(any("version" in w for w in crf.check_feed(feed(version="1.0.0"), R, "v1.0.1")))
        self.assertTrue(any("not attached" in w for w in crf.check_feed(feed(), R, "v1.0.1", ["SHA256SUMS"])))
        f = feed()
        f["packages"][0]["sha512"] = "00"
        self.assertTrue(any("sha512" in w for w in crf.check_feed(f, R, "v1.0.1")))
        self.assertTrue(crf.check_feed({"packages": []}, R, "v1.0.1"))
        self.assertTrue(any("no full" in w for w in crf.check_feed(feed(kinds=["delta"]), R, "v1.0.1")))
        self.assertTrue(crf.check_feed(feed(), R, "latest"))

    def test_every_package_file_name_carries_the_tags_version(self):
        for name in ("Mithnah-1.0.0-full.mup", "Mithnah-1.0.10-full.mup", "Mithnah-11.0.1-full.mup", "Mithnah-full.mup"):
            why = crf.check_feed(feed(names=(name,)), R, "v1.0.1")
            self.assertTrue(any("does not carry the tag's version" in w for w in why), (name, why))
        self.assertEqual(crf.check_feed(feed(names=("Mithnah-1.0.1-full.mup",)), R, "v1.0.1"), [])

    def test_a_delta_must_name_its_base_version_and_a_full_must_not(self):
        two = feed(names=("Mithnah-1.0.1-full.mup", "Mithnah-1.0.0-to-1.0.1-delta.mup"))
        for bad in (None, "", "1.0", "x.y.z", "1.0.1", "1.0.2", 7):
            f = json.loads(json.dumps(two))
            if bad is None:
                del f["packages"][1]["baseVersion"]
            else:
                f["packages"][1]["baseVersion"] = bad
            self.assertTrue(any("baseVersion" in w for w in crf.check_feed(f, R, "v1.0.1")), bad)
        f = json.loads(json.dumps(two))
        f["packages"][0]["baseVersion"] = "1.0.0"
        self.assertTrue(any("full package" in w and "baseVersion" in w for w in crf.check_feed(f, R, "v1.0.1")))

    def test_a_package_that_is_not_an_object_gets_a_clear_message(self):
        for junk in ("Mithnah-1.0.1-full.mup", 7, None, ["x"]):
            f = feed()
            f["packages"].append(junk)
            why = crf.check_feed(f, R, "v1.0.1")          # must not raise
            self.assertTrue(any("package #2 is not an object" in w for w in why), (junk, why))
        only = {"version": "1.0.1", "packages": ["x"]}
        self.assertTrue(any("not an object" in w for w in crf.check_feed(only, R, "v1.0.1")))
        self.assertTrue(any("no full" in w for w in crf.check_feed(only, R, "v1.0.1")))

    def write_files(self, d, names=("Mithnah-1.0.1-full.mup", "Mithnah-1.0.0-to-1.0.1-delta.mup")):
        """Files whose size and sha512 are what the feed states; returns the feed."""
        pk = []
        for n in names:
            body = (n * 40).encode()
            with open(os.path.join(d, n), "wb") as f:
                f.write(body)
            pk.append({"kind": "delta" if "delta" in n else "full", "url": "https://github.com/%s/releases/download/v1.0.1/%s" % (R, n), "size": len(body),
                       "sha512": hashlib.sha512(body).hexdigest()})
            if "delta" in n:
                pk[-1]["baseVersion"] = "1.0.0"
        return {"format": 1, "product": "mithnah", "version": "1.0.1", "packages": pk}

    def test_dir_compares_size_and_sha512_with_the_feed(self):
        with tempfile.TemporaryDirectory() as d:
            doc = self.write_files(d)
            self.assertEqual(crf.check_dir(doc, R, "v1.0.1", d), [])
            with open(os.path.join(d, "Mithnah-1.0.1-full.mup"), "ab") as f:
                f.write(b"x")                                                             # size differs (and so does the hash)
            why = crf.check_dir(doc, R, "v1.0.1", d)
            self.assertTrue(any("bytes, the feed says" in w for w in why), why)
            self.assertTrue(any("sha512" in w for w in why), why)
            with open(os.path.join(d, "Mithnah-1.0.0-to-1.0.1-delta.mup"), "r+b") as f:
                f.write(b"Z")                                                             # same size, other bytes
            why = crf.check_dir(doc, R, "v1.0.1", d)
            self.assertTrue(any("Mithnah-1.0.0-to-1.0.1-delta.mup has sha512" in w for w in why), why)
            os.remove(os.path.join(d, "Mithnah-1.0.0-to-1.0.1-delta.mup"))
            self.assertTrue(any("no such file" in w for w in crf.check_dir(doc, R, "v1.0.1", d)))

    def test_the_command_line_with_dir(self):
        with tempfile.TemporaryDirectory() as d:
            doc = self.write_files(d)
            p = os.path.join(d, "latest.json")
            with open(p, "w") as f:
                json.dump(doc, f)
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(io.StringIO()) as err:
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--dir", d]), 0)
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--dir", d, "--assets", "Mithnah-1.0.1-full.mup,Mithnah-1.0.0-to-1.0.1-delta.mup"]), 0)
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--assets", "Mithnah-1.0.1-full.mup", "--dir", d]), 1)       # the delta is not attached
                os.remove(os.path.join(d, "Mithnah-1.0.1-full.mup"))
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--dir", d]), 1)
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--dir"]), 2)
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--bogus", "1"]), 2)

    def test_the_command_line(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "latest.json")
            with open(p, "w") as f:
                json.dump(feed(), f)
            err = io.StringIO()
            with contextlib.redirect_stdout(io.StringIO()), contextlib.redirect_stderr(err):
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.1", "--assets", "Mithnah-1.0.1-full.mup"]), 0)
                self.assertEqual(crf.main(["x", "feed", p, R, "v1.0.2"]), 1)
                self.assertEqual(crf.main(["x", "url", URL, R]), 0)
                self.assertEqual(crf.main(["x", "url", "http://x", R]), 1)
                self.assertEqual(crf.main(["x"]), 2)

    def test_the_exe_check_finds_ascii_and_utf16_and_refuses_a_build_without_it(self):
        with tempfile.TemporaryDirectory() as d:
            for name, blob in (("a", b"MZ" + URL.encode()), ("w", b"MZ" + URL.encode("utf-16-le")), ("n", b"MZ no url here")):
                with open(os.path.join(d, name), "wb") as f:
                    f.write(blob)
            self.assertTrue(crf.exe_carries(os.path.join(d, "a"), URL))
            self.assertTrue(crf.exe_carries(os.path.join(d, "w"), URL))
            self.assertFalse(crf.exe_carries(os.path.join(d, "n"), URL))


try:
    import yaml
except ImportError:      # without PyYAML the wiring tests are skipped locally (the checker tests still run); under CI they fail (ToolsUnderCI)
    yaml = None
UNDER_CI = bool(os.environ.get("CI"))          # GitHub Actions sets CI=true: there a missing tool fails these tests instead of skipping them


class ToolsUnderCI(unittest.TestCase):
    @unittest.skipUnless(UNDER_CI, "only under CI")
    def test_the_tools_these_tests_need_are_there(self):
        self.assertIsNotNone(yaml, "PyYAML is missing under CI: the release.yml tests of this file would not run")

KEYED_JOB = "keyed-release-config"
FEED_FLAG = "MITHNAH_UPDATE_FEED_URL"
_RESERVED_FEED = re.compile(r"https://[A-Za-z0-9.-]+\.invalid(/[^\s\"'`]*)?")
_ANY_URL = re.compile(r"https?://([^/\s\"'`]+)")


def ci_feed_problems(text):
    """Rulings 253 + 323 on ci.yml text: [] when the feed flag appears only in the keyed-release-config job, every URL in that job is on a
    reserved .invalid host, the flag's value is such a literal (directly or through a FEED_URL env literal), and ci.yml never names the
    repository variable of the feed. Otherwise one reason per problem."""
    problems = []
    if re.search(r"vars\.\s*" + FEED_FLAG, text):
        problems.append("ci.yml references vars.%s" % FEED_FLAG)
    doc = yaml.safe_load(text)
    jobs = doc.get("jobs") or {}
    outside = {k: v for k, v in doc.items() if k != "jobs"}
    if FEED_FLAG in json.dumps(outside):
        problems.append("%s outside the jobs of ci.yml" % FEED_FLAG)
    for name, job in jobs.items():
        blob = json.dumps(job)
        if name != KEYED_JOB:
            if FEED_FLAG in blob:
                problems.append("%s in job %s (only %s may compile a feed in)" % (FEED_FLAG, name, KEYED_JOB))
            continue
        for host in _ANY_URL.findall(blob):
            if not host.lower().endswith(".invalid"):
                problems.append("job %s names a URL on %s (only the reserved .invalid host is allowed)" % (name, host))
        if re.search(r"\$\{\{[^}]*FEED", blob):
            problems.append("job %s takes the feed from an expression" % name)
        for step in job.get("steps") or []:
            env = step.get("env") or {}
            feed_env = env.get("FEED_URL")
            if feed_env is not None and not _RESERVED_FEED.fullmatch(str(feed_env)):
                problems.append("job %s: FEED_URL is %r, not a literal on the reserved .invalid host" % (name, feed_env))
            for value in re.findall(r"-D\s*" + FEED_FLAG + r"=([^\s\"'`]*)", str(step.get("run") or "")):
                if _RESERVED_FEED.fullmatch(value):
                    continue
                if value in ("$env:FEED_URL", "$FEED_URL", "${FEED_URL}") and feed_env is not None:
                    continue    # FEED_URL of this step was checked above
                problems.append("job %s: -D%s=%s is not a literal on the reserved .invalid host" % (name, FEED_FLAG, value))
    return problems


@unittest.skipIf(yaml is None and not UNDER_CI, "PyYAML is not installed (under CI this fails instead)")
class ReleaseWorkflow(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(os.path.join(REPO, ".github", "workflows", "release.yml"), encoding="utf-8") as f:
            cls.text = f.read()
        cls.doc = yaml.safe_load(cls.text)
        cls.steps = cls.doc["jobs"]["release"]["steps"]

    def step(self, needle):
        got = [s for s in self.steps if needle in s.get("name", "")]
        self.assertEqual(len(got), 1, needle)
        return got[0]

    def test_the_feed_url_is_the_repository_variable_checked_and_passed_to_configure(self):
        s = self.step("Update feed URL")
        self.assertEqual(s["env"]["FEED_URL"], "${{ vars.MITHNAH_UPDATE_FEED_URL }}")
        self.assertIn("check_release_feed.py url", s["run"])
        self.assertIn("-DMITHNAH_UPDATE_FEED_URL=$FEED_URL", s["run"])
        self.assertIn("exit 1", s["run"])                                    # a missing variable stops the release: there is no bypass variable (ruling 253)
        self.assertNotIn("WITHOUT_UPDATE_FEED", self.text)
        conf = self.step("Configure + build")["run"]
        self.assertIn("$env:FEED_FLAG", conf)
        self.assertLess(self.steps.index(s), self.steps.index(self.step("Configure + build")))

    def test_the_staged_exe_is_checked_for_the_feed_url(self):
        s = self.step("staged exe carries the feed URL")
        self.assertIn("check_release_feed.py exe stage/app/mithnah.exe", s["run"])
        self.assertLess(self.steps.index(self.step("Stage - tools/ci/stage.ps1")), self.steps.index(s))

    def test_the_notes_name_the_versioned_tag_and_both_feed_files_and_never_latest_for_a_package(self):
        notes = self.step("Release notes")["run"]
        self.assertIn("releases/download/v$VERSION", notes)
        self.assertNotIn("releases/latest/download/Mithnah", notes)
        for needle in ("mkupdate.py latest", "--full-url", "--delta-url", "latest.json.sig", "check_release_feed.py feed latest.json"):
            self.assertIn(needle, notes)

    def test_the_card_is_attached_covered_by_sha256sums_and_its_absence_fails_the_release(self):
        # Ruling 367. Text-level only: the card file itself (docs/card/card-ar.html) is written by another work order and is NOT required to exist here;
        # release.yml checks it at tag time, before anything is built.
        s = self.step("The card (ruling 367)")
        self.assertIn("docs/card/card-ar.html", s["run"])
        self.assertIn("exit 1", s["run"])
        self.assertIn('"release/Mithnah-$VERSION-card-ar.html"', s["run"])
        self.assertLess(self.steps.index(s), self.steps.index(self.step("Full update package")))
        # the name starts with Mithnah-: `sha256sum Mithnah-* > SHA256SUMS` (the step, and the owner's re-run after signing) covers it
        sums = [x for x in self.steps if x.get("name") == "SHA256SUMS"]
        self.assertEqual(len(sums), 1)
        self.assertIn("sha256sum Mithnah-* > SHA256SUMS", sums[0]["run"])
        self.assertLess(self.steps.index(s), self.steps.index(sums[0]))
        self.assertIn('"release/Mithnah-$VERSION-card-ar.html"', self.step("Create (or refresh) the DRAFT release")["run"])
        self.assertIn("Mithnah-$VERSION-card-ar.html", self.step("Release notes")["run"])

    def test_the_ci_workflow_keeps_the_feed_empty(self):
        # Ruling 253, narrowed by ruling 323: only the keyed-release-config job compiles a feed in, and only a literal on the reserved .invalid host.
        with open(os.path.join(REPO, ".github", "workflows", "ci.yml"), encoding="utf-8") as f:
            text = f.read()
        self.assertEqual(ci_feed_problems(text), [])
        self.assertIn(KEYED_JOB, yaml.safe_load(text)["jobs"])

    def test_the_ci_feed_guard_has_teeth(self):
        def wf(keyed_env, keyed_run, other_run="echo build"):
            return yaml.safe_dump({"on": {"push": None}, "jobs": {
                "windows": {"runs-on": "windows-2022", "steps": [{"run": other_run}]},
                KEYED_JOB: {"runs-on": "windows-2022", "steps": [{"env": keyed_env, "run": keyed_run}]}}})
        flag = 'cmake -S . -B build "-DMITHNAH_UPDATE_FEED_URL=$env:FEED_URL"'
        ok = {"FEED_URL": "https://feed.invalid/latest.json"}
        self.assertEqual(ci_feed_problems(wf(ok, flag)), [])                                   # the allowed form
        self.assertEqual(ci_feed_problems(wf({}, "cmake -S . -B build")), [])                  # no feed at all is fine too
        self.assertEqual(ci_feed_problems(wf({}, "cmake -DMITHNAH_UPDATE_FEED_URL=https://feed.invalid/latest.json")), [])
        cases = {
            "flag in another job": wf(ok, flag, other_run="cmake -DMITHNAH_UPDATE_FEED_URL=https://feed.invalid/latest.json"),
            "real feed in the keyed job": wf({"FEED_URL": URL}, flag),
            "real feed via github.repository": wf({"FEED_URL": "https://github.com/${{ github.repository }}/releases/latest/download/latest.json"}, flag),
            "real feed literal in the flag": wf({}, "cmake -DMITHNAH_UPDATE_FEED_URL=" + URL),
            "repository variable in the keyed job": wf({"FEED_URL": "${{ vars.MITHNAH_UPDATE_FEED_URL }}"}, flag),
            "repository variable in the flag": wf({}, "cmake -DMITHNAH_UPDATE_FEED_URL=${{ vars.MITHNAH_UPDATE_FEED_URL }}"),
            "host only looks reserved": wf({"FEED_URL": "https://feed.invalid.example.com/latest.json"}, flag),
            "flag fed from an unchecked variable": wf(ok, 'cmake "-DMITHNAH_UPDATE_FEED_URL=$env:OTHER"'),
            "spaced flag fed from an unchecked variable": wf(ok, 'cmake -D MITHNAH_UPDATE_FEED_URL=$env:OTHER'),
        }
        for name, text in cases.items():
            with self.subTest(name):
                self.assertNotEqual(ci_feed_problems(text), [], name)

    def test_the_workflow_still_only_writes_drafts(self):
        self.assertIn("--draft", self.text)
        self.assertNotIn("gh release edit \"$tag\" --repo \"$GITHUB_REPOSITORY\" --draft=false", self.text)


class VersionLine(unittest.TestCase):
    """Ruling 254: the one version line is CMakeLists.txt project(Mithnah VERSION x.y.z); release.yml, build_installer.ps1 and the exe read it from there."""

    def test_the_single_source_says_1_0_8_and_the_release_regex_reads_it(self):
        with open(os.path.join(REPO, "CMakeLists.txt"), encoding="utf-8") as f:
            text = f.read()
        lines = [l for l in text.splitlines() if re.match(r"^project\(Mithnah VERSION ", l)]
        self.assertEqual(lines, ["project(Mithnah VERSION 1.0.12 LANGUAGES C CXX)"])
        with open(os.path.join(REPO, ".github", "workflows", "release.yml"), encoding="utf-8") as f:
            self.assertIn("project(Mithnah VERSION", f.read())
        with open(os.path.join(REPO, "tools", "ci", "build_installer.ps1"), encoding="utf-8") as f:
            self.assertIn("CMakeLists.txt", f.read())

    def test_no_other_tracked_file_defines_a_second_project_version(self):
        try:
            names = subprocess.run(["git", "ls-files", "-z", "--", "CMakeLists.txt", "*/CMakeLists.txt", "*.cmake"], cwd=REPO, check=True, capture_output=True).stdout.decode().split("\0")
        except (OSError, subprocess.CalledProcessError):
            self.skipTest("not a git checkout")
        hits = []
        for n in filter(None, names):
            if "third_party" in n:
                continue
            with open(os.path.join(REPO, n), encoding="utf-8", errors="replace") as f:
                if re.search(r"^\s*project\(.*\bVERSION\s+[0-9]", f.read(), re.M | re.I):
                    hits.append(n)
        self.assertEqual(hits, ["CMakeLists.txt"])


if __name__ == "__main__":
    unittest.main()
