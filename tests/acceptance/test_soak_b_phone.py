"""tests/soak/soak_b.py: the scripted phone reads between its cycles (pings answered), re-opens a dropped connection with the device token at most
MAX_RESUMES times, counts what that cost, and the verdict does not accept `phone=running` alone (ruling 245-248)."""
import contextlib
import importlib.util
import io
import os
import socket
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))


class FakePhone:
    """Stands for lib.phone.Phone. `script`: what request() does, one entry per call: a reply dict or an exception to raise."""

    def __init__(self, script=None, drain_script=None, closed=None):
        self.script = list(script or [])
        self.drain_script = list(drain_script or [])
        self.closed = closed
        self.pushes = [1, 2, 3]
        self.device_token = "tok"
        self.requests = []
        self.drains = []
        self.resumed_with = None
        self.was_closed = False

    def pair_by_code(self, code):
        pass

    def resume(self, token):
        self.resumed_with = token

    def request(self, type_, payload=None, timeout=None):
        self.requests.append(type_)
        r = self.script.pop(0) if self.script else {"type": "ack", "payload": {}}
        if isinstance(r, BaseException):
            raise r
        return r

    def drain(self, seconds=0.3):
        self.drains.append(seconds)
        r = self.drain_script.pop(0) if self.drain_script else None
        if isinstance(r, BaseException):
            raise r
        return []

    def close(self):
        self.was_closed = True


class SoakBPhone(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("soak_b_under_test", os.path.join(HERE, "..", "soak", "soak_b.py"))
        cls.soak = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.soak)

    def commander(self, first, *later):
        """A Commander on `first`; every connection it opens afterwards is the next of `later`."""
        queue = [first] + list(later)
        patch = mock.patch.object(self.soak.phone, "Phone", lambda host, port: queue.pop(0))
        patch.start()
        self.addCleanup(patch.stop)
        return self.soak.Commander("127.0.0.1", 1, "123456")

    def test_a_dropped_connection_in_a_cycle_is_resumed_once_and_the_command_counts_as_lost(self):
        first = FakePhone(script=[{"type": "library.result", "payload": {"items": []}}, ConnectionAbortedError(10053, "aborted")])
        second = FakePhone()
        c = self.commander(first, second)
        c.minute = 7
        c.cmd("slideshow.next")                                    # dropped
        self.assertEqual((len(c.resumes), c.lost, len(c.errors), c.sent), (1, 1, 1, 1))
        self.assertEqual((c.resumes[0]["minute"], c.resumes[0]["lost"]), (7, 1))
        self.assertIn("aborted", c.resumes[0]["error"])
        self.assertEqual(second.resumed_with, "tok")               # with the token kept from the pairing
        self.assertIs(c.ph, second)
        self.assertTrue(first.was_closed)
        c.cmd("slideshow.next")                                    # the next command goes out on the new connection
        self.assertEqual((second.requests, c.sent, c.lost), (["slideshow.next"], 2, 1))

    def test_the_fourth_drop_of_a_run_fails_it(self):
        drop = ConnectionResetError(10054, "reset")
        phones = [FakePhone(script=[{"type": "library.result", "payload": {"items": []}}, drop])] + [FakePhone(script=[drop]) for _ in range(self.soak.MAX_RESUMES)]
        c = self.commander(*phones)
        for n in range(self.soak.MAX_RESUMES):
            c.cmd("state.get")
            self.assertEqual(len(c.resumes), n + 1)
        with self.assertRaises(self.soak.PhoneLost) as cm:
            c.cmd("state.get")
        self.assertIn("%dth time" % (self.soak.MAX_RESUMES + 1), str(cm.exception))
        self.assertEqual(len(c.resumes), self.soak.MAX_RESUMES)

    def test_a_resume_the_wall_refuses_fails_the_run(self):
        first = FakePhone(script=[{"type": "library.result", "payload": {"items": []}}, BrokenPipeError()])
        second = FakePhone()
        second.resume = lambda token: (_ for _ in ()).throw(self.soak.phone.PhoneError("resume refused"))
        c = self.commander(first, second)
        with self.assertRaises(self.soak.PhoneLost) as cm:
            c.cmd("state.get")
        self.assertIn("refused", str(cm.exception))

    def test_a_slow_reply_is_an_error_but_not_a_resume(self):
        first = FakePhone(script=[{"type": "library.result", "payload": {"items": []}}, socket.timeout("timed out")])
        c = self.commander(first)
        c.cmd("state.get")
        self.assertEqual((len(c.resumes), c.lost, len(c.errors)), (0, 0, 1))
        self.assertIs(c.ph, first)

    def test_idle_reads_in_slices_and_drops_the_pushes(self):
        first = FakePhone(script=[{"type": "library.result", "payload": {"items": []}}])
        c = self.commander(first)
        clock = {"t": 100.0}
        first.drain = lambda seconds=0.3: clock.__setitem__("t", clock["t"] + seconds) or first.drains.append(seconds) or []
        with mock.patch.object(self.soak.time, "monotonic", lambda: clock["t"]):
            c.idle_until(112.0)
        self.assertEqual(first.drains, [5.0, 5.0, 2.0])             # slices of DRAIN_SLICE_S, the last one the rest
        self.assertEqual(first.pushes, [])
        self.assertEqual(c.resumes, [])

    def test_a_drop_while_idle_is_a_resume_that_costs_no_command(self):
        first = FakePhone(script=[{"type": "library.result", "payload": {"items": []}}], drain_script=[self.soak.phone.PhoneError("closed by the wall (1006)")])
        second = FakePhone()
        c = self.commander(first, second)
        c.minute = 3
        clock = {"t": 0.0}
        second.drain = lambda seconds=0.3: clock.__setitem__("t", clock["t"] + seconds) or []
        with mock.patch.object(self.soak.time, "monotonic", lambda: clock["t"]):
            c.idle_until(6.0)
        self.assertEqual((len(c.resumes), c.lost, c.resumes[0]["minute"]), (1, 0, 3))
        self.assertIs(c.ph, second)

    # -- the verdict -----------------------------------------------------------------------------------------------------------------------
    def run_cycles(self, starts, errors=0, lost=0, resumes=0, sent=None):
        c = self.commander(FakePhone(script=[{"type": "library.result", "payload": {"items": []}}]))
        c.cycle_starts = list(starts)
        c.cycles_done = len(starts)
        c.sent = self.soak.CMDS_PER_CYCLE * len(starts) if sent is None else sent
        c.errors = ["e"] * errors
        c.lost = lost
        c.resumes = [{"minute": 1, "error": "x", "lost": 0}] * resumes
        return c

    def verdict(self, c, run_s):
        return self.soak.phone_verdict(c, run_s)

    def test_a_healthy_run_passes_every_phone_check(self):
        c = self.run_cycles([120 + 70 * i for i in range(250)])
        v = self.verdict(c, 120 + 70 * 250 + 20)
        self.assertEqual(len(v), 4)
        self.assertTrue(all(ok for ok, _ in v), v)

    def test_phone_running_alone_is_not_enough(self):
        # the phone stopped cycling an hour before the end: no error at all, and still a failure
        c = self.run_cycles([120 + 70 * i for i in range(50)])
        v = self.verdict(c, 5 * 3600)
        self.assertFalse(v[1][0], v[1][1])
        # no cycle ever ran
        c = self.run_cycles([])
        self.assertFalse(any(ok for ok, _ in self.verdict(c, 600)[:2]))

    def test_commands_must_rise_by_a_whole_cycle_each_time(self):
        c = self.run_cycles([120, 190, 260], sent=47)
        self.assertFalse(self.verdict(c, 300)[0][0])

    def test_errors_are_allowed_only_up_to_the_commands_lost_in_resumes(self):
        self.assertTrue(self.verdict(self.run_cycles([120, 190], errors=1, lost=1, resumes=1), 250)[2][0])
        self.assertFalse(self.verdict(self.run_cycles([120, 190], errors=2, lost=1, resumes=1), 250)[2][0])
        self.assertFalse(self.verdict(self.run_cycles([120, 190], errors=1), 250)[2][0])

    def test_more_than_three_resumes_fail_the_verdict(self):
        self.assertTrue(self.verdict(self.run_cycles([120, 190], resumes=3), 250)[3][0])
        self.assertFalse(self.verdict(self.run_cycles([120, 190], resumes=4), 250)[3][0])



