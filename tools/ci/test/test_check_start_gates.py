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

    def __init__(self, runs=None, artifacts=None, blobs=None, fail=None):
        self.runs = runs if runs is not None else [{'id': int(RUN), 'run_attempt': int(ATT), 'head_sha': SHA, 'conclusion': 'success'}]
        self.artifacts = artifacts if artifacts is not None else [{'id': 7, 'name': C.ARTIFACT, 'expired': False}]
        self.blobs = blobs if blobs is not None else {7: zipped(SAMPLE_BYTES)}
        self.fail = fail or ()

    def list_runs(self, sha):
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


class Find(unittest.TestCase):
    def test_accepted(self):
        ok, why = C.find(FakeFetcher(), SHA)
        self.assertTrue(ok, why)

    def test_no_successful_run(self):
        ok, why = C.find(FakeFetcher(runs=[]), SHA)
        self.assertFalse(ok)
        self.assertIn('no successful ci run', why[0])

    def test_a_run_that_did_not_succeed_or_is_of_another_commit(self):
        for run in ({'id': 1, 'run_attempt': 1, 'head_sha': SHA, 'conclusion': 'failure'}, {'id': 1, 'run_attempt': 1, 'head_sha': 'f' * 40, 'conclusion': 'success'}):
            ok, why = C.find(FakeFetcher(runs=[run]), SHA)
            self.assertFalse(ok)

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

    def test_two_runs_both_not_measured_is_refused(self):
        bad = mutated(measured=False, gates=dict(SAMPLE['gates'], gate_phase='not_measured'))
        ok, why = C.find(FakeFetcher(blobs={7: zipped(dump(bad))}), SHA)
        self.assertFalse(ok)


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


if __name__ == '__main__':
    unittest.main()
