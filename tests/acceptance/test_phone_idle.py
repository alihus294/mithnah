"""A phone that is idle (rulings 245-248): the real server pings it and drops it when it neither answers nor sends anything for two ping intervals
(remote/server/connection.cpp onPing; limits.h pingIntervalMs 15000). lib/phone.py answers a ping only while it reads, so a scripted phone that sleeps
is dropped (soak B attempt 2: WinError 10053 at minute 2). Run against the REAL remote-testhost; also the reproduction of that failure.

Needs the testhost binary: set MITHNAH_TESTHOST to it (cmake --build <dir> --target remote-testhost); without it the tests are skipped, never passed.
The testhost's --fast shortens the ping interval to 0.5 s (a drop after 1 s of silence), so "idle 45 s at 15 s pings" is "idle 4 s at 0.5 s pings" here:
the same eight-fold margin over the drop time, in a fraction of the time. Every other limit stays the server's own (idleMs is 60000 either way)."""
import os
import sys
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "..", "integration", "remote"))
from lib import phone  # noqa: E402

EXE = os.environ.get("MITHNAH_TESTHOST", "")
IDLE_S = 4.0


@unittest.skipUnless(EXE and os.path.isfile(EXE), "MITHNAH_TESTHOST is not set to a built remote-testhost: the idle test is skipped here, CI runs it")
class IdlePhone(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        from wsraw import Host
        cls.host = Host(EXE, "--fast")

    @classmethod
    def tearDownClass(cls):
        cls.host.stop()

    def paired(self):
        p = self.host.cmd("status")["pairing"]
        if not p.get("open"):
            p = self.host.cmd("pairing.open")["pairing"]
        ph = phone.Phone("127.0.0.1", self.host.port)
        ph.pair_by_code(p["code"])
        return ph

    def test_a_phone_that_reads_while_idle_stays_connected(self):
        ph = self.paired()
        try:
            t0 = time.monotonic()
            ph.drain(IDLE_S)                                  # answers every ping, as a browser does
            self.assertGreaterEqual(time.monotonic() - t0, IDLE_S - 0.5)
            self.assertIsNone(ph.closed)
            r = ph.request("state.get", {})
            self.assertEqual(r.get("type"), "state.snapshot", r)
        finally:
            ph.close()

    def test_a_phone_that_sleeps_while_idle_is_dropped_and_a_resume_brings_it_back(self):
        ph = self.paired()
        token = ph.device_token
        try:
            time.sleep(IDLE_S)                                # nothing read, no pong: the server's intended behaviour
            with self.assertRaises((OSError, phone.PhoneError, ValueError)) as cm:
                ph.request("state.get", {}, timeout=3)
            # a drop, not a slow reply: a timeout (socket.timeout, or PhoneError 'no reply to ...') means the server kept the silent phone, and that must fail here
            e = cm.exception
            dropped = isinstance(e, ConnectionError) or (isinstance(e, phone.PhoneError) and (ph.closed is not None or "closed" in str(e)))
            self.assertTrue(dropped, "the silent phone was not dropped (%s: %s): the cause of ruling 245 is wrong" % (type(e).__name__, e))
        finally:
            ph.close()
        back = phone.Phone("127.0.0.1", self.host.port)       # what soak_b's Commander.resume does, with the token of the pairing
        try:
            back.resume(token)
            self.assertEqual(back.request("state.get", {}).get("type"), "state.snapshot")
        finally:
            back.close()


if __name__ == "__main__":
    unittest.main()
