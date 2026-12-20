"""The checks that the acceptance run, the soak and the integration scenarios make on update\\launcher.log, run over what the REAL launcher code wrote.

tests/fixtures/launcher/*.log are the launcher's own output (tests/unit/launcher/launcher_scenarios.cpp, kept equal to the code by the ctest
test_launcher_events). The predicates are tests/integration/launcher/launcher_log.py, which names events through the launcher's table
(launcher/client/events.h). So a rename of an event, or a change of the order of its keys, turns these tests red here, not in a six-hour run on Windows.

    python3 -m unittest discover -s tests/acceptance -p 'test_*.py'
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, os.path.join(REPO, "tests", "integration", "launcher"))
sys.path.insert(0, os.path.join(REPO, "tools", "ci"))
import launcher_events as table  # noqa: E402
import launcher_log as ll  # noqa: E402


def text_of(*parts):
    with open(os.path.join(REPO, *parts), encoding="utf-8") as f:
        return f.read()

CONSUMERS = ("tests/acceptance/acceptance.py", "tests/soak/soak_b.py", "tests/integration/app/run_installed.py", "tests/integration/launcher/run_scenarios.py")


def story(name):
    return table.fixture_lf(name)


class Predicates(unittest.TestCase):
    def test_a_calm_run_is_one_start_and_no_kill(self):
        for name in ("steady-run", "operator-quit"):                       # acceptance.py step "run", soak_b.py, run_installed.py i1, i2, i9
            log = story(name)
            self.assertEqual(ll.app_starts(log), 1, name)
            self.assertFalse(ll.shows_kill_or_restart(log), name)
            self.assertFalse(ll.shows_start_failure(log), name)
        self.assertTrue(ll.has(story("steady-run"), "launcher.exit", " code=0"))           # run_scenarios.py s1
        self.assertFalse(ll.has(story("steady-run"), "app.quit"))
        self.assertTrue(ll.has(story("operator-quit"), "app.quit"))                         # the operator's quit: run_installed.py wants none in i1, i9

    def test_a_crash_and_a_hang_are_seen(self):
        log = story("crash-and-hang")                                                       # acceptance.py "killed" and "hung" steps, run_scenarios.py s2, s3
        self.assertTrue(ll.has(log, "app.failed", " reason=crash"))
        self.assertTrue(ll.has(log, "app.failed", " reason=hang"))
        self.assertTrue(ll.shows_kill_or_restart(log))
        self.assertGreaterEqual(ll.app_starts(log), 3)
        self.assertEqual(len(ll.lines(log, "app.failed")), 3)
        self.assertTrue(ll.lines(log, "app.failed", "backoff"))

    def test_the_backoff_line_is_ms_then_failures(self):
        # run_scenarios.py s2 looks for " ms=100 failures=1" (the delay scaled by its flag): the keys and their order are the launcher's
        first = ll.lines(story("crash-and-hang"), "backoff")[0]
        self.assertRegex(first, r"event=backoff ms=\d+ failures=1$")
        src = text_of("tests", "integration", "launcher", "run_scenarios.py")
        self.assertIn('" ms=100 failures=1"', src)
        self.assertIn('" ms=200 failures=2"', src)

    def test_a_start_that_fails_is_seen(self):
        self.assertTrue(ll.shows_start_failure(story("cannot-start")))

    def test_the_update_trial_and_the_rejection(self):
        self.assertTrue(ll.has(story("update-applied"), "app.started", " trial=1"))        # acceptance.py "trial" wait
        self.assertEqual(ll.app_starts(story("update-applied")), 2)
        self.assertTrue(ll.has(story("bad-version"), "update.rejected"))                   # acceptance.py: staged again, rejected, never applied
        self.assertFalse(ll.has(story("steady-run"), "update.rejected"))

    def test_the_refused_lines_are_the_only_lines_of_a_refusal(self):
        # run_scenarios.py s21 wants exactly "event=launcher.refused reason=<r>" as the whole event of the line, for each reason of core/data_dir.h
        lines = [l.split(" ", 1)[-1] for l in story("refused").splitlines()]
        self.assertEqual(lines, [ll.ev("launcher.refused") + " reason=data_dir_not_absolute", ll.ev("launcher.refused") + " reason=data_dir_forwarded"])

    def test_the_data_dir_line_names_a_source_and_nothing_else(self):
        for name in table.fixture_names():
            for line in ll.lines(story(name), "launcher.data_dir"):
                self.assertRegex(line, r"^\S+ event=launcher\.data_dir source=(appdata|flag|fallback)$", name)

    def test_the_ci_workflow_regex_matches_the_launcher_line(self):
        # .github/workflows/ci.yml (the staged launcher uses %APPDATA%\\Mithnah): Select-String -Pattern 'event=launcher\\.data_dir source=appdata$'
        yml = text_of(".github", "workflows", "ci.yml")
        m = re.search(r"-Pattern '(event=launcher\\\.data_dir source=appdata\$)'", yml)
        self.assertTrue(m, "ci.yml no longer carries the data_dir check this test pins")
        rx = re.compile(m.group(1))
        hits = [l for l in table.fixture("steady-run").split("\r\n") if rx.search(l)]       # the file as the launcher wrote it: CR LF, a line is a line
        self.assertEqual(len(hits), 1)
        self.assertFalse(any(rx.search(l) for l in ("event=launcher.data_dir source=flag", "event=launcher.data_dir source=fallback")))

    def test_an_event_that_is_not_in_the_table_raises(self):
        with self.assertRaises(KeyError):
            ll.has("", "app.crashed")
        with self.assertRaises(KeyError):
            ll.count("", "app.start")


class IsolatedStart(unittest.TestCase):
    """run_wine.sh, tests/integration/launcher/CMakeLists.txt and tools/ci/wine_ten_minutes.sh start these with `python3 -I`: no PYTHONPATH, no user site and NO
    script folder on sys.path. A script that imports a neighbour (launcher_log, run_scenarios, lib) must put its own folder there first."""

    def test_every_script_that_reads_the_launcher_log_starts_under_python_dash_I(self):
        with tempfile.TemporaryDirectory() as elsewhere:                          # not the repository: nothing can be found by the working folder
            for rel in CONSUMERS:
                r = subprocess.run([sys.executable, "-I", os.path.join(REPO, *rel.split("/")), "--help"], cwd=elsewhere, capture_output=True, text=True, timeout=60)
                self.assertEqual(r.returncode, 0, "%s --help under -I: %s" % (rel, r.stderr[-400:]))
                self.assertIn("usage:", r.stdout, rel)

    def test_the_helpers_start_under_python_dash_I_too(self):
        code = "import sys; sys.path.insert(0, %r); import launcher_log as ll; print(ll.app_starts(''))" % os.path.join(REPO, "tests", "integration", "launcher")
        r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True, timeout=60)
        self.assertEqual((r.returncode, r.stdout.strip()), (0, "0"), r.stderr[-400:])


class NoTypedEventNames(unittest.TestCase):
    def test_the_consumers_name_launcher_events_only_through_the_table(self):
        launcher_events = set(table.table())
        for rel in CONSUMERS:
            with open(os.path.join(REPO, rel), encoding="utf-8") as f:
                for n, line in enumerate(f, 1):
                    if line.lstrip().startswith("#"):
                        continue
                    for name in table.names_in(line):
                        # the app's own events (city.list, update.check, time_store.write ...) are the app's, not the launcher's
                        self.assertNotIn(name, launcher_events,
                                         "%s:%d spells event=%s: use tests/integration/launcher/launcher_log.py" % (rel, n, name))


if __name__ == "__main__":
    unittest.main()
