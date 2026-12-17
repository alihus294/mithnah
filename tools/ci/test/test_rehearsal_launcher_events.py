"""Ruling 439 (coherence finding M2): the rehearsal's "launcher: no rollback, rejection or failed step" check reads the launcher's REAL event names.

Every `event=<name>` the launcher sources can write must be classified in tools/ci/rehearsal.py, as a failure (LAUNCHER_FAILURE_EVENTS) or as
benign (LAUNCHER_BENIGN_EVENTS). A new launcher event fails this test until somebody decides which it is; a classified name that the launcher
no longer writes fails it too (the old check matched `swap.failed`, which no launcher line ever wrote).

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import rehearsal as rh  # noqa: E402

LAUNCHER = os.path.join(REPO, "launcher")
CHECK = "launcher: no rollback, rejection or failed step"


def launcher_events():
    """{name: [path:line]} of every event the launcher's C++ sources write, read with the rehearsal's own pattern (rh.LAUNCHER_EVENT).
    A name built from two pieces (`"event=app." + (x ? "a" : "b")`) is expanded with the string literals that follow it on the same line; a
    piece with no literal after it is an error. So is any `event=` not followed by a lowercase letter (a name from a variable, or uppercase):
    no launcher line may escape the classification."""
    found = {}
    for root, _dirs, files in os.walk(LAUNCHER):
        for f in sorted(files):
            if not f.endswith((".cpp", ".h", ".hpp", ".inc")):
                continue
            path = os.path.join(root, f)
            with open(path, encoding="utf-8", errors="replace") as fh:
                for no, line in enumerate(fh, 1):
                    where = "%s:%d" % (os.path.relpath(path, REPO), no)
                    for m in re.finditer(r"event=", line):
                        if not re.match(r"[a-z]", line[m.end():m.end() + 1]):
                            raise AssertionError("%s: `event=` is not followed by a lowercase event name: %s" % (where, line.strip()))
                    for m in rh.LAUNCHER_EVENT.finditer(line):
                        name = m.group(1)
                        if name.endswith("."):
                            tails = re.findall(r'"([a-z_][a-z0-9_]*)"', line[m.end():])
                            if not tails:
                                raise AssertionError("%s: event name %r is built from pieces this test cannot resolve" % (where, name))
                            for t in tails:
                                found.setdefault(name + t, []).append(where)
                        else:
                            found.setdefault(name, []).append(where)
    return found


def is_legacy(name):
    why = rh.LAUNCHER_FAILURE_EVENTS.get(name) or rh.LAUNCHER_BENIGN_EVENTS.get(name) or ""
    return why.startswith(rh.LEGACY_MARK)


def check(res):
    got = [(ok, lines) for n, ok, lines in res if n == CHECK]
    assert len(got) == 1, [n for n, _o, _l in res]
    return got[0]


GOOD_LAUNCHER = """2026-12-20T00:36:01.100 event=launcher.start splash_painted_ms=40
2026-12-20T00:36:03.200 event=app.started trial=0
2026-12-20T02:11:04.000 event=app.apply_update
2026-12-20T02:11:05.000 event=update.staged version=1.0.1 armed=1
2026-12-20T02:11:09.000 event=app.started trial=1
2026-12-20T02:11:14.000 event=update.confirmed version=1.0.1
2026-12-20T02:11:14.100 event=trial.confirmed
"""
GOOD_APP = """2026-12-19T21:36:30.000Z WARN  update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=delta
2026-12-19T23:11:03.500Z WARN  update armed 1.0.1 (window): exit 75
"""

# The full launcher.log of the v1.0.1 rehearsal, run 50178688125, copied verbatim from the run artifact rehearsal-v1.0.1-ok (logs/launcher.log),
# CRLF line ends included (the launcher writes them on Windows). The order check quotes 7 of its 13 lines; the other 6 (update.space, journal x3,
# stop, launcher.exit) are benign. The app lines are the two that the same run's evidence quoted.
REAL_1_0_1_LAUNCHER = """2026-12-18T02:01:08.919 event=launcher.start splash_painted_ms=544
2026-12-18T02:01:08.932 event=app.started trial=0
2026-12-18T02:02:09.910 event=app.apply_update
2026-12-18T02:02:09.925 event=update.staged version=1.0.1 armed=1
2026-12-18T02:02:09.925 event=update.space need=87935238 free=82701168640
2026-12-18T02:02:09.925 event=journal phase=build version=1.0.1 attempts=1
2026-12-18T02:02:14.955 event=journal phase=swap version=1.0.1 attempts=1
2026-12-18T02:02:14.971 event=journal phase=trial version=1.0.1 attempts=1
2026-12-18T02:02:15.002 event=app.started trial=1
2026-12-18T02:02:15.104 event=update.confirmed version=1.0.1
2026-12-18T02:02:15.121 event=trial.confirmed
2026-12-18T02:02:16.472 event=stop
2026-12-18T02:02:16.472 event=launcher.exit code=0
""".replace("\n", "\r\n")
REAL_1_0_1_APP = """2026-12-17T23:01:11.350Z WARN  update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=delta
2026-12-17T23:02:09.865Z WARN  update armed 1.0.1 (window): exit 75
"""


class Classification(unittest.TestCase):
    def test_the_extractor_sees_the_launcher(self):
        ev = launcher_events()
        for name in ("launcher.start", "update.staged", "trial.confirmed", "swap.undone", "app.apply_update", "app.restart", "journal", "stop"):
            self.assertIn(name, ev)
        self.assertNotIn("app", ev)                                  # the two-piece apply line is expanded, never a bare "app"

    def test_every_launcher_event_is_classified(self):
        known = set(rh.LAUNCHER_FAILURE_EVENTS) | set(rh.LAUNCHER_BENIGN_EVENTS)
        missing = {n: w for n, w in launcher_events().items() if n not in known}
        self.assertEqual(missing, {}, "classify each new launcher event in tools/ci/rehearsal.py as failure or benign")

    def test_every_classified_event_is_written_by_the_launcher(self):
        # A name the launcher stopped writing stays classified, marked legacy: an older base launcher in the rehearsal may still write it.
        ev = launcher_events()
        stale = sorted(n for n in list(rh.LAUNCHER_FAILURE_EVENTS) + list(rh.LAUNCHER_BENIGN_EVENTS) if n not in ev and not is_legacy(n))
        self.assertEqual(stale, [], "these names are classified but no launcher source writes them: mark them %r or remove them" % rh.LEGACY_MARK)
        wrongly = sorted(n for n in ev if is_legacy(n))
        self.assertEqual(wrongly, [], "these names are marked legacy but the launcher still writes them")

    def test_no_event_is_both_and_every_one_has_a_reason(self):
        self.assertEqual(set(rh.LAUNCHER_FAILURE_EVENTS) & set(rh.LAUNCHER_BENIGN_EVENTS), set())
        for table in (rh.LAUNCHER_FAILURE_EVENTS, rh.LAUNCHER_BENIGN_EVENTS):
            for name, why in table.items():
                self.assertTrue(why.strip(), name)

    def test_the_success_path_is_benign(self):
        for name in ("launcher.start", "app.started", "app.apply_update", "update.staged", "update.confirmed", "trial.confirmed", "journal",
                     "update.space", "stop", "app.quit", "launcher.exit"):
            self.assertIn(name, rh.LAUNCHER_BENIGN_EVENTS)


class FailedStepCheck(unittest.TestCase):
    def run_eval(self, launcher, app=GOOD_APP):
        return rh.evaluate(launcher, app, "1.0.0", "1.0.1", "1.0.1", "h1", "h1")

    def test_the_real_1_0_1_run_still_passes(self):
        res = rh.evaluate(REAL_1_0_1_LAUNCHER, REAL_1_0_1_APP, "1.0.0", "1.0.1", "1.0.1", "h1", "h1", expected_kind="delta")
        self.assertEqual([n for n, ok, _ in res if not ok], [])
        self.assertEqual(check(res), (True, ["(none)"]))

    def test_swap_undone_then_a_later_successful_confirm_fails(self):
        log = GOOD_LAUNCHER.replace("2026-12-20T02:11:09.000 event=app.started trial=1\n",
                                    "2026-12-20T02:11:06.000 event=swap.undone\n"
                                    "2026-12-20T02:11:08.000 event=update.staged version=1.0.1 armed=1\n"
                                    "2026-12-20T02:11:09.000 event=app.started trial=1\n")
        res = self.run_eval(log)
        self.assertTrue(next(ok for n, ok, _ in res if n.startswith("launcher: start, apply, trial, healthy")))   # the order alone looks fine
        ok, lines = check(res)
        self.assertFalse(ok)
        self.assertEqual(lines, ["2026-12-20T02:11:06.000 event=swap.undone"])

    def test_each_failure_event_fails_the_check(self):
        for name in sorted(rh.LAUNCHER_FAILURE_EVENTS):
            line = "2026-12-20T02:11:10.000 event=%s code=x" % name
            log = GOOD_LAUNCHER.replace("2026-12-20T02:11:14.000", line + "\n2026-12-20T02:11:14.000")
            ok, lines = check(self.run_eval(log))
            self.assertFalse(ok, name)
            self.assertEqual(lines, [line], name)

    def test_each_benign_event_leaves_the_check_green(self):
        for name in sorted(rh.LAUNCHER_BENIGN_EVENTS):
            log = GOOD_LAUNCHER + "2026-12-20T02:11:20.000 event=%s x=1\n" % name
            self.assertEqual(check(self.run_eval(log)), (True, ["(none)"]), name)

    def test_an_unknown_event_fails_closed_and_says_so(self):
        log = GOOD_LAUNCHER + "2026-12-20T02:11:20.000 event=swap.something_new\n"
        ok, lines = check(self.run_eval(log))
        self.assertFalse(ok)
        self.assertEqual(len(lines), 1)
        self.assertIn("event=swap.something_new", lines[0])
        self.assertIn("unknown launcher event", lines[0])

    def test_a_prefix_is_not_a_match(self):
        # app.failedx is not app.failed: an event name is matched whole, so this line is an unknown event (and still fails)
        ok, lines = check(self.run_eval(GOOD_LAUNCHER + "2026-12-20T02:11:20.000 event=app.failedx\n"))
        self.assertFalse(ok)
        self.assertIn("unknown launcher event", lines[0])


if __name__ == "__main__":
    unittest.main()
