"""ci.yml is several jobs that hand work to one another. A step id, an env value or an output does not cross a job: a condition that names one from
another job is simply false, the step is skipped and the job stays green. These tests hold the wiring.   python3 -m unittest discover -s tools/ci/test"""
import os
import re
import sys
import unittest

import yaml

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tools", "ci"))
import check_test_shards  # noqa: E402
with open(os.path.join(REPO, ".github", "workflows", "ci.yml"), encoding="utf-8") as fh:
    JOBS = yaml.safe_load(fh)["jobs"]


def text(job):
    return yaml.safe_dump(job, width=100000)


def needs(job):
    n = job.get("needs") or []
    return [n] if isinstance(n, str) else n


def artifacts(job, action):
    return [s["with"]["name"] for s in job["steps"] if s.get("uses", "").startswith("actions/%s-artifact@" % action)]


class Wiring(unittest.TestCase):
    def test_every_steps_reference_is_an_id_of_its_own_job(self):
        for name, job in JOBS.items():
            ids = {s["id"] for s in job["steps"] if "id" in s}
            self.assertEqual(set(re.findall(r"steps\.([A-Za-z0-9_-]+)\.", text(job))) - ids, set(), name)

    def test_every_needs_reference_is_needed_and_published(self):
        for name, job in JOBS.items():
            for dep, key in re.findall(r"needs\.([A-Za-z0-9_-]+)\.(?:outputs\.)?([A-Za-z0-9_]+)", text(job)):
                self.assertIn(dep, needs(job), name)
                if key != "result":
                    self.assertIn(key, JOBS[dep].get("outputs") or {}, "%s reads %s.%s" % (name, dep, key))

    def test_every_download_has_an_uploader_that_runs_before_it(self):
        for name, job in JOBS.items():
            for art in artifacts(job, "download"):
                self.assertTrue(any(art in artifacts(JOBS[d], "upload") for d in needs(job)), "%s downloads %s" % (name, art))

    def test_no_two_jobs_upload_one_name(self):
        names = [a for job in JOBS.values() for a in artifacts(job, "upload")]
        self.assertEqual(sorted({a for a in names if names.count(a) > 1}), [])

    def test_the_toolchain_variables_are_used_only_where_they_are_set(self):
        for name, job in JOBS.items():
            t = text(job)
            if "env:MINGW_BIN" in t or "env:QT_ROOT_DIR" in t:
                self.assertIn("install-qt-action@", t, name)
            if "env:MINGW_BIN" in t:
                self.assertIn('"MINGW_BIN=', t, name)

    def test_every_job_that_takes_a_file_of_windows_build_checks_its_hash(self):
        for name in ("windows-gates", "start-gates", "acceptance", "wine-installer", "wine-ten-minutes"):
            self.assertIn("needs.windows-build.outputs.installer", text(JOBS[name]), name)
        self.assertIn("needs.windows-build.outputs.exe", text(JOBS["windows-gates"]))
        self.assertIn("needs.windows-build.outputs.exe", text(JOBS["start-gates"]))
        self.assertIn("needs.windows-build.outputs.launcher", text(JOBS["start-gates"]))
        self.assertIn("needs.windows-build.outputs.acc", text(JOBS["acceptance"]))
        self.assertIn("needs.windows-build.outputs.exe", text(JOBS["acceptance"]))

    def test_the_gates_runner_runs_no_other_work(self):
        for name in ("windows-gates", "start-gates"):
            for other in ("ctest ", "cmake ", "acceptance.py"):
                self.assertNotIn(other, text(JOBS[name]), name)
        for other in ("footprint.ps1", "installer_lifecycle.ps1", "run_installed.py", "loadtrace.ps1", "timedate_front.ps1"):
            self.assertNotIn(other, text(JOBS["start-gates"]))

    def test_the_cold_start_is_measured_judged_and_uploaded_by_start_gates_alone(self):
        # it starts with windows-build, not behind another measurement; its verdict is what release.yml reads
        self.assertEqual(needs(JOBS["start-gates"]), ["windows-build"])
        for name, job in JOBS.items():
            runs = "\n".join(s.get("run", "") for s in job["steps"])
            here = name == "start-gates"
            self.assertEqual("coldstart.ps1 -AppDir" in runs, here, name)
            self.assertEqual("coldstart.ps1 -Gate" in runs, here, name)
            self.assertEqual("start-gates-verdict" in artifacts(job, "upload"), here, name)

    def test_no_parallel_ctest_on_windows_or_under_asan(self):
        for name in ("windows-tests", "keyed-release-config", "linux-asan", "linux-asan-heavy"):
            for s in JOBS[name]["steps"]:
                for line in s.get("run", "").split("\n"):
                    if "ctest" in line:
                        self.assertNotRegex(line, r"(\s-j\s*\d|--parallel)", name)

    def test_the_asan_shards_and_the_heavy_job_select_by_one_pair_of_lists(self):
        # the three run lines carry the selectors check_test_shards.py proves; "${NAME}" stands for the list in the shell
        first, second, heavy = [" ".join((flag, '"%s\\$"' % rx[:-1])) for flag, rx in check_test_shards.selectors("${ASAN_HEAVY}", "${ASAN_SHARD2}")]
        zones = JOBS["linux-asan"]
        self.assertEqual(zones["strategy"]["matrix"], {"tz": ["UTC", "Asia/Baghdad", "America/New_York"], "shard": [1, 2]})
        runs = {s["run"]: s.get("if") for s in zones["steps"] if "ctest" in s.get("run", "") and "-N" not in s.get("run", "")}
        flood = [r for r in runs if "--repeat" in r]
        self.assertEqual(len(flood), 1)
        self.assertIn("-R '^test_remote_flood$' --repeat until-fail:5", flood[0])
        self.assertEqual(runs.pop(flood[0]), "matrix.shard == 2")   # once per zone
        self.assertEqual(runs, {"tools/ci/ctest-tz.sh build-asan %s --no-tests=error" % first: "matrix.shard == 1",
                                "tools/ci/ctest-tz.sh build-asan %s --no-tests=error" % second: "matrix.shard == 2"})
        self.assertEqual(JOBS["linux-asan-heavy"]["steps"][-1]["run"], "tools/ci/ctest-tz.sh build-asan %s --no-tests=error" % heavy)
        for job in ("linux-asan", "linux-asan-heavy"):
            checks = [s for s in JOBS[job]["steps"] if 'check_test_shards.py build-asan "$ASAN_HEAVY" "$ASAN_SHARD2"' in s.get("run", "")]
            self.assertEqual([s.get("if") for s in checks], [None], job)

    def test_a_regenerating_goldens_run_ends_red_after_its_uploads(self):
        last = JOBS["goldens"]["steps"][-1]
        self.assertIn("inputs.update_goldens", last["if"])
        self.assertIn("always()", last["if"])
        self.assertTrue(last["run"].rstrip().endswith("exit 1"))
        self.assertNotIn("continue-on-error", last)


    def test_a_rerun_of_the_gates_reruns_the_clock_set_too(self):
        # release.yml takes a verdict only from the run's current attempt: clock-set must be re-run whenever the start gates are re-run
        self.assertIn("start-gates", needs(JOBS["clock-set"]))


