"""Self-test of tools/ci/rehearsal.py and of .github/workflows/rehearsal.yml (rulings 259-264):  python3 -m unittest discover -s tools/ci/test"""
import contextlib
import datetime
import hashlib
import http.server
import io
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import rehearsal as rh  # noqa: E402

try:
    import yaml
except ImportError:
    yaml = None


def rel(tag, assets=(), draft=False, pre=False):
    return {"tag_name": tag, "draft": draft, "prerelease": pre,
            "assets": [{"name": n, "browser_download_url": "https://github.com/o/r/releases/download/%s/%s" % (tag, n), "size": 1234, "digest": ""} for n in assets]}


def stamped(r, published, assets_at=None):
    r["published_at"] = published
    for a in r["assets"]:
        a["created_at"] = assets_at or published
    return r


def utc(text):
    return datetime.datetime.fromisoformat(text).replace(tzinfo=datetime.timezone.utc)


def full(tag):
    v = tag[1:]
    return rel(tag, ("Mithnah-%s-setup.exe" % v, "Mithnah-%s-full.mup" % v, "latest.json", "latest.json.sig", "SHA256SUMS"))


class Plan(unittest.TestCase):
    def test_the_first_rebuild_release_has_no_previous_and_ends_neutral(self):
        rels = [full("v1.0.0"), rel("v0.6.0", ("Mithnah-0.6.0-x64.exe",))]
        p = rh.plan(rels, "v1.0.0")
        self.assertEqual(p["action"], "neutral")
        self.assertIn("no usable previous", p["reason"])

    def test_an_electron_latest_ends_neutral(self):
        self.assertEqual(rh.plan([rel("v0.6.0", ("a.exe",))], "v0.6.0")["action"], "neutral")

    def test_one_oh_one_over_one_oh_oh(self):
        p = rh.plan([full("v1.0.1"), full("v1.0.0"), rel("v0.6.0", ("a.exe",))], "v1.0.1")
        self.assertEqual((p["action"], p["version"], p["prev_tag"], p["prev_version"], p["installer_name"]), ("rehearse", "1.0.1", "v1.0.0", "1.0.0", "Mithnah-1.0.0-setup.exe"))
        self.assertTrue(p["installer_url"].endswith("/v1.0.0/Mithnah-1.0.0-setup.exe"))
        self.assertTrue(p["sums_url"].endswith("/SHA256SUMS"))

    def test_the_previous_is_the_highest_older_published_one_and_drafts_are_ignored(self):
        rels = [full("v1.0.3"), full("v1.0.1"), rel("v1.0.2", ("Mithnah-1.0.2-setup.exe",), draft=True), full("v1.0.0"), rel("v1.1.0", ("Mithnah-1.1.0-setup.exe",), pre=True)]
        p = rh.plan(rels, "v1.0.3")
        self.assertEqual(p["prev_tag"], "v1.0.1")

    def test_a_published_release_without_its_feed_fails(self):
        r = rel("v1.0.1", ("Mithnah-1.0.1-setup.exe", "Mithnah-1.0.1-full.mup"))
        p = rh.plan([r, full("v1.0.0")], "v1.0.1")
        self.assertEqual(p["action"], "fail")
        self.assertIn("latest.json", p["reason"])

    def test_a_rehearsed_release_is_not_repeated_and_a_failed_one_is_never_retried_by_itself(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        self.assertEqual(rh.plan(rels, "v1.0.1", done_ok=1)["action"], "neutral")
        p = rh.plan(rels, "v1.0.1", done_failed=1)
        self.assertEqual(p["action"], "neutral")
        self.assertIn("never retried", p["reason"])
        self.assertEqual(rh.plan(rels, "v1.0.1", done_failed=1, force=True)["action"], "rehearse")

    def test_the_start_time_must_reach_the_window_and_fit_the_limit(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        for m, want in ((30, "rehearse"), (23 * 60, "rehearse"), (22 * 60 + 30, "rehearse"), (2 * 60 + 15, "rehearse"), (2 * 60 + 16, "neutral"), (2 * 60 + 59, "neutral"),
                        (3 * 60, "neutral"), (10 * 60, "neutral"), (22 * 60 + 29, "neutral")):
            self.assertEqual(rh.plan(rels, "v1.0.1", local_minutes=m)["action"], want, m)

    def test_a_start_too_late_ends_neutral_as_too_late_tonight(self):
        rels = [full("v1.0.1"), full("v1.0.0")]
        for m in (2 * 60 + 16, 3 * 60, 6 * 60):
            p = rh.plan(rels, "v1.0.1", local_minutes=m)
            self.assertEqual(p["action"], "neutral")
            self.assertIn("too late tonight", p["reason"])
            self.assertFalse(p["attention"])
        self.assertIn("too early", rh.plan(rels, "v1.0.1", local_minutes=15 * 60)["reason"])

    def test_the_latest_start_arms_inside_the_window_and_finishes_inside_the_wall_steps_timeout(self):
        self.assertEqual(rh.START_UNTIL_MIN, 2 * 60 + 15)
        for m in range(0, 24 * 60):
            if m >= rh.START_FROM_MIN or m <= rh.START_UNTIL_MIN:
                self.assertIsNone(rh.start_problem(m), m)
        # the worst case of the latest start, by hand: prepare 30 + staging 20 minutes after 02:15 = 03:05, before the window closes at 03:30; apply 15 more
        self.assertLess(rh.START_UNTIL_MIN + rh.PREP_BUDGET_MIN + rh.STAGE_WAIT_S // 60, rh.WINDOW_END_MIN)
        # a wall step whose timeout is shorter than the wait for the window makes the early starts "too late to finish" (the check is not a fixed list)
        with mock.patch.object(rh, "WALL_STEP_TIMEOUT_MIN", 60):
            self.assertIn("timeout", rh.start_problem(22 * 60 + 30))
            self.assertIn("timeout", rh.start_problem(0))
        with mock.patch.object(rh, "STAGE_WAIT_S", 60 * 60):
            self.assertIn("too late tonight", rh.start_problem(2 * 60 + 15))

    def test_no_marker_for_a_release_ready_before_the_previous_night_needs_attention_and_is_not_rerun(self):
        old = [stamped(full("v1.0.1"), "2026-12-10T10:00:00Z"), full("v1.0.0")]
        now = utc("2026-12-15 21:40:00")                                            # tonight's slot is 21:30, the previous night's was 12-14 21:30
        p = rh.plan(old, "v1.0.1", now_utc=now)
        self.assertEqual((p["action"], p["attention"]), ("neutral", True))
        self.assertIn("needs attention", p["reason"])
        self.assertEqual(rh.plan(old, "v1.0.1", force=True, now_utc=now)["action"], "rehearse")          # by hand: yes
        # published after the previous night's run: not yet seen by any run, rehearsed tonight
        self.assertEqual(rh.plan([stamped(full("v1.0.1"), "2026-12-14T22:00:00Z"), full("v1.0.0")], "v1.0.1", now_utc=now)["action"], "rehearse")
        self.assertEqual(rh.plan([stamped(full("v1.0.1"), "2026-12-14T21:00:00Z"), full("v1.0.0")], "v1.0.1", now_utc=now)["attention"], True)
        # a delayed schedule (after midnight UTC) and a manual start by day belong to the same slot logic
        self.assertEqual(rh.previous_night_slot(utc("2026-12-16 00:10:00")), utc("2026-12-14 21:30:00"))
        self.assertEqual(rh.previous_night_slot(utc("2026-12-15 10:00:00")), utc("2026-12-13 21:30:00"))
        # a marker (ok or failed) means rehearsed: neutral, not "attention"
        for kw in ({"done_ok": 1}, {"done_failed": 1}):
            q = rh.plan(old, "v1.0.1", now_utc=now, **kw)
            self.assertEqual((q["action"], q["attention"]), ("neutral", False))

    def test_a_release_whose_feed_was_attached_late_counts_from_the_upload(self):
        late = stamped(full("v1.0.1"), "2026-12-01T10:00:00Z")
        for a in late["assets"]:
            if a["name"] in ("latest.json", "latest.json.sig"):
                a["created_at"] = "2026-12-15T08:00:00Z"                              # the owner attached the feed this morning
        self.assertEqual(rh.plan([late, full("v1.0.0")], "v1.0.1", now_utc=utc("2026-12-15 21:40:00"))["action"], "rehearse")

    def test_a_missing_feed_is_a_fail_plan_whatever_the_age(self):
        r = stamped(rel("v1.0.1", ("Mithnah-1.0.1-setup.exe", "Mithnah-1.0.1-full.mup")), "2026-11-01T10:00:00Z")
        self.assertEqual(rh.plan([r, full("v1.0.0")], "v1.0.1", now_utc=utc("2026-12-15 21:40:00"))["action"], "fail")

    def test_no_latest_at_all(self):
        self.assertEqual(rh.plan([], "")["action"], "neutral")


class Package(unittest.TestCase):
    FEED = {"version": "1.0.1", "packages": [{"kind": "full", "url": "u1", "size": 10, "sha512": "a" * 128},
                                              {"kind": "delta", "url": "u2", "size": 4, "sha512": "b" * 128, "baseVersion": "1.0.0"}]}

    def test_the_delta_for_the_installed_version_wins_else_the_full(self):
        self.assertEqual(rh.pick_package(self.FEED, "1.0.0")[1], "1.0.1-delta.mup")
        self.assertEqual(rh.pick_package(self.FEED, "0.9.0")[1], "1.0.1-full.mup")

    def test_not_newer_is_refused(self):
        with self.assertRaises(ValueError):
            rh.pick_package(self.FEED, "1.0.1")


class Served(http.server.BaseHTTPRequestHandler):
    DATA = bytes(range(256)) * 40

    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/download/pkg.mup":
            self.send_response(302)
            self.send_header("Location", "/blob/pkg.mup?token=SECRET123")
            self.end_headers()
            return
        if self.path.startswith("/blob/pkg.mup"):
            rng = self.headers.get("Range")
            self.server.last_range = rng
            if rng and not getattr(self.server, "ignore_range", False):
                m = re.match(r"bytes=(\d+)-(\d+)?$", rng)
                a = int(m.group(1))
                b = int(m.group(2)) if m.group(2) else len(self.DATA) - 1
                body = self.DATA[a:b + 1]
                self.send_response(206)
                self.send_header("Content-Range", "bytes %d-%d/%d" % (a, b, len(self.DATA)))
            else:
                body = self.DATA
                self.send_response(200)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Accept-Ranges", "bytes")
            self.end_headers()
            self.wfile.write(body)
            return
        self.send_response(404)
        self.end_headers()


class Http(unittest.TestCase):
    def setUp(self):
        self.srv = http.server.HTTPServer(("127.0.0.1", 0), Served)
        self.srv.ignore_range = False
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()
        self.addCleanup(self.srv.server_close)
        self.addCleanup(self.srv.shutdown)
        self.base = "http://127.0.0.1:%d" % self.srv.server_address[1]

    def test_the_range_request_follows_the_redirect_records_the_chain_and_hides_the_token(self):
        hops = []
        with tempfile.TemporaryDirectory() as d:
            part = os.path.join(d, "update", "downloads", "1.0.1-full.mup.part")
            n = rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA), part, hops)
            with open(part, "rb") as f:
                self.assertEqual(f.read(), Served.DATA[:n])
        self.assertEqual(n, len(Served.DATA) // 2)
        self.assertEqual([h["status"] for h in hops], [302, 206])
        text = rh.format_hops(hops)
        self.assertIn("content-range: bytes 0-%d/%d" % (n - 1, len(Served.DATA)), text)
        self.assertNotIn("SECRET123", text)
        self.assertIn("<15 chars>", text)

    def test_the_resume_probe_asks_for_16_bytes_at_the_prefix_size_and_records_the_answer(self):
        hops = []
        n = len(Served.DATA) // 2
        self.assertEqual(rh.probe_range(self.base + "/download/pkg.mup", n, len(Served.DATA), hops), 16)
        self.assertEqual([h["status"] for h in hops], [302, 206])
        self.assertIn("content-range: bytes %d-%d/%d" % (n, n + 15, len(Served.DATA)), rh.format_hops(hops))
        self.assertEqual(self.srv.last_range, "bytes=%d-%d" % (n, n + 15))
        self.assertEqual(rh.probe_range(self.base + "/download/pkg.mup", len(Served.DATA) - 4, len(Served.DATA), []), 4)          # clamped at the end
        self.srv.ignore_range = True
        with self.assertRaises(ValueError):
            rh.probe_range(self.base + "/download/pkg.mup", n, len(Served.DATA), [])

    def test_a_server_that_ignores_range_is_refused(self):
        self.srv.ignore_range = True
        with tempfile.TemporaryDirectory() as d, self.assertRaises(ValueError):
            rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA), os.path.join(d, "x.part"), [])

    def test_a_size_that_disagrees_with_the_feed_is_refused(self):
        with tempfile.TemporaryDirectory() as d, self.assertRaises(ValueError):
            rh.write_prefix(self.base + "/download/pkg.mup", len(Served.DATA) + 10, os.path.join(d, "x.part"), [])

    def test_a_download_writes_the_file_and_the_hash_matches(self):
        with tempfile.TemporaryDirectory() as d:
            dest = os.path.join(d, "f")
            status, _h, _b = rh.get(self.base + "/download/pkg.mup", dest=dest, hops=[])
            self.assertEqual(status, 200)
            self.assertEqual(rh.sha(dest), hashlib.sha256(Served.DATA).hexdigest())


