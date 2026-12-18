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


class CityDiagnostics(unittest.TestCase):
    """The diagnostic of 1.0.2 (rulings 498-503): the wall's log line about the city list read, the CPU spinner inside the job, the uncapped cold pass."""

    class FakeProbe:
        interval = 0.125

        def __init__(self, stamps, error=None):
            self.stamps, self.error = stamps, error

    def test_city_list_reads_come_from_the_wall_logs_oldest_first(self):
        import acceptance
        with tempfile.TemporaryDirectory() as d:
            os.makedirs(os.path.join(d, "logs"))
            with open(os.path.join(d, "logs", "mithnah.log"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T10:00:05.100Z INFO  mithnah.phone event=city.list result=ready ms=983 cpu_ms=120\n"
                        "2026-12-20T10:00:00.000Z INFO  mithnah.config event=config.write result=ok bytes=1\n"
                        "2026-12-20T10:00:06.000Z WARN  mithnah.phone city list: city.read_failed\n")
            with open(os.path.join(d, "logs", "mithnah.1.log"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T09:00:05.100Z INFO  mithnah.phone event=city.list result=ready ms=1078 cpu_ms=-1\n")
            with open(os.path.join(d, "logs", "other.txt"), "w", encoding="utf-8") as f:
                f.write("2026-12-20T11:00:00.000Z INFO  mithnah.phone event=city.list result=ready ms=1 cpu_ms=1\n")
            self.assertEqual(acceptance.city_list_reads(d), [("2026-12-20T09:00:05.100Z", 1078, -1), ("2026-12-20T10:00:05.100Z", 983, 120)])
            self.assertEqual(acceptance.city_list_reads(os.path.join(d, "nothing")), [])

    def test_the_reads_sentence(self):
        import acceptance
        self.assertIn("no 'event=city.list", acceptance._reads_text([]))
        self.assertEqual(acceptance._reads_text([("t", 983, 120), ("u", 900, -1)]), "983 ms wall clock, 120 ms CPU; 900 ms wall clock")

    def test_the_spinner_burns_the_cpu_time_asked_and_reports_its_clock(self):
        with tempfile.TemporaryDirectory() as d:
            script, done = os.path.join(d, "spin.py"), os.path.join(d, "done.json")
            import acceptance
            with open(script, "w", encoding="utf-8") as f:
                f.write(acceptance.SPIN_SCRIPT)
            subprocess.run([sys.executable, script, "100", done], check=True, timeout=30)
            r = json.load(open(done, encoding="utf-8"))
            self.assertGreaterEqual(r["spin_cpu_ms"], 100)
            self.assertLess(r["spin_cpu_ms"], 400)
            self.assertGreaterEqual(r["end"] - r["start"], 0.09)
            self.assertFalse(os.path.exists(done + ".tmp"))

    def test_the_spin_request_is_a_two_line_file_a_servicer_turns_into_a_process(self):
        import acceptance
        import shlex
        with tempfile.TemporaryDirectory() as d:
            request = os.path.join(d, "weak.spin")
            seen = {}

            def servicer():   # what capped-run.ps1 does with the file: read, delete, start the program in its job
                end = time.time() + 20
                while time.time() < end and not os.path.exists(request):
                    time.sleep(0.02)
                lines = open(request, encoding="ascii").read().splitlines()
                os.remove(request)
                seen["lines"] = lines
                # the argument line is a Windows command line (list2cmdline), as AddProcess passes it to CreateProcess; shlex would eat its backslashes
                cmd = '"%s" %s' % (lines[0], lines[1]) if os.name == "nt" else [lines[0]] + shlex.split(lines[1])
                subprocess.run(cmd, check=True, timeout=30)

            t = threading.Thread(target=servicer)
            t.start()
            r = acceptance.request_spin_in_job(d, request, 50, wait_s=30)
            t.join()
            self.assertIsNotNone(r)
            self.assertGreaterEqual(r["spin_cpu_ms"], 50)
            self.assertEqual(len(seen["lines"]), 2)
            self.assertEqual(seen["lines"][0], sys.executable)
            self.assertTrue(seen["lines"][1].endswith("spin.done.json") or seen["lines"][1].endswith('spin.done.json"'))
            self.assertFalse(os.path.exists(request + ".tmp"))

    def test_no_servicer_means_none_after_the_wait(self):
        import acceptance
        with tempfile.TemporaryDirectory() as d:
            self.assertIsNone(acceptance.request_spin_in_job(d, os.path.join(d, "weak.spin"), 50, wait_s=0.3))

    def test_the_cap_control_finds_the_silence_around_the_spin(self):
        import acceptance
        # asked every 125 ms, answered at once, except that nothing is answered between 0.75 s and 1.75 s (the spin runs 0.8 s to 1.6 s)
        stamps = [(t / 8, t / 8 + 0.002) for t in range(0, 7)] + [(1.75, 1.752)] + [(1.75 + i / 8, 1.752 + i / 8) for i in range(1, 6)]
        spin = {"start": 0.8, "end": 1.6, "spin_cpu_ms": 101, "process_cpu_ms": 140}
        c = acceptance.cap_control_summary(self.FakeProbe(stamps), spin, 0.0, 2.4)
        self.assertEqual(c["spin"], {"start_ms": 800, "end_ms": 1600, "wall_ms": 800, "cpu_ms": 101, "process_cpu_ms": 140})
        self.assertEqual(c["gap_ms_around_spin"], round((1.752 - 0.752 - 0.125) * 1000))
        self.assertEqual(c["gap_ms_whole_window"], c["gap_ms_around_spin"])
        self.assertEqual(c["stamps_ms_after_window_start"][0], [0, 2])
        json.dumps(c)   # the artifact

    def test_the_cap_control_without_a_spin_has_no_gap_around_it(self):
        import acceptance
        c = acceptance.cap_control_summary(self.FakeProbe([(t / 8, t / 8 + 0.002) for t in range(0, 17)]), None, 0.0, 2.0)
        self.assertIsNone(c["spin"])
        self.assertIsNone(c["gap_ms_around_spin"])
        self.assertLessEqual(c["gap_ms_whole_window"], 10)

    def test_a_cold_pass_that_finds_no_connection_returns_none(self):
        import acceptance
        with mock.patch.object(acceptance, "_cold_connections", return_value=None) as cc:
            self.assertIsNone(acceptance._cold_search_pass("127.0.0.1", 3100, "tok", connect_s=7))
        cc.assert_called_once_with("127.0.0.1", 3100, "tok", 7)

    def test_the_cold_data_is_json(self):
        import acceptance
        probe = self.FakeProbe([(0.0, 0.002), (0.125, 0.127)])
        probe.interval = 0.125
        r = {"search_ms": 2004, "busy": [2], "busy_at": 1.1, "probe": probe, "w0": 0.0, "w1": 2.0, "s0": 0.1}
        d = acceptance._cold_data(r, {"measured": True})
        self.assertEqual((d["city_search_ms"], d["busy_shown"], d["busy_retry_after_sec"], d["search_sent_at_ms"], d["window_ms"]), (2004, 1, [2], 100, [0, 2000]))
        json.dumps(d)

    def test_the_diagnostics_never_touch_the_hard_gates(self):
        import acceptance
        import inspect
        src = inspect.getsource(acceptance.step_city_weak)
        # the capped cold pass keeps its gates; the uncapped pass and the control are reported through notes and st.data only
        self.assertIn("_report_window(st, \"cold pass\", probe2, w0, w1, r[\"busy_at\"], True)", src)
        self.assertIn("r[\"busy_at\"], False)", src)
        self.assertIn('st.data["city_cold_uncapped"]', src)
        self.assertIn("diag_cap_control(", src)
        self.assertIn("cold_ms <= 5000", src)
        self.assertIn("len(busyc) <= 2", src)


def citycheck_judge(probe):
    from lib import citycheck
    end = probe.stamps[-1][0] + 1.0 if probe.stamps else 1.0
    return citycheck.judge_window(probe.stamps, 0.0, end, probe.error)


class Steps(unittest.TestCase):
    def test_every_step_has_a_function_and_a_title(self):
        import acceptance
        self.assertEqual(set(acceptance.STEPS), set(acceptance.ALL_STEPS))
        self.assertEqual(set(acceptance.TITLES), set(acceptance.ALL_STEPS))
        for name in ("usb-full", "feed-delta", "ten-minutes", "mid-apply", "unarmed", "bad-version", "kill-hang", "no-firewall", "screens", "city-weak", "mup-check"):
            self.assertIn(name, acceptance.ALL_STEPS)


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
        for st in ("install", "ten-minutes", "kill-hang", "no-firewall", "soak-b"):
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
