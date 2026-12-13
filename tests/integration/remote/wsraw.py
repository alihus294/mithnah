"""What raw_suite.py and flood_suite.py share: the testhost process, its control port, and a small RFC 6455 client that can also send
broken frames. Standard library only. Clients bind to addresses of 127.0.0.0/8, so every group of checks is its own "LAN host" for the
server's per-address limits."""
import base64
import json
import os
import queue
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.request


class Host:
    """The testhost process. `log` holds everything it wrote to stderr (sanitizer reports included)."""

    def __init__(self, exe, *args):
        self.dir = tempfile.TemporaryDirectory(prefix="remote-testhost-")
        self.p = subprocess.Popen([exe, "--data", os.path.join(self.dir.name, "data"), *args], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
        with open(exe, "rb") as f:
            self.sanitized = b"__asan_init" in f.read()
        self.log = []
        self.reader = threading.Thread(target=lambda: self.log.extend(self.p.stderr), daemon=True)
        self.reader.start()
        lines = queue.Queue()
        threading.Thread(target=lambda: [lines.put(l) for l in self.p.stdout], daemon=True).start()
        line = ""
        deadline = time.time() + 60
        while not line.startswith("REMOTE-TESTHOST READY "):
            try:
                line = lines.get(timeout=1)
            except queue.Empty:
                if self.p.poll() is not None or time.time() > deadline:
                    raise SystemExit("testhost did not start: rc=%s\n%s" % (self.p.poll(), "".join(self.log)))
        ready = json.loads(line.split("READY ", 1)[1])
        self.port, self.control = ready["port"], ready["control"]
        self.origin = "http://127.0.0.1:%d" % self.port

    def cmd(self, name, **args):
        data = json.dumps(dict(args, cmd=name)).encode()
        with urllib.request.urlopen(self.control, data=data, timeout=60) as r:
            return json.load(r)

    def rss_kb(self):
        try:
            with open("/proc/%d/status" % self.p.pid) as f:
                return next(int(l.split()[1]) for l in f if l.startswith("VmRSS:"))
        except OSError:
            return self._rss_kb_windows() if os.name == "nt" else None

    def _rss_kb_windows(self):
        """Working set through GetProcessMemoryInfo; None when Windows does not say."""
        import ctypes
        from ctypes import wintypes

        class Counters(ctypes.Structure):
            _fields_ = [("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD)] + [
                (n, ctypes.c_size_t) for n in ("PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage", "QuotaPagedPoolUsage",
                                               "QuotaPeakNonPagedPoolUsage", "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")]

        k32, psapi = ctypes.WinDLL("kernel32"), ctypes.WinDLL("psapi")
        k32.OpenProcess.restype = wintypes.HANDLE
        k32.CloseHandle.argtypes = [wintypes.HANDLE]
        psapi.GetProcessMemoryInfo.argtypes = [wintypes.HANDLE, ctypes.POINTER(Counters), wintypes.DWORD]
        handle = k32.OpenProcess(0x0410, False, self.p.pid)  # QUERY_INFORMATION | VM_READ
        if not handle:
            return None
        c = Counters()
        c.cb = ctypes.sizeof(c)
        ok = psapi.GetProcessMemoryInfo(handle, ctypes.byref(c), c.cb)
        k32.CloseHandle(handle)
        return c.WorkingSetSize // 1024 if ok else None

    def stop(self):
        """Clean exit; returns (exit code, sanitizer report lines)."""
        if self.p.poll() is None:
            try:
                self.cmd("quit")
            except OSError:
                pass
        try:
            rc = self.p.wait(60)
        except subprocess.TimeoutExpired:
            self.p.kill()
            rc = "killed"
        self.reader.join(10)
        bad = [l for l in self.log if "Sanitizer" in l or "runtime error" in l or "outgoing_invalid" in l or "ASSERT" in l]
        self.dir.cleanup()
        return rc, bad

    # --- clients -----------------------------------------------------------------------------------------------------------------------
    def tcp(self, ip="127.0.0.1", timeout=10, rcvbuf=None):
        s = socket.socket()
        if rcvbuf:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, rcvbuf)
        s.settimeout(timeout)
        s.bind((ip, 0))
        s.connect(("127.0.0.1", self.port))
        return s

    def upgrade_bytes(self, path="/ws", **override):
        h = {"Host": "127.0.0.1:%d" % self.port, "Origin": self.origin, "Upgrade": "websocket", "Connection": "Upgrade",
             "Sec-WebSocket-Version": "13", "Sec-WebSocket-Key": base64.b64encode(os.urandom(16)).decode()}
        h.update({k.replace("_", "-"): v for k, v in override.items()})
        return ("GET %s HTTP/1.1\r\n" % path + "".join("%s: %s\r\n" % kv for kv in h.items() if kv[1] is not None) + "\r\n").encode()

    def http(self, raw, ip="127.0.0.1", timeout=10):
        """(status, bytes) for raw request bytes; status None when the server just closed. `http_end`: how the last request ended."""
        s = self.tcp(ip, timeout)
        out = b""
        try:
            s.sendall(raw)
            while True:
                c = s.recv(65536)
                if not c:
                    self.http_end = "closed after %d bytes" % len(out)
                    break
                out += c
        except (ConnectionError, socket.timeout) as e:
            self.http_end = "%r after %d bytes" % (e, len(out))
        finally:
            s.close()
        first = out.split(b"\r\n", 1)[0].split(b" ")
        return (int(first[1]) if len(first) > 1 and first[1].isdigit() else None), out

    def ws(self, ip="127.0.0.1", **kw):
        return WS(self, ip, **kw)

    def pair(self, ip="127.0.0.1", name="raw"):
        """(ws, device id, device token) of a newly paired phone, its snapshot already read."""
        p = self.cmd("status")["pairing"]
        if not p["open"]:
            p = self.cmd("pairing.open")["pairing"]
        w = self.ws(ip)
        r = w.ask("auth.pair", {"method": "qr", "pairToken": p["token"], "deviceName": name})
        assert r and r["type"] == "auth.paired", r
        assert w.recv()["type"] == "state.snapshot"
        return w, r["payload"]["deviceId"], r["payload"]["deviceToken"]


def frame(op, payload=b"", fin=True, mask=True, rsv=0, length=None):
    if isinstance(payload, str):
        payload = payload.encode("utf-8", "surrogatepass")
    n = len(payload) if length is None else length
    m = 0x80 if mask else 0
    b0 = (0x80 if fin else 0) | (rsv << 4) | op
    if n < 126:
        head = struct.pack("!BB", b0, m | n)
    elif n < 65536:
        head = struct.pack("!BBH", b0, m | 126, n)
    else:
        head = struct.pack("!BBQ", b0, m | 127, n)
    if not mask:
        return head + payload
    k = b"\x01\x02\x03\x04"
    return head + k + bytes(c ^ k[i & 3] for i, c in enumerate(payload))


def msg(type_, payload=None, id_="m1"):
    return json.dumps({"v": 1, "type": type_, "id": id_, "payload": payload or {}}, ensure_ascii=False)


class WS:
    """After `recv()` returned None: `code` is the close code the server sent, or None when the connection just ended."""

    def __init__(self, host, ip, timeout=10, rcvbuf=None):
        self.code = None
        self.buf = b""
        self.n = 0
        self.s = host.tcp(ip, timeout, rcvbuf)
        self.s.sendall(host.upgrade_bytes())
        while b"\r\n\r\n" not in self.buf:
            c = self.s.recv(4096)
            if not c:
                raise ConnectionError("no 101: %r" % self.buf)
            self.buf += c
        head, self.buf = self.buf.split(b"\r\n\r\n", 1)
        if b" 101 " not in head.split(b"\r\n", 1)[0]:
            raise ConnectionError("no 101: %r" % head)

    def _take(self, n):
        while len(self.buf) < n:
            c = self.s.recv(65536)
            if not c:
                raise ConnectionError("closed")
            self.buf += c
        out, self.buf = self.buf[:n], self.buf[n:]
        return out

    def recv(self):
        """The next text message as an object; None when the connection has ended."""
        try:
            while True:
                b0, b1 = self._take(2)
                n = b1 & 0x7F
                if n == 126:
                    n = struct.unpack("!H", self._take(2))[0]
                elif n == 127:
                    n = struct.unpack("!Q", self._take(8))[0]
                body = self._take(n)
                op = b0 & 15
                if op == 1:
                    return json.loads(body.decode())
                if op == 8:
                    self.code = struct.unpack("!H", body[:2])[0] if len(body) >= 2 else 1005
                    return None
                if op == 9:
                    self.send(frame(10, body))
        except ConnectionError:
            return None

    def send(self, data):
        self.s.sendall(data)

    def text(self, t):
        self.send(frame(1, t))

    def ask(self, type_, payload=None):
        """Sends and returns the direct reply (pushes in between are dropped)."""
        self.n += 1
        id_ = "m%d" % self.n
        self.text(msg(type_, payload, id_))
        while True:
            r = self.recv()
            if r is None or r.get("re") == id_:
                return r

    def ended(self):
        """Reads to the end; the error codes seen on the way and the close code."""
        codes = []
        while True:
            r = self.recv()
            if r is None:
                return codes, self.code
            if r["type"] == "error":
                codes.append(r["payload"]["code"])

    def reset(self):
        """RST instead of FIN."""
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii" if os.name != "nt" else "hh", 1, 0))
        self.s.close()

    def close(self):
        self.s.close()


def wait_until(what, seconds=15):
    end = time.time() + seconds
    while time.time() < end:
        if what():
            return True
        time.sleep(0.05)
    return False