def load(name):
    with open(os.path.join(REPO, ".github", "workflows", name), encoding="utf-8") as fh:
        return fh.read()


class FastLane(unittest.TestCase):
    TEXT = load("fast.yml")
    FAST = yaml.safe_load(TEXT)

    def runs(self, jobs):
        return [s["run"] for j in jobs.values() for s in j["steps"] if "run" in s]

    def test_it_never_runs_on_the_branches_ci_and_releases_use_and_a_newer_push_cancels(self):
        on = self.FAST.get("on", self.FAST.get(True))
        self.assertEqual(on, {"push": {"branches-ignore": ["main", "rebuild"]}})
        self.assertEqual(self.FAST["concurrency"], {"group": "fast-${{ github.ref }}", "cancel-in-progress": True})
        self.assertEqual(self.FAST["permissions"], {"contents": "read"})
        self.assertNotIn("secrets.", self.TEXT)
        self.assertNotIn("github.token", self.TEXT)

    def test_its_steps_are_the_ones_of_ci(self):
        ci = self.runs(JOBS)
        own = [r for r in self.runs(self.FAST["jobs"]) if r not in ci]
        self.assertEqual(sorted(r.split()[0] for r in own), ["mkdir", "sudo"], own)

    def test_the_compile_cache_stays_out_of_what_releases(self):
        for name in ("ci.yml", "release.yml"):
            self.assertNotRegex(load(name), r"ccache|actions/cache@|COMPILER_LAUNCHER", name)

    def test_release_reads_ci_and_nothing_of_this_workflow(self):
        self.assertIn("--workflow ci.yml", load("release.yml"))
        self.assertNotIn("fast.yml", load("release.yml"))
        for job in self.FAST["jobs"].values():
            self.assertFalse({"start-gates-verdict", "clock-set-verdict", "mithnah-installer"} & set(artifacts(job, "upload")))


if __name__ == "__main__":
    unittest.main()
