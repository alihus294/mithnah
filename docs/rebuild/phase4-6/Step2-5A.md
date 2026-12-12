# 5A remote server: report

## Status: PARTIAL
The work is done and green on Linux. Windows CI is **not green yet**: the one 5A failure there was in my test client. It is fixed, but CI has not re-run it.

Local commits on `rebuild`, own files only, **not pushed by me**: `cc84c50`, `ad7b907`, `fcbc8a9`. Another session already pushed up to `5a40eaa`, which includes `cc84c50`. **`ad7b907` and `fcbc8a9` still need a push and a Windows run.**

| Check | Result |
|---|---|
| Every valid example accepted, every invalid one rejected by the C++ validator | PASS, Linux and Windows |
| Auth matrix: 24 command types, all wall-only names and 3 unknown names before auth | PASS on Linux. Windows: see below |
| Flood, 20 consecutive runs under ASan+UBSan with leak check | PASS, zero reports. Now part of every sanitizer ctest (2 runs otherwise) |
| Raw malformed suite | PASS on Linux (normal, ASan). The `cc84c50` version also passed on Windows |
| 3 time zones | PASS (details below) |
| MinGW 8.1 build with `-Werror` | PASS in CI at `cc84c50` |
| `test_remote_server` on Windows | **FAIL in CI** at `cc84c50` (13 passed, 61 failed). Fixed in `fcbc8a9`, unverified |
| `tools/ci/hygiene.sh` | OK, but it does not scan `remote/` |

## Evidence
Final ASan+UBSan run (`ctest -R remote`):
```
1: Totals: 236 passed, 0 failed   (protocol)
2: Totals: 46 passed, 0 failed    (units)
3: Totals: 74 passed, 0 failed    (real-socket server)
4: raw suite: 173 checks, 0 failed
5: flood: 20 runs, 0 failed, exit code 0, 0 sanitizer lines, 82 s
100% tests passed, 0 tests failed out of 5
```
- **Each flood run:** 120 auth attempts, 120 garbage clients, 300 churned connections, 60 idle, 40 page requests and 2 ping-only non-readers. Meanwhile a working phone must keep getting answers and a device is revoked mid-run.
- **Time zones:**
  - Full suite, normal build: 72/72 under UTC, Asia/Baghdad and America/New_York, at `5a40eaa` plus the `ad7b907` changes.
  - After the last fix I re-ran only the 5 remote tests, in all three zones: 5/5.
  - ASan ran only the remote tests, in one zone.
- **Windows CI run 48999121258** (`5a40eaa`): protocol, units, raw (166 checks) and flood (2 runs) passed. The job also fails on `test_app_runtime` and `test_update_download`, which are not mine.

## Red then green
I broke each guard in a scratch copy; the matching test failed. The unmodified code passes.

| Guard broken | Failure |
|---|---|
| `deleteLater` replaced by `delete` | `ERROR: AddressSanitizer: heap-use-after-free ... Connection::abortNow() connection.cpp:205` in the flood and raw suites |
| Auth gate removed | `authMatrix(state.get)` Actual `""`, Expected `"auth_required"` |
| Duplicate-key check removed | `dup-key-escaped-name.json` Actual `"wall_only"`, Expected `"bad_json"` |
| Push no longer held until the reply (S14) | Actual `"state.slideshow"`, Expected `"ack"` |
| Origin check removed | Actual `101`, Expected `403` |
| 512 KiB queue cap removed | `FAIL non-reader (commands) is dropped ... 15.0 s` |
| Revoke, per-IP limiter, "server_full consumes nothing" | matching tests failed |

**Server bug found by the tests and fixed:** a binary frame before auth was not counted by the per-IP limiter (Actual 1, Expected 2).

**Windows failure:** all 61 failures are a missing last message or close code in the QWebSocket **test client**.
- The Qt source shows `disconnected` is emitted before the queued `processData` runs.
- In the same CI run, the raw client's strict check received `auth_required` and close 4401, so the server does send them.
- The test client now waits for them, and the raw suite checks 8 pre-auth refusals plus revocation strictly on the wire.

## Files
- `/home/ali/work/mithnah/remote/server/`: library `mithnah_remote_server`, plus `testhost/` (`remote-testhost`; control commands listed in `testhost/control.h`)
- `/home/ali/work/mithnah/tests/integration/remote/`: 3 C++ tests, `raw_suite.py`, `flood_suite.py`, `wsraw.py`

The only download was the Qt WebSockets 5.15.2 source, for reading only and not in the repo: https://download.qt.io/archive/qt/5.15/5.15.2/submodules/qtwebsockets-everywhere-src-5.15.2.tar.xz, SHA-256 `a0b42d85dd34ff6e2d23400e02f83d8b85bcd80e60efd1521d12d9625d4a233f` (Qt open-source licence).

## Not verified
- The `test_remote_server` fix on Windows.
- My changes on top of the newest app commits: the last tested tree was `9dd15d0` plus my changes, while `fcbc8a9` sits on `0229b24`.
- The 5B page suite against the final server. 5B's commit message reports 74 passed, 50 mock-only skipped on the testhost. Since then I only added a `connections` field to the control status.
- Real phones, a real network or IP change, and port sharing on Windows. Address change was tested with the container's own private address.
- Non-reader memory: the drop is proven, but RSS barely moves (0-12 KiB), so it is weak evidence of the bound.

## Deviations from the README
1. Invalid UTF-8 frames are closed 1007 by Qt, before our code sees them, not answered with `bad_json`. Per the Qt source, unmasked client frames are also accepted (not tested).
2. Core allows 8 paired devices and 90 idle days; the README says 16 and 180 [P]. The server follows core.
3. Announcements: the protocol allows 240 code points, ConfigStore 240 UTF-16 units. Long emoji-heavy text gets `invalid_payload`.
4. A client that only sends pings and never answers ours is dropped by the ping timer, because Qt hides incoming pings.

## Open items for the director
1. Push `ad7b907` and `fcbc8a9`, then check Windows CI.
2. Phase 7 must implement `WallBridge` (dashboard content, current Hijri month, busy state). Config names may be 120 characters but the dashboard schema allows 80/80/60, so clip with `wireText()`.
3. Extend `hygiene.sh` to `remote/`, and add `remote.*` error codes to the catalogue.
4. The limit of 4 unauthenticated connections per address also counts page downloads. A browser opening extra connections could have one refused, so test on real phones.
5. Coordinates far from any city take the nearest city's time zone (README open item 6).
6. `cities.json` has a bad name: id 7259466, "Redford DUPLICATE OF https://www.geonames.org/...".
7. `resumeDevice` updates last-seen even when the reply is `server_full`.
8. Packaging must ship Qt5Network and Qt5WebSockets (6C). Not checked.

## Side effect to know about
Early on I unpacked a HEAD export over another worker's scratch snapshot, `/tmp/claude-1000/s/303728979244/scratchpad/src`. Their `dbuild.sh` re-syncs it on each run, but a build of theirs around 18:57 may have seen the older `app/CMakeLists.txt`. No repo file was affected.

