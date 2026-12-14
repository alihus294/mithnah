"""A phone for the acceptance scripts: a WebSocket client (standard library only) that speaks the wall's protocol (remote/protocol/README.md).

    ph = Phone(host, port)
    ph.pair_by_code(code, "هاتف الاختبار")     # auth.pair {method: code}
    reply = ph.request("slideshow.blank", {"on": True})   # ack, or the error
    ph.snapshot                                  # last state.snapshot payload
    ph.pushes                                    # every push seen, in order

The Host header is host:port and Origin is http://host:port, as the server's S8 rule wants (a missing or different Origin is refused with 403).
"""
import base64
import hashlib
import json
import os
import socket
import struct
import time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


class PhoneError(Exception):
    pass


def encode_frame(opcode, payload, mask=True):
    head = bytes([0x80 | opcode])
    n = len(payload)
    mbit = 0x80 if mask else 0
    if n < 126:
        head += bytes([mbit | n])
    elif n < 65536:
        head += bytes([mbit | 126]) + struct.pack(">H", n)
    else:
        head += bytes([mbit | 127]) + struct.pack(">Q", n)
    if not mask:
        return head + payload
    key = os.urandom(4)
    return head + key + bytes(b ^ key[i % 4] for i, b in enumerate(payload))


def read_exact(sock, n):
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            raise PhoneError("connection closed")
        buf += chunk
    return buf


def decode_frame(sock):
    """One frame -> (fin, opcode, payload). Masked frames (a client's) are unmasked too, so the tests can use it on the server side."""
    b0, b1 = read_exact(sock, 2)
    n = b1 & 0x7F
    if n == 126:
        n = struct.unpack(">H", read_exact(sock, 2))[0]
    elif n == 127:
        n = struct.unpack(">Q", read_exact(sock, 8))[0]
    key = read_exact(sock, 4) if b1 & 0x80 else None
    data = read_exact(sock, n)
    if key:
        data = bytes(b ^ key[i % 4] for i, b in enumerate(data))
    return bool(b0 & 0x80), b0 & 0x0F, data


