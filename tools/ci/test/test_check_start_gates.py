"""tools/ci/check_start_gates.py fails closed (rulings 579, 580). One test for every doubtful case the ruling names, plus the accepting case.

The sample verdict in fixtures/ is the file coldstart.ps1 -Gate wrote in the self-test (coldstart.tests.ps1 compares the two), so the contract between the
PowerShell writer and this reader is pinned from both sides.   python3 -m unittest discover -s tools/ci/test -p 'test_check_start_gates.py'
"""
import contextlib
import copy
import io
import json
import os
import sys
import tempfile
import unittest
import zipfile
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import check_start_gates as C  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
with open(os.path.join(HERE, 'fixtures', 'start-gates-verdict-sample.json'), 'rb') as fh:
    SAMPLE_BYTES = fh.read()
SAMPLE = json.loads(SAMPLE_BYTES.decode('utf-8'))
SHA, RUN, ATT = SAMPLE['sha'], SAMPLE['run_id'], SAMPLE['run_attempt']


def dump(v):
    return json.dumps(v).encode('utf-8')


def zipped(raw, name=C.MEMBER):
    b = io.BytesIO()
    with zipfile.ZipFile(b, 'w') as z:
        z.writestr(name, raw)
    return b.getvalue()


def mutated(**kw):
    v = copy.deepcopy(SAMPLE)
    for k, x in kw.items():
        v[k] = x
    return v