class FeedVerdict(unittest.TestCase):
    def test_a_feed_signed_by_a_given_key_verifies_and_another_does_not(self):
        sys.path.insert(0, os.path.join(REPO, "tools", "update"))
        import ed25519
        seed = bytes(range(32))
        pub = ed25519.public_key(seed) if hasattr(ed25519, "public_key") else None
        if pub is None:
            self.skipTest("ed25519.public_key missing")
        data = b'{"format":1}'
        sig = ed25519.sign(seed, data)
        self.assertIn("verified", rh.verify_feed(data, sig, [pub.hex()]))
        with self.assertRaises(ValueError):
            rh.verify_feed(data, sig, [("00" * 31) + "01"])
        self.assertIn("not checked", rh.verify_feed(data, sig, []))
        self.assertIn("production key A", rh.verify_feed(data, sig, ["A=" + pub.hex()]))
        self.assertIn("production key B", rh.verify_feed(data, sig, ["B=" + pub.hex()]))                          # a lone key B is B
        self.assertIn("production key B", rh.verify_feed(data, sig, ["A=" + "00" * 31 + "01", "B=" + pub.hex()]))
        self.assertIn("production key B", rh.verify_feed(data, sig, [("A", "00" * 31 + "01"), ("B", pub.hex())]))
        self.assertIn("production key A", rh.verify_feed(data, sig, [pub.hex()]))                                  # unlabelled: by position
        self.assertIn("production key B", rh.verify_feed(data, sig, ["00" * 31 + "01", pub.hex()]))

    def test_the_key_arguments(self):
        self.assertEqual(rh.parse_pubkeys(["A=ab", "B=cd"]), [("A", "ab"), ("B", "cd")])
        self.assertEqual(rh.parse_pubkeys(["B=cd"]), [("B", "cd")])
        self.assertEqual(rh.parse_pubkeys(None), [])
        with self.assertRaises(ValueError):
            rh.parse_pubkeys(["A=zz"])


