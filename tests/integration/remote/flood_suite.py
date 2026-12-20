"""The flood gate of README S15: pre-auth floods, 120 parallel auth attempts, non-readers and connection churn, all at once, with an
authenticated phone working through it and devices being revoked underneath. One server process for every run; after each run it must
answer, pair a phone and be back to the connections it had. Usage: flood_suite.py <remote-testhost> [--runs 20]
Exit code 0 = every run passed, clean exit (leak check included), no sanitizer report."""
import argparse
import os
import random
import socket
import sys
import threading
import time

from wsraw import Host, frame, msg, wait_until

NON_READERS = 2
PINGS_TRIES_MAX = 48  # tries one non-reader may need (rulings 376, 556): three times the largest of 10812 runs in 26 ci runs since 1.0.1, which was 16
PINGS_DEADLINE_S = 25.0  # a non-reader's own deadline: inside the 30 s the run waits for the first ping, before the victim is revoked


def flood(h, run, rnd):
    problems = []
    tally = dict.fromkeys(("idle", "auth", "churn", "garbage", "pings", "served", "knocks"), 0)
    lock = threading.Lock()

    def did(what):
        with lock:
            tally[what] += 1

    def quiet(fn):
        """Attackers may fail in any socket way; only the server's behaviour is judged."""
        def go(*a):
            try:
                fn(*a)
            except (OSError, AssertionError, ValueError):
                pass
        return go

    worker, _, _ = h.pair("127.3.0.1", "worker")
    victim, victim_id, victim_token = h.pair("127.3.0.2", "victim")
    right = h.cmd("status")["pairing"]["token"]
    stop = threading.Event()

    def knock(ip, data, **kw):
        """Upgrades and sends. The server evicts waiting connections while the others flood it: come back until let in. The pause grows and
        is random: 240 clients that all return after the same 20 ms keep each other out, and on a slow machine run out of tries."""
        for attempt in range(4000):
            did("knocks")
            try:
                w = h.ws(ip, **kw)
                w.send(data)
                return w
            except OSError:
                time.sleep(0.02 + 0.02 * min(attempt, 20) * rnd.random())
        raise OSError("never let in")

    @quiet
    def idle(i):  # head never finished, or upgraded and silent
        ip = "127.4.%d.1" % (i % 10)
        s = h.tcp(ip)
        if i % 3 == 0:
            s.sendall(b"GET / HTT")
        elif i % 3 == 1:
            s.sendall(h.upgrade_bytes())
        did("idle")
        stop.wait(1.0 + (i % 5) * 0.2)
        s.close()

    @quiet
    def auth(i):  # 120 at once from 40 addresses: wrong tokens, the right pair token many times, a revoked-while-used device token
        ip = "127.5.%d.1" % (i % 40)
        kind = i % 4
        if kind == 0:
            texts = [msg("auth.resume", {"deviceToken": "A" * 43})]
        elif kind == 1:
            texts = [msg("auth.pair", {"method": "qr", "pairToken": right, "deviceName": "flood"})]
        elif kind == 2:
            texts = [msg("auth.resume", {"deviceToken": victim_token})]
        else:
            texts = [msg("auth.pair", {"method": "code", "code": "%06d" % rnd.randrange(10**6), "deviceName": "flood"}), msg("state.get")]
        w = knock(ip, b"".join(frame(1, t) for t in texts))
        did("auth")
        w.recv()
        if i % 2:
            w.reset()
        else:
            w.close()

    @quiet
    def churn(i):  # cut the connection at every stage
        ip = "127.6.%d.1" % (i % 60)
        s = h.tcp(ip)
        up = h.upgrade_bytes()
        cut = rnd.randrange(len(up) + 60)
        s.sendall((up + frame(1, msg("auth.resume", {"deviceToken": "B" * 43})))[:cut] if i % 2 else up[:cut])
        if i % 3 == 0:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, __import__("struct").pack("ii" if os.name != "nt" else "hh", 1, 0))
        s.close()
        did("churn")

    @quiet
    def garbage(i):  # after the 101: random bytes, half frames, frames after a refused one
        data = bytes(rnd.randrange(256) for _ in range(rnd.randrange(1, 400)))
        w = knock("127.7.%d.1" % (i % 60), frame(1, "{") + frame(1, msg("state.get")) * 5 + data if i % 2 else data)
        did("garbage")
        if i % 3:
            w.recv()
        w.reset()

    ping_why = {}  # why a non-reader's try did not get in (ruling 364): reported when the flood did not get in
    ping_tries = {}  # tries per non-reader thread (ruling 376): printed on every run, a run fails above PINGS_TRIES_MAX
    # A thread that is not in when the victim is revoked stops on auth_failed: the bound covers it only until then (ruling 364 asks for one ping, not two).
    ping_in = {}     # whether that thread got its auth.ok

    def why(reason):
        with lock:
            ping_why[reason] = ping_why.get(reason, 0) + 1

    def pings(i):  # authenticated (auth.ok read), then never reads again
        """Ruling 364: before, each non-reader had ONE connection after its knock; when the server closed it before the first send (pre-auth
        eviction under the flood, or the victim's token resumed elsewhere), the thread ended with pings 0 and the run failed after the 30 s
        wait. Now it comes back until it is in: enough tries, a growing random pause, a deadline of its own inside that wait, and the
        reason of every failed try is kept for the report. Once a ping went out, a later close ends it, as before."""
        deadline = time.time() + PINGS_DEADLINE_S
        data = frame(9, "x" * 125) * 100
        attempt = 0
        while not stop.is_set() and time.time() < deadline:
            did("knocks")
            with lock:
                ping_tries[i] = ping_tries.get(i, 0) + 1
            sent = False
            w = None
            try:
                w = h.ws("127.8.0.%d" % (i + 1), rcvbuf=4096, timeout=3)
                w.send(frame(1, msg("auth.resume", {"deviceToken": victim_token})))
                r = w.recv()
                if r is None or r.get("type") != "auth.ok":
                    code = r and r.get("type") == "error" and r["payload"].get("code")
                    why("auth reply %s" % (code or (r and r.get("type")) or "none (close %s)" % w.code))
                    if code == "auth_failed":
                        return  # the victim was revoked: its token will never get in again
                    raise ConnectionError("not let in")
                ping_in[i] = True
                while not stop.is_set():
                    w.send(data)
                    sent = True
                    did("pings")
                return
            except (OSError, ValueError) as e:
                if sent:
                    return  # in, pinged, then cut off (replaced, or a non-reader the server let go): that is the server's right
                if not isinstance(e, ConnectionError) or str(e) != "not let in":
                    why(type(e).__name__)
            finally:
                if w is not None:
                    try:
                        w.reset()
                    except OSError:
                        pass
            attempt += 1
            time.sleep(0.02 + 0.02 * min(attempt, 20) * rnd.random())

    @quiet
    def served(i):  # asks for the page and leaves without reading it
        s = h.tcp("127.9.%d.1" % (i % 20), rcvbuf=2048)
        s.sendall(b"GET / HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n\r\n" % h.port)
        did("served")
        if i % 2:
            s.close()
        else:
            stop.wait(0.5)
            s.close()

    plan = [(idle, i) for i in range(60)] + [(auth, i) for i in range(120)] + [(churn, i) for i in range(300)] + [(garbage, i) for i in range(120)]
    plan += [(pings, i) for i in range(NON_READERS)] + [(served, i) for i in range(40)]
    rnd.shuffle(plan)
    threads = [threading.Thread(target=f, args=(i,), daemon=True) for f, i in plan]

    # The honest phone: every command must still be answered, in order, while all this goes on.
    answers = []

    def work():
        try:
            worker.ask("library.open", {"kind": "dua", "id": "kumayl"})
            while not stop.is_set():
                r = worker.ask(rnd.choice(["slideshow.next", "slideshow.prev", "state.get"]))
                answers.append(r and r["type"])
                if r is None:
                    return
                time.sleep(0.11)
        except OSError as e:
            answers.append(repr(e))

    phone = threading.Thread(target=work, daemon=True)
    phone.start()
    for t in threads:
        t.start()
    time.sleep(1.0)
    # The non-readers use the victim's token: on a slow machine they may still be knocking after a second, and would never get in once it is revoked.
    wait_until(lambda: tally["pings"], 30)
    h.cmd("device.revoke", id=victim_id)  # while its connections are busy
    for step in range(10):
        h.cmd("wall", do="next")
        h.cmd("clock.advance", ms=1500)  # buckets refill, so more gets through to the parsers
        time.sleep(0.1)
    wait_until(lambda: tally["auth"] >= 120 and tally["garbage"] >= 120, 60)
    stop.set()
    for t in threads:
        t.join(30)
    phone.join(30)
    if any(t.is_alive() for t in threads) or phone.is_alive():
        problems.append("a client thread hangs")
    if tally["auth"] < 120 or tally["garbage"] < 120 or not tally["pings"]:
        problems.append("the flood did not get in: %s; non-reader tries that did not get in: %s" % (tally, ping_why or "none"))
    if len(answers) < 5 or any(a not in ("ack", "state.snapshot") for a in answers):
        problems.append("the working phone got %s" % answers[-3:])
    victim.close()
    worker.close()
    h.cmd("device.revokeAll")
    if not wait_until(lambda: h.cmd("status")["connections"] == 0):
        problems.append("%d connections are left" % h.cmd("status")["connections"])
    if h.http(b"GET / HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n\r\n" % h.port, "127.3.0.3")[0] != 200:
        problems.append("the page is not served")
    w, _, _ = h.pair("127.3.0.4", "after")
    r = w.ask("tracker.open", {"rakahs": 3})
    if not r or r["type"] != "ack":
        problems.append("no answer after the flood: %s" % r)
    w.close()
    h.cmd("device.revokeAll")
    tries = [ping_tries.get(i, 0) for i in range(NON_READERS)]
    if max(tries) > PINGS_TRIES_MAX:
        problems.append("a non-reader needed %d tries, the limit is %d: %s" % (max(tries), PINGS_TRIES_MAX, ping_why or "no reason kept"))
    return problems, tally, len(answers), "max=%d spread=%d..%d threads=%s in=%d/%d" % (
        max(tries), min(tries), max(tries), tries, sum(1 for i in range(NON_READERS) if ping_in.get(i)), len(tries))


