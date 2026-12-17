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
    """The pieces of the city-weak step that can run anywhere (plan 3 of 1.0.2): asking again after `busy`, and measuring how long the wall's thread
    could not answer."""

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
        import acceptance
        ok = {"type": "location.cities", "payload": {"items": [{"cityId": 1}]}}
        ph = self.Ph([self.busy(2), self.busy(3), ok])
        slept = []
        r, busy = acceptance.search_cities_retrying(ph, "q", 10, sleep=slept.append)
        self.assertEqual(r, ok)
        self.assertEqual(busy, [2, 3])
        self.assertEqual(slept, [2, 3])
        self.assertEqual([c[0] for c in ph.calls], ["location.searchCities"] * 3)
        self.assertEqual(ph.calls[0][1], {"query": "q", "limit": 10})

    def test_no_busy_means_one_request_and_nothing_slept(self):
        import acceptance
        ok = {"type": "location.cities", "payload": {"items": []}}
        slept = []
        r, busy = acceptance.search_cities_retrying(self.Ph([ok]), "q", sleep=slept.append)
        self.assertEqual((r, busy, slept), (ok, [], []))

    def test_other_errors_are_not_retried(self):
        import acceptance
        err = {"type": "error", "payload": {"code": "internal"}}
        ph = self.Ph([err])
        r, busy = acceptance.search_cities_retrying(ph, "q", sleep=lambda s: self.fail("slept"))
        self.assertEqual((r, busy, len(ph.calls)), (err, [], 1))

    def test_a_list_that_never_gets_ready_gives_up_with_the_last_busy(self):
        import acceptance
        now = [0.0]

        def sleep(s):
            now[0] += s
        ph = self.Ph([self.busy(2) for _ in range(50)])
        r, busy = acceptance.search_cities_retrying(ph, "q", wait_s=10, clock=lambda: now[0], sleep=sleep)
        self.assertEqual(r["payload"]["code"], "busy")
        self.assertEqual(len(busy), 6)   # t = 0, 2, 4, 6, 8, 10: the sixth is the last one asked

    def test_the_longest_stretch_without_an_answer_is_the_gap_between_two_answers_minus_the_interval(self):
        import acceptance
        # answers at 0.00, 0.02, 0.04, then nothing until 1.10 (a wall busy for a second), then regular again
        stamps = [(0.0, 0.00), (0.02, 0.02), (0.04, 0.04), (0.06, None), (0.08, 1.10), (1.12, 1.12), (1.14, 1.14)]
        self.assertEqual(acceptance.longest_unanswered_ms(stamps, 0.0, 1.2), round((1.10 - 0.04 - 0.02) * 1000))
        self.assertEqual(acceptance.longest_unanswered_ms(stamps, 0.0, 1.2), 1040)

    def test_a_regular_probe_shows_no_block_and_a_probe_without_answers_shows_none(self):
        import acceptance
        stamps = [(i * 0.03, i * 0.03 + 0.005) for i in range(100)]
        self.assertLessEqual(acceptance.longest_unanswered_ms(stamps, 0.5, 2.0), 20)
        self.assertEqual(acceptance.longest_unanswered_ms([], 0, 1), 0)
        self.assertEqual(acceptance.longest_unanswered_ms([(0.0, None), (0.1, None)], 0, 1), 0)

    def test_a_block_before_the_window_is_not_counted(self):
        import acceptance
        stamps = [(0.0, 0.0), (0.02, 3.0), (3.02, 3.02), (3.04, 3.04), (3.06, 3.06)]
        self.assertEqual(acceptance.longest_unanswered_ms(stamps, 3.5, 3.6), 0)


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
