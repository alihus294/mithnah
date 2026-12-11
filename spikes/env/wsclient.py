#!/usr/bin/env python3
"""Minimal stdlib WebSocket echo client: one text round trip (RFC 6455). Exit 0 iff the echo matches.
Usage: wsclient.py <port> [--host 127.0.0.1] [--wait SECONDS]   (retries the connection until --wait expires)"""
import argparse, base64, hashlib, os, socket, struct, sys, time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def recv_exact(s, n):
    buf = b""
    while len(buf) < n:
        chunk = s.recv(n - len(buf))
        if not chunk:
            raise ConnectionError("closed while reading")
        buf += chunk
    return buf


def roundtrip(host, port, text):
    s = socket.create_connection((host, port), timeout=5)
    s.settimeout(5)
    key = base64.b64encode(os.urandom(16)).decode()
    s.sendall(("GET / HTTP/1.1\r\nHost: %s:%d\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
               "Sec-WebSocket-Key: %s\r\nSec-WebSocket-Version: 13\r\n\r\n" % (host, port, key)).encode())
    head = b""
    while b"\r\n\r\n" not in head:
        head += s.recv(1)
    status = head.split(b"\r\n")[0]
    if b" 101 " not in status:
        raise RuntimeError("handshake failed: %r" % status)
    accept = base64.b64encode(hashlib.sha1((key + GUID).encode()).digest()).decode()
    if accept.encode() not in head:
        raise RuntimeError("bad Sec-WebSocket-Accept")
    payload = text.encode()
    mask = os.urandom(4)
    masked = bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
    assert len(payload) < 126
    s.sendall(bytes([0x81, 0x80 | len(payload)]) + mask + masked)
    b0, b1 = recv_exact(s, 2)
    ln = b1 & 0x7F
    if ln == 126:
        ln = struct.unpack(">H", recv_exact(s, 2))[0]
    data = recv_exact(s, ln)
    s.sendall(bytes([0x88, 0x80]) + os.urandom(4))  # close
    s.close()
    if (b0 & 0x0F) != 1:
        raise RuntimeError("unexpected opcode %d" % (b0 & 0x0F))
    return data.decode()


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("port", type=int)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--wait", type=float, default=0)
    a = ap.parse_args()
    msg = "mithnah-ping-" + os.urandom(6).hex()
    end = time.time() + a.wait
    while True:
        try:
            t = time.time()
            got = roundtrip(a.host, a.port, msg)
            print("ws round-trip %s: sent=%s got=%s (%.1f ms)" % ("OK" if got == msg else "MISMATCH", msg, got, (time.time() - t) * 1000))
            return 0 if got == msg else 1
        except (OSError, RuntimeError, ConnectionError) as e:
            if time.time() >= end:
                print("ws round-trip FAILED: %s" % e)
                return 1
            time.sleep(0.5)


if __name__ == "__main__":
    sys.exit(main())
