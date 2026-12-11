#!/usr/bin/env python3
"""Raw-socket abuse tests against the running (ASan/UBSan) remote-server. Stdlib only.

  python3 spikes/remote/test/raw.py [--host 127.0.0.1] [--port 8765] [--ctl 9100] [--head-timeout 3] [--auth-timeout 3] [--ping 1]

Server must have been started by supervisor.py (token, short timeouts). Exit 0 iff every check passes. The sanitizer log check
is done by run.sh after the server is stopped gracefully.
"""
import argparse, json, os, random, socket, struct, sys, threading, time, urllib.request
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from wslib import WS, frame, frame_fast, http, status_of, upgrade_request, read_head

TOKEN = "t0k3n-0123456789abcdef-spike0c"
ARGS = None
RESULTS = []
START_COUNT = [None]   # supervisor start count when raw.py began; a change means the server crashed and was restarted


def check(name, ok, detail=""):
    RESULTS.append((name, bool(ok)))
    print(("PASS  " if ok else "FAIL  ") + name + (("  [" + str(detail) + "]") if detail != "" else ""), flush=True)
    return ok


def authed(path="/ws", headers=None):
    w = WS(ARGS.host, ARGS.port, path, headers)
    assert w.ok, "upgrade failed %r" % w.head[:80]
    w.send_text(json.dumps({"type": "auth", "token": TOKEN}))
    assert json.loads(w.recv_text())["type"] == "authed"
    return w


def alive(tag):
    """A full authenticated echo on a fresh connection plus the HTML page: proves the server still serves."""
    try:
        w = authed()
        msg = json.dumps({"type": "echo", "id": 1, "data": "alive-" + tag})
        w.send_text(msg)
        got = w.recv_text()
        w.close()
        page = http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\nHost: %s:%d\r\n\r\n" % (ARGS.host.encode(), ARGS.port))
        ok = got == msg and status_of(page) == 200
    except Exception as e:  # noqa
        return check("server alive after: " + tag, False, repr(e))
    try:
        st = json.load(urllib.request.urlopen("http://127.0.0.1:%d/status" % ARGS.ctl, timeout=3))
        ok = ok and st["running"] and st["starts"] == START_COUNT[0]
    except Exception as e:  # noqa
        return check("server alive after: " + tag, False, "supervisor " + repr(e))
    return check("server alive after: " + tag, ok)


def hostline():
    return b"Host: %s:%d\r\n" % (ARGS.host.encode(), ARGS.port)


def t_auth():
    w = authed()
    for i in range(5):
        m = json.dumps({"type": "echo", "id": i, "data": "مرحبا %d" % i})
        w.send_text(m)
        assert w.recv_text() == m
    w.close()
    check("auth: valid token in first message, echo works", True)

    w = WS(ARGS.host, ARGS.port, "/ws?token=" + TOKEN)
    ok = w.ok
    if ok:
        assert json.loads(w.recv_text())["type"] == "authed"
        m = json.dumps({"type": "echo", "id": 1, "data": "q"})
        w.send_text(m)
        ok = w.recv_text() == m
    w.close()
    check("auth: valid token in query works", ok)

    w = WS(ARGS.host, ARGS.port)
    w.send_text(json.dumps({"type": "auth", "token": "wrong-token-wrong-token"}))
    check("auth: wrong token in first message -> close 1008", w.expect_close() == 1008)
    w.close()

    w = WS(ARGS.host, ARGS.port)
    w.send_text(json.dumps({"type": "echo", "id": 1, "data": "no auth"}))
    check("auth: command without token -> close 1008, no echo", w.expect_close() == 1008)
    w.close()

    w = WS(ARGS.host, ARGS.port)
    w.send_text(json.dumps({"type": "auth"}))
    check("auth: auth message with missing token -> close 1008", w.expect_close() == 1008)
    w.close()

    w = WS(ARGS.host, ARGS.port)
    w.send_text(json.dumps({"type": "auth", "token": 12345}))
    check("auth: non-string token -> close 1008", w.expect_close() == 1008)
    w.close()

    w = WS(ARGS.host, ARGS.port)
    w.send_text("not json at all")
    c = w.expect_close()
    check("auth: garbage first message -> closed (1008)", c == 1008, c)
    w.close()

    w = WS(ARGS.host, ARGS.port, "/ws?token=wrong-token-wrong-token")
    check("auth: wrong token in query -> HTTP 401, no upgrade", w.status == 401, w.status)
    w.close()

    w = WS(ARGS.host, ARGS.port, "/ws?token=")
    check("auth: empty query token -> HTTP 401", w.status == 401, w.status)
    w.close()

    t0 = time.time()
    w = WS(ARGS.host, ARGS.port)
    c = w.expect_close(ARGS.auth_timeout + 4)
    dt = time.time() - t0
    check("auth: upgraded but silent socket is dropped by auth timeout", c in (1008, None) and dt < ARGS.auth_timeout + 2.5, "close=%s after %.1fs" % (c, dt))
    w.close()
    alive("auth group")


