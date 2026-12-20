"""The start-gate rule replayed on the fixture of real measurements (rulings 575, 576, 579; plan tests 13 and 14).

tools/ci/test/fixtures/start-gates-history.json holds the raw samples of the 31 distinct windows-job measurements of 13-19 Dec 2026 (the five failed
attempts of the 1.0.2 gate are A, B, C, D, E) plus synthetic boundary cases, each with the exact expected state of every gate. coldstart.tests.ps1 feeds
the same file through coldstart.ps1 -Gate; this test feeds it through start_gates_model.py. Run: python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import json
import os
import unittest
from collections import Counter

import start_gates_model as M

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, 'fixtures', 'start-gates-history.json'), encoding='utf-8') as f:
    FIX = json.load(f)
CASES = FIX['cases']
HISTORY = [c for c in CASES if c['origin'] == 'log']


class StartGatesModel(unittest.TestCase):
    def test_every_case_gives_its_exact_expected_states(self):
        for c in CASES:
            with self.subTest(case=c['id']):
                e = M.evaluate(c)
                self.assertEqual(e['gates'], c['expect'])
                self.assertEqual(e['runner'], c['expect_runner'])
                self.assertEqual(e['measured'], c['expect_measured'])
                self.assertEqual(e['result'], c['expect_result'])

    def test_the_limits_in_the_fixture_are_the_limits_of_the_script(self):
        self.assertEqual(FIX['limits'], M.LIMITS)
        with open(os.path.join(HERE, '..', 'coldstart.ps1'), encoding='utf-8') as f:
            ps1 = f.read()
        for needle in ('$GateMs = 10000', '$WarmGateMs = 1000', '$WarmSplashGateMs = 100', '$PhaseGateMs = 100', '$SplashMedianAlarmMs = 1000',
                       '$NoisyControlMs = 1000', '$NoisySlowerPairs = 8', '$NoisySlowerOf = 10'):
            self.assertIn(needle, ps1.replace('[int]', ''), needle)

    def test_replay_of_the_31_measurements(self):
        # 31 distinct measurements: 19 measured pass, 1 measured fail (C, a quiet runner), 11 not measured (ruling 575 / plan 5.1)
        self.assertEqual(len(HISTORY), 31)
        self.assertEqual(Counter(c['expect_result'] for c in HISTORY), Counter({'pass': 19, 'not_measured': 11, 'fail': 1}))
        self.assertEqual(Counter(M.evaluate(c)['result'] for c in HISTORY), Counter({'pass': 19, 'not_measured': 11, 'fail': 1}))

    def test_the_five_failed_attempts(self):
        named = {c['named']: M.evaluate(c) for c in HISTORY if 'named' in c}
        self.assertEqual(sorted(named), ['A', 'B', 'C', 'D', 'E'])
        for k in 'ABDE':   # runner noise, over a limit on a noisy runner: that exact state, never a plain not measured and never a pass
            self.assertEqual(named[k]['runner'], 'noisy', k)
            self.assertIn('over_limit_noisy', named[k]['gates'].values(), k)
            self.assertFalse(named[k]['measured'], k)
        self.assertEqual(named['A']['gates']['gate'], 'over_limit_noisy')            # cold app 11981
        self.assertEqual(named['B']['gates']['gate_splash_warm'], 'over_limit_noisy')  # warm splash 226
        self.assertEqual(named['D']['gates']['gate'], 'over_limit_noisy')            # cold app 11522
        self.assertEqual(named['D']['gates']['gate_splash_warm'], 'over_limit_noisy')  # warm splash 112
        self.assertEqual(named['E']['gates']['gate_splash_warm'], 'over_limit_noisy')  # warm splash 189
        # C: the control was quiet (502 ms), the launcher 112 ms over: still a fail, to the director, never remeasured automatically
        self.assertEqual(named['C']['runner'], 'quiet')
        self.assertEqual(named['C']['gates']['gate_phase'], 'fail')
        self.assertEqual(named['C']['result'], 'fail')

    def test_no_noisy_run_counts_as_a_pass_and_no_quiet_run_is_softened(self):
        for c in HISTORY:
            e = M.evaluate(c)
            if e['runner'] == 'noisy':
                self.assertFalse(e['measured'], c['id'])
                self.assertEqual(e['gates']['gate_splash'], 'not_measured', c['id'])
                self.assertEqual(e['gates']['gate_phase'] in ('not_measured', 'over_limit_noisy', 'fail'), True, c['id'])
            else:   # a quiet runner: no gate is over_limit_noisy or not_measured by noise
                self.assertNotIn('over_limit_noisy', e['gates'].values(), c['id'])

    def test_the_noisy_line_sits_in_the_empty_gap_of_the_history(self):
        # plan test 14: if a future change of -NoisyControlMs (or a different runner image) puts the line inside the observed values, this fails
        med = {}
        for c in HISTORY:
            med[c['id']] = M.median([p[3] for p in c['pairs']])
        quiet = [v for v in med.values() if v <= M.LIMITS['noisy_control']]
        noisy = [v for v in med.values() if v > M.LIMITS['noisy_control']]
        self.assertEqual((len(quiet), len(noisy)), (20, 11))
        self.assertEqual((min(quiet), max(quiet)), (480, 641))
        self.assertEqual((min(noisy), max(noisy)), (1347, 2364))
        self.assertTrue(max(quiet) < M.LIMITS['noisy_control'] < min(noisy))

    def test_slower_pairs_follow_the_pair_count(self):
        self.assertEqual([M.slower_needed(n) for n in (1, 10, 15, 20, 30)], [1, 8, 12, 16, 24])

    def test_a_noisy_median_over_the_limit_needs_the_scaled_share(self):
        # the two noisy attempts of 959b489 together: median 158, 12 of 20 slower. At "8 slower" this would fail on noise; at 16 it is not measured.
        c = [x for x in CASES if x['id'].startswith('S11')][0]
        diffs = [p[2] - p[3] for p in c['pairs']]
        self.assertEqual((M.median(diffs), sum(1 for d in diffs if d > 0), len(diffs)), (158, 12, 20))
        self.assertEqual(M.evaluate(c)['gates']['gate_phase'], 'not_measured')

    def test_a_missing_control_is_not_a_noisy_runner(self):
        c = json.loads(json.dumps([x for x in CASES if x['id'].startswith('S6')][0]))
        c['pairs'] = [[p[0], None, p[2], None] for p in c['pairs']]
        self.assertEqual(M.runner_state(c), 'unknown')
        self.assertEqual(M.evaluate(c)['gates']['gate'], 'fail')   # an over-limit absolute value is not softened


    def test_a_warm_run_that_never_painted_fails_on_any_runner(self):
        for cid in ('S12', 'S14'):
            c = [x for x in CASES if x['id'].startswith(cid)][0]
            self.assertEqual(M.evaluate(c)['gates']['gate_warm'], 'fail', cid)

    def test_a_negative_span_is_a_missing_key(self):
        c = [x for x in CASES if x['id'].startswith('S13')][0]
        self.assertEqual(M.evaluate(c)['gates']['gate_phase'], 'fail')
        self.assertIsNone(M._span(-1))
        self.assertEqual(M._span(0), 0)


    def test_ruling_648_an_unproven_leg_over_the_limit_is_not_set_aside(self):
        got = {c['id'].split()[0]: M.evaluate(c)['gates']['gate'] for c in CASES if c['id'][:3] in ('S15', 'S16', 'S17', 'S18', 'S19')}
        self.assertEqual(got, {'S15': 'fail', 'S16': 'over_limit_noisy', 'S17': 'fail', 'S18': 'cold_not_achieved', 'S19': 'pass'})

    def test_ruling_648_costs_the_31_history_rows_nothing(self):
        # every one of the 62 recorded legs has a proven purge, so no leg was ever set aside; the two legs over 10 s (A and D) were proven and noisy
        legs = [(c, l) for c in HISTORY for l in c['legs'].values()]
        self.assertEqual(len(legs), 62)
        self.assertEqual([1 for c, l in legs if not M.leg_proven(l, c['legs_purge_ok'])], [])
        self.assertEqual(sorted(c['named'] for c, l in legs if M.median(l['cold']) > 10000 and 'named' in c), ['A', 'D'])


if __name__ == '__main__':
    unittest.main()
