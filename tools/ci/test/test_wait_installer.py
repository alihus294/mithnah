"""tools/ci/wait_installer.sh (soak B waits for its installer), run with a stand-in gh:  python3 -m unittest discover -s tools/ci/test"""
import json
import os
import subprocess
import tempfile
import unittest

import yaml

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
SCRIPT = os.path.join(REPO, "tools", "ci", "wait_installer.sh")
SHA = "a" * 40

# Each call of `gh run view` takes the next state of the scenario (the last one stays); `gh api` answers the artifact count of that same state.
FAKE_GH = r'''#!/usr/bin/env python3
import json, os, sys
d = os.environ["FAKE_DIR"]
sc = json.load(open(os.path.join(d, "scenario.json")))
n_file = os.path.join(d, "n")
n = int(open(n_file).read()) if os.path.exists(n_file) else 0
args = sys.argv[1:]
if args[:2] == ["run", "list"]:
    print("\n".join(sc.get("list", [])))
elif args[:2] == ["run", "view"]:
    open(n_file, "w").write(str(n + 1))
    st = sc["states"][min(n, len(sc["states"]) - 1)]
    print("|".join([st.get("sha", "a" * 40), st["status"], st.get("conclusion", ""), "ci"]))
elif args[0] == "api":
    print(sc["states"][min(n - 1, len(sc["states"]) - 1)]["have"])
elif args[:2] == ["run", "download"]:
    os.makedirs("inst")
    open(os.path.join(d, "downloaded"), "w").write(args[2])
'''


def run(states=None, run_id="7", hours="5", minutes="355", runs=()):
    with tempfile.TemporaryDirectory() as d:
        gh = os.path.join(d, "gh")
        with open(gh, "w") as f:
            f.write(FAKE_GH)
        os.chmod(gh, 0o755)
        with open(os.path.join(d, "scenario.json"), "w") as f:
            json.dump({"states": states or [], "list": list(runs)}, f)
        env = dict(os.environ, PATH=d + os.pathsep + os.environ["PATH"], FAKE_DIR=d, GITHUB_REPOSITORY="o/r", GITHUB_SHA=SHA, RUN_ID=run_id,
                   SOAK_HOURS=hours, JOB_MINUTES=minutes, POLL_S="0", GITHUB_STEP_SUMMARY="")
        p = subprocess.run(["bash", SCRIPT], cwd=d, env=env, capture_output=True, text=True, timeout=60)
        got = os.path.join(d, "downloaded")
        return p.returncode, p.stdout + p.stderr, open(got).read() if os.path.exists(got) else None


BUILDING = {"status": "in_progress", "have": 0}
UPLOADED = {"status": "in_progress", "have": 1}


class Wait(unittest.TestCase):
    def test_it_waits_until_the_installer_is_there(self):
        rc, out, got = run([BUILDING, BUILDING, UPLOADED])
        self.assertEqual((rc, got), (0, "7"), out)
        self.assertIn("has not finished", out)

    def test_a_run_that_ended_without_an_installer_fails_at_once(self):
        rc, out, got = run([BUILDING, {"status": "completed", "conclusion": "success", "have": 0}])
        self.assertEqual((rc, got), (1, None))
        self.assertIn("ended without", out)

    def test_a_red_run_and_a_run_of_another_commit_are_refused(self):
        for st in ({"status": "completed", "conclusion": "failure", "have": 1}, {"status": "in_progress", "have": 1, "sha": "b" * 40}):
            rc, out, got = run([st])
            self.assertEqual((rc, got), (1, None), out)

    def test_the_wait_ends_where_the_soak_hours_would_no_longer_fit(self):
        rc, out, got = run([BUILDING], hours="5.5", minutes="345")     # 345 - 330 - 15 = no time to wait at all
        self.assertEqual((rc, got), (1, None))
        self.assertIn("cut the 5.5 h soak short", out)
        rc, out, got = run([UPLOADED], hours="6")
        self.assertEqual(rc, 1)
        self.assertIn("does not fit", out)

    def test_without_a_run_id_it_takes_the_run_of_the_commit(self):
        rc, out, got = run([UPLOADED], run_id="", runs=["9|in_progress|", "8|completed|success"])
        self.assertEqual((rc, got), (0, "8"), out)
        rc, out, got = run([UPLOADED], run_id="", runs=["9|in_progress|", "8|completed|failure"])
        self.assertEqual((rc, got), (0, "9"), out)
        rc, out, got = run([UPLOADED], run_id="", runs=["8|completed|failure"])
        self.assertEqual((rc, got), (1, None), out)

    def test_soak_yml_tells_the_script_the_job_timeout(self):
        with open(os.path.join(REPO, ".github", "workflows", "soak.yml"), encoding="utf-8") as f:
            job = yaml.safe_load(f)["jobs"]["soak-b"]
        step = next(s for s in job["steps"] if "wait_installer.sh" in s.get("run", ""))
        self.assertEqual(step["env"]["JOB_MINUTES"], str(job["timeout-minutes"]))
        self.assertLessEqual(job["timeout-minutes"], 360)


if __name__ == "__main__":
    unittest.main()