GOOD_LAUNCHER = """2026-12-20T00:36:01.100 event=launcher.start splash_painted_ms=40
2026-12-20T00:36:03.200 event=app.started trial=0
2026-12-20T02:11:04.000 event=app.apply_update
2026-12-20T02:11:05.000 event=update.staged version=1.0.1 armed=1
2026-12-20T02:11:09.000 event=app.started trial=1
2026-12-20T02:11:14.000 event=update.confirmed version=1.0.1
2026-12-20T02:11:14.100 event=trial.confirmed
"""
GOOD_APP = """2026-12-19T21:36:30.000Z WARN update event=update.check by=auto installed=1.0.0 offered=1.0.1 result=staged package=delta
2026-12-19T23:11:03.500Z WARN update armed 1.0.1 (window): exit 75
2026-12-19T23:11:20.000Z WARN update event=update.check by=auto installed=1.0.1 offered=1.0.1 result=skipped code=update.no_package
"""


class Evaluate(unittest.TestCase):
    def run_eval(self, launcher=GOOD_LAUNCHER, app=GOOD_APP, tree="1.0.1", before="h1", after="h1"):
        return rh.evaluate(launcher, app, "1.0.0", "1.0.1", tree, before, after)

    def failed(self, res):
        return [n for n, ok, _ in res if not ok]

    def test_a_good_run_passes_every_check_and_quotes_the_lines(self):
        res = self.run_eval()
        self.assertEqual(self.failed(res), [])
        quoted = "\n".join("\n".join(l) for _n, _o, l in res)
        for needle in ("result=staged package=delta", "armed 1.0.1 (window): exit 75", "local 02:11", "event=update.staged version=1.0.1 armed=1", "event=trial.confirmed"):
            self.assertIn(needle, quoted)

    def test_armed_outside_the_window_or_by_grace_fails(self):
        late = GOOD_APP.replace("T23:11:03", "T00:40:03").replace("2026-12-19T00:40", "2026-12-20T00:40")      # 03:40 local
        self.assertEqual(len(self.failed(self.run_eval(app=late))), 1)
        self.assertIn("armed inside", self.failed(self.run_eval(app=late))[0])
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("(window)", "(grace)"))))
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "22:59:59"))))          # 01:59:59 local
        self.assertEqual(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "23:00:00"))), [])     # 02:00:00 local
        self.assertTrue(self.failed(self.run_eval(app=GOOD_APP.replace("23:11:03", "00:30:00"))))          # 03:30:00 local is outside (exclusive)

    def test_no_staged_line_no_armed_line(self):
        self.assertTrue(self.failed(self.run_eval(app="")))
        self.assertTrue(any("staged" in n for n in self.failed(self.run_eval(app=GOOD_APP.replace("result=staged", "result=failed code=update.bad_signature")))))

    def test_the_launcher_order_and_a_rollback(self):
        swapped = GOOD_LAUNCHER.replace("event=trial.confirmed\n", "") + "2026-12-20T02:11:15 event=trial.confirmed\n"
        self.assertEqual(self.failed(self.run_eval(launcher=swapped)), [])
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("event=update.confirmed", "event=update.rollback version=1.0.1 reason=trial.crash\n x event=update.confirmed"))))
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("event=app.started trial=1\n", ""))))
        self.assertTrue(self.failed(self.run_eval(launcher=GOOD_LAUNCHER.replace("armed=1", "armed=0 reason=missing"))))

    def test_version_and_config_hash(self):
        self.assertTrue(any("installed version" in n for n in self.failed(self.run_eval(tree="1.0.0"))))
        self.assertTrue(any("config.json" in n for n in self.failed(self.run_eval(after="h2"))))
        self.assertTrue(any("config.json" in n for n in self.failed(self.run_eval(before="", after=""))))

    def test_deadline_is_the_next_0330(self):
        import datetime
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 20, 0, 40)), datetime.datetime(2026, 12, 20, 3, 30))
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 19, 23, 5)), datetime.datetime(2026, 12, 20, 3, 30))
        self.assertEqual(rh.next_deadline(datetime.datetime(2026, 12, 20, 3, 30)), datetime.datetime(2026, 12, 21, 3, 30))


