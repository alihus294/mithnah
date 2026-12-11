"""Tiny stdlib RFC 6455 client used by raw.py (also able to send deliberately broken frames)."""
import base64, hashlib, os, socket, struct, time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def upgrade_request(host, port, path="/ws", headers=None, key=None, version="13"):
    key = key or base64.b64encode(os.urandom(16)).decode()
    h = {"Host": "%s:%d" % (host, port), "Upgrade": "websocket", "Connection": "Upgrade",
         "Sec-WebSocket-Key": key, "Sec-WebSocket-Version": version}
    h.update(headers or {})
    h = {k: v for k, v in h.items() if v is not None}
    return ("GET %s HTTP/1.1\r\n%s\r\n\r\n" % (path, "\r\n".join("%s: %s" % kv for kv in h.items()))).encode(), key


def read_head(s, limit=65536):
    buf = b""
    while b"\r\n\r\n" not in buf and len(buf) < limit:
        c = s.recv(1)
        if not c:
            break
        buf += c
    return buf


def http(host, port, raw, timeout=5, read_all=True):
    """Send raw bytes, return everything the server sends until it closes (or timeout)."""
    s = socket.create_connection((host, port), timeout=timeout)
    s.settimeout(timeout)
    try:
        s.sendall(raw)
        out = b""
        while True:
            try:
                c = s.recv(65536)
            except socket.timeout:
                break
            if not c:
                break
            out += c
            if not read_all:
                break
        return out
    except (ConnectionError, OSError):
        return b""
    finally:
        s.close()


def status_of(resp):
    line = resp.split(b"\r\n", 1)[0]
    parts = line.split(b" ")
    return int(parts[1]) if len(parts) > 1 and parts[1].isdigit() else None


def frame(opcode, payload=b"", fin=True, mask=True, rsv=0):
    b0 = (0x80 if fin else 0) | (rsv << 4) | opcode
    n = len(payload)
    m = 0x80 if mask else 0
    if n < 126:
        hdr = struct.pack("!BB", b0, m | n)
    elif n < 65536:
        hdr = struct.pack("!BBH", b0, m | 126, n)
    else:
        hdr = struct.pack("!BBQ", b0, m | 127, n)
    if mask:
        k = os.urandom(4)
        return hdr + k + bytes(c ^ k[i % 4] for i, c in enumerate(payload))
    return hdr + payload


def frame_fast(opcode, payload):
    """masked frame, fast for big payloads (xor with a zero mask key is a no-op)."""
    n = len(payload)
    if n < 126:
        hdr = struct.pack("!BB", 0x80 | opcode, 0x80 | n)
    elif n < 65536:
        hdr = struct.pack("!BBH", 0x80 | opcode, 0x80 | 126, n)
    else:
        hdr = struct.pack("!BBQ", 0x80 | opcode, 0x80 | 127, n)
    return hdr + b"\0\0\0\0" + payload


class WS:
    def __init__(self, host, port, path="/ws", headers=None, timeout=5):
        self.s = socket.create_connection((host, port), timeout=timeout)
        self.s.settimeout(timeout)
        req, key = upgrade_request(host, port, path, headers)
        self.s.sendall(req)
        self.head = read_head(self.s)
        self.status = status_of(self.head)
        self.ok = self.status == 101
        if self.ok:
            acc = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest())
            assert acc in self.head, "bad accept"

    def send_text(self, t):
        self.s.sendall(frame_fast(1, t.encode()))

    def send_raw(self, b):
        self.s.sendall(b)

    def recv_exact(self, n):
        buf = b""
        while len(buf) < n:
            c = self.s.recv(n - len(buf))
            if not c:
                raise ConnectionError("closed")
            buf += c
        return buf

    def recv_frame(self):
        b0, b1 = self.recv_exact(2)
        n = b1 & 0x7F
        if n == 126:
            n = struct.unpack("!H", self.recv_exact(2))[0]
        elif n == 127:
            n = struct.unpack("!Q", self.recv_exact(8))[0]
        return b0 & 0x0F, self.recv_exact(n)

    def recv_text(self):
        while True:
            op, p = self.recv_frame()
            if op == 1:
                return p.decode()
            if op == 9:
                self.s.sendall(frame(10, p))
            if op == 8:
                raise ConnectionError("close %r" % p[:2])

    def expect_close(self, timeout=6):
        """Return the close code the server sent (or None if it just dropped the TCP connection) within timeout."""
        self.s.settimeout(timeout)
        t0 = time.time()
        try:
            while True:
                op, p = self.recv_frame()
                if op == 8:
                    return struct.unpack("!H", p[:2])[0] if len(p) >= 2 else 1005
                if op == 9:
                    self.s.sendall(frame(10, p))
                if time.time() - t0 > timeout:
                    return "timeout"
        except (ConnectionError, OSError) as e:
            return None if not isinstance(e, socket.timeout) else "timeout"

    def close(self):
        try:
            self.s.close()
        except OSError:
            pass