class FakeFetcher:
    """What `gh api` would answer: the runs of a SHA, the artifacts of a run, the bytes of an artifact."""

    def __init__(self, runs=None, artifacts=None, blobs=None, fail=None, failed_runs=None):
        self.failed_runs = failed_runs if failed_runs is not None else []
        self.runs = runs if runs is not None else [{'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'success'}]
        self.artifacts = artifacts if artifacts is not None else [{'id': 7, 'name': C.ARTIFACT, 'expired': False}]
        self.blobs = blobs if blobs is not None else {7: zipped(SAMPLE_BYTES)}
        self.fail = fail or ()

    def list_runs(self, sha, status='success'):
        if status == 'failure':
            if 'failed_runs' in self.fail:
                raise C.FetchError('HTTP 502')
            return self.failed_runs
        if 'runs' in self.fail:
            raise C.FetchError('HTTP 502')
        return self.runs

    def list_artifacts(self, run_id):
        if 'artifacts' in self.fail:
            raise C.FetchError('HTTP 502')
        return self.artifacts

    def download(self, artifact_id):
        if 'download' in self.fail:
            raise C.FetchError('HTTP 410')
        return self.blobs[artifact_id]


class Judge(unittest.TestCase):
    def refused(self, raw, needle, sha=SHA, run=RUN, att=ATT):
        why = C.judge(raw, sha, run, att)
        self.assertTrue(why, 'accepted, but it must be refused (%s)' % needle)
        self.assertTrue(any(needle in w for w in why), '%r not in %r' % (needle, why))

    def test_the_verdict_coldstart_wrote_is_accepted(self):
        self.assertEqual(C.judge(SAMPLE_BYTES, SHA, RUN, ATT), [])

    def test_a_utf8_bom_is_tolerated(self):
        self.assertEqual(C.judge(b'\xef\xbb\xbf' + SAMPLE_BYTES, SHA, RUN, ATT), [])

    def test_ints_from_the_github_api_match_the_strings_of_the_verdict(self):
        self.assertEqual(C.judge(SAMPLE_BYTES, SHA, int(RUN), int(ATT)), [])

    def test_empty(self):
        self.refused(b'', 'empty')

    def test_unreadable_not_json(self):
        self.refused(b'{not json', 'not readable JSON')

    def test_unreadable_not_utf8(self):
        self.refused(b'\xff\xfe{\x00', 'not readable JSON')

    def test_not_an_object(self):
        self.refused(b'[1, 2]', 'not a JSON object')

    def test_too_big(self):
        self.refused(b' ' * (C.MAX_BYTES + 1), 'over the')

    def test_another_sha(self):
        self.refused(SAMPLE_BYTES, 'SHA', sha='0' * 40)

    def test_verdict_without_sha(self):
        v = mutated()
        del v['sha']
        self.refused(dump(v), 'SHA')

    def test_another_run(self):
        self.refused(SAMPLE_BYTES, 'run', run='999')

    def test_another_attempt(self):
        self.refused(SAMPLE_BYTES, 'attempt', att='4')

    def test_no_attempt_in_the_verdict(self):
        v = mutated()
        del v['run_attempt']
        self.refused(dump(v), 'attempt')

    def test_unknown_state(self):
        g = dict(SAMPLE['gates'], gate_phase='passed')
        self.refused(dump(mutated(gates=g)), 'unknown state')

    def test_a_gate_absent_from_the_file(self):
        g = dict(SAMPLE['gates'])
        del g['gate_launcher']
        self.refused(dump(mutated(gates=g)), 'gate_launcher is missing')

    def test_every_gate_is_needed_one_test_each(self):
        for name in C.GATES:
            g = dict(SAMPLE['gates'])
            del g[name]
            with self.subTest(gate=name):
                self.refused(dump(mutated(gates=g)), '%s is missing' % name)

    def test_a_gate_this_check_does_not_know(self):
        g = dict(SAMPLE['gates'], gate_new='pass')
        self.refused(dump(mutated(gates=g)), 'does not know')

    def test_no_gates_at_all(self):
        self.refused(dump(mutated(gates=None)), 'no gates')

    def test_measured_false(self):
        g = dict(SAMPLE['gates'], gate_phase='not_measured')
        self.refused(dump(mutated(gates=g, measured=False)), 'did NOT measure')

    def test_over_limit_on_a_noisy_runner(self):
        g = dict(SAMPLE['gates'], gate='over_limit_noisy')
        self.refused(dump(mutated(gates=g, measured=False)), 'over_limit_noisy')

    def test_cold_not_achieved_and_not_set(self):
        for st in ('cold_not_achieved', 'not_set'):
            g = dict(SAMPLE['gates'], gate_splash=st)
            with self.subTest(state=st):
                self.refused(dump(mutated(gates=g, measured=False)), st)

    def test_a_failed_gate(self):
        g = dict(SAMPLE['gates'], gate_warm='fail')
        self.refused(dump(mutated(gates=g, measured=True)), 'FAILED')

    def test_measured_flag_that_disagrees_with_the_gates(self):
        g = dict(SAMPLE['gates'], gate_phase='not_measured')
        self.refused(dump(mutated(gates=g, measured=True)), 'measured says')
        self.refused(dump(mutated(measured=False)), 'measured says')

    def test_measured_not_a_boolean(self):
        self.refused(dump(mutated(measured='true')), 'not a boolean')
        self.refused(dump(mutated(measured=1)), 'not a boolean')

    def test_schema(self):
        self.refused(dump(mutated(schema=2)), 'schema')
        self.refused(dump(mutated(schema=True)), 'schema')

    def test_a_noisy_or_unknown_runner(self):
        for st in ('noisy', 'unknown', None):
            r = dict(SAMPLE['runner'], state=st)
            with self.subTest(state=st):
                self.refused(dump(mutated(runner=r)), 'not quiet')
        self.refused(dump(mutated(runner=None)), 'not quiet')

    def test_too_few_pairs(self):
        self.refused(dump(mutated(pairs=19)), 'cold pairs')
        self.refused(dump(mutated(pairs=None)), 'cold pairs')
        self.refused(dump(mutated(pairs=True)), 'cold pairs')


class Consistency(unittest.TestCase):
    """N1: result, line and the control median must agree with the gates and the runner; a file that contradicts itself is refused."""

    def refused(self, v, needle):
        why = C.judge(dump(v), SHA, RUN, ATT)
        self.assertTrue(why, 'accepted: %r' % needle)
        self.assertTrue(any(needle in w for w in why), '%r not in %r' % (needle, why))

    def test_result_that_is_not_pass(self):
        self.refused(mutated(result='fail'), 'result says')
        self.refused(mutated(result='not_measured'), 'result says')
        self.refused(mutated(result=None), 'result')

    def test_result_that_disagrees_with_the_gates(self):
        g = dict(SAMPLE['gates'], gate_warm='fail')
        self.refused(mutated(gates=g, result='pass'), 'result says')

    def test_line_that_is_not_the_pass_line(self):
        self.refused(mutated(line='START GATES: NOT MEASURED - not measured: PHASE'), 'the line is not')
        self.refused(mutated(line=None), 'the line is not')
        self.refused(mutated(line=SAMPLE['line'] + ' and more'), 'the line is not')
        v = mutated()
        del v['line']
        self.refused(v, 'the line is not')

    def test_line_that_disagrees_with_the_file(self):
        self.refused(mutated(line=SAMPLE['line'].replace('median 90 ms', 'median 91 ms')), 'disagrees')
        self.refused(mutated(line=SAMPLE['line'].replace('20 pairs', '30 pairs')), 'disagrees')
        self.refused(mutated(line=SAMPLE['line'].replace('line 1000 ms', 'line 2000 ms')), 'disagrees')

    def test_control_median_over_the_line_or_not_a_number(self):
        for val in (1001, 5000, -1, None, '90', True):
            r = dict(SAMPLE['runner'], control_cold_median_ms=val)
            with self.subTest(value=val):
                self.assertTrue(C.judge(dump(mutated(runner=r)), SHA, RUN, ATT))

    def test_control_median_over_the_line_with_a_line_that_agrees(self):
        # the file is consistent with itself: only the comparison of the median with the noisy line can refuse it
        for val in (1001, 5000):
            r = dict(SAMPLE['runner'], control_cold_median_ms=val)
            with self.subTest(value=val):
                self.refused(mutated(runner=r, line=SAMPLE['line'].replace('median 90 ms', 'median %d ms' % val)), 'over the line')

    def test_a_noisy_line_other_than_ruling_72s(self):
        r = dict(SAMPLE['runner'], noisy_line_ms=99999, control_cold_median_ms=3000)
        line = SAMPLE['line'].replace('median 90 ms', 'median 3000 ms').replace('line 1000 ms', 'line 99999 ms')
        self.refused(mutated(runner=r, line=line), 'noisy line')


class Find(unittest.TestCase):
    def test_accepted(self):
        ok, why = C.find(FakeFetcher(), SHA)
        self.assertTrue(ok, why)

    def test_no_successful_run(self):
        ok, why = C.find(FakeFetcher(runs=[]), SHA)
        self.assertFalse(ok)
        self.assertIn('no successful ci run', why[0])

    def test_a_run_that_did_not_succeed_is_not_looked_at(self):
        # the run, its id and attempt are the verdict's own: only the conclusion filter can refuse it
        run = {'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'failure'}
        ok, why = C.find(FakeFetcher(runs=[run]), SHA)
        self.assertFalse(ok)
        self.assertIn('no successful ci run', why[0])

    def test_a_run_of_another_commit_is_not_looked_at(self):
        run = {'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': 'f' * 40, 'conclusion': 'success'}
        ok, why = C.find(FakeFetcher(runs=[run]), SHA)
        self.assertFalse(ok)
        self.assertIn('no successful ci run', why[0])

    def test_a_run_without_id_or_attempt(self):
        for run in ({'id': None, 'run_attempt': int(ATT)}, {'id': int(RUN), 'run_attempt': None}, {'id': int(RUN), 'run_attempt': 0}, {'run_attempt': int(ATT)}):
            run = dict(run, head_sha=SHA, conclusion='success')
            ok, why = C.find(FakeFetcher(runs=[run]), SHA)
            self.assertFalse(ok, run)
            self.assertTrue(any('no id or attempt' in w for w in why), why)

    def test_the_run_list_cannot_be_read(self):
        ok, why = C.find(FakeFetcher(fail=('runs',)), SHA)
        self.assertFalse(ok)
        self.assertIn('could not list', why[0])

    def test_artifact_missing(self):
        ok, why = C.find(FakeFetcher(artifacts=[{'id': 9, 'name': 'ci-evidence', 'expired': False}]), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('no artifact' in w for w in why), why)

    def test_artifact_expired(self):
        ok, why = C.find(FakeFetcher(artifacts=[{'id': 7, 'name': C.ARTIFACT, 'expired': True}]), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('expired' in w for w in why), why)

    def test_artifact_listing_without_the_expired_field(self):
        ok, why = C.find(FakeFetcher(artifacts=[{'id': 7, 'name': C.ARTIFACT}]), SHA)
        self.assertFalse(ok)

    def test_the_artifact_list_cannot_be_read(self):
        ok, why = C.find(FakeFetcher(fail=('artifacts',)), SHA)
        self.assertFalse(ok)

    def test_the_download_fails(self):
        ok, why = C.find(FakeFetcher(fail=('download',)), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('HTTP 410' in w for w in why), why)

    def test_the_artifact_is_not_a_zip(self):
        ok, why = C.find(FakeFetcher(blobs={7: b'PK nope'}), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('not a readable zip' in w for w in why), why)

    def test_the_zip_holds_another_file(self):
        ok, why = C.find(FakeFetcher(blobs={7: zipped(SAMPLE_BYTES, 'other.json')}), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('exactly one' in w for w in why), why)

    def test_the_verdict_of_another_run_in_this_runs_artifact(self):
        ok, why = C.find(FakeFetcher(runs=[{'id': 111, 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'success'}]), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('run' in w and 'not' in w for w in why), why)

    def test_the_verdict_of_another_attempt_of_the_run(self):
        ok, why = C.find(FakeFetcher(runs=[{'id': int(RUN), 'run_attempt': int(ATT) + 1, 'head_sha': SHA, 'conclusion': 'success'}]), SHA)
        self.assertFalse(ok)
        self.assertTrue(any('attempt' in w for w in why), why)

    def test_a_second_run_with_a_good_verdict_is_enough(self):
        bad = mutated(measured=False, gates=dict(SAMPLE['gates'], gate_phase='not_measured'))
        runs = [{'id': 5, 'run_attempt': 1, 'head_sha': SHA, 'conclusion': 'success'}, {'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'success'}]

        class Two(FakeFetcher):
            def list_artifacts(self, run_id):
                return [{'id': 8 if run_id == 5 else 7, 'name': C.ARTIFACT, 'expired': False}]
        f = Two(runs=runs, blobs={8: zipped(dump(dict(bad, run_id='5', run_attempt='1'))), 7: zipped(SAMPLE_BYTES)})
        ok, why = C.find(f, SHA)
        self.assertTrue(ok, why)

    def test_information_lines_name_the_attempt_and_the_failed_runs(self):
        info = []
        ok, why = C.find(FakeFetcher(failed_runs=[{'id': 55, 'run_attempt': 1, 'head_sha': SHA, 'conclusion': 'failure'}]), SHA, info=info)
        self.assertTrue(ok, why)
        self.assertIn('successful ci run %s, attempt %s' % (RUN, ATT), info)
        self.assertIn('failed ci runs of this SHA: run 55 attempt 1', info)
        info = []
        C.find(FakeFetcher(), SHA, info=info)
        self.assertIn('failed ci runs of this SHA: none', info)

    def test_information_never_changes_the_verdict(self):
        info = []
        ok, why = C.find(FakeFetcher(fail=('failed_runs',)), SHA, info=info)
        self.assertTrue(ok, why)
        self.assertTrue(any('could not list the failed ci runs' in i for i in info), info)
        ok, why = C.find(FakeFetcher(runs=[], failed_runs=[{'id': 1, 'run_attempt': 1, 'head_sha': SHA}]), SHA)
        self.assertFalse(ok)

    def test_two_runs_both_not_measured_is_refused(self):
        bad = mutated(measured=False, gates=dict(SAMPLE['gates'], gate_phase='not_measured'))
        ok, why = C.find(FakeFetcher(blobs={7: zipped(dump(bad))}), SHA)
        self.assertFalse(ok)


class ReadZip(unittest.TestCase):
    def test_a_member_over_the_size_limit_is_refused_before_it_is_read(self):
        with self.assertRaises(C.FetchError) as cm:
            C.read_zip(zipped(b'x' * (C.MAX_BYTES + 1)))
        self.assertIn('over the', str(cm.exception))

    def test_a_member_at_the_limit_is_read(self):
        self.assertEqual(len(C.read_zip(zipped(b'x' * C.MAX_BYTES))), C.MAX_BYTES)

    def test_another_member_name(self):
        with self.assertRaises(C.FetchError):
            C.read_zip(zipped(b'x', 'other.json'))


class FakeGh:
    """Stands in for subprocess.run: records the argument lists and answers one canned result."""

    def __init__(self, stdout=b'{}', returncode=0, stderr=b'', exc=None):
        self.calls, self.stdout, self.returncode, self.stderr, self.exc = [], stdout, returncode, stderr, exc

    def __call__(self, args, **kw):
        self.calls.append(args)
        if self.exc:
            raise self.exc
        return mock.Mock(returncode=self.returncode, stdout=self.stdout, stderr=self.stderr)


class Gh(unittest.TestCase):
    def fetcher(self):
        return C.GhFetcher('own/repo', 'ci.yml')

    def test_the_run_query_asks_for_this_sha_and_successful_runs_only(self):
        gh = FakeGh(json.dumps({'workflow_runs': [{'id': 1}]}).encode())
        with mock.patch.object(C.subprocess, 'run', gh):
            self.assertEqual(self.fetcher().list_runs(SHA), [{'id': 1}])
        self.assertEqual(gh.calls[0][:2], ['gh', 'api'])
        q = gh.calls[0][2]
        self.assertIn('repos/own/repo/actions/workflows/ci.yml/runs?', q)
        self.assertIn('head_sha=%s' % SHA, q)
        self.assertIn('status=success', q)
        with mock.patch.object(C.subprocess, 'run', gh):
            self.fetcher().list_runs(SHA, 'failure')
        self.assertIn('status=failure', gh.calls[1][2])

    def test_a_gh_failure_is_a_refusal(self):
        with mock.patch.object(C.subprocess, 'run', FakeGh(returncode=1, stderr=b'HTTP 403')):
            with self.assertRaises(C.FetchError) as cm:
                self.fetcher().list_runs(SHA)
        self.assertIn('exit 1', str(cm.exception))
        self.assertIn('HTTP 403', str(cm.exception))

    def test_gh_missing_or_hanging_is_a_refusal(self):
        for exc in (OSError('no gh'), C.subprocess.TimeoutExpired('gh', 300)):
            with mock.patch.object(C.subprocess, 'run', FakeGh(exc=exc)):
                with self.assertRaises(C.FetchError):
                    self.fetcher().list_runs(SHA)

    def test_an_answer_that_is_not_the_expected_json(self):
        for out in (b'not json', b'[]', b'{"workflow_runs": 3}', b'{}'):
            with mock.patch.object(C.subprocess, 'run', FakeGh(out)):
                with self.assertRaises(C.FetchError, msg=out):
                    self.fetcher().list_runs(SHA)

    def test_artifacts_and_the_download(self):
        gh = FakeGh(json.dumps({'artifacts': [{'id': 7, 'name': C.ARTIFACT, 'expired': False}]}).encode())
        with mock.patch.object(C.subprocess, 'run', gh):
            self.assertEqual(self.fetcher().list_artifacts(123)[0]['id'], 7)
        self.assertIn('repos/own/repo/actions/runs/123/artifacts', gh.calls[0][2])
        gh = FakeGh(b'PKzip-bytes')
        with mock.patch.object(C.subprocess, 'run', gh):
            self.assertEqual(self.fetcher().download(7), b'PKzip-bytes')
        self.assertEqual(gh.calls[0][2], 'repos/own/repo/actions/artifacts/7/zip')

    def test_the_whole_find_through_a_fake_gh(self):
        def answer(args, **kw):
            q = args[2]
            if '/runs?' in q:
                body = {'workflow_runs': [{'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'success'}] if 'status=success' in q else []}
                return mock.Mock(returncode=0, stdout=json.dumps(body).encode(), stderr=b'')
            if q.endswith('/artifacts?per_page=100'):
                return mock.Mock(returncode=0, stdout=json.dumps({'artifacts': [{'id': 7, 'name': C.ARTIFACT, 'expired': False}]}).encode(), stderr=b'')
            if q.endswith('/artifacts/7/zip'):
                return mock.Mock(returncode=0, stdout=zipped(SAMPLE_BYTES), stderr=b'')
            raise AssertionError(q)
        with mock.patch.object(C.subprocess, 'run', answer):
            ok, why = C.find(self.fetcher(), SHA)
        self.assertTrue(ok, why)


class Cli(unittest.TestCase):
    def run_main(self, argv, fetcher=None):
        err = io.StringIO()
        out = io.StringIO()
        with contextlib.redirect_stderr(err), contextlib.redirect_stdout(out):
            code = C.main(argv, fetcher)
        return code, out.getvalue(), err.getvalue()

    def test_find_ok(self):
        code, out, err = self.run_main(['find', '--repo', 'o/r', '--sha', SHA], FakeFetcher())
        self.assertEqual(code, 0)
        self.assertIn('accepted', out)
        self.assertIn('start gates info: successful ci run %s, attempt %s' % (RUN, ATT), out)
        self.assertIn('start gates info: failed ci runs of this SHA: none', out)

    def test_find_refused_says_how_to_go_on(self):
        code, out, err = self.run_main(['find', '--repo', 'o/r', '--sha', SHA], FakeFetcher(runs=[]))
        self.assertEqual(code, 1)
        self.assertIn('Re-run the ci run for this SHA', err)
        self.assertIn('START GATES: MEASURED, PASS', err)

    def test_an_unexpected_error_is_a_refusal(self):
        class Boom(FakeFetcher):
            def list_runs(self, sha):
                raise ValueError('boom')
        code, out, err = self.run_main(['find', '--repo', 'o/r', '--sha', SHA], Boom())
        self.assertEqual(code, 1)
        self.assertIn('unexpected error', err)

    def test_file_mode(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, 'v.json')
            with open(p, 'wb') as fh:
                fh.write(SAMPLE_BYTES)
            self.assertEqual(self.run_main(['file', '--verdict', p, '--sha', SHA, '--run-id', RUN, '--attempt', ATT])[0], 0)
            self.assertEqual(self.run_main(['file', '--verdict', p, '--sha', 'a' * 40, '--run-id', RUN, '--attempt', ATT])[0], 1)
            self.assertEqual(self.run_main(['file', '--verdict', os.path.join(d, 'missing.json'), '--sha', SHA, '--run-id', RUN, '--attempt', ATT])[0], 1)

    def test_empty_expected_values_never_match(self):
        self.assertTrue(C.judge(SAMPLE_BYTES, '', RUN, ATT))
        self.assertTrue(C.judge(SAMPLE_BYTES, SHA, '', ATT))
        self.assertTrue(C.judge(SAMPLE_BYTES, SHA, RUN, ''))


class Contract(unittest.TestCase):
    def test_the_gate_names_and_states_are_the_scripts(self):
        with open(os.path.join(HERE, '..', 'coldstart.ps1'), encoding='utf-8') as fh:
            ps1 = fh.read()
        for g in C.GATES:
            self.assertIn("%s = '" % g, ps1, g)
        for st in C.STATES:
            self.assertIn("'%s'" % st, ps1, st)
        self.assertEqual(list(SAMPLE['gates']), list(C.GATES))
        self.assertIn('$NoisyControlMs = %d' % C.NOISY_LINE_MS, ps1)
        self.assertIn('$SplashRuns = %d' % C.MIN_PAIRS, ps1)


if __name__ == '__main__':
    unittest.main()
