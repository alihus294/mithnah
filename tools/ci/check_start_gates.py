#!/usr/bin/env python3
"""Release check of the Windows start gates (rulings 574-580). Standard library only. It FAILS CLOSED.

  check_start_gates.py find --repo OWNER/NAME --sha SHA [--workflow ci.yml] [--artifact start-gates-verdict]
      Asks GitHub (through `gh api`) for the successful ci.yml runs of exactly SHA, reads the artifact `start-gates-verdict` of each and passes
      when at least one run carries a verdict that says: this run measured the product and every gate passed.
  check_start_gates.py file --verdict PATH --sha SHA --run-id ID --attempt N
      The same judgement on a verdict file already downloaded (rehearsal, and what the tests use).

The verdict is tools/ci/coldstart.ps1's `start-gates-verdict.json`. It is accepted only when ALL hold; every other case is a refusal with the reason
on stderr and exit 1:
  - a successful ci.yml run exists for exactly SHA, and its artifact is in the listing and not expired;
  - the artifact is a zip holding start-gates-verdict.json, which is UTF-8 (a BOM is tolerated), small, and a JSON object;
  - schema 1; `sha` is SHA; `run_id` and `run_attempt` are those of the run that carries the artifact (not another run, not another attempt);
  - `gates` holds exactly the six gates, each in a known state; `measured` is a boolean and agrees with the gates (true iff every gate is pass or fail);
  - every gate is `pass`: a `fail`, a `not_measured`, a `cold_not_achieved`, an `over_limit_noisy` or a `not_set` stops the release;
  - the runner was quiet (the control's cold median is a number at or below the 1000 ms line) and at least 20 cold pairs were measured;
  - `result` is pass and `line` is the exact START GATES: MEASURED, PASS line whose control median, line and pair count are those of the file.
Nothing here decides a limit: the numbers are coldstart.ps1's; this file only reads what it wrote. Exit 0 = released may go on, 1 = refused.
"""
import argparse
import io
import json
import re
import subprocess
import sys
import zipfile

GATES = ('gate', 'gate_warm', 'gate_launcher', 'gate_splash', 'gate_splash_warm', 'gate_phase')
STATES = ('pass', 'fail', 'not_measured', 'cold_not_achieved', 'over_limit_noisy', 'not_set')
MIN_PAIRS = 20
NOISY_LINE_MS = 1000   # ruling 72's line; a verdict made with another line is refused
LINE_RE = re.compile(r'^START GATES: MEASURED, PASS \(runner quiet, control cold median (\d+) ms, line (\d+) ms, (\d+) pairs\)$')
MAX_BYTES = 64 * 1024
ARTIFACT = 'start-gates-verdict'
MEMBER = 'start-gates-verdict.json'
ADVICE = ('Re-run the ci run for this SHA (the start-gates job alone is enough; clock-set re-runs with it), wait for START GATES: MEASURED, PASS in its log, and re-run the failed release run (Actions > release > Re-run all jobs; the tag is already on GitHub, pushing it again starts nothing). '
          'A run that is NOT MEASURED, over the limit on a noisy runner, or whose verdict has expired, does not release.')


class FetchError(Exception):
    """GitHub could not be asked, or answered with something unusable. Always a refusal."""


def _num(v):
    return v if isinstance(v, (int, float)) and not isinstance(v, bool) else None


def _text(v):
    return v if isinstance(v, str) else None


