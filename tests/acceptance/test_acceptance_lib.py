"""Self-test of the acceptance library on any machine: the phone client against a fake wall that speaks the protocol (handshake with Host/Origin check, auth.pair by
code, commands, pushes), the capability probe, the report states, the seeded configuration against core/config/schema.cpp, and the step table."""
import contextlib
import io
import json
import os
import re
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zlib
from types import SimpleNamespace
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from lib import hooks, install_info, osx, pairing_ui, phone, report, seed, simtime  # noqa: E402


class FakeWall(threading.Thread):
    """Just enough of the wall: S8 (Host and Origin), auth.pair by code 123456, state.get, announcement.set, location.searchCities."""

    def __init__(self):
        super().__init__(daemon=True)
        self.srv = socket.socket()
        self.srv.bind(("127.0.0.1", 0))
        self.srv.listen(2)
        self.port = self.srv.getsockname()[1]
        self.refused = 0
        self.announcement = {"text": "", "enabled": False}
        self.start()

    def dashboard(self):
        times = {k: {"utcMs": 1, "local": "05:00"} for k in ("fajr", "sunrise", "dhuhr", "asr", "maghrib", "isha", "midnight")}
        return {"serverTimeUtcMs": 1765440000000, "method": {"id": "Auto"}, "prayer": {"times": times}, "eventsToday": [], "upcoming": [],
                "announcement": dict(self.announcement)}

    def send(self, c, type_, payload, re_=None):
        m = {"v": 1, "type": type_, "id": "s", "payload": payload}
        if re_:
            m["re"] = re_
        c.sendall(phone.encode_frame(0x1, json.dumps(m).encode(), mask=False))

    def run(self):
        while True:
            try:
                c, _ = self.srv.accept()
            except OSError:
                return
            threading.Thread(target=self.serve, args=(c,), daemon=True).start()

    def serve(self, c):
        if True:
            try:
                head = b""
                while b"\r\n\r\n" not in head:
                    head += c.recv(1)
                lines = head.decode().split("\r\n")
                hdr = {l.split(":", 1)[0].lower(): l.split(":", 1)[1].strip() for l in lines[1:] if ":" in l}
                if hdr.get("host") != "127.0.0.1:%d" % self.port or hdr.get("origin") != "http://127.0.0.1:%d" % self.port:
                    self.refused += 1
                    c.sendall(b"HTTP/1.1 403 Forbidden\r\n\r\n")
                    return
                import base64
                import hashlib
                acc = base64.b64encode(hashlib.sha1((hdr["sec-websocket-key"] + phone.GUID).encode()).digest()).decode()
                c.sendall(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
                while True:
                    fin, op, data = phone.decode_frame(c)
                    if op == 0x8:
                        break
                    m = json.loads(data.decode())
                    t, p, i = m["type"], m["payload"], m["id"]
                    if t == "auth.pair":
                        if p.get("code") != "123456":
                            self.send(c, "error", {"code": "auth_failed", "attemptsLeft": 4}, i)
                            continue
                        self.send(c, "auth.paired", {"deviceId": "d_1", "deviceName": p["deviceName"], "deviceToken": "T" * 43, "epoch": "e"}, i)
                        self.send(c, "state.snapshot", {"epoch": "e", "rev": 1, "dashboard": self.dashboard()})
                    elif t == "state.get":
                        self.send(c, "state.snapshot", {"epoch": "e", "rev": 2, "dashboard": self.dashboard()}, i)
                    elif t == "announcement.set":
                        self.announcement = {"text": p["text"], "enabled": p["enabled"]}
                        self.send(c, "ack", {"rev": 3}, i)
                        self.send(c, "state.dashboard", {"rev": 3})
                    elif t == "location.searchCities":
                        self.send(c, "location.cities", {"items": [{"cityId": 1, "nameAr": "القطيف"}]}, i)
            except (OSError, phone.PhoneError):
                pass
            finally:
                c.close()


class PhoneClient(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.wall = FakeWall()

    def test_frames_round_trip_all_lengths(self):
        for n in (0, 5, 125, 126, 70000):
            a, b = socket.socketpair()
            payload = bytes(range(256)) * (n // 256 + 1)
            payload = payload[:n]
            a.sendall(phone.encode_frame(0x1, payload))
            fin, op, data = phone.decode_frame(b)
            self.assertEqual((fin, op, data), (True, 1, payload), n)

    def test_pairs_by_code_and_sends_commands(self):
        ph = phone.Phone("127.0.0.1", self.wall.port)
        ph.pair_by_code("123456", "هاتف")
        self.assertEqual(len(phone.five_prayer_cells(ph.snapshot)), 5)
        self.assertEqual(ph.snapshot["dashboard"]["method"]["id"], "Auto")
        r = ph.request("location.searchCities", {"query": "القطيف", "limit": 10})
        self.assertEqual(r["type"], "location.cities")
        self.assertEqual(r["payload"]["items"][0]["nameAr"], "القطيف")
        r = ph.request("announcement.set", {"text": "نص", "enabled": True})
        self.assertEqual(r["type"], "ack")
        snap = ph.refresh()
        self.assertEqual(snap["dashboard"]["announcement"], {"text": "نص", "enabled": True})
        self.assertTrue(any(m["type"] == "state.dashboard" for m in ph.pushes), "the push before the next reply is kept")
        ph.close()

    def test_a_wrong_code_is_an_error_not_a_pairing(self):
        ph = phone.Phone("127.0.0.1", self.wall.port)
        with self.assertRaises(phone.PhoneError):
            ph.pair_by_code("000000")
        ph.close()

    def test_the_origin_is_the_walls_own(self):
        before = self.wall.refused
        ph = phone.Phone("127.0.0.1", self.wall.port)   # a client with the right Host/Origin is accepted
        ph.close()
        self.assertEqual(self.wall.refused, before)


class Capabilities(unittest.TestCase):
    def test_switch_names_are_found_as_ascii_or_utf16_and_missing_ones_wait(self):
        with tempfile.TemporaryDirectory() as d:
            exe = os.path.join(d, "mithnah.exe")
            with open(exe, "wb") as f:
                f.write(b"MZ" + b"\0" * 100 + "test-hooks".encode("utf-16-le") + b"\0\0" + b"test-clock-speed" + b"\0")
            caps = hooks.Capabilities(exe)
            self.assertTrue(caps.has("test_hooks"))
            self.assertTrue(caps.has("test_hooks", "clock_speed"))
            self.assertFalse(caps.has("test_hooks", "usb_dir"))
            self.assertEqual(caps.missing("test_hooks", "usb_dir", "update_feed"), ["test-usb-dir", "test-update-feed"])
            self.assertEqual(caps.test_args(("clock_speed", 5), ("usb_dir", "x")), ["--test-hooks", "--test-clock-speed", "5"])
            self.assertEqual(hooks.Capabilities(os.path.join(d, "nothing.exe")).test_args(), [])
            self.assertIn("WAITS FOR COMMIT 3", str(hooks.Waits(["test-usb-dir"], "x")))

    def test_contract_names_are_plain_switch_names(self):
        for k, sw in hooks.load_contract()["switches"].items():
            self.assertRegex(sw["name"], r"^[a-z][a-z0-9-]+$", k)


class Report(unittest.TestCase):
    def test_states_and_the_table(self):
        # the report prints "FAIL" for the failing step c ON PURPOSE: it is captured so the CI log shows no fake failure
        with tempfile.TemporaryDirectory() as d:
            r = report.Report(d)
            out_ = io.StringIO()
            with contextlib.redirect_stdout(out_):
                a = r.begin("a", "A")
                a.check(True, "x")
                b = r.begin("b", "B")
                b.waits("needs --test-hooks")
                c = r.begin("c", "C")
                c.check(False, "bad")
                c.waits("late waits must not turn a failure into a wait")
                d_ = r.begin("d", "D")
                d_.skip("needs Windows")
                e = r.begin("e", "E")
                e.check(True, "ok")
                e.skip("a skip after a pass still is not a pass")
            with contextlib.redirect_stdout(out_):
                for s_ in (a, b, c, d_, e):
                    r.end(s_)
            self.assertEqual((a.status, b.status, c.status, d_.status, e.status), ("pass", "waits", "fail", "skip", "skip"))
            self.assertEqual(r.counts(), {"pass": 1, "fail": 1, "waits": 1, "skip": 2})
            md = open(os.path.join(d, "acceptance.md"), encoding="utf-8").read()
            self.assertIn("WAITS FOR COMMIT 3", md)
            self.assertIn("**FAIL**", md)
            self.assertIn("**NOT RUN HERE**", md)
            self.assertEqual(json.load(open(os.path.join(d, "acceptance.json"), encoding="utf-8"))["counts"]["waits"], 1)


class MupTree(unittest.TestCase):
    def test_the_package_is_built_from_the_installed_tree_without_the_launcher_marker(self):
        import acceptance
        import subprocess
        with tempfile.TemporaryDirectory() as d:
            app = os.path.join(d, "app")
            for rel, data in ((".mithnah-tree", b"mithnah-tree 1\n"), ("mithnah.exe", b"exe"), ("plugins/platforms/q.dll", b"dll")):
                os.makedirs(os.path.dirname(os.path.join(app, rel)), exist_ok=True)
                open(os.path.join(app, rel), "wb").write(data)

            class Ctx:
                work = d

            class St:
                def __init__(self):
                    self.res = []

                def check(self, ok, what):
                    self.res.append(ok)
            st = St()
            copy = acceptance.mup_tree_copy(Ctx, st, app)
            self.assertEqual(st.res, [True, True])
            self.assertEqual(sorted(os.listdir(copy)), ["mithnah.exe", "plugins"])
            self.assertEqual(open(os.path.join(copy, "plugins", "platforms", "q.dll"), "rb").read(), b"dll")
            key = os.path.join(d, "k")
            os.makedirs(key)
            self.assertEqual(subprocess.run([sys.executable, "-I", os.path.join(REPO, "tools", "update", "keygen.py"), "--out-dir", key, "--name", "t"], capture_output=True).returncode, 0)
            pkg = os.path.join(d, "p.mup")
            r = subprocess.run([sys.executable, os.path.join(REPO, "tools", "update", "mkupdate.py"), "full", "--app-dir", copy, "--version", "9.9.9", "--out", pkg, "--key", os.path.join(key, "t.key")], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stderr)
            r = subprocess.run([sys.executable, os.path.join(REPO, "tools", "ci", "mup_tool.py"), "check", pkg, copy], capture_output=True, text=True)
            self.assertEqual(r.returncode, 0, r.stdout)


class Feed(unittest.TestCase):
    def test_the_loopback_document_is_what_mkupdate_writes_but_with_http_loopback_urls(self):
        from lib import feed
        with tempfile.TemporaryDirectory() as d:
            app, base = os.path.join(d, "new"), os.path.join(d, "old")
            for root, data in ((app, b"new exe"), (base, b"old exe")):
                os.makedirs(root)
                open(os.path.join(root, "mithnah.exe"), "wb").write(data)
                open(os.path.join(root, "same.dll"), "wb").write(b"same")
            key = os.path.join(d, "k")
            os.makedirs(key)
            mk = os.path.join(REPO, "tools", "update", "mkupdate.py")
            run = lambda *a: subprocess.run([sys.executable] + list(a), capture_output=True, text=True)
            self.assertEqual(run("-I", os.path.join(REPO, "tools", "update", "keygen.py"), "--out-dir", key, "--name", "t").returncode, 0)
            full, delta = os.path.join(d, "full.mup"), os.path.join(d, "delta.mup")
            self.assertEqual(run(mk, "full", "--app-dir", app, "--version", "2.0.0", "--out", full, "--key", os.path.join(key, "t.key")).returncode, 0)
            r = run(mk, "delta", "--app-dir", app, "--base-dir", base, "--base-version", "1.0.0", "--version", "2.0.0", "--out", delta, "--key", os.path.join(key, "t.key"))
            self.assertEqual(r.returncode, 0, r.stderr)
            ours = feed.write_latest(os.path.join(d, "latest.json"), full, delta, os.path.join(key, "t.key"))
            self.assertIn(b"http://127.0.0.1/full.mup", ours)
            self.assertIn(b"http://127.0.0.1/delta.mup", ours)
            self.assertNotIn(b"file:", ours)
            ref = os.path.join(d, "ref.json")
            r = run(mk, "latest", "--full", full, "--full-url", "https://127.0.0.1/full.mup", "--delta", delta, "--delta-url", "https://127.0.0.1/delta.mup", "--out", ref, "--key", os.path.join(key, "t.key"))
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(ours.replace(b"http://127.0.0.1/", b"https://127.0.0.1/"), open(ref, "rb").read())
            self.assertTrue(os.path.exists(os.path.join(d, "latest.json.sig")))


class SeedState(unittest.TestCase):
    def test_the_seed_zone_is_one_the_bundled_tz_folder_has(self):
        for off, zone in seed.ZONES_BY_OFFSET.items():
            self.assertTrue(os.path.isfile(os.path.join(REPO, "content", "tz", *zone.split("/"))), zone)
        self.assertIn(seed.config()["zone"], seed.ZONES_BY_OFFSET.values())
        self.assertEqual(seed.config(zone="Asia/Dubai")["zone"], "Asia/Dubai")

    def test_time_store_and_pin_files(self):
        import base64
        import hashlib
        with tempfile.TemporaryDirectory() as d:
            seed.write_time_store(d, 1234567890123)
            t = json.load(open(os.path.join(d, "time.json")))
            self.assertEqual(t, {"schema": 1, "lastSeenUtcMs": 1234567890123, "correctionMs": 0})     # no "unconfirmed": a confirmed store
            seed.write_pin(d, "2468")
            sec = json.load(open(os.path.join(d, "secrets.json")))
            self.assertEqual(set(sec), {"schema", "seq", "pin"})
            self.assertEqual(set(sec["pin"]), {"kdf", "iterations", "salt", "hash"})       # exactly the keys core/security/secrets_store.cpp accepts
            self.assertEqual(len(base64.b64decode(sec["pin"]["salt"])), 16)
            self.assertEqual(base64.b64decode(sec["pin"]["hash"]), hashlib.pbkdf2_hmac("sha256", b"2468", base64.b64decode(sec["pin"]["salt"]), 120000, 32))


class SimTime(unittest.TestCase):
    """lib/simtime.py: the time of day the update stages show the app (rulings 223-225)."""
    LNG = 50.0115      # the seeded city

    def utc_ms(self, y, mo, d, h=0, mi=0):
        import datetime
        return int(datetime.datetime(y, mo, d, h, mi, tzinfo=datetime.timezone.utc).timestamp() * 1000)

    def test_the_seed_city_is_the_one_the_estimate_is_pinned_for(self):
        self.assertEqual(seed.config()["location"]["lng"], self.LNG)

    def test_dhuhr_estimate_is_within_three_minutes_of_the_apps_own(self):
        import datetime
        # Dhuhr (minutes after 00:00 UTC) computed by the app's core/prayer for the seeded city, method Auto (probe in the ruling-224 report), all seasons
        app = {(2026, 12, 14): 515, (2027, 2, 11): 534, (2027, 3, 15): 529, (2027, 5, 15): 516, (2027, 7, 27): 527, (2027, 9, 15): 515, (2027, 11, 3): 504}
        for (y, m, d), minute in app.items():
            est = simtime.dhuhr_utc_minute(datetime.date(y, m, d), self.LNG)
            self.assertLessEqual(abs(est - minute), 3, (y, m, d, est, minute))

    def test_equation_of_time_has_the_known_extremes(self):
        self.assertAlmostEqual(simtime.equation_of_time_min(307), 16.4, delta=1.0)    # 3 November
        self.assertAlmostEqual(simtime.equation_of_time_min(42), -14.2, delta=1.0)    # 11 February

    def test_inside_target_is_dhuhr_plus_three_and_at_most_a_day_ahead(self):
        for now in (self.utc_ms(2026, 12, 14, 0, 0), self.utc_ms(2026, 12, 14, 8, 40), self.utc_ms(2026, 12, 14, 23, 59), self.utc_ms(2027, 7, 1, 12, 0)):
            target = simtime.inside_window_target(now, self.LNG)
            self.assertGreaterEqual(target, now)
            self.assertLess(target - now, simtime.DAY_MS)
            import datetime
            day = datetime.datetime.fromtimestamp(target / 1000.0, tz=datetime.timezone.utc)
            minute = day.hour * 60 + day.minute
            self.assertEqual(minute, simtime.inside_window_minute(day.date(), self.LNG))
            self.assertTrue(8 * 60 + 20 <= minute <= 8 * 60 + 60, minute)         # 08:24..08:54 UTC is Dhuhr in the seeded city; +3

    def test_safe_target_is_five_utc_and_forward(self):
        now = self.utc_ms(2026, 12, 14, 5, 0)
        self.assertEqual(simtime.safe_target(now), now)                          # exactly now counts: no shift at all
        self.assertEqual(simtime.safe_target(now + 1), now + simtime.DAY_MS)     # a millisecond late: tomorrow 05:00
        self.assertEqual(simtime.safe_target(self.utc_ms(2026, 12, 14, 1, 58)), self.utc_ms(2026, 12, 14, 5, 0))

    def test_store_for_is_forward_only_and_confirmed_in_the_past(self):
        now = self.utc_ms(2026, 12, 14, 1, 58)
        target = simtime.safe_target(now)
        last_seen, corr = simtime.store_for(now, target)
        self.assertEqual(corr, target - now)
        self.assertEqual(last_seen, target - 60000)
        with self.assertRaises(ValueError):
            simtime.store_for(now, now - 1)                    # backwards would show the clock warning
        with self.assertRaises(ValueError):
            simtime.store_for(now, now + simtime.DAY_MS)       # a day or more is not what the policy needs
        with tempfile.TemporaryDirectory() as d:
            seed.write_time_store(d, last_seen, corr)
            doc = json.load(open(os.path.join(d, "time.json")))
            self.assertEqual((doc["lastSeenUtcMs"], doc["correctionMs"]), (last_seen, corr))
            self.assertNotIn("unconfirmed", doc)


class Seed(unittest.TestCase):
    def test_the_seeded_config_has_every_field_the_app_writes(self):
        text = open(os.path.join(REPO, "core", "config", "schema.cpp"), encoding="utf-8").read()
        body = text[text.index("QJsonObject configToJson"):text.index("QByteArray serializeConfig")]
        top = set(re.findall(r'j\.insert\(key\("(\w+)"\)', body))
        self.assertIn("schemaVersion", top)
        self.assertEqual(set(seed.config()) ^ top, set(), "tests/acceptance/lib/seed.py and core/config/schema.cpp configToJson differ")
        feats = set(re.findall(r'\{"(\w+)", &Features::\w+\}', text))
        self.assertEqual(set(seed.config()["features"]) ^ feats, set())
        self.assertEqual(seed.config()["method"], "Auto")
        self.assertTrue(seed.config()["onboardingCompleted"])


class CitySearchHelpers(unittest.TestCase):
    """The pieces of the city-weak step that can run anywhere (plan 3 of 1.0.2, rulings 469-480): asking again after `busy`, the probe's rate and what it
    counts as an answer, the gap rule and when a pass is "not measured"."""

    class Ph:
        def __init__(self, replies):
            self.replies, self.calls = list(replies), []

        def request(self, type_, payload=None, timeout=None):
            self.calls.append((type_, payload))
            return self.replies.pop(0)

    @staticmethod
    def busy(sec=2):
        return {"type": "error", "payload": {"code": "busy", "retryAfterSec": sec}}

    def test_busy_is_asked_again_after_the_walls_own_retry_time_and_counted(self):
        from lib import citycheck
        ok = {"type": "location.cities", "payload": {"items": [{"cityId": 1}]}}
        ph = self.Ph([self.busy(2), self.busy(3), ok])
        slept, seen = [], []
        r, busy = citycheck.search_cities_retrying(ph, "q", 10, sleep=slept.append, on_busy=lambda t, s: seen.append(s))
        self.assertEqual(r, ok)
        self.assertEqual(busy, [2, 3])
        self.assertEqual(slept, [2, 3])
        self.assertEqual(seen, [2, 3])
        self.assertEqual([c[0] for c in ph.calls], ["location.searchCities"] * 3)
        self.assertEqual(ph.calls[0][1], {"query": "q", "limit": 10})

    def test_no_busy_means_one_request_and_nothing_slept(self):
        from lib import citycheck
        ok = {"type": "location.cities", "payload": {"items": []}}
        slept = []
        r, busy = citycheck.search_cities_retrying(self.Ph([ok]), "q", sleep=slept.append)
        self.assertEqual((r, busy, slept), (ok, [], []))

    def test_other_errors_are_not_retried(self):
        from lib import citycheck
        err = {"type": "error", "payload": {"code": "internal"}}
        ph = self.Ph([err])
        r, busy = citycheck.search_cities_retrying(ph, "q", sleep=lambda s: self.fail("slept"))
        self.assertEqual((r, busy, len(ph.calls)), (err, [], 1))

    def test_a_list_that_never_gets_ready_gives_up_with_the_last_busy(self):
        from lib import citycheck
        now = [0.0]

        def sleep(s):
            now[0] += s
        ph = self.Ph([self.busy(2) for _ in range(50)])
        r, busy = citycheck.search_cities_retrying(ph, "q", wait_s=10, clock=lambda: now[0], sleep=sleep)
        self.assertEqual(r["payload"]["code"], "busy")
        self.assertEqual(len(busy), 6)   # t = 0, 2, 4, 6, 8, 10: the sixth is the last one asked

    # -- the gap rule: between consecutive answers, minus the interval, and the end of the window counts ----------------------------------
    def test_the_gap_is_the_longest_stretch_between_answers_minus_the_interval(self):
        from lib import citycheck
        answers = [0.00, 0.125, 0.25, 1.30, 1.425]    # the wall was silent from 0.25 to 1.30
        self.assertEqual(citycheck.longest_gap_ms(answers, 0.0, 1.5, 0.125), round((1.30 - 0.25 - 0.125) * 1000))
        self.assertEqual(citycheck.longest_gap_ms(answers, 0.0, 1.5, 0.125), 925)

    def test_the_stretch_from_the_last_answer_to_the_end_of_the_window_counts(self):
        from lib import citycheck
        answers = [0.0, 0.125, 0.25]                  # then nothing: the search answered at 2.25 and the wall never spoke again in between
        self.assertEqual(citycheck.longest_gap_ms(answers, 0.0, 2.25, 0.125), round((2.25 - 0.25 - 0.125) * 1000))

    def test_the_stretch_from_the_start_counts_from_the_last_answer_before_it_or_from_the_start(self):
        from lib import citycheck
        # a stall that straddles the window's start: the last answer before it is at 1.0, the window starts at 2.0, the next answer is at 3.0
        self.assertEqual(citycheck.longest_gap_ms([0.0, 0.5, 1.0, 3.0, 3.125, 3.25], 2.0, 3.25, 0.125), round((3.0 - 1.0 - 0.125) * 1000))
        # nothing before the start (a cold window starts at the probe's first send): counted from the start itself
        self.assertEqual(citycheck.longest_gap_ms([1.5, 1.625, 1.75], 0.0, 1.75, 0.125), round((1.5 - 0.0 - 0.125) * 1000))

    def test_a_regular_probe_shows_no_block_and_no_answers_at_all_is_the_whole_window(self):
        from lib import citycheck
        answers = [i * 0.13 + 0.005 for i in range(40)]
        self.assertLessEqual(citycheck.longest_gap_ms(answers, 0.5, 4.0, 0.125), 20)
        self.assertEqual(citycheck.longest_gap_ms([], 1.0, 3.0, 0.125), 1875)   # a probe that heard nothing is not a clean 0

    def test_an_answer_after_the_window_does_not_end_a_stall_inside_it(self):
        from lib import citycheck
        self.assertEqual(citycheck.longest_gap_ms([0.0, 0.125, 9.0], 0.0, 2.0, 0.125), round((2.0 - 0.125 - 0.125) * 1000))

    # -- a pass is measured only when it is valid ---------------------------------------------------------------------------------------
    @staticmethod
    def regular(first=0.0, last=2.0, step=0.125, lag=0.004):
        out, t = [], first
        while t <= last:
            out.append((t, t + lag))
            t += step
        return out

    def test_a_valid_window_is_measured(self):
        from lib import citycheck
        j = citycheck.judge_window(self.regular(0, 2), 0.0, 2.0)
        self.assertTrue(j["measured"], j)
        self.assertLessEqual(j["gap_ms"], 20)
        self.assertGreaterEqual(j["answers"], 5)

    def test_too_few_answers_is_not_measured(self):
        from lib import citycheck
        j = citycheck.judge_window(self.regular(0, 0.375), 0.0, 1.0)   # 4 answers, a 1 s window
        self.assertFalse(j["measured"])
        self.assertIn("answered probes", j["reason"])
        self.assertIsNone(j["gap_ms"])

    def test_an_error_on_the_probe_connection_is_not_measured_whatever_else_is_true(self):
        from lib import citycheck
        j = citycheck.judge_window(self.regular(0, 2), 0.0, 2.0, error="error rate_limited on the probe's connection (re=None)")
        self.assertFalse(j["measured"])
        self.assertIn("rate_limited", j["reason"])

    def test_a_short_window_is_not_measured(self):
        from lib import citycheck
        j = citycheck.judge_window(self.regular(0, 0.6), 0.0, 0.69)
        self.assertFalse(j["measured"])
        self.assertIn("700", j["reason"])
        self.assertTrue(citycheck.judge_window(self.regular(0, 0.8), 0.0, 0.7)["measured"])   # exactly 700 ms is long enough

    def test_an_unanswered_probe_inside_the_window_is_not_measured(self):
        from lib import citycheck
        stamps = self.regular(0, 2) + [(1.0625, None)]
        j = citycheck.judge_window(stamps, 0.0, 2.0)
        self.assertFalse(j["measured"])
        self.assertEqual(j["unanswered"], 1)
        # one sent after the window is no one's business
        self.assertTrue(citycheck.judge_window(self.regular(0, 2) + [(2.5, None)], 0.0, 2.0)["measured"])

    def test_with_a_busy_some_answer_must_have_come_before_it(self):
        from lib import citycheck
        stamps = self.regular(0.5, 2.5)
        self.assertFalse(citycheck.judge_window(stamps, 0.0, 2.5, first_busy_at=0.4)["measured"])   # the first probe is sent at 0.5
        j = citycheck.judge_window(stamps, 0.0, 2.5, first_busy_at=0.6)
        self.assertTrue(j["measured"], j)
        self.assertTrue(citycheck.judge_window(stamps, 0.0, 2.5, first_busy_at=None)["measured"])

    def test_the_busy_rule_judges_on_send_time_not_on_the_two_threads_stamps(self):
        """The probe stamps its answer after parsing a big snapshot, the main thread stamps the Busy after a tiny error: the answer's stamp can be the later
        one although the probe was sent, and alive, before the Busy."""
        from lib import citycheck
        stamps = self.regular(0.5, 2.5)                       # the first probe: sent 0.500, answered 0.504
        j = citycheck.judge_window(stamps, 0.0, 2.5, first_busy_at=0.502)   # the Busy is stamped between the send and the answer
        self.assertTrue(j["measured"], j)
        self.assertEqual(j["reason"], "")
        # a probe sent before the Busy that never got its answer does not count as alive (and a question left unanswered fails the pass anyway)
        gone = [(0.5, None)] + [(t, t + 0.004) for t, _ in self.regular(0.625, 2.5)]
        j = citycheck.judge_window(gone, 0.0, 2.5, first_busy_at=0.6)
        self.assertFalse(j["measured"])
        # the send must be at or after the window start
        self.assertFalse(citycheck.judge_window(self.regular(0.5, 2.5), 0.5001, 2.5, first_busy_at=0.6)["measured"])

    # -- the report of a pass: what the step turns into checks ------------------------------------------------------------------------------
    class FakeSt:
        def __init__(self):
            self.checks, self.notes = [], []

        def check(self, ok, text):
            self.checks.append((bool(ok), text))
            return bool(ok)

        def note(self, text):
            self.notes.append(text)

    class FakeProbe:
        def __init__(self, stamps, error=None):
            self.stamps, self.error = stamps, error

    def test_a_cold_gap_over_250_ms_fails_a_check(self):
        import acceptance
        st = self.FakeSt()
        stamps = [(t, t + 0.004) for t in (0.0, 0.125, 0.25, 0.375, 0.5)] + [(1.2, 1.204)] + [(1.2 + 0.125 * i, 1.204 + 0.125 * i) for i in range(1, 6)]
        j = acceptance._report_window(st, "cold pass", self.FakeProbe(stamps), 0.0, 1.9, None, True)
        self.assertTrue(j["measured"], j)
        self.assertGreater(j["gap_ms"], 250)
        self.assertEqual([ok for ok, _ in st.checks], [False])
        self.assertIn("cold pass", st.checks[0][1])
        self.assertEqual(st.notes, [])

    def test_a_cold_gap_within_250_ms_passes_the_check(self):
        import acceptance
        st = self.FakeSt()
        j = acceptance._report_window(st, "cold pass", self.FakeProbe(self.regular(0.0, 2.0)), 0.0, 2.0, None, True)
        self.assertTrue(j["measured"], j)
        self.assertLessEqual(j["gap_ms"], 250)
        self.assertEqual([ok for ok, _ in st.checks], [True])

    def test_not_measured_fails_a_check_when_gated(self):
        import acceptance
        st = self.FakeSt()
        j = acceptance._report_window(st, "cold pass", self.FakeProbe(self.regular(0.0, 2.0), error="rate_limited"), 0.0, 2.0, None, True)
        self.assertFalse(j["measured"])
        self.assertEqual([ok for ok, _ in st.checks], [False])
        self.assertIn("NOT MEASURED", st.checks[0][1])
        self.assertIn("rate_limited", st.checks[0][1])
        # a window that is too short or an answer missing is the same: a failed check, never a quiet pass
        st = self.FakeSt()
        acceptance._report_window(st, "cold pass", self.FakeProbe(self.regular(0.0, 0.3)), 0.0, 0.3, None, True)
        self.assertEqual([ok for ok, _ in st.checks], [False])
        self.assertIn("NOT MEASURED", st.checks[0][1])

    def test_not_measured_is_only_a_note_when_not_gated(self):
        import acceptance
        st = self.FakeSt()
        acceptance._report_window(st, "normal pass", self.FakeProbe([], error="boom"), 0.0, 2.0, None, False)
        self.assertEqual(st.checks, [])
        self.assertIn("NOT MEASURED", st.notes[0])

    # -- the cold pass finds the app again on any port of its own range -------------------------------------------------------------------------
    def test_cold_connections_try_the_whole_port_range_of_the_app(self):
        import acceptance
        tried, opened = [], []

        class Ph:
            def __init__(self, host, port):
                tried.append(port)
                if port != 3103:
                    raise ConnectionRefusedError(port)
                self.port = port
                opened.append(self)

            def resume(self, token):
                pass

            def close(self):
                pass

        with mock.patch.object(acceptance.phone, "Phone", Ph), mock.patch.object(acceptance.time, "sleep"):
            conns = acceptance._cold_connections("127.0.0.1", 3100, "tok", 5)
        self.assertEqual(len(conns), 2)
        self.assertEqual({c.port for c in conns}, {3103})
        self.assertEqual(tried[:5], [3100, 3101, 3102, 3103, 3103])    # the old port first, then the rest of 3100-3109, both connections on the one port
        self.assertEqual(acceptance.APP_PORTS, tuple(range(3100, 3110)))

    def test_cold_connections_give_up_after_the_bounded_time(self):
        import acceptance

        class Ph:
            def __init__(self, host, port):
                raise ConnectionRefusedError(port)

        clock = [0.0]

        def mono():
            clock[0] += 0.3
            return clock[0]

        def nap(_s):
            clock[0] += 0.5

        with mock.patch.object(acceptance.phone, "Phone", Ph), mock.patch.object(acceptance.time, "sleep", nap), mock.patch.object(acceptance.time, "monotonic", mono):
            self.assertIsNone(acceptance._cold_connections("127.0.0.1", 3100, "tok", 5))

    # -- the probe itself ----------------------------------------------------------------------------------------------------------------
    class FakeClock:
        def __init__(self):
            self.t = 0.0

        def now(self):
            return self.t

        def sleep(self, s):
            self.t += s

    class ProbePhone:
        """A phone whose wall answers each state.get after `delay` seconds of fake time. `script[n]`: what happens to question n instead: a message
        (returned in place of the answer, once; for an error frame that is all), or "stray" (a snapshot answering some other id, then silence)."""
        def __init__(self, clock, delay=0.004, stop_at=3.0):
            self.clock, self.delay, self.stop_at, self.probe = clock, delay, stop_at, None
            self.sent, self.pushes, self._n, self._strayed = [], [], 0, False
            self.script = {}

        def send(self, type_, payload=None, id_=None):
            self._n += 1
            self.sent.append((self.clock.now(), type_))
            return "a%d" % self._n

        def recv(self, timeout=None):
            import socket
            n = self._n
            what = self.script.get(n)
            if what == "stray":
                if not self._strayed:
                    self._strayed = True
                    return {"type": "state.snapshot", "re": "not-mine", "payload": {}}
                self._strayed = False
                self.clock.t += timeout
                raise socket.timeout("timed out")
            self.clock.t += self.delay
            if self.clock.t >= self.stop_at and self.probe is not None:
                self.probe.stop()
            if isinstance(what, dict):
                return what
            return {"type": "state.snapshot", "re": "a%d" % n, "payload": {}}

    def run_probe(self, delay=0.004, stop_at=3.0, script=None):
        from lib import citycheck
        clock = self.FakeClock()
        ph = self.ProbePhone(clock, delay, stop_at)
        probe = citycheck.Probe(ph, clock=clock.now, sleep=clock.sleep)
        ph.probe = probe
        ph.script = script or {}
        probe.run()   # in this thread: the fake clock makes it finish
        return probe, ph

    def test_the_probe_never_sends_more_than_eight_a_second(self):
        probe, ph = self.run_probe(stop_at=3.0)
        times = [t for t, _ in ph.sent]
        self.assertGreater(len(times), 15)
        self.assertLessEqual(len(times), 8 * 3 + 1)
        for a, b in zip(times, times[1:]):
            self.assertGreaterEqual(b - a, 0.125 - 1e-9)
        for i in range(len(times)):                       # and in any whole second
            self.assertLessEqual(len([t for t in times if times[i] <= t < times[i] + 1.0]), 8)
        self.assertTrue(all(ty == "state.get" for _t, ty in ph.sent))
        self.assertIsNone(probe.error)
        self.assertTrue(all(b is not None for _a, b in probe.stamps))

    def test_a_slow_answer_does_not_make_the_probe_catch_up_with_a_burst(self):
        probe, ph = self.run_probe(delay=0.6, stop_at=3.0)   # the wall takes 600 ms for every answer
        times = [t for t, _ in ph.sent]
        for a, b in zip(times, times[1:]):
            self.assertGreaterEqual(b - a, 0.125 - 1e-9)

    def test_only_the_reply_to_its_own_id_counts(self):
        # question 2 is "answered" only by a snapshot of another id: that is read and dropped, the question stays unanswered, the probe goes on
        probe, ph = self.run_probe(stop_at=2.0, script={2: "stray"})
        self.assertIsNone(probe.error)
        self.assertIsNone(probe.stamps[1][1])
        self.assertTrue(all(b is not None for i, (_a, b) in enumerate(probe.stamps) if i != 1))
        j = citycheck_judge(probe)
        self.assertFalse(j["measured"])
        self.assertEqual(j["unanswered"], 1)

    def test_any_error_frame_ends_the_probe_and_is_kept(self):
        err = {"type": "error", "payload": {"code": "rate_limited", "retryAfterSec": 1}}   # refused without a `re`, as the 1.0.0 probe was
        probe, ph = self.run_probe(stop_at=5.0, script={3: err})
        self.assertIsNotNone(probe.error)
        self.assertIn("rate_limited", probe.error)
        self.assertEqual(len(ph.sent), 3)   # it stopped asking
        self.assertIsNone(probe.stamps[-1][1])
        self.assertFalse(citycheck_judge(probe)["measured"])
        self.assertIn("rate_limited", citycheck_judge(probe)["reason"])

    def test_the_artifact_stamps_are_milliseconds_after_the_origin(self):
        from lib import citycheck
        self.assertEqual(citycheck.stamps_ms([(10.0, 10.004), (10.125, None)], 10.0), [[0, 4], [125, None]])


class CityUncapped(unittest.TestCase):
    """The uncapped cold pass (ruling 506) and the wall's log line about the city list read."""

    class FakeSt:
        def __init__(self):
            self.checks, self.notes = [], []

        def check(self, ok, text):
            self.checks.append((bool(ok), text))
            return bool(ok)

        def note(self, text):
            self.notes.append(text)

    # a read of 300 ms that ended at perf 1.5 s: the probe asks every 60 ms from 0 s
    @staticmethod
    def stamps(lat=0.002, first=0.0, last=2.6, step=0.06, skip=()):
        out, t, i = [], first, 0
        while t <= last:
            out.append((t, None if i in skip else t + lat))
            t, i = t + step, i + 1
        return out

    def judge(self, stamps, read_ms=300, end=1.5, error=None, w1=2.65, busy=None):
        from lib import citycheck
        start, stop = end + citycheck.CLOCK_TICK_S - read_ms / 1000.0, end
        return citycheck.judge_read(stamps, [0.0] + [0.06] * (len(stamps) - 1), 0.0, w1, read_ms, start, stop, error, busy)

    # -- placement ------------------------------------------------------------------------------------------------------------------------
    def test_a_log_stamp_is_utc_milliseconds(self):
        from lib import citycheck
        self.assertEqual(citycheck.log_stamp_to_epoch("1970-01-01T00:00:01.250Z"), 1.25)
        self.assertEqual(citycheck.log_stamp_to_epoch("2026-12-12T10:11:12.345Z"), 1797070272.345)

    def test_the_read_is_placed_on_the_probe_clock_from_its_log_stamp(self):
        from lib import citycheck
        # the log says the read ended at epoch 1000.500 and took 300 ms; the pair says epoch 1000.0 was perf 50.0
        stamp = "1970-01-01T00:16:40.500Z"
        start, end = citycheck.place_read(stamp, 300, 1000.0, 50.0)
        self.assertAlmostEqual(end, 50.5, places=6)                                   # the stamp is cut to its tick: the end is at least this
        self.assertAlmostEqual(start, 50.5 + citycheck.CLOCK_TICK_S - 0.3, places=6)   # the start is at most this late: what is certainly inside is D - tick long
        self.assertAlmostEqual(end - start, 0.3 - citycheck.CLOCK_TICK_S, places=6)

    def test_sync_clocks_waits_for_the_wall_clock_to_tick(self):
        from lib import citycheck
        walls = iter([10.0, 10.0, 10.0, 10.0156, 10.0156])
        perfs = iter([1.0, 1.002, 1.01, 1.0156, 1.02])
        w, p = citycheck.sync_clocks(wall=lambda: next(walls), perf=lambda: next(perfs))
        self.assertEqual((w, p), (10.0156, 1.0156))   # the pair is taken at the tick, not mid-tick
        w, p = citycheck.sync_clocks(wall=lambda: 5.0, perf=iter([0.0, 0.0, 0.2, 0.2]).__next__, limit_s=0.1)   # a clock that never ticks: gives up
        self.assertEqual(w, 5.0)

    # -- the pass is valid only when it measured something ----------------------------------------------------------------------------------
    def test_a_clean_pass_is_measured_with_every_inside_probe_fast_and_a_small_gap(self):
        j = self.judge(self.stamps())
        self.assertTrue(j["measured"], j)
        self.assertGreaterEqual(j["probes_inside_read"], 3)
        self.assertEqual(j["slow"], [])
        self.assertLessEqual(j["max_latency_ms"], 2.1)
        self.assertLessEqual(j["gap_ms"], 10)
        json.dumps(j)

    def test_a_read_under_80_ms_is_not_measured(self):
        j = self.judge(self.stamps(), read_ms=79)
        self.assertFalse(j["measured"])
        self.assertIn("79 ms", j["reason"])
        self.assertTrue(self.judge(self.stamps(), read_ms=80)["measured"])

    def test_a_read_nobody_logged_is_not_measured(self):
        from lib import citycheck
        j = citycheck.judge_read(self.stamps(), [0.0] + [0.06] * 100, 0.0, 2.7, None, 0.0, 0.0)
        self.assertFalse(j["measured"])
        self.assertIn("no 'event=city.list", j["reason"])

    def test_a_read_with_no_probe_sent_inside_it_is_not_measured(self):
        # the probe asked only at 0 and 2.0 s ... (a probe thread that was starved)
        j = self.judge([(0.0, 0.002), (0.9, 0.902), (1.9, 1.902), (2.0, 2.002), (2.1, 2.102), (2.2, 2.202), (2.3, 2.302), (2.4, 2.402)], read_ms=300, end=1.5)
        self.assertEqual(j["probes_inside_read"], 0)
        self.assertFalse(j["measured"])
        self.assertIn("no probe was sent inside the read", j["reason"])

    def test_a_read_placed_outside_the_window_is_not_measured(self):
        # after the window: the log stamp says the read ended at 3.5 s, the window ends at 2.65 s
        j = self.judge(self.stamps(), read_ms=300, end=3.5)
        self.assertFalse(j["measured"])
        self.assertIn("outside the probe's window", j["reason"])
        # well before it: the read ended at 0.1 s, started before the first probe by more than the slack
        j = self.judge(self.stamps(), read_ms=300, end=0.1)
        self.assertFalse(j["measured"])
        self.assertIn("outside the probe's window", j["reason"])
        # a read that began a little before the first probe (within 150 ms) is fine
        self.assertTrue(self.judge(self.stamps(), read_ms=300, end=0.3)["measured"])

    def test_a_probe_error_or_a_short_window_is_not_measured(self):
        self.assertFalse(self.judge(self.stamps(), error="error rate_limited on the probe's connection (re=None)")["measured"])
        self.assertFalse(self.judge(self.stamps(last=0.5), w1=0.6)["measured"])

    # -- the hard rules ------------------------------------------------------------------------------------------------------------------------
    def test_a_probe_inside_the_read_answered_after_20_ms_is_slow(self):
        st = self.stamps()
        k = next(i for i, (a, _b) in enumerate(st) if a >= 1.3)       # sent inside the read
        st[k] = (st[k][0], st[k][0] + 0.021)
        j = self.judge(st)
        self.assertTrue(j["measured"])
        self.assertEqual(len(j["slow"]), 1)
        self.assertEqual(j["slow"][0][1], 21.0)
        st[k] = (st[k][0], st[k][0] + 0.020)                          # exactly 20 ms is allowed
        self.assertEqual(self.judge(st)["slow"], [])

    def test_a_slow_probe_outside_the_read_is_not_slow_for_the_read_rule(self):
        st = self.stamps()
        st[3] = (st[3][0], st[3][0] + 0.05)                           # sent at 0.18 s, before the read started (1.2 s)
        j = self.judge(st)
        self.assertEqual(j["slow"], [])

    def test_a_probe_inside_the_read_never_answered_is_slow_or_the_pass_is_not_measured(self):
        st = self.stamps()
        k = next(i for i, (a, _b) in enumerate(st) if a >= 1.3)
        st[k] = (st[k][0], None)
        j = self.judge(st)
        self.assertFalse(j["measured"])          # an unanswered question inside the window: judge_window refuses the pass, which fails the step
        self.assertIn("never got their answer", j["reason"])

    def test_the_gap_counts_the_whole_window_with_the_probes_own_cadence_taken_off(self):
        from lib import citycheck
        st = self.stamps(last=2.4)
        # nothing answered between 0.9 s and 1.4 s: the 60 ms cadence is taken off the 500 ms
        st = [(a, b) if not (0.9 < a < 1.4) else (a, a + 0.5 + (1.4 - a) - 0.5 + 0.002) for a, b in st]
        j = self.judge(st, w1=2.5)
        self.assertTrue(j["measured"], j)
        self.assertTrue(440 <= j["gap_ms"] <= 520, j["gap_ms"])
        gap = citycheck.longest_gap_ms_cadence(self.stamps(), [0.0] + [0.06] * 100, 0.0, 2.6)
        self.assertLessEqual(gap, 70)   # a quiet wall: the closing stretch to the window's end is one cadence

    def test_a_silence_at_the_end_of_the_window_counts(self):
        from lib import citycheck
        st = [(t / 16.0, t / 16.0 + 0.002) for t in range(0, 17)]          # answers to 1.0 s
        self.assertGreaterEqual(citycheck.longest_gap_ms_cadence(st, [0.0] + [0.0625] * 16, 0.0, 2.0), 900)

    def test_the_cadence_changes_after_the_fast_phase(self):
        from lib import citycheck
        st = [(0.0, 0.002), (0.06, 0.062), (0.12, 0.122), (0.245, 0.247), (0.37, 0.372)]
        self.assertEqual(citycheck.longest_gap_ms_cadence(st, [0.0, 0.06, 0.06, 0.125, 0.125], 0.0, 0.372), 2)   # the first answer's own 2 ms

    # -- the probe's fast phase -----------------------------------------------------------------------------------------------------------------
    def test_the_fast_phase_stays_inside_the_connections_bucket(self):
        from lib import citycheck
        # README 7.2: 10 a second, burst 20. n(t) = t / 0.06 + 2 messages (the auth.resume and the first probe included) by t against 20 + 10 t.
        t = citycheck.FAST_PHASE_S
        n = t / citycheck.FAST_INTERVAL_S + 2
        self.assertLessEqual(n, 20 + 10 * t)
        self.assertLess(n, 20 + 10 * t - 1)                      # with a message of spare, as the 8 a second of the slow phase has
        # and the slow phase after it refills the bucket
        self.assertLess(1 / citycheck.PROBE_INTERVAL_S, 10)
        self.assertLessEqual(citycheck.FAST_PHASE_S, 2.5)       # not the 3 s of the first sketch: at 60 ms the bucket is empty at 2.7 s

    def test_a_probe_with_a_fast_phase_changes_its_pause_and_records_it(self):
        from lib import citycheck
        clock = SimpleClock()
        ph = FastPhone(clock)
        pr = citycheck.Probe(ph, interval=0.125, clock=clock.now, sleep=clock.sleep, fast_interval=0.06, fast_s=0.3)
        stop_at = 0.9

        def on_time(t):
            if t >= stop_at:
                pr.stop()
        clock.on_time = on_time
        pr.run()
        sent = [a for a, _b in pr.stamps]
        self.assertEqual(len(pr.stamps), len(pr.intervals))
        self.assertEqual(pr.intervals[0], 0.0)
        self.assertEqual(set(pr.intervals[1:6]), {0.06})                 # 0.06 .. 0.30
        self.assertEqual(set(pr.intervals[7:]), {0.125})
        self.assertAlmostEqual(sent[1] - sent[0], 0.06, delta=0.025)
        self.assertAlmostEqual(sent[-1] - sent[-2], 0.125, delta=0.025)

    # -- what the step does with it -------------------------------------------------------------------------------------------------------
    def test_the_step_checks_are_hard_and_a_not_measured_pass_fails(self):
        import acceptance
        st = self.FakeSt()
        acceptance._check_uncapped(st, self.judge(self.stamps()))
        self.assertEqual([ok for ok, _ in st.checks], [True, True, True])
        st = self.FakeSt()
        acceptance._check_uncapped(st, self.judge(self.stamps(), read_ms=40))
        self.assertEqual([ok for ok, _ in st.checks], [False])
        self.assertIn("40 ms", st.checks[0][1])
        sl = self.stamps()
        k = next(i for i, (a, _b) in enumerate(sl) if a >= 1.3)
        sl[k] = (sl[k][0], sl[k][0] + 0.05)
        st = self.FakeSt()
        acceptance._check_uncapped(st, self.judge(sl))
        self.assertEqual([ok for ok, _ in st.checks], [True, False, True])
        self.assertIn("late", st.checks[1][1])
        gappy = [(a, b) if not (0.9 < a < 1.4) else (a, 1.41) for a, b in self.stamps()]
        st = self.FakeSt()
        acceptance._check_uncapped(st, self.judge(gappy))
        self.assertEqual([ok for ok, _ in st.checks][2], False)

    def test_judge_uncapped_puts_the_logged_read_on_the_probe_clock(self):
        import acceptance
        probe = SimpleNamespace(stamps=self.stamps(), intervals=[0.0] + [0.06] * 100, error=None)
        r = {"probe": probe, "w0": 0.0, "w1": 2.7, "busy_at": None}
        # the pair: epoch 1000.0 is perf 50.0; the log says the read ended at epoch 1000.0 + (perf 1.5 - 50.0 + 50.0) ... i.e. at perf 51.5 -> shift the probe by 50
        shift = [(a + 50.0, b + 50.0) for a, b in probe.stamps]
        probe.stamps = shift
        r["w0"], r["w1"] = 50.0, 52.7
        j = acceptance._judge_uncapped(r, [("1970-01-01T00:16:41.500Z", 300, 90)], (1000.0, 50.0))
        self.assertTrue(j["measured"], j)
        self.assertEqual(j["read_ms"], 300)
        self.assertEqual(j["read_window_ms"][1], 1500)
        j = acceptance._judge_uncapped(r, [], (1000.0, 50.0))
        self.assertFalse(j["measured"])

    def test_city_list_reads_come_from_the_wall_logs_oldest_first(self):
        import acceptance
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "logs"))
            with open(os.path.join(d, "logs", "mithnah.log"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T10:00:05.100Z WARN  mithnah.phone event=city.list result=ready ms=983 cpu_ms=120\n"
                        "2026-12-20T10:00:00.000Z WARN  mithnah.config event=config.write result=ok bytes=1\n"
                        "2026-12-20T10:00:06.000Z WARN  mithnah.phone city list: city.read_failed\n")
            with open(os.path.join(d, "logs", "mithnah.1.log"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T09:00:05.100Z WARN  mithnah.phone event=city.list result=ready ms=1078 cpu_ms=-1\n")
            with open(os.path.join(d, "logs", "other.txt"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T11:00:00.000Z WARN  mithnah.phone event=city.list result=ready ms=1 cpu_ms=1\n")
            self.assertEqual(acceptance.city_list_reads(d), [("2026-12-20T09:00:05.100Z", 1078, -1), ("2026-12-20T10:00:05.100Z", 983, 120)])
            self.assertEqual(acceptance.city_list_reads(os.path.join(d, "nothing")), [])

    def test_the_reads_sentence(self):
        import acceptance
        self.assertIn("no 'event=city.list", acceptance._reads_text([]))
        self.assertEqual(acceptance._reads_text([("t", 983, 120), ("u", 900, -1)]), "983 ms wall clock, 120 ms CPU; 900 ms wall clock")

    def test_a_cold_pass_that_finds_no_connection_returns_none(self):
        import acceptance
        with mock.patch.object(acceptance, "_cold_connections", return_value=None) as cc:
            self.assertIsNone(acceptance._cold_search_pass("127.0.0.1", 3100, "tok", connect_s=7))
        cc.assert_called_once_with("127.0.0.1", 3100, "tok", 7)

    def test_the_cold_data_is_json(self):
        import acceptance
        probe = SimpleNamespace(stamps=[(0.0, 0.002), (0.125, 0.127)], interval=0.125, error=None)
        r = {"search_ms": 2004, "busy": [2], "busy_at": 1.1, "probe": probe, "w0": 0.0, "w1": 2.0, "s0": 0.1}
        d = acceptance._cold_data(r, {"measured": True})
        self.assertEqual((d["city_search_ms"], d["busy_shown"], d["busy_retry_after_sec"], d["search_sent_at_ms"], d["window_ms"]), (2004, 1, [2], 100, [0, 2000]))
        json.dumps(d)

    def test_the_gates_of_the_step_are_as_ruled(self):
        import acceptance
        import inspect
        src = inspect.getsource(acceptance.step_city_weak)
        # ruling 505: the capped cold pass keeps its hard total and Busy limits; its gap is a note (gate False) naming the cap; the uncapped pass is hard
        self.assertIn("cold_ms <= 5000", src)
        self.assertIn("len(busyc) <= 2", src)
        self.assertIn('"cold pass (capped)", probe2, w0, w1, r["busy_at"], False)', src)
        self.assertIn("50292183779", src)
        self.assertIn("launch(True)", src)
        self.assertIn("_check_uncapped(st, ju)", src)
        self.assertIn('"fast_interval": citycheck.FAST_INTERVAL_S', src)
        self.assertNotIn("spin", src.lower())
        self.assertEqual(citycheck_const("MAX_GAP_MS"), 250)
        self.assertEqual(citycheck_const("READ_ANSWER_MS"), 20)
        self.assertEqual(citycheck_const("READ_MIN_MS"), 80)


class SimpleClock:
    """A clock the probe's sleep advances; `on_time` sees every reading."""

    def __init__(self):
        self.t = 0.0
        self.on_time = None

    def now(self):
        if self.on_time:
            self.on_time(self.t)
        return self.t

    def sleep(self, s):
        self.t += s


class FastPhone:
    """A phone whose every question is answered at once with its own state.snapshot."""

    def __init__(self, clock):
        self.clock, self.n, self.queue, self.pushes = clock, 0, [], {}
        self.pushes = _Clearable()

    def send(self, type_, payload):
        self.n += 1
        self.queue.append({"type": "state.snapshot", "re": "q%d" % self.n})
        return "q%d" % self.n

    def recv(self, timeout=None):
        return self.queue.pop(0)


class _Clearable(dict):
    pass


def citycheck_const(name):
    from lib import citycheck
    return getattr(citycheck, name)


def citycheck_judge(probe):
    from lib import citycheck
    end = probe.stamps[-1][0] + 1.0 if probe.stamps else 1.0
    return citycheck.judge_window(probe.stamps, 0.0, end, probe.error)


class Steps(unittest.TestCase):
    def test_every_step_has_a_function_and_a_title(self):
        import acceptance
        self.assertEqual(set(acceptance.STEPS), set(acceptance.ALL_STEPS))
        self.assertEqual(set(acceptance.TITLES), set(acceptance.ALL_STEPS))
        for name in ("usb-full", "feed-delta", "ten-minutes", "mid-apply", "unarmed", "bad-version", "kill-hang", "splash-cases", "front", "no-firewall", "screens", "city-weak", "mup-check"):
            self.assertIn(name, acceptance.ALL_STEPS)


class SplashInTheWait(unittest.TestCase):
    """kill-hang, ruling 829: what counts as "the splash was up in the wait"."""
    T0 = 1797732751.0   # 2026-12-20T02:12:31Z

    def watch(self, up_at, failures=2, line_at=0.0, zone=0, **kw):
        import acceptance
        now = [self.T0 + line_at - 0.3 - zone]
        line = ("2026-12-20T02:12:00.000 event=backoff ms=1000 failures=1\n2026-12-20T02:12:31.000 event=backoff ms=2000 failures=2\n")

        def sleep(s):
            now[0] += s

        def up():
            now[0] += 0.02
            return up_at(now[0] + zone - self.T0)
        return acceptance.watch_wait(lambda: line if now[0] + zone >= self.T0 + line_at else "", up, failures, 10, clock=lambda: now[0], sleep=sleep, **kw)

    def test_up_all_the_time(self):
        length, seen = self.watch(lambda t: True)
        self.assertEqual(length, 2.0)
        self.assertGreater(len(seen), 20)
        self.assertTrue(all(seen))

    def test_the_old_launcher_put_it_up_only_after_the_wait(self):
        _, seen = self.watch(lambda t: t >= 2.0)
        self.assertGreater(len(seen), 20)
        self.assertFalse(any(seen))

    def test_the_stamp_is_local_time_in_any_zone(self):
        for hours in (3, -8, 5.75):
            _, seen = self.watch(lambda t: 0 <= t < 2.0, zone=hours * 3600)
            self.assertGreater(len(seen), 20)
            self.assertTrue(all(seen), hours)

    def test_a_look_that_comes_too_late_counts_for_nothing(self):
        self.assertEqual(self.watch(lambda t: True, line_at=2.5), (2.0, []))

    def test_a_wait_that_never_comes(self):
        self.assertEqual(self.watch(lambda t: True, failures=7), (None, []))

    def test_during_runs_once_and_can_end_the_watch(self):
        calls = []
        _, seen = self.watch(lambda t: True, during=lambda: calls.append(1))
        self.assertEqual((len(calls), len(seen) > 1), (1, True))
        self.assertEqual(self.watch(lambda t: True, during=lambda: True)[1], [True])


class WordsOnTheSplash(unittest.TestCase):
    """kill-hang, rulings 831 and 832: which text the screenshot of the fourth wait shows."""

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = tmp.name

    def png(self, name, rows):
        def chunk(kind, data):
            return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
        path = os.path.join(self.dir, name)
        with open(path, "wb") as f:
            f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0)) +
                    chunk(b"IDAT", zlib.compress(b"".join(b"\0" + bytes(c for p in row for c in p) for row in rows))) + chunk(b"IEND", b""))
        return path

    def screen(self, draw, bg=(0x0E, 0x3B, 0x2E)):
        """A 640x400 screen whose picture ends at line 350, with `draw` {(x, y): colour}."""
        return self.png("screen.png", [[draw.get((x, y), bg) for x in range(640)] for y in range(400)])

    def shown(self, draw):
        import acceptance
        return acceptance.words_on_the_splash(self.screen(draw), self.dir)

    def test_only_the_whole_second_text_passes(self):
        import acceptance
        from lib import report
        gold, dim, bg = (0xD9, 0xB4, 0x4A), (136, 132, 63), (0x0E, 0x3B, 0x2E)
        self.png("splash-strip-wait.png", [[gold, dim]])
        self.png("splash-strip-retry.png", [[dim, bg, gold, gold], [gold, gold, bg, dim]])
        first = {(318, 360): dim, (320, 360): gold, (321, 360): gold}
        retry = {**first, (318, 361): gold, (319, 361): gold, (321, 361): dim}
        taskbar = {(x, 399): (1, 2, 3) for x in range(640)}

        def verdict(screenshot):
            st = report.Step("kill-hang", "")
            with contextlib.redirect_stdout(io.StringIO()):
                acceptance.check_words(st, screenshot, self.dir)
            return st.status, [n for n in st.notes if "splash-wait-4.png" in n] != []
        self.assertEqual(verdict(self.screen(retry)), ("pass", False))
        self.assertEqual(verdict(self.screen({**retry, **taskbar})), ("pass", False))
        self.assertEqual(verdict(self.screen(taskbar)), ("fail", True), "no words, something else at the bottom")
        self.assertEqual(verdict(self.screen(first)), ("fail", True), "half of the text")
        self.assertEqual(verdict(self.screen({}, bg=(200, 200, 200))), ("fail", True), "another picture on the whole screen")
        self.assertEqual(verdict(self.screen({(319, 360): gold, (320, 360): dim, **taskbar})), ("fail", False), "the first text")
        self.assertEqual(verdict(self.screen({})), ("fail", False), "no words")
        self.assertEqual(verdict(None), ("fail", False), "no screenshot")

    def test_which_text(self):
        gold, dim, bg = (0xD9, 0xB4, 0x4A), (136, 132, 63), (0x0E, 0x3B, 0x2E)
        self.assertEqual(self.shown({}), "no strip")
        self.png("splash-strip-wait.png", [[gold, dim]])
        self.png("splash-strip-retry.png", [[dim, bg, gold, gold], [gold, gold, bg, dim]])
        wait = {(319, 360): gold, (320, 360): dim}
        retry = {(318, 360): dim, (320, 360): gold, (321, 360): gold, (318, 361): gold, (319, 361): gold, (321, 361): dim}
        self.assertEqual(self.shown({}), "none")
        self.assertEqual(self.shown({(320, 200): gold}), "none")   # the minaret is not the words
        self.assertEqual(self.shown(wait), "wait")
        self.assertEqual(self.shown(retry), "retry")
        taskbar = {(x, 399): (1, 2, 3) for x in range(640)}
        self.assertEqual(self.shown({**wait, **taskbar}), "wait")   # must not pass for the second text
        self.assertEqual(self.shown({k: v for k, v in retry.items() if k != (321, 361)}), "other")
        self.assertEqual(self.shown({(x + 1, y): v for (x, y), v in retry.items()}), "other")


class KillHangCleansUp(unittest.TestCase):
    """kill-hang, the review of 99dab14: the click beside the Task Manager, and what must not stay behind."""

    def test_a_point_beside_the_window_in_front(self):
        import acceptance
        size, splash = (1024, 768), (7, "launcher.exe")

        def window(left, top, right, bottom):
            return lambda x, y: (9, "taskmgr.exe") if left <= x < right and top <= y < bottom else splash
        for rect in ((100, 100, 900, 700), (0, 0, 900, 768), (0, 0, 1024, 700)):
            at = acceptance.point_of(7, size, window(*rect))
            self.assertEqual(window(*rect)(*at), splash)
            self.assertTrue(0 < at[0] < 1024 and 0 < at[1] < 768)
        self.assertIsNone(acceptance.point_of(7, size, window(0, 0, 1024, 768)))

    def test_the_click_beside_the_task_manager(self):
        import acceptance
        from lib import report
        from unittest import mock

        def verdict(front, waiting=(True, True), beside=(51, 38)):
            st, clicks, waits = report.Step("kill-hang", ""), [], iter(waiting)
            with contextlib.redirect_stdout(io.StringIO()), mock.patch.object(acceptance.time, "sleep", lambda s: None):
                acceptance.check_click(st, lambda x, y: clicks.append((x, y)), lambda: front, 9, lambda: next(waits), beside)
            return st.status, "INCONCLUSIVE" in st.checks[0][1], len(clicks)
        self.assertEqual(verdict((9, "taskmgr.exe")), ("pass", False, 1))
        self.assertEqual(verdict((7, "launcher.exe")), ("fail", False, 1), "run 50608475670")
        self.assertEqual(verdict((0, "")), ("fail", False, 1), "the Task Manager lost the keyboard, variant r of run 50618691876")
        self.assertEqual(verdict((9, "taskmgr.exe"), (True, False)), ("fail", True, 1), "the wait ended during the click")
        self.assertEqual(verdict((9, "taskmgr.exe"), (False,)), ("fail", True, 0), "the wait was over before it")
        self.assertEqual(verdict((9, "taskmgr.exe"), beside=None), ("fail", True, 0), "no splash beside it")

    def test_ends_its_own_task_manager_and_every_wall(self):
        import acceptance
        from unittest import mock
        ctx, killed = mock.Mock(inst="i", wine=False), []
        with mock.patch.object(acceptance.osx, "pids_of", lambda exe: [11, 12]), mock.patch.object(acceptance.ri, "wall_pids", lambda inst: [21, 22]), \
                mock.patch.object(acceptance.osx, "kill_pid", lambda pid, wine: killed.append(pid)):
            left = acceptance.end_leftovers(ctx, [11])
        self.assertEqual(killed, [12, 21, 22])
        self.assertEqual(left, [("taskmgr.exe", 12), ("mithnah.exe", 21), ("mithnah.exe", 22)])

    def test_reads_tasklist(self):
        from unittest import mock
        from lib import osx
        for out, want in (('"Taskmgr.exe","4711","Console","1","30,000 K"\n"Taskmgr.exe","12","Console","1","1 K"\n', [4711, 12]),
                          ("INFO: No tasks are running which match the specified criteria.\n", [])):
            with mock.patch.object(osx, "IS_WINDOWS", True), mock.patch.object(osx, "run", lambda argv: mock.Mock(stdout=out)):
                self.assertEqual(osx.pids_of("taskmgr.exe"), want)


class UpdateSteps(unittest.TestCase):
    """CI 49092251697: the feed stages never saw the app read a feed. These pin the two causes."""

    def caps(self):
        c = hooks.Capabilities(None)
        c.have = {k: True for k in c.contract["switches"]}
        return c

    def test_the_feed_run_has_the_fast_clock(self):
        # an update the app fetched itself is armed only at 02:00-03:30 or after 48 h staged: without the acceptance clock the 900 s wait cannot see it
        import acceptance
        ctx = mock.Mock(caps=self.caps(), work="work", inst="inst", version_new="0.1.1")
        got = {}
        with mock.patch.object(acceptance, "_update_prereq", return_value=True), mock.patch.object(acceptance, "_throwaway_key", return_value=ctx.work), \
                mock.patch.object(acceptance, "_new_tree_copy", return_value="tree"), mock.patch.object(acceptance, "copy_without_reserved"), \
                mock.patch.object(acceptance.subprocess, "run"), mock.patch.object(acceptance.feedlib, "write_latest"), \
                mock.patch.object(acceptance.osx, "installed_version", return_value="0.1.0"), mock.patch.object(acceptance.os.path, "getsize", return_value=1), \
                mock.patch.object(acceptance.seed, "write"), mock.patch.object(acceptance.shutil, "rmtree"), mock.patch.object(acceptance.os, "makedirs"), \
                mock.patch.object(acceptance, "_update_run", side_effect=lambda c, st, label, extra, v, d: got.setdefault("extra", extra)):
            acceptance.step_feed_delta(ctx, mock.Mock())
        extra = got["extra"]
        self.assertIn("--test-clock-speed", extra)
        speed = float(extra[extra.index("--test-clock-speed") + 1])
        self.assertLessEqual(48 * 3600 / speed + 60, 600, "48 simulated hours plus one tick must fit well inside the 900 s wait")

    def test_the_app_side_of_bad_version_runs_the_real_app(self):
        # the rollback part runs the fake app, which has no update controller: the feed must be offered to an install of the REAL tree
        import acceptance
        real = {"mithnah.exe": b"the real app"}
        ctx = mock.Mock(caps=self.caps(), app_dir="app-dir")
        installed = []

        class Stop(Exception):
            pass

        def install(name, files, version):
            installed.append(files)
            raise Stop()
        with mock.patch.object(acceptance, "real_tree", return_value=real), mock.patch.object(acceptance.ri, "install", side_effect=install):
            with self.assertRaises(Stop):
                acceptance._bad_version_not_staged_again(ctx, mock.Mock(), "fake-root", "fake-root/app")
        self.assertEqual(installed, [real])


class SplashCases(unittest.TestCase):
    """splash-cases (row 61, rulings 849 and 850): what is checked, what is only recorded, and that nothing unmeasured passes."""
    OURS, NOTE, APP, NOBODY = (7, "launcher.exe"), (9, "notepad.exe"), (21, "mithnah.exe"), (0, "")

    def step(self, call):
        st = report.Step("splash-cases", "")
        with contextlib.redirect_stdout(io.StringIO()):
            result = call(st)
        return st, result

    def wait(self, middle, front=None, failures=2, ups=None, **kw):
        """check_wait over a watch that takes one look for each entry of `middle`; the last entry of `late` is a look after the wait."""
        import acceptance
        middle, front, late = list(middle), list(front or middle), kw.pop("late", 0)
        active = list(kw.pop("active", [False] * len(middle)))
        looks = {"n": 0}

        def shown_at(x, y):
            looks["n"] += 1
            return middle[looks["n"] - 1]

        def watch(read_log, look, failures, timeout, during=None):
            seen = [look() for _ in middle]
            return (2.0, seen[:len(seen) - late]) if seen else (None, [])
        up = iter(ups or [True] * len(middle))
        with mock.patch.multiple(acceptance.osx, screen_size=lambda: (1024, 768), shown_at=shown_at, foreground=lambda: front[looks["n"] - 1],
                                 made_active=lambda pid: active[looks["n"] - 1],
                                 windows_above=lambda pid: ["notepad.exe/Notepad [256,192 512x384]"] if middle[looks["n"] - 1] != self.OURS else [],
                                 visible_windows=lambda: [(7, "Mithnah", 1)] if next(up) else []), mock.patch.object(acceptance, "watch_wait", watch):
            return self.step(lambda st: acceptance.check_wait(st, 7, lambda: "", failures, 30, **kw))

    def test_kill_hang_stays_strict_about_the_middle(self):
        st, _ = self.wait([self.OURS, self.OURS])
        self.assertEqual([t for _, t in st.checks], ["wait 2 (2.0 s): a window of the launcher is up at each look (2 of 2)",
                                                     "wait 2: the middle of the screen shows launcher.exe at every look"])
        self.assertEqual(st.status, "pass")
        for n in (1, 2, 3, 4):
            self.assertEqual(self.wait([self.OURS, self.NOTE], failures=n)[0].status, "fail", n)
        self.assertEqual(self.wait([(8, "launcher.exe")])[0].status, "fail", "another launcher")
        self.assertEqual(self.wait([self.NOTE], failures=5)[0].status, "pass", "the technician's windows are in front on purpose")
        self.assertEqual(self.wait([self.OURS, self.OURS], ups=[True, False])[0].status, "fail")

    def test_the_new_stage_records_the_middle(self):
        st, (fronts, active) = self.wait([self.NOTE, self.OURS, self.NOTE], [self.NOTE, self.NOBODY, self.APP], recorded="a", active=[True, False, None])
        self.assertEqual(st.status, "pass")
        self.assertEqual(len(st.checks), 1)
        self.assertEqual(fronts, [self.NOTE, self.NOBODY, self.APP])
        self.assertEqual(active, [True, False, None])
        text = "\n".join(st.notes)
        for said in ("a, wait 2: THE MIDDLE OF THE SCREEN SHOWS notepad.exe (2), launcher.exe (1); this launcher's window at 1 of 3 looks",
                     "in front is notepad.exe (1), no window (1), mithnah.exe (1)", "notepad.exe/Notepad [256,192 512x384] (2)", "nothing (1)",
                     "the splash is the active window of its own thread: yes (1), no (1), not readable (1)"):
            self.assertIn(said, text)
        self.assertEqual(st.data["a_wait_2"]["in_middle"], 1)

    def test_the_new_stage_still_needs_the_splash_up_and_a_look(self):
        self.assertEqual(self.wait([self.NOTE, self.NOTE], ups=[True, False], recorded="b")[0].status, "fail")
        st, _ = self.wait([], recorded="b")
        self.assertEqual(st.status, "fail")
        self.assertIn("INCONCLUSIVE", st.checks[0][1])

    def test_a_late_look_is_not_recorded(self):
        _, seen = self.wait([self.NOTE, self.APP], recorded="a", late=1)
        self.assertEqual(seen, ([self.NOTE], [False]))

    def test_the_foreground_in_a_re_show(self):
        import acceptance

        def verdict(before, fronts, active=False):
            st, _ = self.step(lambda st: acceptance.check_front_not_taken(st, 7, 1, before, fronts, [False] * (len(fronts) - 1) + [active] * bool(fronts)))
            return st.status, "INCONCLUSIVE" in st.checks[0][1]
        self.assertEqual(verdict(self.NOTE, [self.NOTE, self.NOTE]), ("pass", False))
        self.assertEqual(verdict(self.APP, [self.NOBODY, self.NOTE]), ("pass", False), "the app in front was killed: Windows chooses the next")
        self.assertEqual(verdict(self.NOTE, [self.NOTE, self.OURS]), ("fail", False))
        self.assertEqual(verdict(self.NOTE, [self.NOTE, self.NOTE], active=True), ("fail", False), "Windows refused it the front, but it was shown the activating way")
        self.assertEqual(verdict(self.NOTE, [self.NOTE], active=None), ("fail", True), "not readable")
        self.assertEqual(verdict(self.NOTE, []), ("fail", True), "no look")
        self.assertEqual(verdict(self.NOBODY, [self.NOBODY]), ("fail", True), "a desktop that shows no foreground at all measures nothing")
        self.assertEqual(verdict(self.OURS, [self.OURS]), ("fail", True), "it was in front before the splash came back")

    def test_a_picture_counts_only_inside_the_wait(self):
        import acceptance
        for taken, inside, want in ((True, True, ("pass", False)), (True, False, ("fail", True)), (False, True, ("fail", True))):
            with mock.patch.object(acceptance.osx, "desktop_screenshot", lambda path: taken):
                st, _ = self.step(lambda st: acceptance.picture_in_wait(st, "x/y.png", lambda: inside))
            self.assertEqual((st.status, "INCONCLUSIVE" in st.checks[0][1]), want)

    def test_supervised(self):
        import acceptance
        ev = acceptance.ll.table.ev
        four = (ev("app.started") + "\n" + ev("app.failed") + " reason=crash code=1\n") * 4

        def verdict(log, running=True):
            proc = mock.Mock(poll=lambda: None if running else 0)
            with mock.patch.object(acceptance, "poll", lambda cond, seconds, step=0: cond()):
                return self.step(lambda st: acceptance.check_supervised(st, "a", proc, lambda: log, 4))[0].status
        self.assertEqual(verdict(four + ev("app.started")), "pass")
        self.assertEqual(verdict(four), "fail", "the last restart is missing")
        self.assertEqual(verdict(four + ev("app.started"), running=False), "fail", "the launcher ended")
        self.assertEqual(verdict(four.replace("reason=crash", "reason=hang", 1) + ev("app.started")), "fail", "not the failure this case makes")

    def test_the_foreign_window_must_be_where_the_case_needs_it(self):
        import acceptance

        def verdict(middle, front, topmost, need_front, is_topmost=True):
            w = acceptance.ForeignWindow("w", topmost)
            w.proc, w.hwnd = mock.Mock(pid=9, poll=lambda: None), 5
            with mock.patch.multiple(acceptance.osx, screen_size=lambda: (1024, 768), shown_at=lambda x, y: middle, foreground=lambda: front,
                                     is_topmost=lambda hwnd: is_topmost), mock.patch.object(acceptance, "poll", lambda cond, seconds, step=0: cond()):
                st, ok = self.step(lambda st: w.check_ready(st, "x", need_front))
            self.assertEqual(ok, st.status == "pass")
            self.assertEqual("INCONCLUSIVE" in st.checks[0][1], not ok)
            return ok
        self.assertTrue(verdict(self.NOTE, self.APP, True, False))
        self.assertFalse(verdict(self.APP, self.NOTE, True, False), "covered")
        self.assertFalse(verdict(self.NOTE, self.NOTE, True, False, is_topmost=False))
        self.assertTrue(verdict(self.NOTE, self.NOTE, False, True, is_topmost=False))
        self.assertFalse(verdict(self.NOTE, self.APP, False, True, is_topmost=False), "it does not hold the front")
        self.assertFalse(verdict(self.NOTE, self.NOTE, False, True, is_topmost=True), "the other case")

    def test_the_app_must_have_had_the_front_when_it_died(self):
        import acceptance

        def verdict(before, fronts):
            st, _ = self.step(lambda st: acceptance.check_front_not_taken(st, 7, 2, before, fronts, [False] * len(fronts), holder=self.APP[0]))
            return st.status, "INCONCLUSIVE" in st.checks[0][1]
        self.assertEqual(verdict(self.APP, [self.NOTE, self.NOTE]), ("pass", False))
        self.assertEqual(verdict(self.APP, [self.NOTE, self.OURS]), ("fail", False))
        self.assertEqual(verdict(self.NOTE, [self.NOTE]), ("fail", True), "not the case of a real wall")

    def test_a_launcher_the_stopper_cannot_stop_is_ended(self):
        import acceptance
        with tempfile.TemporaryDirectory() as tmp:
            for stop in (mock.Mock(side_effect=RuntimeError("the stopper hangs")), mock.Mock(return_value=None)):
                proc, foreign, killed = mock.Mock(pid=7, poll=lambda: None), mock.Mock(), []
                managers = mock.Mock(return_value=[99])
                with mock.patch.multiple(acceptance, start_launcher=lambda *a, **k: proc, stop_launcher=stop, log_of=lambda inst: ""), \
                        mock.patch.multiple(acceptance.osx, pids_of=managers, kill_pid=lambda pid, wine=False: killed.append(pid)), \
                        mock.patch.object(acceptance.ri, "wall_pids", lambda inst: [21]), mock.patch.object(acceptance.traceback, "print_exc", lambda: None):
                    st, _ = self.step(lambda st: acceptance._splash_case(mock.Mock(shots=tmp, wine=False), st, "a", tmp, tmp, [], foreign, lambda start, log, picture: start()))
                proc.kill.assert_called_once_with()
                foreign.close.assert_called_once_with(st)
                self.assertEqual(killed, [21], "the wall of the case, and no Task Manager: the stage opens none")
                self.assertEqual(st.status, "fail", "a launcher that had to be ended is said")

    def desk(self, front_in_wait, raise_in=None, app_comes_forward=True, active=False):
        """The whole stage over a faked desktop: a launcher (7), an app (21) and the foreign window (9). -> (step, [what was closed])."""
        import acceptance
        ev = acceptance.ll.table.ev
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        d = {"log": "", "splash": False, "launcher": None, "foreign": False, "front": self.APP, "case": 0}
        closed, shots = [], []

        def write(line):
            d["log"] += time.strftime("%Y-%m-%dT%H:%M:%S.000 ", time.gmtime()) + line + "\n"

        def popen(cmd, **kw):
            if "notepad" in cmd[0].lower():
                d["foreign"], d["front"] = True, self.NOTE
                return mock.Mock(pid=9, poll=lambda: None, kill=lambda: (closed.append("foreign"), d.update(foreign=False)))
            self.fail("nothing else is started here: %s" % cmd)

        def start(ctx, inst, data, extra, fast=False):
            self.assertFalse(fast, "real waits")
            self.assertIsNone(d["launcher"], "the launcher of the case before is still there")
            d.update(launcher=mock.Mock(pid=7, poll=lambda: None), case=d["case"] + 1, splash=d["case"] == 1)
            write(ev("app.started"))
            return d["launcher"]

        def stop(ctx, proc):
            closed.append("launcher")
            d.update(launcher=None, splash=False)
            return 0

        def watch(read_log, look, failures, timeout, during=None):
            if raise_in == d["case"]:
                raise RuntimeError("boom")
            write(ev("app.failed") + " reason=crash code=1")
            write(ev("backoff") + " ms=60000 failures=%d" % failures)
            before, d["front"], d["splash"] = d["front"], front_in_wait, True
            seen = [look()]
            if during:
                during()
            seen.append(look())
            d["front"], d["splash"] = before, d["case"] == 2
            write(ev("app.started"))
            return 60.0, seen
        ctx = mock.Mock(inst=os.path.join(tmp.name, "inst"), work=tmp.name, shots=tmp.name, wine=False)
        windows = lambda: [(21, "Mithnah", 3)] * (d["case"] == 1) + ([(7, "Mithnah", 1)] if d["splash"] else []) + ([(9, "x - Notepad", 5)] if d["foreign"] else [])  # noqa: E731
        with mock.patch.multiple(acceptance.osx, IS_WINDOWS=True, screen_size=lambda: (1024, 768), shown_at=lambda x, y: self.NOTE if d["foreign"] else self.OURS,
                                 foreground=lambda: d["front"], bring_to_front=lambda hwnd: d.update(front=self.APP) if app_comes_forward and hwnd == 3 else None, windows_above=lambda pid: [], visible_windows=windows, pids_of=lambda exe: [],
                                 made_active=lambda pid: active, place_window=lambda hwnd, rect, topmost: d.update(topmost=topmost), is_topmost=lambda hwnd: d["topmost"], click=lambda x, y: True,
                                 kill_pid=lambda pid, wine=False: None, desktop_screenshot=lambda path: shots.append(os.path.basename(path)) or True), \
                mock.patch.multiple(acceptance, start_launcher=start, stop_launcher=stop, watch_wait=watch, installed_ok=lambda ctx, st: True, log_of=lambda inst: d["log"],
                                    poll=lambda cond, seconds, step=0: cond()), \
                mock.patch.multiple(acceptance.ri, wall_pids=lambda inst: [21] if d["launcher"] else [], install=lambda name, files, version: os.path.join(tmp.name, name)), \
                mock.patch.object(acceptance.s, "version_files", lambda version, **kw: self.assertEqual(kw, {"mode": "crash"}) or {}), \
                mock.patch.object(acceptance.seed, "write", lambda data: None), mock.patch.object(acceptance.subprocess, "Popen", popen), \
                mock.patch.object(acceptance.time, "sleep", lambda s: None), mock.patch.object(acceptance.traceback, "print_exc", lambda: None):
            st, _ = self.step(lambda st: acceptance.step_splash_cases(ctx, st))
        self.assertFalse(d["foreign"], "the foreign window never stays")
        return st, closed, shots

    def test_the_stage_runs_to_its_end(self):
        st, closed, shots = self.desk(self.NOTE)
        self.assertEqual([t for ok, t in st.checks if not ok], [])
        self.assertEqual(closed, ["launcher", "foreign"] * 2)
        self.assertEqual(shots, ["splash-case-a-topmost.png", "splash-case-b-front-from-boot.png"])
        self.assertEqual({k for k in st.data if "wait" in k}, {"%s_wait_%d" % (c, n) for c in "ab" for n in (1, 2, 3, 4)})
        self.assertIn("boot", " ".join(st.notes))

    def test_a_splash_that_takes_the_front_fails_only_where_it_is_shown_again(self):
        st, _, _ = self.desk(self.OURS)
        bad = [t for ok, t in st.checks if not ok]
        self.assertEqual(len(bad), 4)
        self.assertTrue(all(t.startswith("a, wait ") for t in bad), bad)

    def test_a_splash_shown_the_activating_way_fails_though_windows_refuses_it_the_front(self):
        st, _, _ = self.desk(self.NOTE, active=True)
        bad = [t for ok, t in st.checks if not ok]
        self.assertEqual(len(bad), 4, bad)
        self.assertTrue(all(t.startswith("a, wait ") for t in bad), "in case b it is only recorded: %s" % bad)

    def test_an_app_that_does_not_come_forward_is_inconclusive(self):
        st, _, _ = self.desk(self.NOTE, app_comes_forward=False)
        bad = [t for ok, t in st.checks if not ok]
        self.assertEqual(len(bad), 3, bad)
        self.assertTrue(all("INCONCLUSIVE: a, wait %d" % n in t for n, t in zip((2, 3, 4), bad)), bad)

    def test_a_case_that_crashes_hides_nothing_and_leaves_nothing(self):
        for case in (1, 2):
            st, closed, shots = self.desk(self.NOTE, raise_in=case)
            self.assertEqual(st.status, "fail")
            self.assertEqual(closed, ["launcher", "foreign"] * 2)
            self.assertEqual(len(shots), 1, "the other case still ran")


class RestartedWallInFront(unittest.TestCase):
    """The stage `front`: what counts as the wall standing whole in front, F3 answered, and the splash fitting the screen."""
    APP = (21, "mithnah.exe")
    BAR = (4, "explorer.exe")

    def step(self, f):
        from lib import report
        st = report.Step("front", "")
        with mock.patch("builtins.print"):
            f(st)
        return st

    def desk(self, front, bar_rows=(), above=()):
        import acceptance
        at = lambda x, y: self.BAR if y in bar_rows else self.APP  # noqa: E731
        with mock.patch.multiple(acceptance.osx, foreground=lambda: front, shown_at=at, screen_size=lambda: (1366, 768), made_active=lambda pid: True,
                                 windows_above=lambda pid: None if above is None else list(above)), \
                mock.patch.object(acceptance, "poll", lambda cond, seconds, step=0: cond()):
            return [ok for ok, _ in self.step(lambda st: acceptance.check_whole_in_front(st, "x", 21)).checks]

    def test_in_front_and_whole(self):
        self.assertEqual(self.desk(self.APP), [True, True, True])
        self.assertEqual(self.desk(self.BAR, (766, 748)), [True, False, False], "seen on Windows 11: the taskbar has the keyboard and stands over the wall")
        self.assertEqual(self.desk(self.APP, (766,)), [True, True, False])
        self.assertEqual(self.desk((22, "mithnah.exe")), [True, False, True], "another process of that name is not this wall")
        self.assertEqual(self.desk(self.APP, above=["notepad.exe/Notepad [0,0 9x9]"]), [False, True, True], "seen on Windows 10: the wall has the keyboard, under a Notepad")
        self.assertEqual(self.desk(self.APP, above=None)[0], False, "no window of the wall at all")

    def test_f3(self):
        import acceptance

        def run(shares):
            keys, left = [], iter(shares)
            with mock.patch.multiple(acceptance.osx, press_chord=lambda *vk: keys.append(vk), desktop_screenshot=lambda path: True), \
                    mock.patch.multiple(acceptance, changed_share=lambda a, b: next(left), app_to_front=lambda pid: keys.append("by hand")), \
                    mock.patch.object(acceptance.time, "sleep", lambda s: None):
                st = self.step(lambda st: acceptance.check_f3(mock.Mock(shots="x"), st, "x", 21))
            return st.status, "INCONCLUSIVE" in st.checks[0][1], keys
        f3 = (0x72,)
        self.assertEqual(run([0.8]), ("pass", False, [f3, f3]))
        self.assertEqual(run([0.01, 0.8]), ("fail", False, [f3, "by hand", f3, f3]))
        self.assertEqual(run([0.01, 0.01])[:2], ("fail", True), "a key that never does anything measures nothing")
        self.assertEqual(run([None])[:2], ("fail", True))

    def test_changed_share(self):
        import acceptance
        black, half = (4, 2, [[(0, 0, 0)] * 4] * 2), (4, 2, [[(0, 0, 0)] * 4, [(9, 9, 9)] * 4])
        pictures = {"a": black, "b": half, "c": (2, 2, [[(0, 0, 0)] * 2] * 2)}
        with mock.patch.object(acceptance.make_splash, "read_png", lambda p: pictures[p]):
            self.assertEqual([acceptance.changed_share("a", x) for x in "abc"], [0.0, 0.5, None])
        self.assertIsNone(acceptance.changed_share("no such file", "no such file"))

    def test_the_other_resolution(self):
        import acceptance
        modes = [(640, 480), (800, 600), (1024, 768), (1280, 720), (1280, 1024), (1920, 1080), (3840, 2160)]
        self.assertEqual(acceptance.other_mode(modes, (1024, 768)), (1920, 1080))
        self.assertEqual(acceptance.other_mode(modes, (3840, 2160)), (1920, 1080))
        self.assertIsNone(acceptance.other_mode([(1024, 768)], (1024, 768)))

    def test_the_splash_fits(self):
        import acceptance
        for rect, ok, told in (((0, 0, 1920, 1080), True, True), ((0, 0, 1024, 768), False, True), (None, False, False)):
            with mock.patch.multiple(acceptance.osx, screen_size=lambda: (1920, 1080), window_rect=lambda pid, r=rect: r), \
                    mock.patch.object(acceptance, "poll", lambda cond, seconds, step=0: cond()):
                st = self.step(lambda st: acceptance.check_splash_fits(st, "x", 7, 1))
            self.assertEqual((st.status == "pass", "INCONCLUSIVE" not in st.checks[0][1]), (ok, told))


class ScreenOfXvfb(unittest.TestCase):
    """lib/xwd.py: the Wine image has no screenshot program; Xvfb -fbdir keeps the screen in an xwd file (row 62)."""

    def xwd(self, rows, depth=24, pad=8):
        w, h, name = len(rows[0]), len(rows), b"Xvfb\0"
        line = w * 4 + pad
        head = struct.pack(">25I", 100 + len(name), 7, 2, depth, w, h, 0, 0, 32, 0, 32, 32, line, 4, 0xFF0000, 0xFF00, 0xFF, 8, 256, 2, w, h, 0, 0, 0)
        pixels = b"".join(b"".join(bytes((b, g, r, 0)) for r, g, b in row) + b"\xEE" * pad for row in rows)
        return head + name + b"\x11" * 24 + pixels

    def test_to_png(self):
        import make_splash
        from lib import xwd
        rows = [[(1, 2, 3), (4, 5, 6), (7, 8, 9)], [(0x0E, 0x3B, 0x2E), (255, 0, 0), (0, 0, 255)]]
        with tempfile.TemporaryDirectory() as d:
            src, png = os.path.join(d, "s"), os.path.join(d, "s.png")
            with open(src, "wb") as f:
                f.write(self.xwd(rows))
            xwd.to_png(src, png)
            self.assertEqual(make_splash.read_png(png), (3, 2, rows))

    def test_what_it_does_not_know_is_refused(self):
        from lib import xwd
        with tempfile.TemporaryDirectory() as d:
            for data in (b"", self.xwd([[(1, 2, 3)]], depth=16), self.xwd([[(1, 2, 3)]])[:-9]):
                src = os.path.join(d, "s")
                with open(src, "wb") as f:
                    f.write(data)
                with self.assertRaises(ValueError):
                    xwd.to_png(src, os.path.join(d, "s.png"))
                self.assertFalse(os.path.exists(os.path.join(d, "s.png")))

    def test_the_tree_for_wine_is_a_whole_installation(self):
        import acceptance
        import wine_splash
        with tempfile.TemporaryDirectory() as d, mock.patch.object(acceptance.s, "ARGS", None):
            exe = os.path.join(d, "x.exe")
            with open(exe, "wb") as f:
                f.write(b"MZ")
            root = wine_splash.crash_tree(exe, exe, d)
            self.assertTrue(os.path.exists(os.path.join(root, "launcher.exe")))
            self.assertEqual(acceptance.s.tree_version(os.path.join(root, "app")), "1.0.0")
            with open(os.path.join(root, "app", "fakeapp.ini")) as f:
                self.assertIn("mode=crash", f.read())

    def test_what_the_picture_shows(self):
        import acceptance
        import wine_splash
        bg, gold = acceptance.make_splash.BG, acceptance.make_splash.FG
        splash = [[bg] * 640 for _ in range(400)]
        splash[200][320] = gold
        for rows, want in (([[(0, 0, 0)] * 640] * 400, "NOT the splash"), ([[bg] * 640] * 400, "NOT the splash"), (splash, "the splash")):
            with mock.patch.object(acceptance.make_splash, "read_png", lambda path: (640, 400, rows)), \
                    mock.patch.object(acceptance, "words_on_the_splash", lambda path: "retry"):
                said = wine_splash.describe_splash("x.png")
            self.assertTrue(said.startswith(want), said)
            self.assertIn("retry", said)


class Builds(unittest.TestCase):
    """Ruling 135: every stage runs on exactly one build; the four acceptance switches are the acceptance build's."""

    def test_every_stage_has_one_build(self):
        import acceptance
        b = hooks.load_contract()["builds"]
        stages = set(acceptance.ALL_STEPS) | {"soak-a", "soak-b"}
        self.assertEqual(set(b["shipped"]) | set(b["acceptance"]), stages)
        self.assertEqual(set(b["shipped"]) & set(b["acceptance"]), set())
        for st in acceptance.ALL_STEPS:
            self.assertEqual(acceptance.build_of(st), "acceptance" if st in b["acceptance"] else "shipped")

    def test_the_ruling_135_split(self):
        b = hooks.load_contract()["builds"]
        self.assertEqual(set(b["acceptance"]), {"usb-full", "feed-delta", "bad-version", "mid-apply", "unarmed", "soak-a"})
        for st in ("install", "ten-minutes", "kill-hang", "splash-cases", "front", "no-firewall", "soak-b"):
            self.assertIn(st, b["shipped"])

    def test_only_test_hooks_is_in_the_shipped_exe(self):
        sw = hooks.load_contract()["switches"]
        self.assertEqual([k for k, v in sw.items() if v["build"] == "shipped"], ["test_hooks"])
        self.assertEqual(sorted(k for k, v in sw.items() if v["build"] == "acceptance"), ["clock_speed", "update_feed", "update_pub", "usb_dir"])


class InstallRecord(unittest.TestCase):
    def test_firewall_value_is_replaced_added_and_the_other_lines_kept(self):
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "install-info.ini"), "wb") as f:
                f.write(b"[install]\r\nversion=1.2.3\r\nfirewall=skipped\r\n[other]\r\nfirewall=nope\r\n")
            self.assertEqual(install_info.read_firewall(d), "skipped")
            install_info.set_firewall(d, "ok")
            self.assertEqual(install_info.read_firewall(d), "ok")
            text = open(os.path.join(d, "install-info.ini"), "rb").read().decode("utf-8")
            self.assertIn("version=1.2.3", text)
            self.assertIn("[other]\r\nfirewall=nope", text)       # another section is not touched
            self.assertEqual(text.count("firewall=ok"), 1)
            install_info.set_firewall(d, "skipped")
            self.assertEqual(install_info.read_firewall(d), "skipped")

    def test_a_missing_file_or_section_is_created(self):
        with tempfile.TemporaryDirectory() as d:
            self.assertIsNone(install_info.read_firewall(d))
            install_info.set_firewall(d, "ok")
            self.assertEqual(install_info.read_firewall(d), "ok")
            with open(os.path.join(d, "install-info.ini"), "wb") as f:
                f.write(b"[install]\r\nversion=1\r\n")
            install_info.set_firewall(d, "ok")
            self.assertEqual(install_info.read_firewall(d), "ok")


class PairingUi(unittest.TestCase):
    def test_the_click_points_follow_the_layout_code(self):
        (bx, by), (rx, ry) = pairing_ui.menu_click_points(1920, 1080, 7, 4)
        self.assertEqual((bx, by), (24 + 140, 1080 - 96 - 24 + 48))             # unit 1
        row_h, panel_h = 110, 7 * 110 + 24
        top = 1080 - panel_h - 24 - 110
        self.assertEqual((rx, ry), (24 + 340, top + 12 + 4 * 110 + 55))
        for w, h in ((1024, 576), (1280, 720)):
            (bx, by), (rx, ry) = pairing_ui.menu_click_points(w, h)
            self.assertTrue(0 < bx < w and 0 < by < h and 0 < rx < w and 0 < ry < h, (w, h))

    def test_the_menu_is_clicked_then_the_row_and_the_next_layout_is_tried(self):
        with tempfile.TemporaryDirectory() as d:
            pf = os.path.join(d, "test-pairing.json")
            clicks = []

            def click(x, y):
                clicks.append((round(x), round(y)))
                if len(clicks) == 4:               # the second layout's row click opens the screen
                    open(pf, "w").write("{}")
            esc = []
            got = pairing_ui.open_pairing((100, 50, 1024, 576), click, pf, lambda: esc.append(1), wait_s=0.3)
            self.assertEqual(got, (6, 3))
            self.assertEqual(len(clicks), 4)
            self.assertEqual(len(esc), 2)           # the first layout failed: the menu was closed again
            self.assertTrue(all(c[0] >= 100 and c[1] >= 50 for c in clicks))

    def test_the_key_sequence_resets_the_selection_then_walks_to_the_row(self):
        self.assertEqual(pairing_ui.key_sequence(7, 4), ["Escape"] * 3 + ["F2"] + ["Up"] * 7 + ["Down"] * 4 + ["Return"])
        self.assertEqual(pairing_ui.key_sequence(6, 3)[-4:], ["Down", "Down", "Down", "Return"])
        self.assertEqual(pairing_ui.key_sequence(7, 4, clear=0)[0], "F2")

    def test_keys_are_tried_first_and_no_click_is_made_when_they_work(self):
        with tempfile.TemporaryDirectory() as d:
            pf = os.path.join(d, "test-pairing.json")
            keys, clicks = [], []
            sel = {"open": False, "i": 0}

            def press(name):                     # a model of the menu: 6 rows, selection kept between openings
                keys.append(name)
                if name == "Escape":
                    sel["open"] = False
                elif name == "F2":
                    sel["open"] = True
                elif name == "Up":
                    sel["i"] = max(0, sel["i"] - 1)
                elif name == "Down":
                    sel["i"] = min(5, sel["i"] + 1)
                elif name == "Return" and sel["open"] and sel["i"] == 3:
                    open(pf, "w").write("{}")
            with mock.patch.object(pairing_ui.time, "sleep", lambda s: None):
                got = pairing_ui.open_pairing((0, 0, 1024, 576), lambda x, y: clicks.append((x, y)), pf, lambda: keys.append("Esc"), wait_s=0.01, press=press)
            self.assertEqual(got, (6, 3))
            self.assertEqual(clicks, [])
            self.assertEqual(keys.count("F2"), 2)          # the 7-row attempt landed on another row, then the 6-row attempt worked

    def test_clicks_follow_when_the_keys_open_nothing(self):
        with tempfile.TemporaryDirectory() as d:
            pf = os.path.join(d, "test-pairing.json")
            clicks = []

            def click(x, y):
                clicks.append((x, y))
                if len(clicks) == 2:
                    open(pf, "w").write("{}")
            with mock.patch.object(pairing_ui.time, "sleep", lambda s: None):
                got = pairing_ui.open_pairing((0, 0, 1024, 576), click, pf, lambda: None, wait_s=0.01, press=lambda n: None)
            self.assertEqual(got, (7, 4))
            self.assertEqual(len(clicks), 2)


class WaitForDisplay(unittest.TestCase):
    def test_returns_once_the_display_answers(self):
        answers = iter([1, 1, 0])
        with mock.patch.object(osx.time, "sleep", lambda s: None):
            self.assertTrue(osx.wait_for_display(timeout=30, runner=lambda: next(answers)))

    def test_gives_up_after_the_timeout(self):
        calls = []
        with mock.patch.object(osx.time, "sleep", lambda s: None), mock.patch.object(osx.time, "monotonic", side_effect=[0, 1, 2, 100, 100]):
            self.assertFalse(osx.wait_for_display(timeout=5, runner=lambda: calls.append(1) or 1))
        self.assertGreaterEqual(len(calls), 2)

    def test_a_missing_xdotool_is_not_a_crash(self):
        def boom():
            raise FileNotFoundError("xdotool")
        with mock.patch.object(osx.time, "sleep", lambda s: None), mock.patch.object(osx.time, "monotonic", side_effect=[0, 100]):
            self.assertFalse(osx.wait_for_display(timeout=5, runner=boom))


class KeepPhone(unittest.TestCase):
    """tests/soak/soak_a.py keep_phone: pings answered by reading, a lost or out-of-step connection re-opened and counted."""

    @classmethod
    def setUpClass(cls):
        import importlib.util
        spec = importlib.util.spec_from_file_location("soak_a_under_test", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "soak", "soak_a.py"))
        cls.soak = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.soak)

    class FakePhone:
        def __init__(self, drain_error=None, closed=None):
            self.drain_error, self.closed, self.pushes = drain_error, closed, [1, 2]
            self.host, self.port, self.device_token = "127.0.0.1", 1, "tok"

        def drain(self, seconds):
            if self.drain_error:
                raise self.drain_error

        def close(self):
            pass

    def run_keep(self, ph, resume_ok=True):
        state, problems = {"reconnects": 0}, []
        new = self.FakePhone()
        new.resume = (lambda t: None) if resume_ok else (lambda t: (_ for _ in ()).throw(RuntimeError("refused")))
        with mock.patch.object(self.soak.phone, "Phone", lambda host, port: new), contextlib.redirect_stdout(io.StringIO()):
            got = self.soak.keep_phone(ph, state, problems)
        return got, new, state, problems

    def test_a_healthy_connection_is_kept_and_its_pushes_dropped(self):
        ph = self.FakePhone()
        got, _, state, problems = self.run_keep(ph)
        self.assertIs(got, ph)
        self.assertEqual((state["reconnects"], problems, ph.pushes), (0, [], []))

    def test_a_closed_connection_a_broken_pipe_and_a_cut_frame_are_each_re_opened_and_counted(self):
        for ph in (self.FakePhone(closed=1006), self.FakePhone(drain_error=BrokenPipeError()), self.FakePhone(drain_error=ValueError("cut frame")),
                   self.FakePhone(drain_error=self.soak.phone.PhoneError("closed"))):
            got, new, state, problems = self.run_keep(ph)
            self.assertIs(got, new)
            self.assertEqual((state["reconnects"], problems), (1, []))

    def test_a_connection_that_cannot_be_re_opened_is_a_verdict_line_not_a_traceback(self):
        got, _, state, problems = self.run_keep(self.FakePhone(drain_error=ValueError("x")), resume_ok=False)
        self.assertIs(got, False)
        self.assertEqual(state["reconnects"], 0)
        self.assertTrue(problems and "could not be kept connected" in problems[0])


if __name__ == "__main__":
    unittest.main()