class RecvKeepsItsTimeout(unittest.TestCase):
    """lib.phone.Phone.recv answers pings; pings that come faster than its timeout (the testhost's --fast: every 0.5 s) must not keep it waiting for
    ever (the ci step of ruling 249 hung 44 minutes on that)."""

    def test_fast_pings_do_not_hold_a_wait_open(self):
        import sys
        import threading
        import time
        sys.path.insert(0, HERE)
        from lib import phone
        a, b = socket.socketpair()
        stop = threading.Event()

        def pinger():
            while not stop.is_set():
                try:
                    b.sendall(phone.encode_frame(0x9, b"x", mask=False))
                except OSError:
                    return
                time.sleep(0.05)
        threading.Thread(target=pinger, daemon=True).start()
        ph = phone.Phone.__new__(phone.Phone)
        ph.sock, ph.timeout, ph.pushes, ph.snapshot, ph.closed = a, 10.0, [], None, None
        try:
            t0 = time.monotonic()
            with self.assertRaises(socket.timeout):
                ph.recv(timeout=0.5)
            self.assertLess(time.monotonic() - t0, 2.0)
            t0 = time.monotonic()
            ph.drain(0.5)                                     # the soak's idle reader: ends on time with pings all the way
            self.assertLess(time.monotonic() - t0, 2.0)
        finally:
            stop.set()
            a.close()
            b.close()


if __name__ == "__main__":
    unittest.main()
