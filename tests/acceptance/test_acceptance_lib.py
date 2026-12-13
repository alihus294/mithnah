"""Self-test of the acceptance library on any machine: the phone client against a fake wall that speaks the protocol (handshake with Host/Origin check, auth.pair by
code, commands, pushes), the capability probe, the report states, the seeded configuration against core/config/schema.cpp, and the step table."""
import json
import os
import re
import socket
import struct
import sys
import tempfile
import threading
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", ".."))
sys.path.insert(0, HERE)
from lib import hooks, phone, report, seed  # noqa: E402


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
        with tempfile.TemporaryDirectory() as d:
            r = report.Report(d)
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
            for s_ in (a, b, c, d_, e):
                r.end(s_)
            self.assertEqual((a.status, b.status, c.status, d_.status, e.status), ("pass", "waits", "fail", "skip", "skip"))
            self.assertEqual(r.counts(), {"pass": 1, "fail": 1, "waits": 1, "skip": 2})
            md = open(os.path.join(d, "acceptance.md"), encoding="utf-8").read()
            self.assertIn("WAITS FOR COMMIT 3", md)
            self.assertIn("**FAIL**", md)
            self.assertIn("**NOT RUN HERE**", md)
            self.assertEqual(json.load(open(os.path.join(d, "acceptance.json"), encoding="utf-8"))["counts"]["waits"], 1)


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


class Steps(unittest.TestCase):
    def test_every_step_has_a_function_and_a_title(self):
        import acceptance
        self.assertEqual(set(acceptance.STEPS), set(acceptance.ALL_STEPS))
        self.assertEqual(set(acceptance.TITLES), set(acceptance.ALL_STEPS))
        for name in ("usb-full", "feed-delta", "ten-minutes", "mid-apply", "unarmed", "bad-version", "kill-hang", "no-firewall", "screens", "city-weak", "mup-check"):
            self.assertIn(name, acceptance.ALL_STEPS)


if __name__ == "__main__":
    unittest.main()
