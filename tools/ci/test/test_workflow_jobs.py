"""ci.yml is several jobs that hand work to one another. A step id, an env value or an output does not cross a job: a condition that names one from
another job is simply false, the step is skipped and the job stays green. These tests hold the wiring.   python3 -m unittest discover -s tools/ci/test"""
import os
import re
import unittest

import yaml

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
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
        for name in ("windows-gates", "acceptance", "wine-installer", "wine-ten-minutes"):
            self.assertIn("needs.windows-build.outputs.installer", text(JOBS[name]), name)
        self.assertIn("needs.windows-build.outputs.exe", text(JOBS["windows-gates"]))
        self.assertIn("needs.windows-build.outputs.acc", text(JOBS["acceptance"]))
        self.assertIn("needs.windows-build.outputs.exe", text(JOBS["acceptance"]))

    def test_the_gates_runner_runs_no_other_work(self):
        t = text(JOBS["windows-gates"])
        for other in ("ctest ", "cmake ", "acceptance.py"):
            self.assertNotIn(other, t)

    def test_no_parallel_ctest_on_windows_or_under_asan(self):
        for name in ("windows-tests", "keyed-release-config", "linux-asan", "linux-asan-heavy"):
            for s in JOBS[name]["steps"]:
                for line in s.get("run", "").split("\n"):
                    if "ctest" in line:
                        self.assertNotRegex(line, r"(\s-j\s*\d|--parallel)", name)

    def test_the_asan_zones_and_the_heavy_job_select_by_one_list(self):
        zones, heavy = text(JOBS["linux-asan"]), text(JOBS["linux-asan-heavy"])
        self.assertIn('ctest-tz.sh build-asan -E "^(${ASAN_HEAVY})\\$" --no-tests=error', JOBS["linux-asan"]["steps"][-2]["run"])
        self.assertIn('ctest-tz.sh build-asan -R "^(${ASAN_HEAVY})\\$" --no-tests=error', JOBS["linux-asan-heavy"]["steps"][-1]["run"])
        for t in (zones, heavy):
            self.assertIn('check_test_shards.py build-asan "$ASAN_HEAVY"', t)

    def test_a_regenerating_goldens_run_ends_red_after_its_uploads(self):
        last = JOBS["goldens"]["steps"][-1]
        self.assertIn("inputs.update_goldens", last["if"])
        self.assertIn("always()", last["if"])
        self.assertTrue(last["run"].rstrip().endswith("exit 1"))
        self.assertNotIn("continue-on-error", last)


if __name__ == "__main__":
    unittest.main()
