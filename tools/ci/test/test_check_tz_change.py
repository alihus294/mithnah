"""tools/ci/check_tz_change.py judges the time zone change measurement of ruling 600. The samples here are made by a small model of the running
process: it ticks every 100 ms, UTC and the monotonic clock advance together, and a zone change moves the OFFSET the process reports after a delay
(or never), never UTC. Each test breaks exactly one thing of a run that passes.
   python3 -m unittest discover -s tools/ci/test -p 'test_check_tz_change.py'
"""
import contextlib
import io
import json
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import check_tz_change as C  # noqa: E402

T0 = 1_760_000_000_000   # an arbitrary UTC instant in ms
TICK = 100
ARAB, INDIA, UTC0 = 10800, 19800, 0


def run(plan, base_offset=0, seconds=20, drift_ms=lambda t: 0, utc_jump=None, offset_delay=120, noise=lambda t: 0, skip=lambda t: False):
    """plan: list of (name, offset_s, start_s, end_s) as the step would mark them. Returns (samples, marks changes).

    offset_delay: ms after the START of a change before the process reports the new offset; None = never.
    utc_jump: (at_s, ms) the UTC clock itself moves.
    skip(t_ms): True drops the sample at that time (the process was away)."""
    samples = []
    changes = []
    for name, off, a, b in plan:
        changes.append({'zone': name, 'offset_s': off, 'tzutil_exit': 0, 'zone_after': name,
                        't_start_utc_ms': T0 + int(a * 1000), 't_end_utc_ms': T0 + int(b * 1000)})
    for k in range(seconds * 1000 // TICK + 1):
        t = k * TICK
        if skip(t):
            continue
        offset = base_offset
        for _, off, a, _b in plan:
            if offset_delay is not None and t >= a * 1000 + offset_delay:
                offset = off
        utc = T0 + t + drift_ms(t) + noise(t)
        if utc_jump and t >= utc_jump[0] * 1000:
            utc += utc_jump[1]
        samples.append(C.Sample(5000 + t, utc, offset))
    return samples, changes


# the step: baseline 2 s, then three changes, each followed by about 2.5 s
PLAN = [('Arab Standard Time', ARAB, 2.0, 2.2), ('India Standard Time', INDIA, 7.0, 7.2), ('UTC', UTC0, 12.0, 12.2)]


def verdict(samples, changes, **kw):
    ok, lines = C.judge(samples, changes, **kw)
    return ok, '\n'.join(lines)


class Passing(unittest.TestCase):
    def test_a_run_that_does_what_it_should_passes_and_prints_every_number(self):
        ok, out = verdict(*run(PLAN))
        self.assertTrue(ok, out)
        self.assertIn('TZ-CHANGE: PASS', out)
        self.assertNotIn('FAIL', out)
        self.assertIn('largest deviation over the whole run +0 ms', out)
        for z, off in (('Arab Standard Time', '+10800 s'), ('India Standard Time', '+19800 s'), ('UTC', '+0 s')):
            self.assertIn('"%s" (%s)' % (z, off), out)
        # the process notices 120 ms after the start; the sample grid is 100 ms, so the first sample with it is at 200 ms, as tzutil returns
        self.assertIn('saw offset +10800 s 0 ms after tzutil returned (200 ms after it was started)', out)

    def test_small_noise_and_slow_drift_pass(self):
        # timer tick resolution (+-15 ms) and a slow slew of the system clock (200 ppm over 20 s = 4 ms)
        s, c = run(PLAN, noise=lambda t: (t // TICK % 3 - 1) * 15, drift_ms=lambda t: t // 5000)
        ok, out = verdict(s, c)
        self.assertTrue(ok, out)

    def test_a_late_but_seen_offset_passes_with_its_delay_printed(self):
        ok, out = verdict(*run(PLAN, offset_delay=1500))
        self.assertTrue(ok, out)
        self.assertIn('1300 ms after tzutil returned', out)

    def test_lines_that_are_not_samples_are_ignored(self):
        text = '# banner\nS 1 2 3\nS x y z\nS 100 200 300 \nS 5 6\n'
        got = C.parse_samples(text)
        self.assertEqual([(s.mono, s.utc, s.offset) for s in got], [(1, 2, 3), (100, 200, 300)])


class UtcSteadiness(unittest.TestCase):
    def test_a_utc_jump_of_one_hour_at_a_change_fails(self):
        # Windows applied the zone to the clock itself: UTC moves by +1 h when the zone moves... here +3 h at the first change
        s, c = run(PLAN, utc_jump=(2.3, 3 * 3600 * 1000))
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('UTC did not stay steady against the monotonic clock: it moved by +10800000 ms', out)
        self.assertIn('Windows moved the UTC clock together with the zone', out)
        self.assertIn('the size of the +10800 s change of the zone to "Arab Standard Time"', out)
        self.assertIn('TZ-CHANGE: FAIL', out)

    def test_a_utc_jump_of_exactly_one_hour_fails(self):
        s, c = run(PLAN, utc_jump=(7.4, 3600 * 1000))
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('moved by +3600000 ms', out)

    def test_a_jump_backwards_fails_too(self):
        s, c = run(PLAN, utc_jump=(12.5, -3600 * 1000))
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('moved by -3600000 ms', out)

    def test_the_tolerance_is_the_line(self):
        s, c = run(PLAN, utc_jump=(9.0, 400))
        self.assertTrue(verdict(s, c)[0])
        s, c = run(PLAN, utc_jump=(9.0, 600))
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('limit +-500 ms', out)
        # a stricter line given on the command line is honoured
        s, c = run(PLAN, utc_jump=(9.0, 400))
        self.assertFalse(verdict(s, c, tolerance_ms=300)[0])

    def test_a_small_step_still_judges_the_offset(self):
        # a one-second step of the runner's time service: UTC fails, but the offset findings are still printed
        s, c = run(PLAN, utc_jump=(9.0, 1000))
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('UTC did not stay steady', out)
        self.assertIn('the running process saw offset', out)


def jumped(plan, at_s, delta_ms, **kw):
    """A UTC jump of delta_ms at `at_s`, as the step sees it: the samples AND every mark the step takes from then on carry it (same clock)."""
    s, c = run(plan, utc_jump=(at_s, delta_ms), **kw)
    for ch in c:
        for k in ('t_start_utc_ms', 't_end_utc_ms'):
            if ch[k] - T0 >= at_s * 1000:
                ch[k] += delta_ms
    return s, c


class UtcJumpsBackwards(unittest.TestCase):
    """The finding the step exists for. It must come out as a verdict on stdout with exit 1, not as an unreadable-marks error."""
    BACK = -3 * 3600 * 1000

    def check(self, s, c):
        ok, out = verdict(s, c)
        self.assertFalse(ok, out)
        self.assertIn('UTC did not stay steady against the monotonic clock: it moved by -10800000 ms', out)
        self.assertNotIn('ends before it starts', out)
        self.assertNotIn('overlap', out)
        self.assertIn('the offset inside the process is not judged', out)
        # and through the files: exit 1 with the verdict on stdout, nothing on stderr
        with tempfile.TemporaryDirectory() as d:
            sp, mp = Files().write(d, s, c)
            o, e = io.StringIO(), io.StringIO()
            with contextlib.redirect_stdout(o), contextlib.redirect_stderr(e):
                rc = C.main(['--samples', sp, '--marks', mp])
            self.assertEqual((rc, e.getvalue()), (1, ''))
            self.assertIn('TZ-CHANGE: FAIL: UTC did not stay steady', o.getvalue())

    def test_between_the_start_and_the_end_of_a_change(self):
        s, c = jumped(PLAN, 2.1, self.BACK)
        self.assertLess(c[0]['t_end_utc_ms'], c[0]['t_start_utc_ms'])   # the mark really is back to front
        self.check(s, c)

    def test_between_two_changes(self):
        s, c = jumped(PLAN, 5.0, self.BACK)
        self.assertLess(c[1]['t_start_utc_ms'], c[0]['t_end_utc_ms'])   # the marks really overlap
        self.check(s, c)

    def test_before_any_sample_passes_the_first_mark(self):
        s, c = jumped(PLAN, 1.0, self.BACK)
        self.check(s, c)

    def test_before_any_sample_passes_the_mark_with_marks_that_did_not_move(self):
        s, c = run(PLAN, utc_jump=(1.0, self.BACK))
        # no sample from the jump on reaches the first mark: the baseline must not swallow them
        self.assertFalse(any(x.mono - 5000 >= 1000 and x.utc >= c[0]['t_start_utc_ms'] for x in s))
        self.check(s, c)

    def test_a_forward_jump_during_a_change_is_named_too(self):
        s, c = jumped(PLAN, 2.1, 3600 * 1000)
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('it moved by +3600000 ms', out)


class OffsetInsideTheProcess(unittest.TestCase):
    def test_an_offset_that_never_changes_is_a_finding(self):
        ok, out = verdict(*run(PLAN, offset_delay=None))
        self.assertFalse(ok)
        self.assertIn('the new offset was NOT seen by the running Qt process', out)
        self.assertIn('NOT seen by the running Qt process within 4700 ms after tzutil set "Arab Standard Time": it kept reporting +0 s, not +10800 s', out)
        self.assertIn('This is a finding, not a pass', out)
        self.assertNotIn('restart', out)
        self.assertNotIn('next change', out)
        self.assertEqual(out.count('was NOT seen'), 2)   # the third change goes to the offset the process reported all along
        self.assertNotIn('PASS', out)
        self.assertNotIn('neither the old offset', out)   # an unseen change does not make the next one look like a stray value

    def test_only_the_second_change_unseen_names_the_second_zone(self):
        s, c = run(PLAN)
        for x in s:
            if 7000 <= x.mono - 5000 < 12000:   # the process keeps reporting the offset of the zone before
                x.offset = ARAB
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertEqual(out.count('was NOT seen'), 1)
        self.assertIn('after tzutil set "India Standard Time": it kept reporting +10800 s, not +19800 s', out)

    def test_an_offset_that_flips_back_fails(self):
        s, c = run(PLAN)
        for x in s:
            if 4000 <= x.mono - 5000 < 4300:
                x.offset = 0
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('the offset did not stay at +10800 s after it was seen', out)

    def test_an_offset_that_is_neither_old_nor_new_fails(self):
        s, c = run(PLAN)
        for x in s:
            if 7000 <= x.mono - 5000 < 7200:   # while tzutil runs, before the new offset is seen
                x.offset = 3600
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('the process reported +3600 s for "India Standard Time" (+19800 s): neither the old offset (+10800 s) nor the new one', out)

    def test_an_offset_that_changes_before_any_tzutil_call_fails(self):
        s, c = run(PLAN)
        for x in s:
            if 500 <= x.mono - 5000 < 800:
                x.offset = 3600
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('the offset changed before any tzutil call', out)

    def test_a_first_zone_with_the_offset_the_runner_already_had_fails(self):
        ok, out = verdict(*run(PLAN, base_offset=ARAB))
        self.assertFalse(ok)
        self.assertIn('has the offset the runner already had (+10800 s)', out)

    def test_two_changes_to_the_same_offset_fail(self):
        plan = [('Arab Standard Time', ARAB, 2.0, 2.2), ('Arabic Standard Time', ARAB, 7.0, 7.2)]
        ok, out = verdict(*run(plan))
        self.assertFalse(ok)
        self.assertIn('has the same offset as the zone before it', out)


class TzutilItself(unittest.TestCase):
    def test_a_failed_tzutil_is_named_and_nothing_else_is_judged(self):
        s, c = run(PLAN, offset_delay=None)
        c[0]['tzutil_exit'] = 1
        c[0]['zone_after'] = 'UTC'
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('tzutil /s "Arab Standard Time" failed (exit code 1): the zone was not changed', out)
        self.assertNotIn('was NOT seen', out)
        self.assertNotIn('samples were read', out)   # the run was stopped at the failed change: its short sample file is not a second finding

    def test_an_exit_code_of_zero_with_another_zone_read_back_is_named(self):
        s, c = run(PLAN)
        c[1]['zone_after'] = 'Arab Standard Time'
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('returned 0 but tzutil /g then read back "Arab Standard Time"', out)

    def test_no_change_at_all_fails(self):
        s, _ = run(PLAN)
        ok, out = verdict(s, [])
        self.assertFalse(ok)
        self.assertIn('made no zone change', out)


class MissingSamples(unittest.TestCase):
    def test_no_samples(self):
        ok, out = verdict([], run(PLAN)[1])
        self.assertFalse(ok)
        self.assertIn('only 0 samples were read', out)

    def test_too_few_samples(self):
        s, c = run(PLAN)
        ok, out = verdict(s[:10], c)
        self.assertFalse(ok)
        self.assertIn('only 10 samples were read', out)

    def test_a_pause_is_printed_and_does_not_fail(self):
        s, c = run(PLAN, skip=lambda t: 8000 <= t < 10300)   # 2.4 s without a sample, inside the second change
        ok, out = verdict(s, c)
        self.assertTrue(ok, out)
        self.assertIn('longest gap 2400 ms', out)
        self.assertIn('the process paused for 2400 ms after monotonic 12900 ms', out)
        self.assertIn('not a failure', out)

    def test_a_pause_of_two_point_three_seconds_right_after_the_offset_was_seen_passes(self):
        s, c = run(PLAN, skip=lambda t: 7300 <= t < 9600)
        ok, out = verdict(s, c)
        self.assertTrue(ok, out)
        self.assertIn('longest gap 2400 ms', out)

    def test_samples_cut_at_the_first_one_with_the_last_offset_fail(self):
        s, c = run(PLAN)
        i = next(k for k, x in enumerate(s) if x.mono - 5000 >= 12200 and x.offset == UTC0)
        ok, out = verdict(s[:i + 1], c)
        self.assertFalse(ok)
        self.assertIn('only 0 samples followed the first sample with the new offset for "UTC" (+0 s) (at least 5 are needed)', out)

    def test_five_samples_after_the_offset_was_seen_are_enough_four_are_not(self):
        s, c = run(PLAN)
        i = next(k for k, x in enumerate(s) if x.mono - 5000 >= 12200 and x.offset == UTC0)
        self.assertTrue(verdict(s[:i + 6], c)[0])
        ok, out = verdict(s[:i + 5], c)
        self.assertFalse(ok)
        self.assertIn('only 4 samples followed', out)

    def test_the_program_gone_before_the_last_change_returned(self):
        s, c = run(PLAN, seconds=12)   # ends at 12.0 s, the last change returns at 12.2 s
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('no sample was read after tzutil returned for "UTC" (+0 s)', out)

    def test_no_baseline_before_the_first_change(self):
        plan = [('Arab Standard Time', ARAB, 0.2, 0.4), ('India Standard Time', INDIA, 7.0, 7.2)]
        ok, out = verdict(*run(plan))
        self.assertFalse(ok)
        self.assertIn('samples were read before the first change (at least 5 are needed)', out)

    def test_a_monotonic_clock_that_goes_back(self):
        s, c = run(PLAN)
        s[50].mono -= 5000
        ok, out = verdict(s, c)
        self.assertFalse(ok)
        self.assertIn('the monotonic clock went back', out)


class Files(unittest.TestCase):
    def write(self, d, samples, changes):
        sp, mp = os.path.join(d, 's.txt'), os.path.join(d, 'm.json')
        with open(sp, 'w') as fh:
            fh.write('# tz_watch\n' + ''.join('S %d %d %d\n' % (x.mono, x.utc, x.offset) for x in samples))
        with open(mp, 'w', encoding='utf-8-sig') as fh:   # Windows PowerShell 5.1 writes a BOM with -Encoding utf8
            json.dump({'original_zone': 'UTC', 'changes': changes}, fh)
        return sp, mp

    def main(self, *argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            rc = C.main(list(argv))
        return rc, out.getvalue(), err.getvalue()

    def test_exit_codes_pass_fail_and_unreadable(self):
        with tempfile.TemporaryDirectory() as d:
            sp, mp = self.write(d, *run(PLAN))
            rc, out, _ = self.main('--samples', sp, '--marks', mp)
            self.assertEqual(rc, 0, out)
            self.assertIn('TZ-CHANGE: PASS', out)
            sp, mp = self.write(d, *run(PLAN, offset_delay=None))
            rc, out, _ = self.main('--samples', sp, '--marks', mp)
            self.assertEqual(rc, 1)
            self.assertIn('TZ-CHANGE: FAIL', out)
            rc, _, err = self.main('--samples', os.path.join(d, 'nope.txt'), '--marks', mp)
            self.assertEqual(rc, 2)
            self.assertIn('cannot judge', err)
            with open(mp, 'w') as fh:
                fh.write('{"changes": [{"zone": "x"}]}')
            rc, _, err = self.main('--samples', sp, '--marks', mp)
            self.assertEqual(rc, 2)
            self.assertIn('has no "offset_s"', err)


if __name__ == '__main__':
    unittest.main()
