# Work order 0c report: one-port HTTP + token-checked WebSocket

## Status
| Check | Result |
|---|---|
| One port is possible (no two-port fallback needed) | PASS |
| Page loads (Chromium Pixel 7, WebKit iPhone 14 profiles) | PASS |
| 1,000 round trips in the browser, every echo identical | PASS, in both engines |
| Wrong or missing token rejected | PASS |
| Client reconnects after a server restart | PASS, in both engines |
| `raw.py`: malformed, oversized, slowloris, half-open, invalid upgrade | PASS (97/97) |
| No ASan, LSan or UBSan report | PASS (checked after a graceful SIGTERM stop) |
| Real Android/iPhone browser | NOT VERIFIED (see Problems) |

The full `run.sh` passed twice in a row (36/36 e2e and 97/97 raw each time). CI was not used, as ordered.

## Evidence
Command: `spikes/remote/run.sh`. It builds with `-fsanitize=address,undefined -Wall -Wextra -Werror` in `mithnah-qt`. It starts the server through `supervisor.py` in docker, runs `e2e.mjs` in `mcr.microsoft.com/playwright:v1.66.0-jammy` (`--network host`), then `raw.py`. It stops the server gracefully and greps the log for sanitizer reports.

Tail of the second run:
```
RESULT: PASS (36 checks, 0 failed)        <- e2e
RESULT: PASS (97 checks, 0 failed)        <- raw.py
no ASan/LSan/UBSan report in server.log
[remote] STATS {"accepted":600,"httpServed":43,"httpRejected":7,"headTimeouts":19,"oversizeHeads":3,"upgraded":226,"authOk":66,"authFailed":11,"authTimeouts":2,"badMessages":4,"evictedPending":410,"evictedClients":0,"pingTimeouts":2,"echoed":1241,...}
=== stopped rc=0 ===      (all 3 server runs exited rc=0)
0c RESULT: PASS
```

e2e lines (Chromium, same pattern for WebKit; the full e2e output is in `out/remote/e2e.txt`):
- `1000 round trips, all echoes identical [bad=0 in 162 ms]` (WebKit: 213 ms).
- `page reconnects and re-authenticates after server restart [838 ms, opens:2, reconnects:1, last close code 1006]` (WebKit: 999 ms).
- `wrong token -> unauthorized, close 1008, no retry loop [sockets=1]`.
- `missing token -> needs-token, no WebSocket opened [sockets=0]`.
- `cross-origin page cannot open the WebSocket (Origin check) [opened:false]`.
- Browser sockets without a token, or with a wrong token, close with 1008 and nothing is echoed. A wrong `?token=` gets no handshake (HTTP 401).
- Page and socket also work through `http://localhost:PORT`.

`raw.py` covered:
- **Malformed requests (30 kinds):** HTTP/0.9, bare LF, obs-fold, NUL byte, duplicate Host or Content-Length, chunked body, traversal paths, bad percent-encoding, h2c upgrade, a short WebSocket key, a missing key, a wrong version, a POST upgrade. All got a 4xx or a close.
- **Oversized:**
  - A 20 KB header line, a 12 KB target and 200 headers were rejected.
  - A 1 MiB header stream was cut off after about 63 KB.
  - A 70 KB and a 4 MiB message, frames claiming 2^62 and 2^63 bytes, and endless fragments were all closed.
- **WebSocket protocol:** reserved bits, an illegal opcode, an oversized ping, a binary frame, invalid UTF-8, nested JSON, and 1,000 pipelined echoes that came back in order.
- **Slowloris and half-open:**
  - 60 dribbling sockets were all closed, while 5 of 5 legitimate clients were served during the attack.
  - A silent socket and a stalled partial head were closed after the 3 s head timeout.
  - An authenticated client that ignores pings, and one stalled mid-frame, were dropped after 2.0 s with a 1 s ping.
- **Churn:**
  - 300 connections reset or closed at every stage.
  - 120 parallel authenticated clients.
  - An authenticated client that sends 200 x 60 KB echo requests and never reads.
  - The server stayed alive after every group, measured by an authenticated echo, a page fetch, and no supervisor restart.