def judge(raw, sha, run_id, attempt):
    """The reasons to refuse the verdict `raw` (bytes) for the run `run_id`, attempt `attempt`, of `sha`; an empty list means: accept."""
    if not isinstance(raw, (bytes, bytearray)):
        return ['the verdict is not bytes']
    if len(raw) == 0:
        return ['the verdict file is empty']
    if len(raw) > MAX_BYTES:
        return ['the verdict file is %d bytes, over the %d allowed' % (len(raw), MAX_BYTES)]
    try:
        v = json.loads(bytes(raw).decode('utf-8-sig'))
    except (UnicodeDecodeError, ValueError) as e:
        return ['the verdict file is not readable JSON (%s)' % e]
    if not isinstance(v, dict):
        return ['the verdict is not a JSON object']
    why = []
    if v.get('schema') != 1 or isinstance(v.get('schema'), bool):
        why.append('schema is %r, expected 1' % (v.get('schema'),))
    if not sha or _text(v.get('sha')) != sha:
        why.append('the verdict is for SHA %r, not %r' % (v.get('sha'), sha))
    if not run_id or _text(v.get('run_id')) != str(run_id):
        why.append('the verdict is of run %r, not %r' % (v.get('run_id'), str(run_id)))
    if not attempt or _text(v.get('run_attempt')) != str(attempt):
        why.append('the verdict is of attempt %r, not %r' % (v.get('run_attempt'), str(attempt)))
    gates = v.get('gates')
    states = {}
    if not isinstance(gates, dict):
        why.append('the verdict has no gates')
    else:
        for g in GATES:
            if g not in gates:
                why.append('gate %s is missing from the verdict' % g)
            elif gates[g] not in STATES:
                why.append('gate %s is in an unknown state %r' % (g, gates[g]))
            else:
                states[g] = gates[g]
        for g in gates:
            if g not in GATES:
                why.append('the verdict names a gate this check does not know: %r' % (g,))
    if len(states) == len(GATES):
        measured = all(s in ('pass', 'fail') for s in states.values())
        if v.get('measured') is not True and v.get('measured') is not False:
            why.append('measured is %r, not a boolean' % (v.get('measured'),))
        elif v.get('measured') != measured:
            why.append('measured says %r but the gates say %r' % (v.get('measured'), measured))
        if v.get('measured') is False or not measured:
            why.append('this run did NOT measure the product (not measured: %s)' % ', '.join('%s=%s' % (g, s) for g, s in states.items() if s not in ('pass', 'fail')))
        bad = [('%s=%s' % (g, s)) for g, s in states.items() if s == 'fail']
        if bad:
            why.append('a start gate FAILED: %s' % ', '.join(bad))
    runner = v.get('runner')
    ctl = line_ms = None
    if not isinstance(runner, dict) or runner.get('state') != 'quiet':
        why.append('the runner was not quiet (%r)' % (runner.get('state') if isinstance(runner, dict) else runner,))
    else:
        ctl, line_ms = runner.get('control_cold_median_ms'), runner.get('noisy_line_ms')
        if _num(ctl) is None or ctl < 0:
            why.append('the control cold median is %r, not a number' % (ctl,))
            ctl = None
        if line_ms != NOISY_LINE_MS or isinstance(line_ms, bool):
            why.append('the noisy line of the verdict is %r ms, not %d' % (line_ms, NOISY_LINE_MS))
        elif ctl is not None and ctl > line_ms:
            why.append('the runner says quiet but its control cold median is %r ms, over the line %d' % (ctl, line_ms))
    pairs = v.get('pairs')
    if isinstance(pairs, bool) or not isinstance(pairs, int) or pairs < MIN_PAIRS:
        why.append('%r cold pairs measured, at least %d needed' % (pairs, MIN_PAIRS))
    if len(states) == len(GATES):
        recomputed = 'fail' if 'fail' in states.values() else ('pass' if all(x == 'pass' for x in states.values()) else 'not_measured')
        if v.get('result') != recomputed:
            why.append('result says %r but the gates say %r' % (v.get('result'), recomputed))
    if v.get('result') != 'pass':
        why.append('result is %r, not pass' % (v.get('result'),))
    m = LINE_RE.match(v['line']) if isinstance(v.get('line'), str) else None
    if not m:
        why.append('the line is not START GATES: MEASURED, PASS (...): %r' % (v.get('line'),))
    elif ctl is not None and not isinstance(pairs, bool) and isinstance(pairs, int) and (int(m.group(1)), int(m.group(2)), int(m.group(3))) != (ctl, line_ms, pairs):
        why.append('the line %r disagrees with the file (control %r, line %r, pairs %r)' % (v.get('line'), ctl, line_ms, pairs))
    return why


def read_zip(blob, member=MEMBER):
    """The verdict bytes inside an artifact zip, or raises FetchError. `member`: the file it must hold (tools/ci/check_clock_set.py passes its own)."""
    try:
        with zipfile.ZipFile(io.BytesIO(blob)) as z:
            names = [n for n in z.namelist() if n == member]
            if len(names) != 1:
                raise FetchError('the artifact does not hold exactly one %s (%s)' % (member, ', '.join(z.namelist()[:5]) or 'empty'))
            info = z.getinfo(member)
            if info.file_size > MAX_BYTES:
                raise FetchError('%s is %d bytes, over the %d allowed' % (member, info.file_size, MAX_BYTES))
            return z.read(member)
    except zipfile.BadZipFile as e:
        raise FetchError('the artifact is not a readable zip (%s)' % e)


class GhFetcher:
    """Asks GitHub through the `gh` CLI (GH_TOKEN in the environment). The three calls are the whole surface the tests replace."""

    def __init__(self, repo, workflow):
        self.repo = repo
        self.workflow = workflow

    def _api(self, path):
        try:
            p = subprocess.run(['gh', 'api', path], capture_output=True, timeout=300)
        except (OSError, subprocess.SubprocessError) as e:
            raise FetchError('could not run gh api %s: %s' % (path, e))
        if p.returncode != 0:
            raise FetchError('gh api %s failed (exit %d): %s' % (path, p.returncode, p.stderr.decode('utf-8', 'replace').strip()[:300]))
        return p.stdout

    def _json(self, path):
        try:
            return json.loads(self._api(path).decode('utf-8'))
        except (UnicodeDecodeError, ValueError) as e:
            raise FetchError('gh api %s returned something that is not JSON (%s)' % (path, e))

    def list_runs(self, sha, status='success'):
        d = self._json('repos/%s/actions/workflows/%s/runs?head_sha=%s&status=%s&per_page=100' % (self.repo, self.workflow, sha, status))
        runs = d.get('workflow_runs') if isinstance(d, dict) else None
        if not isinstance(runs, list):
            raise FetchError('the run list has no workflow_runs')
        return runs

    def list_artifacts(self, run_id):
        d = self._json('repos/%s/actions/runs/%s/artifacts?per_page=100' % (self.repo, run_id))
        arts = d.get('artifacts') if isinstance(d, dict) else None
        if not isinstance(arts, list):
            raise FetchError('the artifact list has no artifacts')
        return arts

    def download(self, artifact_id):
        return self._api('repos/%s/actions/artifacts/%s/zip' % (self.repo, artifact_id))


