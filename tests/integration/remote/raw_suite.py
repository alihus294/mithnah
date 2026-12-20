"""Malformed and hostile input against the real server over raw sockets (README S15; the cases of the Phase 0 spike, adapted to the
protocol). Usage: raw_suite.py <remote-testhost>. Exit code 0 = every check passed, the server exited cleanly, no sanitizer report."""
import itertools
import json
import os
import socket
import struct
import sys
import time

from wsraw import Host, frame, msg, wait_until

checks, failed = 0, []
_ip = itertools.count(1)


def new_ip():
    """A fresh 'LAN host' per case: the per-address limiter must not leak from one case into the next."""
    n = next(_ip)
    return "127.1.%d.%d" % (n // 250, n % 250 + 1)


def check(name, ok, detail=""):
    global checks
    checks += 1
    if not ok:
        failed.append(name)
        print("FAIL  %s  %s" % (name, detail), flush=True)


def http(h):
    host = "Host: 127.0.0.1:%d\r\n" % h.port
    get = "GET / HTTP/1.1\r\n" + host

    def status(name, raw, want):
        got, body = h.http(raw if isinstance(raw, bytes) else raw.encode("latin-1"), new_ip())
        check("http " + name, got in (want if isinstance(want, tuple) else (want,)), "got %s, %s" % (got, h.http_end))
        return body

    body = status("index", get + "\r\n", 200)

    # Every page whole, and none cut off by the server's close (CI 49048328870: some answers of 0 bytes on Windows).
    cut = []
    for i in range(400):
        got, page = h.http((get + "\r\n").encode(), new_ip())   # one address each: the pre-auth limit per address must not race the close of the last page
        if got != 200 or page != body:
            cut.append("page %d: %s, %s" % (i, got, h.http_end))
    check("400 pages, each one whole (%d bytes)" % len(body), not cut and body.lower().rstrip().endswith(b"</html>"), "%d cut: %s" % (len(cut), cut[:5]))
    check("csp", b"default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self' ws://127.0.0.1:%d; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n" % h.port in body)
    check("no bare ws: in csp", body.split(b"\r\n\r\n")[0].count(b"ws:") == 1)  # the one above, with its address
    head = status("head", get.replace("GET", "HEAD") + "\r\n", 200)
    check("head has no body", head.endswith(b"\r\n\r\n"))
    status("unknown", "GET /x HTTP/1.1\r\n" + host + "\r\n", 404)
    status("traversal", "GET /../../etc/passwd HTTP/1.1\r\n" + host + "\r\n", 404)
    status("query", "GET /?token=abc HTTP/1.1\r\n" + host + "\r\n", 400)
    status("post", "POST / HTTP/1.1\r\n" + host + "Content-Length: 3\r\n\r\nabc", (405, 413))
    status("post big body", b"POST / HTTP/1.1\r\n" + host.encode() + b"Content-Length: 60000\r\n\r\n" + b"x" * 60000, (405, 413))
    for m in ("PUT", "DELETE", "OPTIONS", "TRACE", "CONNECT"):
        status(m, m + " / HTTP/1.1\r\n" + host + "\r\n", 405)
    status("no host", "GET / HTTP/1.1\r\n\r\n", 400)
    foreign = status("foreign host", "GET / HTTP/1.1\r\nHost: evil.example\r\n\r\n", 421)
    check("a refused host is not echoed", b"evil" not in foreign and b"ws:" not in foreign)
    status("rebinding host with port", "GET / HTTP/1.1\r\nHost: evil.example:%d\r\n\r\n" % h.port, 421)
    status("two hosts", get + host + "\r\n", 400)
    status("folded", get + "X: a\r\n b\r\n\r\n", 400)
    status("bare lf", "GET / HTTP/1.1\nHost: 127.0.0.1:%d\r\n\r\n" % h.port, 400)
    status("nul", "GET /\0 HTTP/1.1\r\n" + host + "\r\n", 400)
    status("tls hello", b"\x16\x03\x01\x02\x00\x01\x00\x01\xfc\x03\x03\r\n\r\n", 400)
    status("smuggling", get + "Content-Length: 0\r\nTransfer-Encoding: chunked\r\n\r\n", 400)
    status("pipelined", (get + "\r\n") * 5, 200)
    status("64 header lines", get + "X: y\r\n" * 63 + "\r\n", 200)
    status("65 header lines", get + "X: y\r\n" * 64 + "\r\n", (400, 431))
    pad = 8192 - len(get) - len("X: \r\n\r\n")
    status("head of 8192 bytes", get + "X: " + "a" * pad + "\r\n\r\n", 200)
    status("head of 8193 bytes", get + "X: " + "a" * (pad + 1) + "\r\n\r\n", 431)
    status("endless head", get + "X: " + "a" * 60000, 431)

    for name, override, want in (("no origin", {"Origin": None}, 403), ("foreign origin", {"Origin": "http://evil.example"}, 403), ("null origin", {"Origin": "null"}, 403),
                                 ("origin of another port", {"Origin": "http://127.0.0.1:1"}, 403), ("foreign host", {"Host": "evil.example"}, 421),
                                 ("version 8", {"Sec_WebSocket_Version": "8"}, 400), ("bad key", {"Sec_WebSocket_Key": "x"}, 400), ("no key", {"Sec_WebSocket_Key": None}, 400),
                                 ("no connection header", {"Connection": "close"}, 400), ("h2c", {"Upgrade": "h2c"}, 400)):
        status("upgrade " + name, h.upgrade_bytes(**override), want)
    status("upgrade with token in the query", h.upgrade_bytes("/ws?token=abc"), 400)
    status("upgrade elsewhere", h.upgrade_bytes("/"), 404)
    status("bytes before the 101", h.upgrade_bytes() + frame(1, msg("state.get")), 400)

    # One byte at a time, fast enough.
    s = h.tcp(new_ip())
    for b in (get + "\r\n").encode():
        s.sendall(bytes([b]))
    check("http byte by byte", s.recv(20).startswith(b"HTTP/1.1 200"))
    s.close()
    # Slower than the head timer (1.2 s with --fast): dripping does not extend it.
    s = h.tcp(new_ip())
    start = time.time()
    try:
        while time.time() - start < 6:
            s.sendall(b"G")
            time.sleep(0.1)
    except OSError:
        pass
    check("dripped head is cut", time.time() - start < 3, "%.1f s" % (time.time() - start))
    s.close()


BAD_FRAMES = [
    ("reserved opcode 3", frame(3, "x"), (1002,)),
    ("reserved opcode 11", frame(11, "x"), (1002,)),
    ("rsv1", frame(1, "{}", rsv=4), (1002,)),
    ("fragmented ping", frame(9, "x", fin=False), (1002,)),
    ("ping of 126 bytes", frame(9, "x" * 126), (1002,)),
    ("continuation without a start", frame(0, "x"), (1002,)),
    ("text inside a fragmented text", frame(1, "a", fin=False) + frame(1, "b"), (1002,)),
    ("bad utf-8", frame(1, b"\xff\xfe"), (1007,)),
    ("utf-8 surrogate", frame(1, b"\xed\xa0\x80"), (1007,)),
    ("binary", frame(2, b"\0\1"), (1003,)),
    ("frame of 8193 bytes", frame(1, "x" * 8193), (1009,)),
    ("announced 2^62 bytes", frame(1, "x", length=1 << 62), (1009,)),
    ("announced 2^63 bytes", frame(1, "x", length=1 << 63), (1002, 1009)),
    ("fragments over 8 KiB", frame(1, "x" * 5000, fin=False) + frame(0, "x" * 5000), (1009,)),
    ("10000 empty fragments then junk", frame(1, "", fin=False) + frame(0, "", fin=False) * 10000 + frame(3), (1002,)),
    ("close with one byte", frame(8, "x"), (1002,)),
    ("close with code 1", frame(8, b"\0\1"), (1002,)),
]


def frames(h):
    for where in ("pre-auth", "authed"):
        for name, data, want in BAD_FRAMES:
            ip = new_ip()
            if where == "authed":
                w, _, _ = h.pair(ip)
            else:
                w = h.ws(ip)
            before = h.cmd("status")["stats"]["commandsRun"]
            try:
                w.send(data)
            except OSError:
                pass
            codes, code = w.ended()
            # None: QWebSocket closes by itself on the frames it refuses (1002, 1007, 1009), with our bytes maybe still unread (a TCP reset):
            # still closed. The binary frame (1003) is the server's own close since 1.0.2 (closeWith, ruling 412): its code must arrive.
            tolerated = want if want == (1003,) else want + (None,)
            check("%s: %s" % (where, name), code in tolerated, "close %s, errors %s" % (code, codes))
            w.close()
            check("%s: %s ran nothing" % (where, name), h.cmd("status")["stats"]["commandsRun"] == before)
            if where == "authed":
                h.cmd("device.revokeAll")
    # A message may come in fragments with a ping in between.
    w, _, _ = h.pair(new_ip())
    t = msg("state.get", id_="frag")
    w.send(frame(1, t[:10], fin=False) + frame(9, "ping") + frame(0, t[10:]))
    r = w.recv()
    check("fragmented message works", r and r.get("re") == "frag", r)
    w.close()
    h.cmd("device.revokeAll")


def messages(h):
    # Before auth: the refusal AND the close code must both reach the phone, on every platform (nothing is left unread, so no reset).
    for text, want in ((msg("state.get"), ("auth_required", 4401)), (msg("tracker.open"), ("auth_required", 4401)), (msg("pin.set"), ("auth_required", 4401)),
                       ("{", ("bad_json", 4400)), ("[]", ("bad_envelope", 4400)), (msg("auth.resume"), ("invalid_payload", 4400)),
                       (msg("auth.resume", {"deviceToken": "A" * 43}), ("auth_failed", 4401)),
                       (msg("auth.pair", {"method": "qr", "pairToken": "A" * 43, "deviceName": "x"}), ("pair_expired", 4401))):
        w = h.ws(new_ip())
        w.text(text)
        codes, code = w.ended()
        check("pre-auth refusal %r" % text[:60], (codes, code) == ([want[0]], want[1]), (codes, code))
        w.close()
    w, device, _ = h.pair(new_ip())
    h.cmd("device.revoke", id=device)
    r = w.recv()
    check("revoked: told why, then 4403", r and r["type"] == "session.closing" and r["payload"]["reason"] == "revoked" and w.recv() is None and w.code == 4403, (r, w.code))
    w.close()

    # After auth: an error each, nothing runs, the connection stays (until the tenth).
    cases = [("", "bad_json"), ("{", "bad_json"), ("\0", "bad_json"), ('{"v":1,"v":1,"type":"tracker.open","id":"a","payload":{}}', "bad_json"),
             ('{"v":1,"type":"tracker.open","id":"a","payload":{"rakahs":2,"rakahs":3}}', "bad_json"),
             ('{"v":1,"type":"announcement.set","id":"a","payload":{"text":"\\ud800"}}', "bad_json"),
             ("[" * 4000 + "]" * 4000, "bad_envelope"), ("[" * 8000, "bad_json"), ('{"a":' * 1300 + "1" + "}" * 1300, "bad_envelope"),
             ('{"v":1,"type":"tracker.open","id":"a"}', "bad_envelope"), ('{"v":1,"type":"tracker.open","id":"a","payload":{},"token":"x"}', "bad_envelope"),
             (msg("tracker.open", {"rakahs": 5}), "invalid_payload"), (msg("tracker.open", {"rakahs": "3"}), "invalid_payload"),
             (msg("library.open", {"kind": "dua", "id": "../../secrets"}), "invalid_payload"), (msg("library.open", {"kind": "dua", "id": "a/b"}), "invalid_payload"),
             (msg("announcement.set", {"text": "‮م"}), "invalid_payload"), (msg("announcement.set", {"text": "x" * 241}), "invalid_payload"),
             (msg("state.snapshot"), "unknown_type"), (msg("__proto__"), ("unknown_type", "bad_envelope")), (msg("x" * 5000), ("unknown_type", "bad_envelope"))]
    ip = new_ip()
    for i in range(0, len(cases), 8):
        w, _, _ = h.pair(ip)
        rev = h.cmd("status")["rev"]
        for text, want in cases[i:i + 8]:
            w.text(text)
            r = w.recv()
            got = r and r["type"] == "error" and r["payload"]["code"]
            check("message %r" % text[:50], got in (want if isinstance(want, tuple) else (want,)), "got %s" % got)
        r = w.ask("state.get")
        check("the connection survives 8 bad messages", r and r["type"] == "state.snapshot", r)
        check("bad messages changed nothing", h.cmd("status")["rev"] == rev)
        w.close()
        h.cmd("device.revokeAll")


def nonreaders(h):
    """Runs with the real timers: the 15 s ping timer cannot be what drops them within a few seconds.

    Windows may take longer. There the server sometimes stops hearing from the socket of a phone that floods it (CI 49044593459: 2.6 MB
    were accepted into the buffers of Windows, the server's memory stood still, the event loop went on). It has read little then, so the
    byte limit has nothing to act on, and the phone goes with the ping timer: the third tick, 45 s, is the promise there."""
    patience = 50 if os.name == "nt" else 3
    # An authenticated phone that only sends pings and never reads: the answers are made inside QWebSocket, so only the byte limit stops it.
    base = h.cmd("status")["connections"]
    for name, data in (("pings", frame(9, "x" * 125) * 200), ("commands", frame(1, msg("library.browse", {"kind": "dua", "offset": 0, "limit": 60})))):
        w, _, token = h.pair(new_ip())
        w.close()
        w = h.ws(new_ip(), rcvbuf=4096, timeout=3)
        w.text(msg("auth.resume", {"deviceToken": token}))
        check("non-reader (%s) authenticated" % name, wait_until(lambda: h.cmd("status")["connections"] == base + 1))
        rss = h.rss_kb()
        start, sent, peak = time.time(), 0, rss or 0
        try:
            while time.time() - start < 12:
                w.send(data)
                peak = max(peak, h.rss_kb() or 0)
                sent += len(data)
                if name == "commands":  # let the token bucket refill without waiting; the ping timer stays real
                    h.cmd("clock.advance", ms=200)
        except OSError:
            pass
        sending = time.time() - start
        gone = wait_until(lambda: h.cmd("status")["connections"] == base, patience)
        took = time.time() - start
        check("non-reader (%s) is dropped" % name, gone and (took < 15 or os.name == "nt"), "after %d bytes, %.1f s" % (sent, took))
        print("          non-reader (%s): sent for %.1f s, gone after %.1f s%s" % (name, sending, took, "" if took < 15 else ", by the PING TIMER, not the byte limit"))
        grown = peak - (rss or 0)
        if h.sanitized:  # freed memory stays in ASan's quarantine, so its RSS says nothing about the queue
            print("          non-reader (%s): %d KiB sent; memory not judged in a sanitizer build" % (name, sent // 1024))
        else:
            print("          non-reader (%s): %d KiB sent, server memory grew by %d KiB" % (name, sent // 1024, grown))
            check("non-reader (%s) memory" % name, grown < 8 * 1024, "%d KiB" % grown)  # 512 KiB queue plus copies; 0c grew by 12 MB
        w.close()
        h.cmd("device.revokeAll")


def slow(h):
    base = h.cmd("status")["connections"]
    # A phone whose radio vanished: no pong, no FIN.
    w, _, _ = h.pair(new_ip())
    start = time.time()
    check("silent phone is dropped", wait_until(lambda: h.cmd("status")["connections"] == base, 6))
    check("but not at once", time.time() - start > 0.7, "%.2f s" % (time.time() - start))
    w.close()
    h.cmd("device.revokeAll")

    # A phone that answers (pongs) but never reads what waits for it, and stays below the byte limit.
    _, _, token = first = h.pair(new_ip())
    first[0].close()
    w = h.ws(new_ip(), rcvbuf=4096, timeout=3)
    w.text(msg("auth.resume", {"deviceToken": token}))
    check("pong-only phone authenticated", wait_until(lambda: h.cmd("status")["connections"] == base + 1))
    start = time.time()
    try:
        w.send(frame(9, "x" * 125) * 3500)
        while time.time() - start < 8:
            w.send(frame(10, "x"))
            time.sleep(0.05)
    except OSError:
        pass
    check("a phone that answers but never reads is dropped", time.time() - start < 6 and wait_until(lambda: h.cmd("status")["connections"] == base, 3),
          "still there after %.1f s" % (time.time() - start))
    w.close()
    h.cmd("device.revokeAll")

    # Refused, told to close, but never reads, answers or closes: gone after the linger time.
    stuck = []
    for _ in range(4):
        w = h.ws("127.2.0.1")
        w.text("{")
        stuck.append(w)
    check("closing connections do not linger", wait_until(lambda: h.cmd("status")["connections"] == base, 6))
    for w in stuck:
        w.close()

    # Upgraded and silent; the auth time runs from accept.
    w = h.ws(new_ip())
    codes, code = w.ended()
    check("auth timeout", codes == ["auth_required"] and code == 4401, (codes, code))
    # Pings do not extend it.
    w = h.ws(new_ip())
    start = time.time()
    try:
        while time.time() - start < 6:
            w.send(frame(9, "x"))
            time.sleep(0.05)
    except OSError:
        pass
    check("pings do not extend the auth time", time.time() - start < 3, "%.1f s" % (time.time() - start))
    w.close()


def read_to_close(w):
    """Every message up to the server's close frame: (types, close code). The code is None when the connection ended without one (a
    reset makes the kernel drop the close frame before it is read: the phone's 1006)."""
    types = []
    while True:
        r = w.recv()
        if r is None:
            return types, w.code
        types.append(r["type"] if r["type"] != "error" else "error:" + r["payload"]["code"])


def tcp_end(w, seconds):
    """How the server ends the TCP connection after its close frame: ('fin' | 'rst' | 'open', seconds waited)."""
    start = time.time()
    w.s.settimeout(seconds)
    try:
        while True:
            if not w.s.recv(65536):
                return "fin", time.time() - start
    except ConnectionError:
        return "rst", time.time() - start
    except socket.timeout:
        return "open", time.time() - start


def close_handshake(h):
    """Rulings 301, 305, 314: the server's close code reaches the phone, and the TCP connection ends with a FIN after the close handshake,
    never with a reset. A frame that arrives after the server's close used to be left unread, so closing the socket reset the connection
    and the phone's kernel threw the close frame away (1006, wasClean false). Run with the real timers: the linger is 2 s."""
    linger = 2.0
    answer = frame(8, struct.pack("!H", 1000))
    late = frame(1, msg("state.get", id_="late"))
    pad = frame(1, msg("state.get", id_="p" + "x" * 3800)) * 24  # about 92 KiB: more than the server reads at once (64 KiB)

    def case(name, w, want_types, want_code, answered=True, sent_ok=True, closed_at=None):
        """sent_ok: every send of the phone after the server's close went through. A send that fails means the server had already closed
        the socket and its kernel answered with a reset (the browser's 1006 on Windows; Linux keeps the read data, so the reset is seen here)."""
        types, code = read_to_close(w)
        check("close handshake %s: told why, then %s" % (name, want_code), code == want_code and all(t in types for t in want_types), (types, code))
        end = None
        if answered:
            try:
                w.send(answer)
            except OSError as e:
                end, took = "rst (%s on the phone's close)" % type(e).__name__, 0.0
        if end is None:
            end, took = tcp_end(w, linger + 2)
        check("close handshake %s: no reset while the phone was still sending" % name, sent_ok, "a send failed: the server had reset the connection")
        if answered:
            check("close handshake %s: FIN soon after the phone's close" % name, end == "fin" and took < linger / 2, "%s after %.2f s" % (end, took))
        else:
            took = time.time() - closed_at  # the linger runs from the server's close
            check("close handshake %s: FIN after the linger, not a reset" % name, end == "fin" and linger - 0.3 < took < linger + 1.0, "%s %.2f s after the close" % (end, took))
        w.close()

    def keep_sending(w, data, seconds):
        """Sends `data` again and again for `seconds`; False when a send failed."""
        # Above the 10/s burst-20 bucket on purpose: it runs after a pre-auth refusal on a connection the server is closing and reads no
        # replies, so the per-connection bucket cannot change what it checks (ruling 483; tests/README.md polling rule).
        end = time.time() + seconds
        try:
            while time.time() < end:
                w.send(data)
                time.sleep(0.01)
        except OSError:
            return False
        return True

    # Before auth: refused, and the phone's next frame arrives after the server closed (it has not read anything yet).
    for answered in (True, False):
        w = h.ws(new_ip())
        w.text("{")
        closed_at = time.time()
        time.sleep(0.2)
        ok = keep_sending(w, late, 0.3)
        case("pre-auth, frames after the refusal%s" % ("" if answered else ", never answered"), w, ["error:bad_json"], 4400, answered, ok, closed_at)
    # Before auth: the refused frame and more than one read's worth behind it in the same send.
    w = h.ws(new_ip())
    try:
        w.send(frame(1, "{") + pad)
    except OSError:
        pass
    case("pre-auth, 92 KiB behind the refused frame", w, ["error:bad_json"], 4400)
    # Before auth: the phone's own close frame right behind the refused one (the close is seen at once; no wait for the linger).
    w = h.ws(new_ip())
    w.send(frame(1, "{") + answer)
    types, code = read_to_close(w)
    end, took = tcp_end(w, linger + 2)
    check("close handshake pre-auth, the phone's close in the same send", code == 4400 and end == "fin" and took < linger / 2, (types, code, end, "%.2f s" % took))
    w.close()

    # After auth: the tenth bad message, then a command and more in the same send: 4400, then FIN.
    w, _, _ = h.pair(new_ip())
    try:
        w.send(frame(1, "{") * 10 + late + pad)
    except OSError:
        pass
    case("authed, the tenth bad message with frames behind it", w, ["error:bad_json"], 4400)
    h.cmd("device.revokeAll")

    # After auth: revoked while frames of the phone are in flight, and it goes on sending for a moment (ruling 311, made deterministic: the
    # server used to close at once, so the frames that followed met a closed socket and the connection was reset).
    w, device, _ = h.pair(new_ip())
    w.send(frame(1, msg("state.get", id_="inflight")))
    h.cmd("device.revoke", id=device)
    ok = keep_sending(w, frame(9, "still here"), 0.4)
    case("revoked with frames in flight", w, ["session.closing"], 4403, sent_ok=ok)

    # After the close frame the server parses nothing more: a ping is not answered, a command is not run.
    w, device, _ = h.pair(new_ip())
    before = h.cmd("status")["stats"]["commandsRun"]
    h.cmd("device.revoke", id=device)
    time.sleep(0.2)
    try:
        w.send(frame(9, "after") + frame(1, msg("tracker.open", {"rakahs": 3}, id_="after")))
    except OSError:
        pass
    types, code = read_to_close(w)
    rest = b""
    w.s.settimeout(0.5)
    try:
        rest = w.buf + w.s.recv(65536)
    except (OSError, socket.timeout):
        rest = w.buf
    check("close handshake: nothing answered after the close frame", code == 4403 and rest == b"" and h.cmd("status")["stats"]["commandsRun"] == before, (types, code, rest[:40]))
    try:
        w.send(answer)
    except OSError:
        pass
    w.close()


def closing_bound(h):
    """Condition 3 of ruling 412: a connection in its close handshake holds no pre-auth or authed place, and at most maxClosing (16) of them
    linger at once; beyond that the oldest is aborted. A peer that provokes closes and never answers cannot hold sockets."""
    cap = 16
    base = h.cmd("status")["connections"]
    aborted = h.cmd("status")["stats"].get("abortedClosing", 0)
    stuck, peak = [], 0
    for i in range(40):  # 8 addresses: the per-address limit (4) does not stop them, and two of them go into the failure backoff
        try:
            w = h.ws("127.2.1.%d" % (i % 8 + 1))
            w.text("{")
            stuck.append(w)
        except OSError:
            pass
        peak = max(peak, h.cmd("status")["connections"] - base)
    check("closing: none refused, closers hold no pre-auth place", len(stuck) == 40, "%d of 40 let in" % len(stuck))
    check("closing: at most %d linger at once" % cap, peak <= cap + 1, "peak %d" % peak)
    check("closing: the oldest are aborted", h.cmd("status")["stats"].get("abortedClosing", 0) - aborted >= len(stuck) - cap - 1, h.cmd("status")["stats"])
    w, _, _ = h.pair(new_ip())
    r = w.ask("state.get")
    check("closing: a phone still pairs and works meanwhile", r and r["type"] == "state.snapshot", r)
    w.close()
    h.cmd("device.revokeAll")
    check("closing: all gone after the linger", wait_until(lambda: h.cmd("status")["connections"] == base, 4), h.cmd("status")["connections"])
    for w in stuck:
        w.close()

    # Ruling 452: the eviction takes the oldest closing connection of the address holding the most. A revoked phone (host Y) enters its close
    # handshake first, so it is the oldest of all; then host X provokes a cap's worth of closes it never answers. Under a global "oldest
    # first" rule the 17th close would abort Y; under ruling 452 X evicts its own. Y must still be waiting for its close when X is done, and
    # then end with a FIN. The X opens are quick and come right after Y's close frame was read, well inside Y's 2 s linger.
    wait_until(lambda: h.cmd("status")["connections"] == base, 4)
    aborted = h.cmd("status")["stats"].get("abortedClosing", 0)
    phone, device, _ = h.pair(new_ip())
    h.cmd("device.revoke", id=device)
    types, code = read_to_close(phone)
    x = []
    for _ in range(cap):
        w = h.ws("127.2.2.1")
        w.text("{")
        x.append(w)
    still, _ = tcp_end(phone, 0.3)
    check("closing: a revoked phone's close handshake survives another host's flood of closes (still waiting for its close)",
          code == 4403 and "session.closing" in types and still == "open", (types, code, still))
    phone.send(frame(8, struct.pack("!H", 1000)))
    end, took = tcp_end(phone, 4)
    check("closing: then it ends with a FIN after the phone's close", end == "fin" and took < 1.0, "%s after %.2f s" % (end, took))
    check("closing: the flooding host's own closes were evicted", wait_until(lambda: h.cmd("status")["stats"].get("abortedClosing", 0) - aborted >= 1, 2), h.cmd("status")["stats"])
    phone.close()
    h.cmd("device.revokeAll")
    for w in x:
        w.close()
    check("closing: all gone after the flood of closes", wait_until(lambda: h.cmd("status")["connections"] == base, 4), h.cmd("status")["connections"])


def secrets(h):
    """No token, code or PIN in the log; no pair secret in anything a phone receives."""
    w, _, token = h.pair(new_ip())
    p = h.cmd("status")["pairing"]
    snapshot = json.dumps(w.ask("state.get"))
    for s in (token, p["token"], p["code"]):
        check("secret not in a snapshot", s not in snapshot)
    w.close()
    log = "".join(h.log)
    for s in (token, p["token"]):
        check("secret not in the log", s not in log)
    h.cmd("device.revokeAll")


def main():
    exe = sys.argv[1]
    for args, groups in ((("--fast",), (http, frames, messages, slow, secrets)), ((), (close_handshake, closing_bound, nonreaders))):
        h = Host(exe, *args)
        try:
            for group in groups:
                start = time.time()
                group(h)
                check("alive after " + group.__name__, h.p.poll() is None and h.http(("GET / HTTP/1.1\r\nHost: 127.0.0.1:%d\r\n\r\n" % h.port).encode(), new_ip())[0] == 200, h.http_end)
                print("%-10s %.1f s" % (group.__name__, time.time() - start), flush=True)
                h.cmd("pairing.close")
        except (OSError, TypeError, AssertionError) as e:  # TypeError: an answer was None because the connection had ended
            check("suite ran to the end", False, repr(e))
            wait_until(lambda: h.p.poll() is not None, 5)
        rc, bad = h.stop()
        check("clean exit", rc == 0, "rc=%s" % rc)
        first = h.log.index(bad[0]) if bad else 0
        check("no sanitizer report, no invalid outgoing message", not bad, "\n" + "".join(h.log[first:first + 60]))
    print("raw suite: %d checks, %d failed" % (checks, len(failed)))
    return 1 if failed else 0


if __name__ == "__main__":
    socket.setdefaulttimeout(60)
    sys.exit(main())
