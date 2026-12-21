"""tools/ci/check_clock_set.py judges the set clock measurement of M-J plan Phase 0. The files here are made by a small model of the run: the watch
ticks every 100 ms, UTC and the monotonic clock advance together, and each set moves UTC alone; the probe follows the same clock. Each test breaks
exactly one thing of a run that passes.
   python3 -m unittest discover -s tools/ci/test -p 'test_check_clock_set.py'
"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import check_clock_set as C  # noqa: E402

T0 = 1_760_000_000_000
TICK = 100
MIN = 60_000
SETS = [5 * MIN, -5 * MIN, 30_000, 12 * MIN]   # the job's four sets
OUTCOME = {'plain': {5 * MIN: 'Logged', -5 * MIN: 'Logged', 12 * MIN: 'Asked'}, 'tied': {5 * MIN: 'Absorbed', -5 * MIN: 'Absorbed', 12 * MIN: 'Absorbed'}}


def run(sets=SETS, seen=None, extra=None, version=2, outcomes=OUTCOME, held=None, restored=True, drop_set=None):
    """seen: the step the watch shows per set (default the set). extra: (at_k, ms) a step nobody made. drop_set: index of a set the watch never shows."""
    seen = list(sets) if seen is None else seen
    watch, probe = ['# clock_watch v1'], ['# time_jump_probe v%d' % version]
    shift = 0
    at = {10 + 20 * i: i for i in range(len(sets))}
    number = {'plain': 0, 'tied': 0}
    for k in range(20 * len(sets) + 30):
        if k in at and at[k] != drop_set:
            i = at[k]
            shift += seen[i]
            for wall in ('plain', 'tied'):
                o = outcomes[wall].get(sets[i])
                if version >= 2 and o:
                    number[wall] += 1
                    probe.append('J %d %s %s %d %d' % (k * TICK, wall, o, sets[i], number[wall]))
        if extra and k == extra[0]:
            shift += extra[1]
        mono = k * TICK
        utc = T0 + mono + shift
        watch.append('S %d %d %d %d 0' % (mono, mono + 5, mono, utc))
        probe.append('R %d %d T %d T %d' % (mono, utc, utc, utc + 3_600_000))
    marks = {'sets': [{'adjust_ms': s, 'set_exit': 0, 'held': True if held is None else held[i], 'seen_off_ms': 20} for i, s in enumerate(sets)],
             'restored': restored, 'restore_off_ms': 10}
    return '\n'.join(watch) + '\n', '\n'.join(probe) + '\n', json.dumps(marks)


def verdict(files):
    with tempfile.TemporaryDirectory() as d:
        paths = []
        for name, text in zip(('watch.txt', 'probe.txt', 'marks.json'), files):
            p = os.path.join(d, name)
            with open(p, 'w', encoding='utf-8') as f:
                f.write(text)
            paths.append(p)
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = C.main(['--watch', paths[0], '--probe', paths[1], '--marks', paths[2]])
        return rc, out.getvalue()


class TestCheckClockSet(unittest.TestCase):
    def test_a_run_as_planned_passes(self):
        rc, out = verdict(run())
        self.assertEqual(rc, 0, out)
        self.assertIn('CLOCK-SET: PASS', out)

    def test_a_v1_probe_is_printed_not_judged(self):
        rc, out = verdict(run(version=1))
        self.assertEqual(rc, 0, out)
        self.assertIn('probe v1', out)

    def test_a_set_that_did_not_hold_is_not_measured(self):
        rc, out = verdict(run(held=[True, False, True, True]))
        self.assertEqual(rc, 3, out)
        self.assertIn('NOT MEASURED', out)
        self.assertNotIn('PASS', out)

    def test_a_step_nobody_made_is_not_measured(self):
        rc, out = verdict(run(extra=(5, 40_000)))
        self.assertEqual(rc, 3, out)

    def test_a_set_seen_at_another_size_fails(self):
        rc, out = verdict(run(seen=[5 * MIN, -5 * MIN, 30_000, 9 * MIN]))
        self.assertEqual(rc, 1, out)
        self.assertIn('was seen as a step of', out)

    def test_a_set_the_process_never_saw_fails(self):
        rc, out = verdict(run(drop_set=2))
        self.assertEqual(rc, 1, out)

    def test_a_clock_not_put_back_fails(self):
        rc, out = verdict(run(restored=False))
        self.assertEqual(rc, 1, out)
        self.assertIn('not put back', out)

    def test_a_plain_wall_that_is_not_asked_at_twelve_minutes_fails(self):
        wrong = {'plain': {**OUTCOME['plain'], 12 * MIN: 'Logged'}, 'tied': OUTCOME['tied']}
        rc, out = verdict(run(outcomes=wrong))
        self.assertEqual(rc, 1, out)
        self.assertIn('M-J plan 2.4 says Asked', out)

    def test_thirty_seconds_judged_fails(self):
        wrong = {'plain': {**OUTCOME['plain'], 30_000: 'Logged'}, 'tied': OUTCOME['tied']}
        rc, out = verdict(run(outcomes=wrong))
        self.assertEqual(rc, 1, out)

    def test_a_tied_wall_that_moved_fails(self):
        wrong = {'plain': OUTCOME['plain'], 'tied': {}}
        rc, out = verdict(run(outcomes=wrong))
        self.assertEqual(rc, 1, out)

    def test_broken_files_cannot_be_judged(self):
        w, p, m = run()
        self.assertEqual(verdict(('S 1 2\n', p, m))[0], 2)
        self.assertEqual(verdict((w, p, '{"sets": []}'))[0], 2)
        self.assertEqual(verdict((w, 'R x\n', m))[0], 2)

    def test_the_watch_going_back_cannot_be_judged(self):
        w, p, m = run()
        lines = w.splitlines()
        lines.insert(20, 'S 0 0 0 %d 0' % T0)
        self.assertEqual(verdict(('\n'.join(lines) + '\n', p, m))[0], 2)


if __name__ == '__main__':
    unittest.main()