class PartSummary(unittest.TestCase):
    def watcher(self, samples):
        w = rh.PartWatcher("nowhere")
        w.samples = samples
        return w

    def test_consistent_with_a_resume_and_a_restart_are_told_apart(self):
        ok = self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 160), (0.8, "a.part", 200), (0.9, "a.part", -1)]).summary(100)
        self.assertIn("never shrank", ok)
        bad = self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 0), (0.8, "a.part", 200)]).summary(100)
        self.assertIn("SHRANK", bad)
        self.assertIn("no .part sample", self.watcher([]).summary(100))
        self.assertFalse(self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 160)]).shrank(100))
        self.assertTrue(self.watcher([(0.0, "a.part", 100), (0.4, "a.part", 0)]).shrank(100))

    def evidence(self, shrank, cmdlines=()):
        with tempfile.TemporaryDirectory() as d:
            rh.write_evidence(d, {"reason": "v1.0.1 over v1.0.0"}, [("a check", True, ["line"])], "", "RESUME TEXT", ["n"], datetime.datetime(2026, 12, 20, 0, 40), None, None,
                              shrank, cmdlines)
            with open(os.path.join(d, "evidence.md"), encoding="utf-8") as f:
                return f.read()

    def test_a_shrinking_part_is_a_visible_fail_line_in_the_evidence_but_not_a_failed_check(self):
        text = self.evidence(True)
        self.assertRegex(text, r"(?m)^\*\*FAIL \(resume\): the \.part file shrank")
        self.assertNotIn("FAIL (resume)", self.evidence(False))
        self.assertNotIn("FAIL:", text.replace("**FAIL (resume)", ""))                  # no check line is a FAIL: the job verdict is not changed by it

    def test_the_command_lines_of_the_shipped_exes_are_quoted(self):
        text = self.evidence(False, [("mithnah.exe", "123", "C:\\Users\\x\\app\\mithnah.exe"), ("launcher.exe", "99", "launcher.exe")])
        self.assertIn("mithnah.exe (pid 123): C:\\Users\\x\\app\\mithnah.exe", text)
        self.assertIn("(not readable)", self.evidence(False))

    def test_command_lines_are_parsed_and_a_missing_powershell_is_tolerated(self):
        done = mock.Mock(stdout="mithnah.exe|123|C:\\a\\mithnah.exe\r\nlauncher.exe|9|launcher.exe -x|y\r\n\r\n".encode())
        with mock.patch.object(rh.subprocess, "run", return_value=done):
            self.assertEqual(rh.command_lines(), [("mithnah.exe", "123", "C:\\a\\mithnah.exe"), ("launcher.exe", "9", "launcher.exe -x|y")])
        with mock.patch.object(rh.subprocess, "run", side_effect=FileNotFoundError):
            self.assertEqual(rh.command_lines(), [])