def t_origin_host():
    page = lambda extra, host=None: http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\n" + (host if host is not None else hostline()) + extra + b"\r\n")
    check("host: normal page 200", status_of(page(b"")) == 200)
    check("host: Host evil.example -> 403", status_of(page(b"", b"Host: evil.example\r\n")) == 403)
    check("host: Host with wrong port -> 403", status_of(page(b"", b"Host: 127.0.0.1:1\r\n")) == 403)
    check("host: allowed name mithnah.local -> 200", status_of(page(b"", b"Host: mithnah.local:%d\r\n" % ARGS.port)) == 200)
    check("host: localhost -> 200", status_of(page(b"", b"Host: localhost:%d\r\n" % ARGS.port)) == 200)
    check("host: missing Host (HTTP/1.1) -> 400", status_of(http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\n\r\n")) == 400)
    check("host: duplicate Host -> 400", status_of(http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\n" + hostline() + hostline() + b"\r\n")) == 400)
    for origin, expect, label in [(b"http://evil.example", 403, "foreign Origin"), (b"null", 403, "Origin: null"),
                                  (b"http://%s:%d" % (ARGS.host.encode(), ARGS.port), 101, "same Origin")]:
        w = WS(ARGS.host, ARGS.port, headers={"Origin": origin.decode()})
        check("origin: upgrade with %s -> %d" % (label, expect), w.status == expect, w.status)
        w.close()
    w = WS(ARGS.host, ARGS.port, headers={"Host": "evil.example"})
    check("host: upgrade with Host evil.example -> 403", w.status == 403, w.status)
    w.close()
    w = WS(ARGS.host, ARGS.port, headers={"Origin": "http://%s:%d" % (ARGS.host, ARGS.port), "Host": "mithnah.local:%d" % ARGS.port})
    check("origin: Origin/Host mismatch -> 403", w.status == 403, w.status)
    w.close()
    alive("origin/host group")


def t_malformed():
    h = hostline()
    cases = {
        "random binary": os.urandom(2000),
        "HTTP/0.9 style": b"GET /\r\n\r\n",
        "bare LF line endings": b"GET / HTTP/1.1\n" + h.replace(b"\r\n", b"\n") + b"\n",
        "request line two tokens": b"GET /\r\n" + h + b"\r\n",
        "request line four tokens": b"GET / HTTP/1.1 extra\r\n" + h + b"\r\n",
        "lowercase method": b"get / HTTP/1.1\r\n" + h + b"\r\n",
        "unknown method FOO": b"FOO / HTTP/1.1\r\n" + h + b"\r\n",
        "HTTP/2 preface": b"PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n",
        "bad version HTTP/9.9": b"GET / HTTP/9.9\r\n" + h + b"\r\n",
        "NUL byte in header": b"GET / HTTP/1.1\r\n" + h + b"X-A: b\x00c\r\n\r\n",
        "header without colon": b"GET / HTTP/1.1\r\n" + h + b"garbage line\r\n\r\n",
        "obs-fold continuation": b"GET / HTTP/1.1\r\n" + h + b"X-A: b\r\n  folded\r\n\r\n",
        "space before colon": b"GET / HTTP/1.1\r\n" + h + b"X-A : b\r\n\r\n",
        "target without slash": b"GET index.html HTTP/1.1\r\n" + h + b"\r\n",
        "absolute-form target": b"GET http://evil.example/ HTTP/1.1\r\n" + h + b"\r\n",
        "path traversal": b"GET /../../../../etc/passwd HTTP/1.1\r\n" + h + b"\r\n",
        "encoded traversal": b"GET /%2e%2e/%2e%2e/etc/passwd HTTP/1.1\r\n" + h + b"\r\n",
        "percent NUL": b"GET /%00 HTTP/1.1\r\n" + h + b"\r\n",
        "bad percent encoding": b"GET /%zz%1 HTTP/1.1\r\n" + h + b"\r\n",
        "POST with body": b"POST / HTTP/1.1\r\n" + h + b"Content-Length: 5\r\n\r\nhello",
        "chunked body": b"GET / HTTP/1.1\r\n" + h + b"Transfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
        "negative content-length": b"GET / HTTP/1.1\r\n" + h + b"Content-Length: -1\r\n\r\n",
        "duplicate content-length": b"GET / HTTP/1.1\r\n" + h + b"Content-Length: 0\r\nContent-Length: 0\r\n\r\n",
        "upgrade missing key": upgrade_request(ARGS.host, ARGS.port, headers={"Sec-WebSocket-Key": None})[0],
        "upgrade short key": upgrade_request(ARGS.host, ARGS.port, key="abc")[0],
        "upgrade wrong version": upgrade_request(ARGS.host, ARGS.port, version="8")[0],
        "upgrade without Connection": upgrade_request(ARGS.host, ARGS.port, headers={"Connection": None})[0],
        "upgrade to h2c": upgrade_request(ARGS.host, ARGS.port, headers={"Upgrade": "h2c"})[0],
        "upgrade POST": upgrade_request(ARGS.host, ARGS.port)[0].replace(b"GET", b"POST", 1),
        "upgrade wrong path": upgrade_request(ARGS.host, ARGS.port, path="/admin")[0],
    }
    for name, raw in cases.items():
        resp = http(ARGS.host, ARGS.port, raw, timeout=4)
        st = status_of(resp)
        # acceptable outcomes: any 4xx answer, or the connection closed with no answer. Never 200/101 for a broken request.
        ok = (st is not None and 400 <= st < 500) or resp == b""
        check("malformed: " + name, ok, st if st is not None else "closed")
    # requests that are fine and must still work
    check("malformed: HEAD / returns headers and no body", (lambda r: status_of(r) == 200 and r.endswith(b"\r\n\r\n"))(http(ARGS.host, ARGS.port, b"HEAD / HTTP/1.1\r\n" + h + b"\r\n")))
    check("malformed: GET /index.html -> 200", status_of(http(ARGS.host, ARGS.port, b"GET /index.html HTTP/1.1\r\n" + h + b"\r\n")) == 200)
    check("malformed: GET / with query string -> 200", status_of(http(ARGS.host, ARGS.port, b"GET /?t=abc HTTP/1.1\r\n" + h + b"\r\n")) == 200)
    check("malformed: GET /etc/passwd -> 404", status_of(http(ARGS.host, ARGS.port, b"GET /etc/passwd HTTP/1.1\r\n" + h + b"\r\n")) == 404)
    alive("malformed group")


def t_oversized():
    h = hostline()
    st = status_of(http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\n" + h + b"X-Big: " + b"A" * 20000 + b"\r\n\r\n"))
    check("oversized: 20 KB header line -> 431", st == 431, st)
    st = status_of(http(ARGS.host, ARGS.port, b"GET /" + b"a" * 12000 + b" HTTP/1.1\r\n" + h + b"\r\n"))
    check("oversized: 12 KB request target -> 431", st == 431, st)
    many = b"".join(b"X-H%d: v\r\n" % i for i in range(200))
    st = status_of(http(ARGS.host, ARGS.port, b"GET / HTTP/1.1\r\n" + h + many + b"\r\n"))
    check("oversized: 200 headers -> 4xx", st is not None and 400 <= st < 500, st)
    # a never-ending header stream (1 MiB) must be cut off, not buffered
    s = socket.create_connection((ARGS.host, ARGS.port), timeout=5)
    sent, closed = 0, False
    try:
        s.sendall(b"GET / HTTP/1.1\r\n" + h)
        chunk = b"X-Pad: " + b"B" * 1000 + b"\r\n"
        for _ in range(1024):
            s.sendall(chunk)
            sent += len(chunk)
    except OSError:
        closed = True
    s.settimeout(3)
    try:
        resp = s.recv(4096)
        st = status_of(resp)
    except OSError:
        st = None
    s.close()
    check("oversized: 1 MiB header stream cut off early", closed or st == 431 or sent < 1024 * 1000, "sent=%d st=%s" % (sent, st))

    # websocket frames
    cap = 64 * 1024
    w = authed()
    w.send_text(json.dumps({"type": "echo", "id": 1, "data": "x" * (cap - 100)}))
    r = w.recv_text()
    check("oversized: message just under 64 KiB echoes", len(r) > cap - 200)
    w.close()

    def ws_expect_close(label, sender, accept=(1009, 1002, 1007, 1003, 1008, None)):
        w = authed()
        try:
            sender(w)
        except OSError:
            pass
        c = w.expect_close()
        w.close()
        check(label, c in accept, c)

    ws_expect_close("oversized: 70 KB text message -> closed (1009)", lambda w: w.send_text(json.dumps({"type": "echo", "data": "y" * 70000})), (1009, None))
    ws_expect_close("oversized: 4 MiB text message -> closed", lambda w: w.send_raw(frame_fast(1, b'{"type":"echo","data":"' + b"z" * (4 << 20) + b'"}')), (1009, None))
    ws_expect_close("oversized: frame header claims 2^62 bytes -> closed", lambda w: w.send_raw(bytes([0x81, 0xFF]) + struct.pack("!Q", 1 << 62) + b"\0\0\0\0"), (1009, 1002, None))
    ws_expect_close("oversized: frame header claims 2^63 (MSB set) -> closed", lambda w: w.send_raw(bytes([0x81, 0xFF]) + struct.pack("!Q", 1 << 63) + b"\0\0\0\0"), (1009, 1002, None))

    def fragments(w):
        w.send_raw(frame(1, b'{"type":"echo","data":"', fin=False))
        w.s.settimeout(5)
        for _ in range(100):  # 100 x 1000 bytes continuation fragments, 4 x past the 64 KiB cap overall -> must close at the cap
            w.send_raw(frame(0, b"c" * 1000, fin=False, mask=True))
    ws_expect_close("oversized: endless continuation fragments -> closed at cap", fragments, (1009, None))
    alive("oversized group")


def t_ws_protocol():
    def ws_expect_close(label, sender, accept):
        w = authed()
        try:
            sender(w)
        except OSError:
            pass
        c = w.expect_close()
        w.close()
        check(label, c in accept, c)

    # RFC 6455 5.1 says a server MUST close on an unmasked client frame; Qt 5.15 does not enforce it (informational, see report).
    w = authed()
    w.send_raw(frame(1, b'{"type":"hello"}', mask=False))
    try:
        r = w.recv_text()
        info = "Qt accepted the unmasked frame and answered (RFC deviation, harmless): " + r[:30]
    except (ConnectionError, OSError) as e:
        info = "closed: " + repr(e)
    w.close()
    check("ws: unmasked client frame handled without crash (info: %s)" % info, True)
    ws_expect_close("ws: binary frame -> closed (1003)", lambda w: w.send_raw(frame(2, b"\x00\x01\x02")), (1003, 1002, None))
    ws_expect_close("ws: invalid UTF-8 text frame -> closed (1007)", lambda w: w.send_raw(frame(1, b"\xff\xfe\xfa{}")), (1007, 1002, None))
    ws_expect_close("ws: reserved bits set -> closed (1002)", lambda w: w.send_raw(frame(1, b"{}", rsv=4)), (1002, None))
    ws_expect_close("ws: unknown opcode 3 -> closed (1002)", lambda w: w.send_raw(frame(3, b"x")), (1002, None))
    ws_expect_close("ws: ping with 200-byte payload (illegal) -> closed (1002)", lambda w: w.send_raw(frame(9, b"p" * 200)), (1002, None))
    ws_expect_close("ws: fragmented control frame -> closed (1002)", lambda w: w.send_raw(frame(9, b"p", fin=False)), (1002, None))
    ws_expect_close("ws: continuation without start -> closed (1002)", lambda w: w.send_raw(frame(0, b"abc")), (1002, None))
    ws_expect_close("ws: close frame with 1-byte payload -> closed", lambda w: w.send_raw(frame(8, b"\x03")), (1002, 1005, None))
    ws_expect_close("ws: known type but unknown command -> closed", lambda w: w.send_text(json.dumps({"type": "reboot"})), (1002, None))
    ws_expect_close("ws: JSON array instead of object -> closed", lambda w: w.send_text("[1,2,3]"), (1002, None))
    ws_expect_close("ws: deeply nested JSON -> closed or ignored without crash", lambda w: w.send_text("[" * 5000 + "]" * 5000), (1002, None))
    w = authed()
    w.send_raw(frame(9, b"hi"))
    ok = False
    t0 = time.time()
    while time.time() - t0 < 3:
        op, p = w.recv_frame()
        if op == 10 and p == b"hi":
            ok = True
            break
    w.close()
    check("ws: ping answered by pong with same payload", ok)
    # 1000 pipelined echoes without reading in between, then read them all
    w = authed()
    w.s.settimeout(10)
    msgs = [json.dumps({"type": "echo", "id": i, "data": "p%d" % i}) for i in range(1000)]
    w.send_raw(b"".join(frame_fast(1, m.encode()) for m in msgs))
    got = [w.recv_text() for _ in msgs]
    w.close()
    check("ws: 1000 pipelined echoes come back in order", got == msgs)
    alive("ws protocol group")


def t_slow():
    results = {}
    # --- slowloris: N sockets dribble a header forever; legit clients must still get through, all slow sockets die
    N = 60
    socks = []
    for _ in range(N):
        s = socket.create_connection((ARGS.host, ARGS.port), timeout=5)
        s.sendall(b"GET / HTTP/1.1\r\n")
        socks.append(s)
    stop = threading.Event()

    def dribble():
        i = 0
        while not stop.is_set():
            for s in socks:
                try:
                    s.sendall(b"X-%d: a\r\n" % i)
                except OSError:
                    pass
            i += 1
            time.sleep(0.5)
    th = threading.Thread(target=dribble, daemon=True)
    th.start()
    t0 = time.time()
    okc = 0
    for i in range(5):
        try:
            w = authed()
            m = json.dumps({"type": "echo", "id": i, "data": "legit-under-slowloris"})
            w.send_text(m)
            okc += w.recv_text() == m
            w.close()
        except Exception:
            pass
    check("slowloris: 5/5 legit clients served while %d slow sockets dribble" % N, okc == 5, "%d/5 in %.1fs" % (okc, time.time() - t0))
    time.sleep(ARGS.head_timeout + 1.5)
    stop.set()
    th.join()
    dead = 0
    for s in socks:
        s.settimeout(1)
        try:
            while True:
                d = s.recv(4096)
                if not d:
                    dead += 1
                    break
        except socket.timeout:
            pass
        except OSError:
            dead += 1
        s.close()
    check("slowloris: all %d dribbling sockets were closed by the server" % N, dead == N, "%d/%d" % (dead, N))

    # --- half-open: connect, say nothing
    t0 = time.time()
    s = socket.create_connection((ARGS.host, ARGS.port), timeout=ARGS.head_timeout + 5)
    try:
        d = s.recv(10)
    except OSError:
        d = b""
    dt = time.time() - t0
    s.close()
    check("half-open: silent TCP connection closed after head timeout", d == b"" and ARGS.head_timeout - 0.5 < dt < ARGS.head_timeout + 2.5, "%.1fs" % dt)

    # --- partial request head then stall
    t0 = time.time()
    s = socket.create_connection((ARGS.host, ARGS.port), timeout=ARGS.head_timeout + 5)
    s.sendall(b"GET / HT")
    try:
        d = s.recv(10)
    except OSError:
        d = b""
    dt = time.time() - t0
    s.close()
    check("half-open: stalled partial head closed after head timeout", d == b"" and dt < ARGS.head_timeout + 2.5, "%.1fs" % dt)

    # --- authenticated peer that goes silent (never answers pings): dropped within ~3 ping intervals
    w = authed()
    t0 = time.time()
    c = None
    w.s.settimeout(ARGS.ping * 6 + 3)
    try:
        while True:
            op, p = w.recv_frame()  # we read pings but never answer them
            if op == 8:
                c = "close"
                break
    except (ConnectionError, OSError) as e:
        c = "dropped" if not isinstance(e, socket.timeout) else "timeout"
    dt = time.time() - t0
    w.close()
    check("half-open: authenticated client that ignores pings is dropped", c in ("dropped", "close") and dt < ARGS.ping * 5 + 1, "%s after %.1fs" % (c, dt))

    # --- stalls inside a frame (sends 1 of 2 header bytes): also dropped by the same keepalive
    w = authed()
    t0 = time.time()
    w.send_raw(b"\x81")
    w.s.settimeout(ARGS.ping * 6 + 3)
    c = None
    try:
        while True:
            op, p = w.recv_frame()
            if op == 9:
                pass  # ignore pings
    except (ConnectionError, OSError) as e:
        c = "dropped" if not isinstance(e, socket.timeout) else "timeout"
    dt = time.time() - t0
    w.close()
    check("half-open: client stalled mid-frame is dropped", c == "dropped" and dt < ARGS.ping * 5 + 1, "%s after %.1fs" % (c, dt))
    alive("slow group")


def t_churn():
    # abrupt resets at every stage, many times
    def rst(s):
        s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
        s.close()
    for i in range(300):
        s = socket.create_connection((ARGS.host, ARGS.port), timeout=3)
        stage = i % 6
        if stage == 1:
            s.sendall(b"GET / HTTP/1.1\r\n")
        elif stage == 2:
            s.sendall(b"GET / HTTP/1.1\r\n" + hostline() + b"\r\n")
        elif stage == 3:
            s.sendall(upgrade_request(ARGS.host, ARGS.port)[0])
        elif stage == 4:
            s.sendall(upgrade_request(ARGS.host, ARGS.port)[0] + frame_fast(1, json.dumps({"type": "auth", "token": TOKEN}).encode()))
        elif stage == 5:
            s.sendall(upgrade_request(ARGS.host, ARGS.port)[0] + frame_fast(1, json.dumps({"type": "auth", "token": TOKEN}).encode()) + frame_fast(1, b'{"type":"echo","data":"' + b"q" * 50000 + b'"}'))
        rst(s) if i % 2 else s.close()
    check("churn: 300 connections reset/closed at every stage", True)
    alive("churn (immediately after)")

    # parallel flood of well-formed clients, more than maxClients/maxPending
    errs, done = [], []

    def one(i):
        try:
            w = authed()
            m = json.dumps({"type": "echo", "id": i, "data": "flood"})
            w.send_text(m)
            try:
                if w.recv_text() == m:
                    done.append(i)
            except (ConnectionError, OSError):
                pass  # evicted by the client cap: allowed
            w.close()
        except Exception as e:  # noqa
            errs.append(repr(e))
    ts = [threading.Thread(target=one, args=(i,)) for i in range(120)]
    [t.start() for t in ts]
    [t.join() for t in ts]
    check("flood: 120 parallel authenticated clients, server keeps serving (evictions allowed)", len(done) >= 10, "ok=%d errors=%d" % (len(done), len(errs)))
    alive("flood")

    # an authenticated client that never reads while it sends echo requests (needs the token; bounded here, see report)
    w = authed()
    w.s.settimeout(2)
    try:
        for i in range(200):
            w.send_raw(frame_fast(1, json.dumps({"type": "echo", "id": i, "data": "r" * 60000}).encode()))
    except OSError:
        pass
    time.sleep(1)
    w.close()
    alive("authenticated non-reader (200 x 60 KB echoes)")


def main():
    global ARGS
    p = argparse.ArgumentParser()
    p.add_argument("--host", default="127.0.0.1")
    p.add_argument("--port", type=int, default=8765)
    p.add_argument("--ctl", type=int, default=9100)
    p.add_argument("--head-timeout", type=float, default=3)
    p.add_argument("--auth-timeout", type=float, default=3)
    p.add_argument("--ping", type=float, default=1)
    ARGS = p.parse_args()
    random.seed(1)
    START_COUNT[0] = json.load(urllib.request.urlopen("http://127.0.0.1:%d/status" % ARGS.ctl, timeout=3))["starts"]
    for fn in (t_auth, t_origin_host, t_malformed, t_oversized, t_ws_protocol, t_slow, t_churn):
        print("--- " + fn.__name__, flush=True)
        try:
            fn()
        except Exception as e:  # noqa
            import traceback
            traceback.print_exc()
            check(fn.__name__ + " ran to completion", False, repr(e))
    bad = [n for n, ok in RESULTS if not ok]
    print("RESULT: %s (%d checks, %d failed)" % ("PASS" if not bad else "FAIL", len(RESULTS), len(bad)))
    for n in bad:
        print("  failed: " + n)
    sys.exit(0 if not bad else 1)


main()