Git: commit `6e561d0` is pushed to `origin/rebuild` (verified: HEAD equals origin/rebuild). No CI was triggered.

## Files written
All under `/home/ali/work/mithnah/spikes/remote/`:
- `CMakeLists.txt`, `README.md`, `run.sh`
- `server/RemoteServer.h`, `server/RemoteServer.cpp`, `server/main.cpp`, `server/web.qrc`
- `web/index.html`
- `test/e2e.mjs`, `test/raw.py`, `test/wslib.py`, `test/supervisor.py`
- `test/package.json`, `test/package-lock.json` (playwright 1.66.0)

Evidence is in `/home/ali/work/mithnah/out/remote/`: `e2e.txt`, `raw.txt`, `server.log`, `run.out`, `run2.out`, and 4 screenshots. This directory is gitignored.

## Facts verified (measured here) vs assumed
**Verified**
- `QWebSocketServer::handleConnection(QTcpSocket*)` works with a peeked, still-buffered request head on Qt 5.15.2 gcc_64. Both Chromium and WebKit handshake successfully on the same port as the page. This matches the director's claim (https://doc.qt.io/qt-5/qwebsocketserver.html). No second `readyRead` is needed.
- The `mithnah-qt` image already contains QtWebSockets, so no extra Dockerfile was needed.
- Qt 5.15.2 does not enforce RFC 6455's rule that a server must close on an unmasked client frame. It accepted and answered one. `raw.py` records this as informational.
- Qt's `QWebSocketServer` accepts any Sec-WebSocket-Key. I added my own check that the key decodes to 16 bytes and that the version is 13.
- `QAbstractSocket::error` is deprecated in 5.15, so the code uses `errorOccurred`.
- `QtNetwork` prints `qt.network.ssl: QSslSocket: cannot resolve ...` at startup. It is only a warning, because we use no TLS. Running without OpenSSL on Windows should be the same; that is not verified there.

**Assumed or not measured**
- Windows/MinGW behaviour of this server. It was only built and run on Linux (gcc, ASan). `main.cpp`'s SIGTERM handling is Unix-only (`#ifdef Q_OS_UNIX`); a Windows quit path is not written. The CMake file has the W2 defines for Windows but they were not compiled.
- Anything about WebSocket throughput under load. The 1,000 round trips took about 0.2 s over loopback with ASan.

## Problems & recommendations
1. **Not a real device.** The browsers are Playwright's Chromium (Pixel 7 profile) and WebKit (iPhone 14 profile) on Linux. Device emulation is not real Android Chrome or iOS Safari. WebKit also reports `maxTouchPoints=0`. Phase 0 still owes a manual test on a real phone, including iOS Safari's handling of plain `ws://` from an `http://` LAN page.
2. **Eviction trade-off.** At 16 pending connections the oldest is evicted, which is why slowloris did not block legitimate clients. In the 120-parallel-clients burst, only 16 clients were served and 104 were dropped. That is fine for realistic phone counts. If a burst of more than 16 phones is possible, raise `maxPending` or add per-IP limits. Per-IP limits are not implemented.
3. **Authenticated non-reader.** A client that holds the token and never reads its echoes can make the server queue up to roughly 12 MB (200 x 60 KB) in memory. The server survived that test, but there is no write-buffer cap or rate limit. Add one in Phase 5.
4. **Token in the query string** is supported because the order asked for it, but it is a weaker option (browser history, logs). The phone page uses the URL fragment, sent in the first message.
5. **Echo is a spike protocol.** The real command protocol and its schema are not part of 0c.
6. **A shutdown bug found and fixed.** LSan reported leaks when connections were still open at SIGTERM. I added `RemoteServer::shutdown()`. After that, the leak reports stopped appearing; I did not isolate the exact leaked object before the fix. Windows needs its own graceful-quit hook.
7. **Environment.** The Playwright image (about 3.5 GB) is now cached locally. The `run.sh` check takes about 3 minutes, much of it the ASan server's container start-up.