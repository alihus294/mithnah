#!/usr/bin/env python3
"""Judgement of the set clock measurement (M-J plan, Phase 0; ci job `clock-set`). Standard library only.

  check_clock_set.py --watch FILE --probe FILE --marks FILE [--verdict-out PATH --sha SHA --run-id ID --attempt N]
      Judges one run of the job. With --verdict-out it also writes clock-set-verdict.json for the release check (schema 1: sha, run_id,
      run_attempt, result pass|fail|not_measured, line).
  check_clock_set.py find --repo OWNER/NAME --sha SHA [--workflow ci.yml]
  check_clock_set.py file --verdict PATH --sha SHA --run-id ID --attempt N
      The release check (ruling 859 A(6), ruling 580's pattern, through tools/ci/check_start_gates.py's search): at least one successful ci run
      of exactly SHA carries a clock-set-verdict whose result is a MEASURED PASS of that run and attempt. It fails closed.

FILE of --watch is what tests/integration/clock/clock_watch.cpp wrote while the job set Windows' clock with `Set-Date` (the time service stopped):
`S <monotonic ms> <ticks ms> <unbiased ms> <utc ms> <offset s>` per sample and `M <monotonic ms> <utc ms> <name> <wParam>` per window message.
FILE of --probe is what tests/integration/clock/time_jump_probe.cpp wrote meanwhile: `R <monotonic ms> <utc ms> <plain trust> <plain shown ms>
<tied trust> <tied shown ms>` per reading and, from its v2 on (Phase 1), `J <monotonic ms> <plain|tied> <outcome> <step ms> <number>` per set clock
the real TimeSource judged. FILE of --marks is the JSON the job wrote:
  {"sets": [{"adjust_ms": 300000, "set_exit": 0, "held": true, "seen_off_ms": 40}, ...], "restored": true, "restore_off_ms": 12}
`held`: the job read the clock back after the set and again a few seconds later, and both times it was where the set put it (within HELD_MS):
nothing (the time service, the host's time sync) put it back before it was judged. `restored`: the clock was put back at the end.

Verdicts, each on a line of its own:
  NOT MEASURED   a set that did not hold, or a step in UTC against the monotonic clock that the job did not make: the runner's clock moved by
                 itself, so the measurement says nothing. It is not a pass, and not a failure of the job either (ruling 859 A(6), 580's pattern):
                 exit 0 with the verdict line; the release then refuses this run, since it needs a MEASURED PASS.
  FAIL           what was measured is wrong (exit 1):
                   - the watch does not show each set as ONE step of UTC against the monotonic clock, of the size set (within STEP_MS);
                   - the clock was not restored;
                   - a v2 probe: a judged set clock that is not what M-J plan 2.4 says, or one that is missing. |step| < 2 min: nothing judged. Tied:
                     Absorbed. Plain: Asked from 10 minutes, Logged under it. Each J's step is the set's, within STEP_MS.
  MEASURED, PASS exit 0.
Only PRINTED, never judged (Phase 0 measures them for the plan's open questions): the time since boot and the unbiased interrupt time against the
monotonic clock across each set, the window messages seen, and for a v1 probe (1.0.3's TimeSource) what each wall showed after each set: a v1 probe is NOT MEASURED, never a pass.
Exit 2: a file cannot be read or is not what it says it is.
"""
import os
import argparse
import json
import re
import sys

STEP_MS = 2000      # a set is seen as a step of its size within this: the timer tick (15.6 ms), the time Set-Date takes, and a sample interval
NOISE_MS = 1000     # a change of UTC minus monotonic below this between two samples is the clocks' own jitter, not a step
HELD_MS = 3000      # the job's own reading back of a set, two PowerShell calls apart
IGNORE_MS = 120000  # TimeSource::kIgnoreBelowMs
ASK_MS = 600000     # TimeSource::kPlainJumpAsksMs


class Bad(Exception):
    pass


def parse_watch(text):
    samples, messages = [], []
    for line in text.splitlines():
        m = re.match(r'^S (-?\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)$', line.strip())
        if m:
            samples.append(tuple(int(x) for x in m.groups()))
            continue
        m = re.match(r'^M (-?\d+) (-?\d+) (\w+) (\d+)$', line.strip())
        if m:
            messages.append((int(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4))))
    if len(samples) < 10:
        raise Bad('the watch has %d samples: too few to say anything' % len(samples))
    return samples, messages


def parse_probe(text):
    version = 1
    readings, jumps = [], []
    for line in text.splitlines():
        line = line.strip()
        m = re.match(r'^# time_jump_probe v(\d+)$', line)
        if m:
            version = int(m.group(1))
            continue
        m = re.match(r'^R (-?\d+) (-?\d+) ([TZDU]) (-?\d+) ([TZDU]) (-?\d+)$', line)
        if m:
            readings.append((int(m.group(1)), int(m.group(2)), m.group(3), int(m.group(4)), m.group(5), int(m.group(6))))
            continue
        m = re.match(r'^J (-?\d+) (plain|tied) (\w+) (-?\d+) (\d+)$', line)
        if m:
            jumps.append((int(m.group(1)), m.group(2), m.group(3), int(m.group(4)), int(m.group(5))))
    if len(readings) < 10:
        raise Bad('the probe has %d readings: too few to say anything' % len(readings))
    return version, readings, jumps


