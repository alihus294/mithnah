"""Ruling 439 (coherence finding M2): the rehearsal's "launcher: no rollback, rejection or failed step" check reads the launcher's REAL event names.

Every event of the launcher's table (launcher/client/events.h, owned by the launcher; ruling 448, M3) must be classified in tools/ci/rehearsal.py, as a
failure (LAUNCHER_FAILURE_EVENTS) or as benign (LAUNCHER_BENIGN_EVENTS), and the classes must be the table's (Fault / Normal). A new launcher event fails
this test until somebody decides which it is; a classified name that the launcher no longer writes fails it too (the old check matched `swap.failed`,
which no launcher line ever wrote). The log lines used below are the producer's own output (tests/fixtures/launcher), not typed.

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
import launcher_events as lev  # noqa: E402
import rehearsal as rh  # noqa: E402

CHECK = "launcher: no rollback, rejection or failed step"


def line_of(text, needle):
    """The one line of `text` that contains `needle`."""
    hits = [l for l in text.splitlines() if needle in l]
    assert len(hits) == 1, (needle, hits)
    return hits[0]


def written_events():
    """{name: first source that writes it}: the events of the table whose constant (event::Xyz) a source of launcher/ really uses. A row that nothing in
    launcher/ uses any more is not written: it is retired, and its classification must say so (rehearsal.LEGACY_MARK). The ctest test_launcher_events
    additionally makes the running launcher write each one."""
    ids = lev.identifiers()
    found = {}
    for dp, _dn, fns in os.walk(os.path.join(REPO, "launcher")):
        for fn in sorted(fns):
            if not fn.endswith((".cpp", ".h")):
                continue
            path = os.path.join(dp, fn)
            with open(path, encoding="utf-8") as f:
                text = re.sub(r"//[^\n]*", "", f.read())                                  # a comment does not write a line
            for used in set(re.findall(r"\bevent::([A-Z]\w*)", text)):
                if used in ids:
                    found.setdefault(ids[used], os.path.relpath(path, REPO).replace(os.sep, "/"))
    return found


def real_lines():
    """{name: one real launcher.log line of that event, LF, as the producer's stories wrote it}: the first one in the fixtures' order."""
    found = {}
    for story in lev.fixture_names():
        for line in lev.fixture_lf(story).splitlines():
            for name in lev.names_in(line):
                found.setdefault(name, line)
    return found


def is_legacy(name):
    why = rh.LAUNCHER_FAILURE_EVENTS.get(name) or rh.LAUNCHER_BENIGN_EVENTS.get(name) or ""
    return why.startswith(rh.LEGACY_MARK)


def check(res):
    got = [(ok, lines) for n, ok, lines in res if n == CHECK]
    assert len(got) == 1, [n for n, _o, _l in res]
    return got[0]


# The story the rehearsal reads, as the real launcher code wrote it (tests/fixtures/launcher/update-applied.log), LF line ends. The CRLF original is
# checked below, and so is the real log of run 50178688125.
GOOD_LAUNCHER = lev.fixture_lf("update-applied")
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
    def test_the_launcher_sources_write_the_events_the_table_lists(self):
        ev = written_events()
        self.assertEqual(sorted(set(lev.table()) - set(ev)), [], "rows of launcher/client/events.h that no launcher source uses: retired? see launcher/README.md 4b")
        self.assertEqual(ev["launcher.start"], "launcher/client/events.h")                  # the four process-level lines are built there ...
        self.assertEqual(ev["swap.undone"], "launcher/core/update_applier.cpp")             # ... the others where they happen
        self.assertEqual(ev["app.started"], "launcher/core/supervisor.cpp")
        for name in ("app.apply_update", "app.restart"):                                    # the one two-way line of supervisor.cpp
            self.assertEqual(ev[name], "launcher/core/supervisor.cpp", name)

    def test_every_launcher_event_is_classified(self):
        known = set(rh.LAUNCHER_FAILURE_EVENTS) | set(rh.LAUNCHER_BENIGN_EVENTS)
        missing = {n: w for n, w in written_events().items() if n not in known}
        self.assertEqual(missing, {}, "classify each new launcher event in tools/ci/rehearsal.py as failure or benign")

    def test_every_classified_event_is_written_by_the_launcher(self):
        # A name the launcher stopped writing stays classified, marked legacy: an older base launcher in the rehearsal may still write it.
        ev = written_events()
        stale = sorted(n for n in list(rh.LAUNCHER_FAILURE_EVENTS) + list(rh.LAUNCHER_BENIGN_EVENTS) if n not in ev and not is_legacy(n))
        self.assertEqual(stale, [], "these names are classified but no launcher source writes them: mark them %r or remove them" % rh.LEGACY_MARK)
        wrongly = sorted(n for n in ev if is_legacy(n))
        self.assertEqual(wrongly, [], "these names are marked legacy but the launcher still writes them")

    def test_the_classes_are_the_tables(self):
        for name, kind in lev.table().items():
            if kind == lev.FAULT:
                self.assertIn(name, rh.LAUNCHER_FAILURE_EVENTS, "%s is a Fault in launcher/client/events.h: the rehearsal must fail on it" % name)
            else:
                self.assertIn(name, rh.LAUNCHER_BENIGN_EVENTS, "%s is Normal in launcher/client/events.h: the rehearsal must let it pass" % name)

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

    def test_the_producers_update_story_passes_as_written_with_its_crlf(self):
        res = self.run_eval(lev.fixture("update-applied"))
        self.assertEqual([n for n, ok, _ in res if not ok], [])
        self.assertEqual(check(res), (True, ["(none)"]))

    def test_the_producer_writes_the_events_of_the_real_run_in_its_order(self):
        # The real launcher.log of run 50178688125 (a v1.0.1 rehearsal) against what the real code writes in the same story today. The one addition is
        # launcher.data_dir, which the launcher began to write after that run (ruling 411).
        real = lev.names_in(REAL_1_0_1_LAUNCHER)
        made = [n for n in lev.names_in(lev.fixture("update-applied")) if n != "launcher.data_dir"]
        self.assertEqual(made, real)

    def test_swap_undone_then_a_later_successful_confirm_fails(self):
        undone = real_lines()["swap.undone"]
        restaged = line_of(GOOD_LAUNCHER, "event=update.staged version=1.0.1 armed=1")
        trial = line_of(GOOD_LAUNCHER, "event=app.started trial=1")
        log = GOOD_LAUNCHER.replace(trial, undone + "\n" + restaged + "\n" + trial)
        res = self.run_eval(log)
        self.assertTrue(next(ok for n, ok, _ in res if n.startswith("launcher: start, apply, trial, healthy")))   # the order alone looks fine
        ok, lines = check(res)
        self.assertFalse(ok)
        self.assertEqual(lines, [undone])

    def test_each_failure_event_fails_the_check(self):
        confirmed = line_of(GOOD_LAUNCHER, "event=trial.confirmed")
        for name in sorted(rh.LAUNCHER_FAILURE_EVENTS):
            line = real_lines()[name]        # the line the real launcher code wrote for it
            log = GOOD_LAUNCHER.replace(confirmed, line + "\n" + confirmed)
            ok, lines = check(self.run_eval(log))
            self.assertFalse(ok, name)
            self.assertEqual(lines, [line], name)

    def test_each_benign_event_leaves_the_check_green(self):
        for name in sorted(rh.LAUNCHER_BENIGN_EVENTS):
            log = GOOD_LAUNCHER + real_lines()[name] + "\n"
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
