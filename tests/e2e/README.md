# tests/e2e: the phone page against a wall (work order 5B)

Playwright in the official image `mcr.microsoft.com/playwright:v1.66.0-jammy`, two mobile profiles: Chromium (Pixel 7) and WebKit (iPhone 13).
The page is `remote/web`; the wall is one of two backends, chosen by `E2E_WALL`:

| Backend | What | How to run |
|---|---|---|
| `mock` (default) | `harness/mock-wall.mjs`, an in-process stand-in that checks every frame of the page against `$defs/ClientMessage` and every frame it sends against `$defs/ServerMessage` (ajv), plus Host/Origin, the S9 headers, the auth state machine and the close codes | `tests/e2e/run.sh [spec] [--project=...]` |
| `testhost` | the real `remote-testhost` (work order 5A, `remote/server/testhost`), driven through its control port | build it, then `tests/e2e/run-testhost.sh [spec] [--project=...]` |

Both run unit tests first (`node --test unit/*.test.mjs`: pure logic of `core.js` and the static rules of the page: no inline script or style, no
external URL, no `innerHTML`, no geolocation, size budget) and print the size report.

The testhost needs Qt, so it runs in the `mithnah-qt-dev` image under `harness/testhost-supervisor.py` while Playwright runs in its own image; both use
`--network host` and share a state folder. A fresh data folder and port per test; "restart" quits the testhost and the supervisor starts it again on the
same port and data folder (paired phones live there). Build: `docker run --rm -v "$REPO":/src -v /tmp/e2e-build:/b mithnah-qt-dev bash -c "cmake -S /src -B /b -G Ninja && cmake --build /b --target remote-testhost"`.

## What is checked

pairing (QR fragment cleared at once and never stored; 6-digit code in three digit scripts; wrong code and attempts left; locked and rate limited;
resume after reload; revoked token), home, every control (slideshow next/prev/first/last/goto/blank/close, tracker open/rakahs/next/prev/reset/close,
two-tap), library (tabs, paging by 60, folded search, open on the wall), settings (announcement edit with cleaning and 240 limit, Hijri correction, city
search, far-move confirmation, manual coordinates, time sync, forget this phone), reconnect (revoke, restart, wall down, 4409, 4503, mute socket), and
the mock wall's device rule (`unit/mock-wall.test.mjs`: eight phones, a ninth pairing evicts the least recently used, no "busy" refusal, no expiry by time; phase 7 decision 6), the four removed settings staying off the page (`unit/static.test.mjs`), and the page itself: every request and socket stays on the wall's origin, no CSP violation, targets of at least 52 px, no horizontal overflow, hostile text
shown as text. Specs marked `requireMock` need controls only the mock has (hold pushes, inject a push at a chosen rev, mute a socket) and are skipped on
the testhost.

## Pinned tools (npm registry, official; SHA-256 measured 2026-12-12)

| Package | Licence | Tarball SHA-256 |
|---|---|---|
| @playwright/test 1.66.0 | Apache-2.0 | 9bfe244027a8a9dcc0cbdce8d990b7e67794845bf412900dd908146b991fc456 |
| playwright 1.66.0 | Apache-2.0 | b32ea4c01fcedb2ed06dbb1c220834880fd7429f5f34070430fd44f0d1ea4569 |
| playwright-core 1.66.0 | Apache-2.0 | 48c71e982a7bfa578df2dd534f26aab915d19e85ea7aa931ea550da25ef30890 |
| ws 8.23.2 | MIT | 7140edf243cddb2cfa0a7754277d01cf9420c86530a5ecf427a76ef3fb50ab88 |
| ajv 8.20.0 and its four dependencies | MIT / BSD-3-Clause | see `remote/protocol/README.md` section 11 |

URLs are the `resolved` fields of `package-lock.json` (`https://registry.npmjs.org/<name>/-/<file>.tgz`); `npm ci` checks the lockfile's sha512.