class Seed(unittest.TestCase):
    def profile(self):
        with open(os.path.join(REPO, "content", "profiles", "ahsa.json"), encoding="utf-8") as f:
            return json.load(f)

    def test_the_config_is_the_profiles_defaults_with_the_first_run_finished(self):
        p = self.profile()
        c = rh.config_from_profile(p)
        self.assertTrue(c["onboardingCompleted"])
        self.assertEqual((c["zone"], c["method"], c["calendar"]), (p["zone"], p["method"], p["calendar"]))
        self.assertEqual((c["location"]["lat"], c["location"]["lng"], c["location"]["name"]), (p["place"]["lat"], p["place"]["lng"], p["place"]["nameAr"]))
        self.assertEqual(c["clockFormat"], "12")
        self.assertTrue(c["update"]["auto"])

    def test_the_optional_features_equal_the_defaults_of_schema_h(self):
        with open(os.path.join(REPO, "core", "config", "schema.h"), encoding="utf-8") as f:
            text = f.read()
        body = re.search(r"struct Features \{(.*?)\n\};", text, re.S).group(1)
        defaults = {m.group(1): m.group(2) == "true" for m in re.finditer(r"^\s*bool (\w+) = (true|false);", body, re.M)}
        self.assertGreaterEqual(len(defaults), 8)
        self.assertEqual(rh.config_from_profile(self.profile())["features"], defaults)
        for k in ("announcementBanner", "qiblaDisplay", "autoContentToday"):
            self.assertIs(defaults[k], False)

    def test_the_zone_must_be_the_runners(self):
        p = self.profile()
        with mock.patch.object(rh, "local_offset", return_value=10800):
            self.assertIsNone(rh.zone_problem(p))
        with mock.patch.object(rh, "local_offset", return_value=0):
            self.assertIn("tzutil", rh.zone_problem(p))
        with mock.patch.object(rh, "local_offset", return_value=10800):
            self.assertIn("zone", rh.zone_problem(dict(p, zone="Asia/Baghdad")))

    def test_seed_writes_only_config_and_the_firewall_record(self):
        with tempfile.TemporaryDirectory() as d:
            inst, data, out = (os.path.join(d, n) for n in ("inst", "data", "out"))
            os.makedirs(inst)
            args = mock.Mock(profile=os.path.join(REPO, "content", "profiles", "ahsa.json"), out=out)
            with mock.patch.object(rh, "default_dirs", return_value=(inst, data)), mock.patch.object(rh, "local_offset", return_value=10800), \
                    contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(rh.cmd_seed(args), 0)
            self.assertEqual(os.listdir(data), ["config.json"])
            with open(os.path.join(inst, "install-info.ini"), encoding="utf-8") as f:
                self.assertIn("firewall=ok", f.read())
            with open(os.path.join(out, "config.sha256.before")) as f:
                self.assertEqual(f.read(), rh.sha(os.path.join(data, "config.json")))


