# Spike 0c: HTTP page + token-checked WebSocket on ONE port (QtCore + QtNetwork + QtWebSockets only)

```bash
spikes/remote/run.sh        # needs docker, image mithnah-qt (spikes/env) and mcr.microsoft.com/playwright:v1.66.0-jammy
```

Builds `server/` with ASan+UBSan inside `mithnah-qt`, starts it through `test/supervisor.py`, runs `test/e2e.mjs`
(Playwright: Chromium with the Pixel 7 profile, WebKit with the iPhone 14 profile), then `test/raw.py`, stops the server gracefully
(SIGTERM, so LeakSanitizer runs) and fails on any sanitizer line in `out/remote/server.log`. Evidence lands in `out/remote/`.

Design (`server/RemoteServer.cpp`): `QTcpServer::incomingConnection` -> per connection we `peek()` the request head (bytes stay in the
socket buffer), validate it, and either answer it (fixed embedded page for `GET /` and `/index.html`, everything else 404/405) or, for
`Upgrade: websocket` on `/ws`, hand the socket to `QWebSocketServer::handleConnection(QTcpSocket*)`, which reads the buffered head and
does the RFC 6455 handshake. Limits: 8 KiB head, 64 headers, 5 s head timeout, 16 pending connections (oldest evicted), 8 authenticated
clients (least recently active evicted), 64 KiB WebSocket frame/message, 5 s auth timeout, ping every 15 s and drop after two silent intervals.
Host must be an IP literal, `localhost` or `--allow-host`, with our port; a browser `Origin` must equal `http://<Host>`.
Auth: first text message `{"type":"auth","token":...}` or `?token=` on the upgrade; anything else before auth closes with 1008.