def main():
    args = argparse.ArgumentParser()
    args.add_argument("testhost")
    args.add_argument("--runs", type=int, default=20)
    args.add_argument("--seed", type=int, default=1)
    a = args.parse_args()
    h = Host(a.testhost, "--fast")
    failed = 0
    start = time.time()
    try:
        for run in range(1, a.runs + 1):
            try:
                problems, tally, answered, tries = flood(h, run, random.Random(a.seed * 1000 + run))
            except OSError as e:  # the control port is gone: the server died; its report follows below
                print("run %2d  FAIL %s" % (run, e))
                failed += 1
                break
            failed += bool(problems)
            stats = h.cmd("status")["stats"]
            print("run %2d  %s  clients %s  phone answers %d  rss %s KiB  total accepted %d, auth failures %d" % (
                run, "FAIL " + "; ".join(problems) if problems else "ok", tally, answered, h.rss_kb(), stats["accepted"], stats["authFailures"]), flush=True)
            print("        server totals %s" % {k: v for k, v in stats.items() if v}, flush=True)
            print("FLOOD-PINGS-TRIES: %s run=%d" % (tries, run), flush=True)  # ruling 376: stable line, grep for it
    finally:
        wait_until(lambda: h.p.poll() is not None, 5 if failed else 0)
        crashed = h.p.poll()
        rc, bad = h.stop()
    if crashed is not None:
        print("the server died: rc=%s" % crashed)
    print("flood: %d runs, %d failed, exit code %s, %d sanitizer lines, %.0f s" % (a.runs, failed, rc, len(bad), time.time() - start))
    if rc or bad:
        first = h.log.index(bad[0]) if bad else 0
        print("".join(h.log[first:first + 60]))
    return 1 if failed or rc or bad or crashed is not None else 0


if __name__ == "__main__":
    sys.exit(main())
