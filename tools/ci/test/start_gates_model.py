"""A Python model of the start-gate rule of tools/ci/coldstart.ps1 (rulings 72, 575, 576).

It exists so the rule can be replayed and pinned without a Windows runner: tools/ci/test/fixtures/start-gates-history.json holds inputs and the exact
expected states, coldstart.tests.ps1 feeds the same inputs through the real script (-Gate) and test_start_gates_model.py feeds them through this
model. If the two disagree with the fixture, one of them has drifted from the other. Nothing here is imported by the release path.

A case is the compact form of one measurement: the cold and warm app runs of the two uncapped legs, the cold pairs (launcher and control, process
start to first paint and entry to first paint), the warm launcher splash runs and the warm launcher entry-to-paint runs.
"""
GATES = ('gate', 'gate_warm', 'gate_launcher', 'gate_splash', 'gate_splash_warm', 'gate_phase')
LIMITS = {'cold': 10000, 'warm': 1000, 'warm_splash': 100, 'warm_phase': 100, 'alarm': 1000, 'phase': 100,
          'noisy_control': 1000, 'slower_pairs': 8, 'slower_of': 10, 'ratio': 1.25, 'min_diff': 150}


def median(values):
    v = sorted(values)
    return v[(len(v) - 1) // 2] if v else None   # the lower middle value, as Get-Median


def slower_needed(n, lim=LIMITS):
    """Ruling 72's share (8 of 10) follows the pair count: ceil(8 * n / 10), in integers (16 of 20)."""
    return 1 if n < 1 else (lim['slower_pairs'] * n + lim['slower_of'] - 1) // lim['slower_of']


def runner_state(case, lim=LIMITS):
    """'noisy' / 'quiet' / 'unknown'. Only the control's cold median (entry to first paint) decides; no control reading is 'unknown', which is not noisy."""
    spans = [_span(p[3]) for p in case['pairs'] if _span(p[3]) is not None]
    m = median(spans)
    if m is None:
        return 'unknown'
    return 'noisy' if m > lim['noisy_control'] else 'quiet'


def _readings(values):
    return [v for v in values if v is not None]


def _span(v):
    """A phase span below zero (painted before entry) counts as a missing key (Get-PhaseSpan)."""
    return None if v is None or v < 0 else v


def leg_proven(leg, purge_ok, lim=LIMITS):
    cm, wm = median(leg['cold']), median(_readings(leg['warm']))
    if cm is None or wm is None:
        return False
    return bool(purge_ok) and cm >= wm * lim['ratio'] and cm - wm >= lim['min_diff']


def _diff_gate(diffs, limit, noisy, purge_ok, lim):
    m = median(diffs)
    slower = sum(1 for x in diffs if x > 0)
    if m > limit and (not noisy or slower >= slower_needed(len(diffs), lim)):
        return 'fail'
    if m > limit or noisy:
        return 'not_measured'
    return 'pass' if purge_ok else 'cold_not_achieved'


def _verdict(out, state='unknown'):
    measured = all(out[g] in ('pass', 'fail') for g in GATES)
    result = 'fail' if 'fail' in out.values() else ('pass' if measured else 'not_measured')
    return {'gates': out, 'runner': state, 'measured': measured, 'result': result}


def evaluate(case, lim=LIMITS):
    """The state of each of the six gates for one case, plus the runner state and the verdict."""
    state = runner_state(case, lim)
    noisy = state == 'noisy'
    out = {}
    legs = [case['legs'][k] for k in ('noexcl-uncapped', 'excl-uncapped')]
    purge_legs = case.get('legs_purge_ok', True)
    proven = [l for l in legs if leg_proven(l, l.get('purge_ok', purge_legs), lim)]
    over = [median(l['cold']) for l in legs if median(l['cold']) is not None and median(l['cold']) > lim['cold']]   # ruling 648: proven or not
    if over:
        out['gate'] = 'over_limit_noisy' if noisy else 'fail'
    elif not proven:
        out['gate'] = 'cold_not_achieved'
    else:
        out['gate'] = 'pass'
    if any(len(_readings(l['warm'])) != len(l['warm']) or not l['warm'] for l in legs):   # a warm run that never painted: a crash is not a measurement
        out['gate_warm'] = 'fail'
    else:
        worst_warm = max(median(l['warm']) for l in legs)
        out['gate_warm'] = 'pass' if worst_warm <= lim['warm'] else ('over_limit_noisy' if noisy else 'fail')
    out['gate_launcher'] = 'pass'
    purge_splash = case.get('splash_purge_ok', True)
    if any(p[1] is None for p in case['pairs']):   # the control never painted: no differential, never a pass
        out['gate_splash'] = 'fail'
    else:
        out['gate_splash'] = _diff_gate([p[0] - p[1] for p in case['pairs']], lim['alarm'], noisy, purge_splash, lim)
    ws = max(case['warm_splash'])
    out['gate_splash_warm'] = 'pass' if ws <= lim['warm_splash'] else ('over_limit_noisy' if noisy else 'fail')
    # the phase gate: the warm half and the cold half are decided apart, then combined: fail > over_limit_noisy > not_measured > cold_not_achieved > pass
    if any(_span(p[3]) is None or _span(p[2]) is None for p in case['pairs']) or any(_span(w) is None for w in case['warm_phase']):   # phase keys missing (or wrong) on either side
        out['gate_phase'] = 'fail'
        return _verdict(out, state)
    diffs = [p[2] - p[3] for p in case['pairs']]
    med = median(diffs)
    slower = sum(1 for x in diffs if x > 0)
    cold_fail = med > lim['phase'] and (not noisy or slower >= slower_needed(len(diffs), lim))
    warm_over = max(case['warm_phase']) > lim['warm_phase']
    if warm_over and not noisy:
        phase = 'fail'
    elif cold_fail:
        phase = 'fail'
    elif warm_over:
        phase = 'over_limit_noisy'
    elif med > lim['phase'] or noisy:
        phase = 'not_measured'
    else:
        phase = 'pass' if purge_splash else 'cold_not_achieved'
    out['gate_phase'] = phase
    return _verdict(out, state)