def _info(fetcher, sha, info):
    """Information only, never a reason: the failed ci runs of the same SHA (so a green re-run that hides an earlier red one is visible)."""
    try:
        failed = [r for r in fetcher.list_runs(sha, 'failure') if isinstance(r, dict) and r.get('head_sha') == sha]
    except Exception as e:   # noqa: BLE001 - information must never change the verdict
        info.append('could not list the failed ci runs of %s: %s' % (sha, e))
        return
    info.append('failed ci runs of this SHA: %s' % (', '.join('run %s attempt %s' % (r.get('id'), r.get('run_attempt')) for r in failed) or 'none'))


def find(fetcher, sha, artifact=ARTIFACT, info=None, judge_fn=None, member=MEMBER):
    """(accepted, reasons): accepted when one successful run of `sha` carries an artifact whose verdict is accepted by judge().
    `info` (a list) receives information lines: the run and attempt looked at, and the failed runs of the same SHA. `judge_fn` and `member` let
    another verdict of the same pattern use this search (tools/ci/check_clock_set.py, M-J plan Phase 0); by default the start gates'."""
    judge_fn = judge_fn or judge
    reasons = []
    info = info if info is not None else []
    _info(fetcher, sha, info)
    try:
        runs = fetcher.list_runs(sha)
    except FetchError as e:
        return False, ['could not list the ci runs of %s: %s' % (sha, e)]
    runs = [r for r in runs if isinstance(r, dict) and r.get('head_sha') == sha and r.get('conclusion') == 'success']
    if not runs:
        return False, ['no successful ci run exists for exactly %s' % sha]
    for run in runs:
        rid, att = run.get('id'), run.get('run_attempt')
        tag = 'run %s attempt %s' % (rid, att)
        info.append('successful ci run %s, attempt %s' % (rid, att))
        if not rid or not att:
            reasons.append('%s: the run has no id or attempt' % tag)
            continue
        try:
            arts = [a for a in fetcher.list_artifacts(rid) if isinstance(a, dict) and a.get('name') == artifact]
        except FetchError as e:
            reasons.append('%s: could not list its artifacts: %s' % (tag, e))
            continue
        if not arts:
            reasons.append('%s: no artifact %s (never uploaded, or deleted)' % (tag, artifact))
            continue
        for a in arts:
            if a.get('expired') is not False:
                reasons.append('%s: artifact %s has expired or its state is unknown (expired=%r): not verified' % (tag, a.get('id'), a.get('expired')))
                continue
            try:
                raw = read_zip(fetcher.download(a.get('id')), member)
            except FetchError as e:
                reasons.append('%s: artifact %s: %s' % (tag, a.get('id'), e))
                continue
            why = judge_fn(raw, sha, rid, att)
            if not why:
                return True, ['accepted: %s, artifact %s' % (tag, a.get('id'))]
            reasons.extend('%s: artifact %s: %s' % (tag, a.get('id'), w) for w in why)
    return False, reasons


def main(argv=None, fetcher=None):
    ap = argparse.ArgumentParser(description='Release check of the start gates (fails closed).')
    sub = ap.add_subparsers(dest='mode', required=True)
    f = sub.add_parser('find')
    f.add_argument('--repo', required=True)
    f.add_argument('--sha', required=True)
    f.add_argument('--workflow', default='ci.yml')
    f.add_argument('--artifact', default=ARTIFACT)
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
                    raw = fh.read(MAX_BYTES + 1)
            except OSError as e:
                ok, reasons = False, ['the verdict file cannot be read: %s' % e]
            else:
                reasons = judge(raw, a.sha, a.run_id, a.attempt)
                ok = not reasons
        else:
            info = []
            try:
                ok, reasons = find(fetcher or GhFetcher(a.repo, a.workflow), a.sha, a.artifact, info)
            finally:
                for line in info:
                    print('start gates info: %s' % line)
    except Exception as e:   # anything unforeseen is a refusal, never a pass
        ok, reasons = False, ['unexpected error: %s: %s' % (type(e).__name__, e)]
    if ok:
        print('start gates: %s' % (reasons[0] if reasons else 'accepted: the verdict says MEASURED, PASS'))
        return 0
    for r in reasons:
        print('::error title=release::start gates: %s' % r, file=sys.stderr)
    print('::error title=release::the start gates of %s are not verified. %s' % (getattr(a, 'sha', '?'), ADVICE), file=sys.stderr)
    return 1


if __name__ == '__main__':
    sys.exit(main())