class Phone:
    def __init__(self, host, port, timeout=10.0, path="/ws"):
        self.host, self.port, self.timeout = host, int(port), timeout
        self.pushes = []
        self.snapshot = None
        self.device_token = None
        self.device_id = None
        self.closed = None
        self._n = 0
        self.sock = socket.create_connection((host, self.port), timeout=timeout)
        self.sock.settimeout(timeout)
        self._handshake(path)

    # -- transport ---------------------------------------------------------------------------------------------------------------------
    def _handshake(self, path):
        key = base64.b64encode(os.urandom(16)).decode()
        origin = "http://%s:%d" % (self.host, self.port)
        req = ("GET %s HTTP/1.1\r\nHost: %s:%d\r\nOrigin: %s\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n") % (path, self.host, self.port, origin, key)
        self.sock.sendall(req.encode())
        head = b""
        while b"\r\n\r\n" not in head:
            chunk = self.sock.recv(1)
            if not chunk:
                raise PhoneError("closed during the handshake")
            head += chunk
            if len(head) > 8192:
                raise PhoneError("handshake answer too long")
        lines = head.decode("latin-1").split("\r\n")
        if " 101 " not in lines[0]:
            raise PhoneError("handshake refused: " + lines[0])
        want = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
        got = [l.split(":", 1)[1].strip() for l in lines if l.lower().startswith("sec-websocket-accept:")]
        if got != [want]:
            raise PhoneError("wrong Sec-WebSocket-Accept")

    def send(self, type_, payload=None, id_=None):
        self._n += 1
        id_ = id_ or "a%d" % self._n
        msg = {"v": 1, "type": type_, "id": id_, "payload": payload or {}}
        self.sock.sendall(encode_frame(0x1, json.dumps(msg, ensure_ascii=False).encode("utf-8")))
        return id_

    def recv(self, timeout=None):
        """Next JSON message from the wall (pings are answered, a close is recorded and raises)."""
        if timeout is not None:
            self.sock.settimeout(timeout)
        end = None if timeout is None else time.monotonic() + timeout
        try:
            text = b""
            while True:
                fin, op, data = decode_frame(self.sock)
                if op in (0x9, 0xA):
                    if op == 0x9:
                        self.sock.sendall(encode_frame(0xA, data))
                    # the wait keeps its own end: pings that come faster than the timeout (the testhost's --fast pings every 0.5 s) must not hold it open for ever
                    if end is not None:
                        left = end - time.monotonic()
                        if left <= 0:
                            raise socket.timeout("timed out (pings answered meanwhile)")
                        self.sock.settimeout(left)
                    continue
                if op == 0x8:
                    self.closed = struct.unpack(">H", data[:2])[0] if len(data) >= 2 else 1005
                    raise PhoneError("closed by the wall (%s)" % self.closed)
                text += data
                if fin:
                    break
            msg = json.loads(text.decode("utf-8"))
            if msg.get("type") == "state.snapshot":
                self.snapshot = msg["payload"]
            if msg.get("re") is None:
                self.pushes.append(msg)
            return msg
        finally:
            self.sock.settimeout(self.timeout)

    def reply_to(self, id_, timeout=None):
        """Messages are read until the one that answers `id_`; everything else is kept in `pushes` (or `snapshot`)."""
        end = time.monotonic() + (timeout or self.timeout)
        while True:
            left = end - time.monotonic()
            if left <= 0:
                raise PhoneError("no reply to " + id_)
            m = self.recv(timeout=left)
            if m.get("re") == id_:
                return m

    def request(self, type_, payload=None, timeout=None):
        return self.reply_to(self.send(type_, payload), timeout)

    def drain(self, seconds=0.3):
        """Read whatever is pushed within `seconds`."""
        end = time.monotonic() + seconds
        got = []
        while time.monotonic() < end:
            try:
                got.append(self.recv(timeout=max(0.05, end - time.monotonic())))
            except (socket.timeout, TimeoutError):
                break
        return got

    # -- the protocol ------------------------------------------------------------------------------------------------------------------
    def pair_by_code(self, code, device_name="هاتف الاختبار"):
        r = self.request("auth.pair", {"method": "code", "code": str(code), "deviceName": device_name})
        if r.get("type") != "auth.paired":
            raise PhoneError("pairing refused: %s" % json.dumps(r, ensure_ascii=False))
        self.device_token = r["payload"]["deviceToken"]
        self.device_id = r["payload"]["deviceId"]
        self._wait_snapshot()
        return r

    def resume(self, token):
        r = self.request("auth.resume", {"deviceToken": token})
        if r.get("type") != "auth.ok":
            raise PhoneError("resume refused: %s" % json.dumps(r, ensure_ascii=False))
        self._wait_snapshot()
        return r

    def _wait_snapshot(self):
        end = time.monotonic() + self.timeout
        while self.snapshot is None and time.monotonic() < end:
            self.recv(timeout=max(0.1, end - time.monotonic()))
        if self.snapshot is None:
            raise PhoneError("no state.snapshot after the authentication")

    def refresh(self):
        r = self.request("state.get", {})
        return self.snapshot if r.get("type") == "state.snapshot" else None

    def close(self):
        try:
            self.sock.sendall(encode_frame(0x8, struct.pack(">H", 1000)))
        except OSError:
            pass
        self.sock.close()


def five_prayer_cells(snapshot):
    """The five daily prayers of a dashboard with a time each (method Auto: fajr, dhuhr, asr, maghrib, isha). Returns the names found."""
    prayer = (snapshot or {}).get("dashboard", {}).get("prayer", {})
    times = prayer.get("times", {})
    return [k for k in ("fajr", "dhuhr", "asr", "maghrib", "isha") if isinstance(times.get(k), dict) and times[k].get("local")]