def parse_marks(text):
    try:
        marks = json.loads(text)
        sets = marks['sets']
        for s in sets:
            int(s['adjust_ms'])
            bool(s['held'])
        bool(marks['restored'])
    except (ValueError, KeyError, TypeError) as e:
        raise Bad('the marks are not what they say they are: %s' % e)
    if not sets:
        raise Bad('the marks name no set')
    return marks


def steps_of(samples):
    """(index, size ms) of every step of UTC against the monotonic clock between two consecutive samples."""
    out = []
    for i in range(1, len(samples)):
        mono0, _, _, utc0, _ = samples[i - 1]
        mono1, _, _, utc1, _ = samples[i]
        if mono1 < mono0:
            raise Bad('the monotonic clock of the watch went back at sample %d' % i)
        d = (utc1 - utc0) - (mono1 - mono0)
        if abs(d) >= NOISE_MS:
            out.append((i, d))
    return out


def expected_outcome(wall, adjust):
    if abs(adjust) < IGNORE_MS:
        return None
    if wall == 'tied':
        return 'Absorbed'
    return 'Asked' if abs(adjust) >= ASK_MS else 'Logged'


def judge(samples, messages, version, readings, jumps, marks):
    lines, fails, unmeasured = [], [], []
    sets = marks['sets']
    for k, s in enumerate(sets):
        if int(s.get('set_exit', 0)) != 0 or not s['held']:
            unmeasured.append('set %d (%+d ms) did not hold: the runner put its clock back before it could be judged' % (k + 1, s['adjust_ms']))
    steps = steps_of(samples)
    lines.append('watch: %d samples, %d steps of UTC against the monotonic clock, %d window messages' % (len(samples), len(steps), len(messages)))
    if not unmeasured:
        if len(steps) > len(sets):
            unmeasured.append('the watch saw %d steps for %d sets: the clock moved by itself as well' % (len(steps), len(sets)))
        elif len(steps) < len(sets):
            fails.append('the watch saw %d steps for %d sets: a running process did not see every set' % (len(steps), len(sets)))
        else:
            for k, (s, (i, d)) in enumerate(zip(sets, steps)):
                adjust = int(s['adjust_ms'])
                ticks = (samples[i][1] - samples[i - 1][1]) - (samples[i][0] - samples[i - 1][0])
                unbiased = (samples[i][2] - samples[i - 1][2]) - (samples[i][0] - samples[i - 1][0])
                lines.append('set %d: %+d ms, seen as %+d ms; the time since boot %+d ms and the unbiased time %+d ms against the monotonic clock'
                             % (k + 1, adjust, d, ticks, unbiased))
                if abs(d - adjust) > STEP_MS:
                    fails.append('set %d of %+d ms was seen as a step of %+d ms' % (k + 1, adjust, d))
    for mono, utc, name, wparam in messages:
        lines.append('message %s %d at monotonic %d' % (name, wparam, mono))
    if not marks['restored']:
        fails.append('the clock was not put back at the end (restore off by %s ms)' % marks.get('restore_off_ms'))

    if version < 2:
        lines.append('probe v1 (the TimeSource of 1.0.3): its walls are printed, not judged')
        # the steps were measured, the walls were not: no MEASURED PASS for the release (review of fix round 1)
        unmeasured.append('the probe is v1: its walls are not judged, so this run measured the steps only')
        for wall, col in (('plain', 2), ('tied', 4)):
            lines.append('probe %s: trust %s at the end' % (wall, readings[-1][col]))
    elif not unmeasured:
        for wall in ('plain', 'tied'):
            want = [(int(s['adjust_ms']), expected_outcome(wall, int(s['adjust_ms']))) for s in sets]
            want = [(a, o) for a, o in want if o is not None]
            got = [j for j in jumps if j[1] == wall]
            lines.append('probe %s: %s' % (wall, ', '.join('%s %+d' % (j[2], j[3]) for j in got) or 'no set clock judged'))
            if len(got) != len(want):
                fails.append('probe %s judged %d set clocks, M-J plan 2.4 says %d' % (wall, len(got), len(want)))
                continue
            for (adjust, outcome), j in zip(want, got):
                if j[2] != outcome or abs(j[3] - adjust) > STEP_MS:
                    fails.append('probe %s: the set of %+d ms was judged %s %+d, M-J plan 2.4 says %s' % (wall, adjust, j[2], j[3], outcome))
    return lines, fails, unmeasured


VERDICT_ARTIFACT = 'clock-set-verdict'
VERDICT_MEMBER = 'clock-set-verdict.json'
PASS_PREFIX = 'CLOCK-SET: MEASURED, PASS ('