@unittest.skipIf(yaml is None, "PyYAML is not installed")
class Workflow(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(os.path.join(REPO, ".github", "workflows", "rehearsal.yml"), encoding="utf-8") as f:
            cls.text = f.read()
        cls.doc = yaml.safe_load(cls.text)
        cls.job = cls.doc["jobs"]["rehearse"]

    def step(self, needle):
        got = [s for s in self.job["steps"] if needle in s.get("name", "")]
        self.assertEqual(len(got), 1, needle)
        return got[0]

    def test_triggers_runner_and_permissions(self):
        on = self.doc.get("on", self.doc.get(True))
        self.assertEqual(on["schedule"], [{"cron": "30 21 * * *"}])      # 00:30 Riyadh
        self.assertIn("workflow_dispatch", on)
        self.assertEqual(self.job["runs-on"], "windows-2022")      # pinned, as release.yml
        with open(os.path.join(REPO, ".github", "workflows", "release.yml"), encoding="utf-8") as f:
            self.assertEqual(yaml.safe_load(f)["jobs"]["release"]["runs-on"], self.job["runs-on"])
        self.assertEqual(self.doc["permissions"], {"contents": "read", "actions": "read"})      # no write secret

    def test_every_action_is_pinned_by_commit_sha(self):
        for s in self.job["steps"]:
            if "uses" in s:
                self.assertRegex(s["uses"], r"@[0-9a-f]{40}$", s["uses"])

    def test_explicit_timeouts_fit_the_six_hour_limit(self):
        self.assertLessEqual(self.job["timeout-minutes"], 330)
        total = 0
        for s in self.job["steps"]:
            if "run" in s:
                self.assertIn("timeout-minutes", s, s["name"])
                total += s["timeout-minutes"]
        self.assertLessEqual(total, self.job["timeout-minutes"] + 60)
        self.assertLessEqual(self.step("The wall")["timeout-minutes"], 240)
        self.assertEqual(self.step("The wall")["timeout-minutes"], rh.WALL_STEP_TIMEOUT_MIN)                 # the plan's "too late tonight" arithmetic uses it
        prep = sum(self.step(n)["timeout-minutes"] for n in ("Previous published installer", "Seed what", "The real feed"))
        self.assertEqual(prep, rh.PREP_BUDGET_MIN)

    def test_the_runner_is_set_to_the_walls_zone_and_nothing_moves_the_clock(self):
        z = self.step("The runner is in the wall's zone")["run"]
        self.assertIn('tzutil /s "Arab Standard Time"', z)
        for bad in ("Set-Date", "w32tm", "time.json", "--test-", "faketime"):
            self.assertNotIn(bad, self.text)

    def test_no_test_switch_the_launcher_is_started_by_the_helper_without_arguments(self):
        with open(os.path.join(CI, "rehearsal.py"), encoding="utf-8") as f:
            src = f.read()
        self.assertNotIn("--test-", src.replace('"--test-" in', ""))
        self.assertIn('subprocess.Popen([os.path.join(inst, "launcher.exe")]', src)
        self.assertNotIn("--launcher-data-dir", src)
        self.assertNotIn("MITHNAH_DATA_DIR", src)

    def test_the_neutral_end_skips_every_step_after_the_plan(self):
        after = False
        for s in self.job["steps"]:
            if s.get("id") == "plan":
                after = True
                continue
            if after and ("run" in s or "uses" in s):
                self.assertIn("steps.plan.outputs.action", s["if"], s["name"])

    def test_the_artifact_names_the_marker_and_keeps_the_logs_on_failure(self):
        up = self.step("Logs and evidence")
        self.assertTrue(up["if"].startswith("always()"))
        self.assertEqual(up["with"]["name"], "rehearsal-${{ steps.plan.outputs.tag }}-${{ steps.finish.outputs.outcome || 'failed' }}")
        self.assertIn("rehearsal-$latest-ok", self.step("Plan")["run"])
        self.assertIn("rehearsal-$latest-failed", self.step("Plan")["run"])

    def test_the_marker_is_written_only_by_a_run_that_rehearsed(self):
        up = self.step("Logs and evidence")
        self.assertIn("steps.plan.outputs.action == 'rehearse'", up["if"])
        self.assertNotIn("!= 'neutral'", up["if"])                                  # a 'fail' plan (a release without its feed) leaves no marker
        fin = self.step("Evidence (step summary)")
        self.assertIn("!= 'neutral'", fin["if"])                                    # but it still writes the step summary
        self.assertIn("steps.plan.outputs.action == 'fail'", self.step("A release published without its feed")["if"])

    def test_the_plan_counts_markers_only_from_this_repositorys_scheduled_or_dispatched_runs_on_the_default_branch(self):
        run = self.step("Plan")["run"]
        self.assertIn('gh api "repos/$GITHUB_REPOSITORY" --jq .default_branch', run)
        self.assertIn("actions/workflows/rehearsal.yml/runs?branch=$def&status=completed&per_page=100", run)
        flt = re.search(r'--jq "(\.workflow_runs\[\].*?)"\)"', run).group(1)
        self.assertIn('.event == \\"schedule\\" or .event == \\"workflow_dispatch\\"', flt)
        self.assertIn('.head_repository.full_name == \\"$GITHUB_REPOSITORY\\"', flt)
        self.assertIn('.head_branch == \\"$def\\"', flt)
        self.assertIn("actions/runs/$id/artifacts?name=$1", run)
        self.assertIn(".expired | not", run)
        self.assertNotIn("actions/artifacts?name", run)                             # the repository-wide listing (spoofable by a fork run) is gone
        self.assertLess(run.index("workflows/rehearsal.yml/runs"), run.index("actions/runs/$id/artifacts"))

    @unittest.skipUnless(shutil.which("jq"), "jq is not installed")
    def test_the_run_filter_keeps_only_the_trusted_runs(self):
        run = self.step("Plan")["run"]
        flt = re.search(r'--jq "(\.workflow_runs\[\].*?)"\)"', run).group(1).replace('\\"', '"').replace("$GITHUB_REPOSITORY", "o/r").replace("$def", "main")
        runs = {"workflow_runs": [
            {"id": 1, "event": "schedule", "head_branch": "main", "head_repository": {"full_name": "o/r"}},
            {"id": 2, "event": "pull_request", "head_branch": "main", "head_repository": {"full_name": "fork/r"}},
            {"id": 3, "event": "workflow_dispatch", "head_branch": "feature", "head_repository": {"full_name": "o/r"}},
            {"id": 4, "event": "workflow_dispatch", "head_branch": "main", "head_repository": {"full_name": "fork/r"}},
            {"id": 5, "event": "pull_request", "head_branch": "main", "head_repository": {"full_name": "o/r"}},
            {"id": 6, "event": "workflow_dispatch", "head_branch": "main", "head_repository": {"full_name": "o/r"}}]}
        got = subprocess.run(["jq", "-r", flt], input=json.dumps(runs).encode(), capture_output=True, check=True).stdout.decode().split()
        self.assertEqual(got, ["1", "6"])

    def test_a_releases_latest_error_other_than_404_fails_the_job(self):
        run = self.step("Plan")["run"]
        self.assertIn("HTTP 404", run)
        self.assertNotIn('latest=""; fi\n          api', run)
        self.assertRegex(run, r"HTTP 404.*?; then latest=\"\"; else .*?exit 1; fi")
        self.assertNotIn("2>/dev/null", run)                                        # no error is thrown away

    def test_the_summary_and_the_keys(self):
        self.assertIn('"A=$KEY_A"', self.step("The real feed")["run"])
        self.assertIn('"B=$KEY_B"', self.step("The real feed")["run"])

    def test_no_untrusted_text_is_interpolated_into_a_script(self):
        for s in self.job["steps"]:
            if "run" in s:
                for m in re.findall(r"\$\{\{([^}]*)\}\}", s["run"]):
                    self.assertIn(m.strip(), ("job.status",), "%s: ${{ %s }} in a run script" % (s["name"], m))


if __name__ == "__main__":
    unittest.main()
