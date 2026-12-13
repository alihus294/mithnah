"""CR-1 B1: one PC on the Wi-Fi connects over and over, faster than the server can accept. 400 clients in 4 processes do nothing else
while a paired phone keeps asking. The phone must get every answer within a second, the event loop must keep turning, and the objects of
dead connections must not pile up. Two rounds, because the operating system reports them differently: clients that close (FIN) and
clients that reset (RST). --slow-accept-us gives accept() the cost it has on Windows, so the storm wins the race on every machine.
Usage: accept_storm.py <remote-testhost> [--seconds 5] [--slow-us 1300]          Exit code 0 = passed."""
import argparse
import os
import socket
import struct
import subprocess
import sys
import threading
import time

from wsraw import Host

PROCESSES, THREADS = 4, 100
MAX_WAIT_S = 1.0
MAX_OBJECTS = 300  # 30 pending in Qt, 16 in the server's slice, at most 16 pre-auth connections, and what waits for deleteLater
MAX_GROWTH_KB = 64 * 1024
QUIET_S = 2.0         # no connection at all for this long once the storm is over
LEFT_TIMEOUT_S = 30.0  # SYN-ACK retransmits come 1, 3, 7, 15 s after the dropped ACK


def attack(port, number, kind, seconds):
    """The attacking process: prints how often it got through."""
    end = time.time() + seconds
    done = [0] * THREADS

    def run(i):
        while time.time() < end:
            s = socket.socket()
            try:
                s.settimeout(0.05)  # a full queue: give up and come again, instead of the system's own slow retries
                s.bind(("127.77.%d.%d" % (number, 1 + i % 60), 0))
                s.connect(("127.0.0.1", port))
                done[i] += 1
                if kind == "rst":
                    s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii" if os.name != "nt" else "hh", 1, 0))
            except OSError:
                pass
            finally:
                s.close()

    threads = [threading.Thread(target=run, args=(i,), daemon=True) for i in range(THREADS)]
    for t in threads:
        t.start()
    for t in threads:
        t.join()
    print(sum(done))


def storm(h, kind, seconds):
    problems, waits = [], []
    phone, _, _ = h.pair("127.3.0.1", "worker")
    phone.s.settimeout(60)
    stop = threading.Event()

    def ask():
        while not stop.is_set():
            start = time.time()
            try:
                r = phone.ask("state.get")
            except OSError as e:
                problems.append("the phone got %r" % e)
                return
            waits.append(time.time() - start)
            if r is None or r["type"] != "state.snapshot":
                problems.append("the phone got %s" % r)
                return
            time.sleep(0.15)

    before, rss = h.cmd("gauges.reset")["stats"], h.rss_kb()  # pairing has just written to the disk, which may take its time
    asking = threading.Thread(target=ask, daemon=True)
    asking.start()
    attackers = [subprocess.Popen([sys.executable, os.path.abspath(__file__), "--attack", str(h.port), str(n), kind, str(seconds)], stdout=subprocess.PIPE, text=True)
                 for n in range(PROCESSES)]
    knocks = sum(int(a.communicate(timeout=120)[0] or 0) for a in attackers)
    storm_end = h.cmd("status")["stats"]
    stop.set()
    asking.join(60)
    stats, after = storm_end, h.rss_kb()
    accepted = stats["accepted"] - before["accepted"]
    worst = max(waits) if waits else None
    if asking.is_alive() or len(waits) < seconds:
        problems.append("the phone got only %d answers" % len(waits))
    if worst is None or worst > MAX_WAIT_S:
        problems.append("the phone waited %s s" % (worst and round(worst, 2)))
    if stats["longestStallMs"] > MAX_WAIT_S * 1000:  # timers are served apart from sockets: the launcher's heartbeat hangs on one
        problems.append("timers stood still for %d ms" % stats["longestStallMs"])
    if stats["peakObjects"] > MAX_OBJECTS:
        problems.append("%d socket objects at once" % stats["peakObjects"])
    if rss and after and not h.sanitized and after - rss > MAX_GROWTH_KB:
        problems.append("memory grew by %d KiB" % (after - rss))
    # Windows reports a client that reset before accept() as an accept error, and the server then pauses: fewer get through.
    if knocks < (100 if kind == "fin" else 10) * seconds:
        problems.append("no storm: only %d connections" % knocks)
    print("%s  %s  knocks %d, accepted %d, phone answers %d, worst wait %s s, longestStallMs %d, acceptErrors %d, peakObjects %d, rss %s -> %s KiB" % (
        kind, "FAIL " + "; ".join(problems) if problems else "ok", knocks, accepted, len(waits), worst and round(worst, 3), stats["longestStallMs"],
        stats["acceptErrors"] - before["acceptErrors"], stats["peakObjects"], rss, after), flush=True)
    phone.close()
    # Nothing may be left stranded: the storm is over, so a new phone gets in at once and the old connections are gone.
    h.cmd("device.revokeAll")
    late, _, _ = h.pair("127.3.0.2", "late")
    late.close()
    h.cmd("device.revokeAll")
    # The count is of accepted connections only. A client whose final ACK the kernel dropped while the queue was full (Linux,
    # tcp_abort_on_overflow=0) is completed by a SYN-ACK retransmit seconds later and only then accepted, after the storm and after the late
    # phone. So one zero proves nothing: the server must reach zero and stay there for QUIET_S. A stranded connection never lets it.
    end, quiet_since, left, blips = time.time() + LEFT_TIMEOUT_S, None, None, 0
    while time.time() < end:
        left = h.cmd("status")["connections"]
        now = time.time()
        if left:
            if quiet_since is not None:
                blips += 1
            quiet_since = None
        elif quiet_since is None:
            quiet_since = now
        elif now - quiet_since >= QUIET_S:
            break
        time.sleep(0.05)
    if left or quiet_since is None or time.time() - quiet_since < QUIET_S:
        print("%s  FAIL %d connections are left (no %.0f s without one within %.0f s)" % (kind, left or 0, QUIET_S, LEFT_TIMEOUT_S))
        return False
    print("%s  ok  none left (%d late arrivals closed)" % (kind, blips), flush=True)
    return not problems


def main():
    args = argparse.ArgumentParser()
    args.add_argument("testhost")
    args.add_argument("--seconds", type=float, default=5)
    args.add_argument("--slow-us", type=int, default=1300)
    a = args.parse_args()
    h = Host(a.testhost, "--fast", "--slow-accept-us", str(a.slow_us))
    try:
        good = [storm(h, kind, a.seconds) for kind in ("fin", "rst")]
    finally:
        rc, bad = h.stop()
    print("accept storm: %s, exit code %s, %d sanitizer lines" % ("ok" if all(good) else "FAILED", rc, len(bad)))
    if bad:
        print("".join(h.log[:80]))
    return 0 if all(good) and rc == 0 and not bad else 1


if __name__ == "__main__":
    if sys.argv[1:2] == ["--attack"]:
        attack(int(sys.argv[2]), int(sys.argv[3]), sys.argv[4], float(sys.argv[5]))
    else:
        sys.exit(main())