def release_judge(raw, sha, run_id, attempt):
    """Reasons to refuse a clock-set verdict for the release; an empty list accepts it."""
    try:
        v = json.loads(raw.decode('utf-8-sig'))
    except (UnicodeDecodeError, ValueError, AttributeError) as e:
        return ['the verdict is not JSON (%s)' % e]
    if not isinstance(v, dict):
        return ['the verdict is not a JSON object']
    why = []
    if v.get('schema') != 1:
        why.append('schema %r, not 1' % v.get('schema'))
    if v.get('sha') != sha:
        why.append('it is of %r, not of %s' % (v.get('sha'), sha))
    if str(v.get('run_id')) != str(run_id) or str(v.get('run_attempt')) != str(attempt):
        why.append('it is of run %r attempt %r, not of run %s attempt %s' % (v.get('run_id'), v.get('run_attempt'), run_id, attempt))
    if v.get('result') != 'pass':
        why.append('the clock-set job did not measure a pass (result %r)' % v.get('result'))
    line = v.get('line')
    if not isinstance(line, str) or not line.startswith(PASS_PREFIX):
        why.append('its line is not a CLOCK-SET: MEASURED, PASS line')
    return why


def release_main(argv, fetcher=None):
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    import check_start_gates as G  # the search of ruling 580's check, with this verdict
    ap = argparse.ArgumentParser(description='Release check of the clock-set measurement (fails closed).')
    sub = ap.add_subparsers(dest='mode', required=True)
    f = sub.add_parser('find')
    f.add_argument('--repo', required=True)
    f.add_argument('--sha', required=True)
    f.add_argument('--workflow', default='ci.yml')
    g = sub.add_parser('file')
    g.add_argument('--verdict', required=True)
    g.add_argument('--sha', required=True)
    g.add_argument('--run-id', required=True)
    g.add_argument('--attempt', required=True)
    a = ap.parse_args(argv)
    try:
        if a.mode == 'file':
            try:
                with open(a.verdict, 'rb') as fh:
                    reasons = release_judge(fh.read(G.MAX_BYTES + 1), a.sha, a.run_id, a.attempt)
            except OSError as e:
                reasons = ['the verdict file cannot be read: %s' % e]
            ok = not reasons
        else:
            info = []
            try:
                ok, reasons = G.find(fetcher or G.GhFetcher(a.repo, a.workflow), a.sha, VERDICT_ARTIFACT, info, release_judge, VERDICT_MEMBER)
            finally:
                for line in info:
                    print('clock-set info: %s' % line)
    except Exception as e:   # anything unforeseen is a refusal, never a pass
        ok, reasons = False, ['unexpected error: %s: %s' % (type(e).__name__, e)]
    if ok:
        print('clock-set: %s' % (reasons[0] if reasons else 'accepted: MEASURED, PASS'))
        return 0
    for r in reasons:
        print('::error title=release::clock-set: %s' % r, file=sys.stderr)
    print('::error title=release::the set clock measurement of %s is not verified: re-run the ci run of this SHA until its clock-set job says '
          'CLOCK-SET: MEASURED, PASS; if no run can hold a set, that goes to the director with the log (ruling 859 A(6)).' % a.sha, file=sys.stderr)
    return 1


def main(argv=None, fetcher=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv and argv[0] in ('find', 'file'):
        return release_main(argv, fetcher)
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--watch', required=True)
    ap.add_argument('--probe', required=True)
    ap.add_argument('--marks', required=True)
    ap.add_argument('--verdict-out')
    ap.add_argument('--sha', default='')
    ap.add_argument('--run-id', default='')
    ap.add_argument('--attempt', default='')
    a = ap.parse_args(argv)
    try:
        with open(a.watch, encoding='utf-8') as f:
            samples, messages = parse_watch(f.read())
        with open(a.probe, encoding='utf-8') as f:
            version, readings, jumps = parse_probe(f.read())
        with open(a.marks, encoding='utf-8-sig') as f:
            marks = parse_marks(f.read())
    except (OSError, Bad) as e:
        print('CLOCK-SET: cannot judge: %s' % e)
        return 2
    try:
        lines, fails, unmeasured = judge(samples, messages, version, readings, jumps, marks)
    except Bad as e:
        print('CLOCK-SET: cannot judge: %s' % e)
        return 2
    for line in lines:
        print(line)
    for f in fails:
        print('CLOCK-SET: FAIL: %s' % f)
    for u in unmeasured:
        print('CLOCK-SET: NOT MEASURED: %s' % u)
    if fails:
        result, line, rc = 'fail', 'CLOCK-SET: MEASURED, FAIL (%d problems)' % len(fails), 1
    elif unmeasured:
        result, line, rc = 'not_measured', 'CLOCK-SET: NOT MEASURED (not a pass: the release needs a MEASURED PASS of this SHA)', 0
    else:
        result, line, rc = 'pass', PASS_PREFIX + '%d sets, each seen as one step of its size%s)' % (
            len(marks['sets']), '' if version < 2 else ', each judged as M-J plan 2.4 says'), 0
    print(line)
    if a.verdict_out:
        with open(a.verdict_out, 'w', encoding='utf-8') as fh:
            json.dump({'schema': 1, 'sha': a.sha, 'run_id': a.run_id, 'run_attempt': a.attempt, 'result': result, 'line': line}, fh)
    return rc


if __name__ == '__main__':
    sys.exit(main())
