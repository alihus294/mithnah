# Mithnah remote-control protocol, version 1 (normative)

This file and `remote-protocol.schema.json` together define the contract between the wall app (the **server**, Phase 5 `remote/server/`) and the phone page (the **client**, `remote/web/`). Both sides are tested against them. The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119.

- The **schema** (JSON Schema draft 2020-12) defines every message's shape. `$defs/ClientMessage` is phone to wall; `$defs/ServerMessage` is wall to phone.
- This **README** defines everything a schema cannot: the auth state machine, the limits, the server rules and what each command does.
- The **examples** in `examples/valid/` and `examples/invalid/` are executable: `cd tools/protocol && npm ci && node validate.mjs` checks them against the schema. It also checks the three tables in this file (wall-only, error codes, mapping).

Each number below is labelled with its source:
- **[D]**: fixed by the director, in `docs/rebuild/spec/DIRECTOR-VERDICT.md` or decision 8 of `docs/rebuild/PHASE1-ORDERS.md`.
- **[0c]**: the value in spike 0c's code (`RemoteLimits` defaults in `spikes/remote/server/RemoteServer.h`). The 0c test runs shortened some timers (3 s head timeout, 1 s ping), so a [0c] timer value is the spike default, not a measured optimum.
- **[P]**: proposed by work order 1D and not yet approved. Every [P] value is listed under "Open items".

## 1. Transport

- **T1 [D]** One TCP port serves both HTTP and WebSocket, using `QWebSocketServer::handleConnection` (0c showed it works). The QR code and the wall show `http://<private IPv4>:<port>/`.
- **T2 [D]** HTTP serves only fixed resources compiled into the binary, with `GET` and `HEAD` only. Any other method gets 405. An unknown path gets 404. **[P]** A request target with a query string gets 400, so no flow can ever put a secret in a query.
- **T3** The WebSocket endpoint is `GET /ws` with `Upgrade: websocket`, version 13, and a key that decodes to 16 bytes [0c].
- **T4** Text frames only. A binary frame closes the connection with 1003 [0c]. Each text message is exactly one UTF-8 JSON object, which is one protocol message.
- **T5** No TLS (accepted in the verdict [D]). Everything on the LAN is cleartext, so a LAN observer can read the device token. That is the residual risk the verdict accepts. The limits in section 7 keep a stolen token from doing more than an operator could.

## 2. Envelope

Every message, in both directions:

| Field | Type | Rule |
|---|---|---|
| `v` | integer | Protocol version; MUST be `1`. Any other value: error `unsupported_version`, then close 4400. |
| `type` | string | One of the closed lists `$defs/ClientType` / `$defs/ServerType`. |
| `id` | string | 1-36 chars `[A-Za-z0-9_-]`, chosen by the sender. The client SHOULD make ids unique per connection. |
| `re` | string | Server only: the `id` of the client message being answered. Required on `auth.ok`, `auth.paired`, `ack`, `library.result`, `location.cities` and `time.synced`. Present on `error` and `state.snapshot` when they answer a request. |
| `payload` | object | Always present, `{}` when empty. Shape fixed per `type`. Unknown fields are rejected (`additionalProperties: false` everywhere). |

No other top-level field is allowed. In particular, there is no `token` field: auth happens once per connection (section 3).

A request gets exactly one direct reply, either a success reply (`ack`, or a typed result) or `error`. A state change caused by a command is announced to **all** authenticated connections, the sender included, by a `state.*` push. The server sends the sender's direct reply before that push. Each push carries `epoch` (a random id per server run) and `rev` (a monotonic revision within that epoch). The client MUST ignore a push whose `rev` is lower than the last one it applied for the same `epoch`. A new `epoch` means the wall restarted; the client then takes the next snapshot as-is.

## 3. Pairing and authentication

### 3.1 Secrets

| Secret | Size | Lifetime | Where it travels | Where it is stored |
|---|---|---|---|---|
| Pair token | 256 bits from the CSPRNG, base64url (43 chars) | **2 min** [D], one use | QR code, **in the URL fragment only**: `http://<ip>:<port>/#p=<pairToken>`. Browsers do not send the fragment in HTTP requests. The page reads it, removes it at once with `history.replaceState`, and sends it in `auth.pair` | Server memory only |
| Pair code | 6 decimal digits, uniform (CSPRNG, rejection sampling) | Same 2 min as the pair token; **5 attempts per code** [D] | Shown on the wall, typed by the operator, sent in `auth.pair` | Server memory only |
| Device token | 256 bits from the CSPRNG [D], base64url (43 chars) | Until revoked on the wall or forgotten by the phone. **[P]** It also expires after 180 days unused | Sent to the phone exactly once, in `auth.paired`; then only inside `auth.resume` | Server: `secrets.json` keeps only `SHA-256(token)`, never the token [D]. A fast hash is enough for a 256-bit random value. Phone: `localStorage`, so the phone stays paired across browser restarts |

**[D]** A token is never placed in a URL, a query string, a command line, an environment variable, a log line, a config export or a diagnostics bundle. The pair token in the QR fragment is the single, deliberate exception, explained in the table above. It is one-use, lives 2 minutes, never reaches the server in an HTTP request, and is scrubbed from the address bar on load. See open item 1.

### 3.2 Pairing state machine (one per wall app)

```
            operator opens "اقتران هاتف" on the wall (settings PIN applies if set)
  CLOSED ───────────────────────────────────────────────────────────────► OPEN(secrets S, attemptsLeft=5, expiresAt=now+120s)
    ▲                                                                       │
    │ operator closes it, or 10 min [P] without a successful pairing        │
    └───────────────────────────────────────────────────────────────────────┤
                                                                            │ any of: expiry · pairing success ·
                                                                            │ attemptsLeft reaches 0 · global failure trip (3.4)
                                                                            ▼
                                                     ROTATE: discard S, make new S', attemptsLeft=5, expiresAt=now+120s → OPEN
```

- In CLOSED, no pair secret exists, and every `auth.pair` gets `pair_expired`.
- A correct pair token **or** a correct code consumes **both** secrets of that pair (one pairing per QR), and the server rotates them at once. The wall shows "تم اقتران <deviceName>" and keeps the screen open for the next phone.
- A wrong code decrements `attemptsLeft` for that code, whichever IP sent it. At 0, the reply is `pair_code_locked`, the code and token are rotated, and the wall shows the new ones.
- A wrong or expired pair token gets `pair_expired`. It counts as a failure for the per-IP limiter (3.4), but not against `attemptsLeft`.
- Comparisons of pair token, code and device-token hash MUST be constant-time.
- **[P]** At most 16 paired devices. Pairing a 17th gets `busy` ("remove a device in settings").

### 3.3 Connection state machine (one per TCP connection)

```
 ACCEPTED ──head ok, GET page──► served, closed
    │ head ok, valid upgrade on /ws, Host and Origin ok (S8)
    ▼
 WS_PREAUTH  (auth timer 5 s [0c]; only auth.pair / auth.resume accepted; max 1 auth message)
    │  auth.resume ok ─► send auth.ok ─────────┐
    │  auth.pair ok ──► send auth.paired ──────┤
    │                                         ▼
    │                                 AUTHED: send state.snapshot, then pushes; commands accepted
    │                                         │  revoke / forget / limit abuse / shutdown / replaced
    │  timeout, bad JSON, non-auth type,      ▼
    │  failed auth, rate-limited ──────► CLOSING (terminal; one-way; every handler returns early) ─► closed, deleteLater
```

- In WS_PREAUTH, the first message MUST be `auth.pair` or `auth.resume`.
  - Anything else, including a schema-valid command, gets error `auth_required`, then close **4401**. Nothing is executed.
  - Invalid JSON or an invalid envelope gets close **4400**.
  - A failed auth gets error `auth_failed`, `pair_expired`, `pair_code_locked` or `rate_limited`, then close **4401**. An `auth.resume` whose token matches no record always gets `auth_failed`. The server deletes revoked and expired records (no tombstones), so it cannot and does not say why.
- One auth message per connection. A second `auth.*` after success gets `already_authenticated`, and the connection stays open.
- **How "every WebSocket message requires the token" [D] is met.** Auth is bound to the connection once. Before every command, the server MUST look up the connection's `deviceId` in the live device table, and if the device is gone it MUST refuse with `token_revoked` and close 4403. Revoking a device on the wall closes all of that device's open connections in the same event-loop turn: `session.closing {reason:"revoked"}`, then close 4403. So no message is ever executed for a token that is no longer valid. See open item 2.
- **[P]** At most 2 open connections per device. A third one replaces the oldest, which gets `session.closing {reason:"replaced"}` and close 4409.

Close codes: 1000 normal; 1001 server shutdown (after `session.closing {reason:"server_shutdown"}`); 1003 binary frame; 1009 message too large; **4400** malformed message before auth, or bad-message abuse after auth; **4401** auth required, failed or timed out; **4403** token revoked or forgotten; **4409** replaced by a newer connection of the same device; **4429** rate-limit abuse. The phone page MUST NOT auto-reconnect after 4401 or 4403. It shows the pairing screen instead (0c showed the "no retry loop" pattern).

### 3.4 Auth rate limits (decision 8 [D]; numbers [P])

- **Per source IP:** after 5 failed auth messages within 10 minutes, every auth message from that IP gets `rate_limited` with `retryAfterSec`, and the connection is closed 4401. Nothing is evaluated. The backoff doubles from 30 s and is capped at 15 min. A successful auth from that IP resets the count.
- **Global:** more than 30 failed auth messages within 10 minutes, across all IPs, rotates the pair secrets and refuses every `auth.pair` for 60 s. This bounds a code guess spread over many addresses: each code gives at most 5 guesses in 10^6 before it rotates.
- **Per code:** 5 attempts [D] (3.2).
- These counters live in memory. A restart clears them, but a restart also discards every pair secret, so nothing stays guessable across a restart.

## 4. Message catalogue

### 4.1 Phone to wall (`$defs/ClientType`; deny by default)

| Type | Payload | Effect | Success reply |
|---|---|---|---|
| `auth.pair` | `method` `qr` + `pairToken`, or `code` + `code`; `deviceName` | Pair this phone (3.2) | `auth.paired`, then `state.snapshot` |
| `auth.resume` | `deviceToken` | Authenticate a paired phone | `auth.ok`, then `state.snapshot` |
| `state.get` | `{}` | Full refresh | `state.snapshot` with `re` |
| `slideshow.next` / `.prev` / `.first` / `.last` | `ifRev?` | Navigate by page. Navigation clears blank (must-keep) | `ack {rev}` |
| `slideshow.goto` | `page` (0-based), `ifRev?` | Clamped to `[0, pageCount-1]` (must-keep "GOTO clamped"); out of range is not an error | `ack` |
| `slideshow.blank` | `on?`, `ifRev?` | Explicit when `on` is given, toggle when it is absent (must-keep). The phone page SHOULD send `on` computed from the last state | `ack` |
| `slideshow.close` | `ifRev?` | Close the deck. The phone asks for a two-tap confirm first | `ack` |
| `library.browse` | `kind`, `offset`, `limit` ≤ 60 | List decks of a kind in display order (alias table and `LEGACY_ORDER`). Hidden (incomplete) decks are never listed | `library.result` |
| `library.search` | `query`, `kind?`, `offset`, `limit` ≤ 60 | Search on the folded form (no tashkeel, unified alef/ya/ha), so كميل finds كُميل | `library.result` |
| `library.open` | `kind`, `id` | Open the deck on the wall at page 0 and replace any open deck. `tasbih` uses the one-page layout. Unknown or hidden id: `not_found` | `ack` |
| `tracker.open` | `rakahs?` (2/3/4) | Open the rakah tracker, set rakahs if given, clear "display only" | `ack` |
| `tracker.next` / `.prev` | `ifRev?` | Step: rakah 1..N, then tasbih | `ack` |
| `tracker.reset` / `.close` | `ifRev?` | Destructive; the phone asks for a two-tap confirm first | `ack` |
| `tracker.setRakahs` | `rakahs` | Change rakahs without opening | `ack` |
| `announcement.set` | `text` ≤ 240 code points, `enabled?` | Goes through ConfigStore: validated, undoable, persisted. The server trims surrounding whitespace. Length is counted in Unicode code points, as JSON Schema `maxLength` counts it | `ack` |
| `hijri.correction.set` | `delta` -1/0/+1, `forMonth {year, month}` | Correction for the current Hijri month only; it expires at month end [D]. If `forMonth` is not the current base month: `conflict` | `ack` |
| `location.searchCities` | `query`, `limit` ≤ 20 | Search the bundled offline city database [D] | `location.cities` |
| `location.setCity` | `cityId`, `confirmFar?` | Set location and time zone from the city. Farther than 50 km from the current location without `confirmFar:true` gives `confirm_required` with `distanceKm`. It asks, never blocks [D] | `ack` |
| `location.setCoords` | `lat`, `lng`, `source` `manual`/`gps`, `nameAr?`, `accuracyM?`, `confirmFar?` | As above. The time zone comes from the nearest bundled city (open item 6) | `ack` |
| `time.sync` | `phoneUtcMs` | One-tap time correction from the phone clock [D]; see open item 5 | `time.synced` |
| `device.forget` | `{}` | Logout: delete this phone's own device record | `ack`, then `session.closing {forgotten}` and close 4403 |

`ifRev` (optional on navigation and tracker steps): if the topic changed after revision `ifRev`, the command is not executed and the reply is `conflict` with `currentRev`. This replaces the old 409 path. A phone that acts on a stale screen, for example CLOSE after someone else opened a new deck, gets the fresh state instead of a surprise.

Commands that need state: slideshow navigation, blank and close with no open deck get `no_deck`. Tracker steps while the tracker is closed get `tracker_closed`. While the wall is in a state where remote changes must wait (onboarding, an update being applied), every mutating command gets `busy`.

### 4.2 Wall to phone (`$defs/ServerType`)

| Type | When | Payload |
|---|---|---|
| `auth.paired` | Reply to a successful `auth.pair` | `deviceId`, `deviceName`, `deviceToken` (the only time it is sent), `epoch` |
| `auth.ok` | Reply to a successful `auth.resume` | `deviceId`, `deviceName`, `epoch` |
| `ack` | Command accepted and applied | `rev?`: the revision that reflects it |
| `error` | Any refusal; `re` when it answers a request | `code` (section 6), `messageAr` (friendly Arabic, shown as-is), optional `retryAfterSec`, `attemptsLeft`, `distanceKm`, `currentRev`, `field` |
| `state.snapshot` | After auth; reply to `state.get` | `epoch`, `rev`, `dashboard`, `slideshow`, `tracker` |
| `state.dashboard` | Prayer, Hijri, location, announcement, config or clock-warning change; the minute tick when the next prayer changes | `epoch`, `rev`, `dashboard` |
| `state.slideshow` | Any slideshow change from any source (wall keys, another phone, crash-resume) | `epoch`, `rev`, `slideshow` (pages of the deterministic paginator: `page` of `pageCount`) |
| `state.tracker` | Any tracker change from any source | `epoch`, `rev`, `tracker` |
| `library.result` | Reply to browse or search | `offset`, `total`, `items` ≤ 60 (`kind`, `id`, `titleAr`, `subtitleAr?`, `review`) |
| `location.cities` | Reply to `location.searchCities` | `items` ≤ 20 |
| `time.synced` | Reply to `time.sync` | `offsetMs` (phone minus wall), `applied` |
| `session.closing` | Just before the server closes an authenticated socket | `reason`: `revoked` (wall revoked or token expired), `forgotten` (after `device.forget`), `server_shutdown`, `replaced` (section 3.3) |

`dashboard` carries prayer times as `{utcMs, local:"HH:MM"}`, with `local` in the mosque's time zone. The phone therefore needs no time-zone data, and it formats 12/24 h itself from `clockFormat`. `serverTimeUtcMs` lets the phone run its countdown against the wall's clock and not its own. The pairing code and the settings PIN are never part of any push. The old `connection.pin` leak is gone: the schema rejects it, as `examples/invalid/server-snapshot-pin-leak.json` shows.

## 5. Phone-allowed vs wall-only

**Phone-allowed [D]:** slideshow; library browse, search and open; tracker; announcement text; Hijri correction; location by city or coordinates; time sync. Section 4.1 is the complete list. The server dispatches through one allowlist table keyed by `type`, and **any type not in `ClientType` is refused**. The names below are reserved. Because they are not client types, the schema rejects them. A server that sees one MUST answer `wall_only` (other unknown names get `unknown_type`) and MUST have no code path from the remote server to these actions.

<!-- wallonly:begin -->
| Action | Reserved name | Why wall-only |
|---|---|---|
| Set, change or clear the settings PIN | `pin.set` `pin.change` `pin.clear` `pin.verify` | Verdict: changing or clearing requires the current PIN, on the wall |
| Config import | `config.import` | Verdict: wall-only; it replaces the whole config |
| Config export | `config.export` | 1D: an export holds mosque data; it is only written to USB from the wall |
| Quit / kiosk unlock | `app.quit` `kiosk.unlock` | Verdict: wall-only (kiosk close requires the PIN) |
| Update check and install | `update.check` `update.install` | Verdict: wall-only |
| Open the pairing screen | `pairing.open` | 1D: pairing must start from a person standing at the wall |
| List or revoke paired devices | `device.list` `device.revoke` | 1D: device management is a security setting; a phone may only forget itself (`device.forget`) |
| Prayer method, madhab, adjustments, other settings | `config.set` | Verdict: not on the phone-allowed list; only the announcement text is |
| Forgotten-PIN reset | `pin.reset` | Verdict: USB marker plus on-wall confirmation |
| Diagnostics export | `diagnostics.export` | Verdict: "save diagnostics to USB" button on the wall |
<!-- wallonly:end -->

## 6. Error codes

`messageAr` is the operator-facing text. The phone shows it as-is and never shows the code.

<!-- errors:begin -->
| Code | Meaning | Connection after |
|---|---|---|
| `bad_json` | Frame is not valid JSON | Pre-auth: close 4400. Authed: stays (abuse rule S12) |
| `bad_envelope` | JSON is not an object, or `v`/`type`/`id`/`payload` is missing or malformed, or an extra field | As `bad_json` |
| `unsupported_version` | `v` is not 1 | Close 4400 |
| `unknown_type` | `type` is not a client type and not a reserved wall-only name | As `bad_json` |
| `invalid_payload` | Payload breaks the schema; `field` names the first bad field | As `bad_json` |
| `too_large` | Message over the size limit (Qt closes with 1009) | Closed |
| `auth_required` | Non-auth message before auth, or auth timeout | Close 4401 |
| `auth_failed` | Wrong pair code (`attemptsLeft` set), or an `auth.resume` token that matches no device record. Unknown, revoked, forgotten and expired tokens are indistinguishable here, because the server keeps no tombstones | Close 4401 |
| `pair_expired` | No pairing open, pair token expired, rotated or wrong | Close 4401 |
| `pair_code_locked` | 5 wrong attempts on this code; the wall now shows a new one | Close 4401 |
| `token_revoked` | Only on an **authenticated** connection: its device record disappeared (revoked on the wall, or expired) and the per-command live check caught it, or the revocation itself is being announced | Close 4403 |
| `already_authenticated` | Second auth message on an authenticated connection | Stays |
| `wall_only` | Reserved wall-only name (section 5) | Stays |
| `rate_limited` | Section 7.2 limit hit; `retryAfterSec` set; nothing executed | Stays, unless abuse (4429) or pre-auth (4401) |
| `not_found` | Unknown or hidden deck id, or unknown city id | Stays |
| `no_deck` | Slideshow command with no open deck | Stays |
| `tracker_closed` | Tracker step while the tracker is closed | Stays |
| `conflict` | `ifRev` stale, or `forMonth` is not the current month; `currentRev` set | Stays |
| `confirm_required` | Location move over 50 km without `confirmFar`; `distanceKm` set | Stays |
| `busy` | Wall cannot take remote changes now (onboarding, update applying), or device limit reached | Stays |
| `internal` | Server fault; details only in the wall log with a support code | Stays |
<!-- errors:end -->

## 7. Limits

### 7.1 Size limits

| Item | Limit | Source |
|---|---|---|
| HTTP request head | 8 KiB, 64 header lines, complete within 5 s | [0c] |
| Client to server WebSocket message (frame and message) | 8 KiB. Largest schema-valid client message **measured** at 2,995 bytes (`announcement.set` with 240 four-byte code points, all `\u`-escaped, 36-char id). Whitespace padding beyond the cap is simply rejected. Set with `setMaxAllowedIncomingFrameSize/MessageSize` | [P] (0c used 64 KiB) |
| JSON nesting depth of a client message | 4 levels or fewer (the schema needs 3); deeper gives `bad_envelope` | [P] |
| Server to client message | 128 KiB or less. **Measured** worst cases of schema-valid messages (compact UTF-8, every string at its maximum with four-byte code points): `library.result` 105,592 bytes, `location.cities` 23,062, `state.snapshot` 18,153, `error` 1,143. A realistic snapshot (`examples/valid/s-state-snapshot.json`) is 1,866 bytes | [P] |
| Strings | Per schema: announcement 240, device name 40, search 80, deck id 80, message id 36 | Must-keep (240) / [P] |
| Library page | 60 items | Old `LIB_PAGE_SIZE` |
| Paired devices | 16 | [P] |

### 7.2 Rate limits (per authenticated connection, token bucket; nothing executes when refused)

| Class | Rate | Burst | Source |
|---|---|---|---|
| All messages | 10/s | 20 | [P] |
| `library.search`, `location.searchCities` | 3/s | 5 | [P] |
| `announcement.set`, `hijri.correction.set`, `location.setCity`, `location.setCoords` | 1/s | 2 | [P] |
| `time.sync` | 1 per 10 s | 1 | [P] |
| Abuse: more than 100 refused (rate-limited or invalid) messages in 10 s | close 4429 | n/a | [P] |
| Auth attempts | Section 3.4 | n/a | [D] rule, [P] numbers |

### 7.3 Connection limits and timers

| Item | Limit | Source |
|---|---|---|
| Pre-auth connections (head pending or `WS_PREAUTH`) per source IP | 4. A 5th from that IP is refused at once; other IPs' connections are never evicted for it | [D] rule, [P] number |
| Pre-auth connections total | 16. Beyond that, evict the oldest pre-auth connection **of the IP holding the most**, so one LAN host cannot starve the others (fixes the 0c starvation note) | [0c] number, [P] policy |
| Authenticated connections total | 8 | [0c] |
| Authenticated connections per device | 2 (section 3.3) | [P] |
| Auth timeout | 5 s | [0c] |
| Ping | every 15 s; dropped after two intervals without any frame or pong | [0c] |
| Outbound queue per connection | 512 KiB of `bytesToWrite()` (S6), at least four worst-case messages | [D] rule, [P] number |

## 8. Server requirements (decision 8 [D], normative for Phase 5)

- **S1 Ownership.** The server owns every connection object (a QObject parent or an owning container in the server). Each connection has a server-assigned id. Every lambda, timer, queued signal and worker-thread completion refers to a connection by that id (looked up again when it runs) or by `QPointer`, never by a raw pointer that can outlive it. Destruction goes only through `deleteLater()`.
- **S2 Closing is terminal and checked first.** Each connection has a one-way `closing` flag. It is set **before** `close()` or `abort()` is called. Every handler (head read, upgrade, text message, auth timer, ping timer, write-progress, error, disconnected, and any async completion) MUST return early when the connection is closing or its lookup fails. This is the fix for the crash found in the 0c review (`review-0a0b0c.md`: the flood test crashed the server).
- **S3 Auth attempts are rate-limited** as in section 3.4. Failed and successful attempts are counted before any expensive work.
- **S4 No token in a URL or command line.** The server MUST NOT accept any token from a URL, query string, header, cookie, command-line argument or environment variable. The only accepted places are the `auth.pair` and `auth.resume` payloads in the first WebSocket message. Any request target with a query string gets 400 (T2). Logs record `deviceId` and a support code, never a token, a pair code or a hash.
- **S5 Secrets.** All secrets come from `QRandomGenerator::system()`. Comparisons are constant-time. `secrets.json` holds only `SHA-256(deviceToken)` plus `deviceId`, `deviceName`, `createdAt` and `lastSeenAt`. It is written atomically and never included in snapshots, config export or diagnostics.
- **S6 Bounded write queues.** State pushes are coalesced per topic: only the newest unsent `state.dashboard`, `state.slideshow` or `state.tracker` is kept per connection. If a connection's `bytesToWrite()` exceeds 512 KiB, the server marks it closing and aborts it. Memory per connection is therefore bounded. The 0c "authenticated non-reader" grew to about 12 MB.
- **S7 Pre-auth connections are capped per IP** and in total (section 7.3). The head timer and the auth timer run from accept.
- **S8 Origin and Host checks** on every request, before any routing:
  - `Host` MUST equal `<bound private IPv4>:<port>`, `127.0.0.1:<port>` or `localhost:<port>` (DNS-rebinding guard). Otherwise the reply is 421 or 400.
  - On upgrade, `Origin` MUST be present and equal `http://` + the validated Host. Otherwise the reply is 403 with no handshake.
- **S9 CSP** on the page: `default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'`, plus `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer` and `Cache-Control: no-store`.
  - No inline script.
  - `connect-src` MUST NOT contain a bare `ws:` or `wss:` scheme (the 0c spike did; that is not allowed here).
  - The page then reaches only its own server. See open item 3.
- **S10 Binding [D].** Listen only on private IPv4 interface addresses (10/8, 172.16/12, 192.168/16) and loopback. Re-bind when the address changes (the old 8 s IP watcher behaviour) and push the new `connection.url`.
- **S11 Deny by default.** One dispatch table maps each `ClientType` to a handler. There is no reflection and no generic "set config key". Wall-only actions (section 5) have no remote handler.
- **S12 Validation.** Every client message is fully validated before dispatch, with rules equal to the schema: closed field sets, bounds, patterns, code-point lengths.
  - The C++ validator's tests MUST run against every file in `examples/` (valid: accepted; invalid: rejected).
  - After auth, a bad message gets an `error` reply. The connection closes 4400 after 10 bad messages within 60 s [P].
- **S13 Single source of truth.** Commands go through the same `AppState`/`ConfigStore` paths as the wall keyboard, so validation, undo and persistence apply. Every change, from any source, is pushed to all authenticated connections. This fixes old defect 9, where slideshow state was never pushed.
- **S14 Order.** The server sends the direct reply to a command before the push it caused. `rev` increases by one for each applied change.
- **S15 Tests (gate) [D].**
  - Real sockets.
  - An **auth matrix**: every client type sent before auth gets `auth_required` and close 4401, with no side effect.
  - A **malformed-input suite** under ASan and UBSan.
  - A **flood test** run **20 consecutive times under ASan with zero sanitizer reports**, the server alive and answering after every run. The flood covers pre-auth floods, 120 parallel auth attempts, a non-reader and connection churn, as in 0c's `raw.py`.
  - The full server suite **also on Windows** (the MinGW 8.1 build in CI).
  - The Playwright contract test drives the real page against the real binary.

## 9. Mapping of must-keep functions and old phone-UI functions

Sources: the "Must keep" list of `docs/rebuild/spec/spec-content-slideshow-remote.md` (MK), the verdict's phone-allowed list (V), and every function in `build-output/mobile-control.js` (UI, with line). A row with no protocol message carries an explicit disposition. `CLIENT-ONLY` means pure page logic that needs no server data. `NO-MESSAGE` means a server-side behaviour or a deliberate drop. Either way the row cites a decision.

<!-- mapping:begin -->
| # | Source | Function | Message(s) | Notes |
|---|---|---|---|---|
| 1 | MK slideshow | OPEN {deck} | `library.open` `ack` `state.slideshow` | Phone opens by kind+id; the server resolves the deck |
| 2 | MK slideshow | CLOSE | `slideshow.close` `state.slideshow` | Two-tap confirm stays on the phone |
| 3 | MK slideshow | NEXT | `slideshow.next` `state.slideshow` | Page-based (verdict paginator) |
| 4 | MK slideshow | PREV | `slideshow.prev` `state.slideshow` | Page-based; clears blank |
| 5 | MK slideshow | FIRST | `slideshow.first` `state.slideshow` | Not on the old phone; now reachable |
| 6 | MK slideshow | LAST | `slideshow.last` `state.slideshow` | Not on the old phone; now reachable |
| 7 | MK slideshow | GOTO (clamped) | `slideshow.goto` `state.slideshow` | Clamped by the server; old NAV_COMMANDS lacked GOTO (defect 10) |
| 8 | MK slideshow | BLANK (toggle or explicit) | `slideshow.blank` `state.slideshow` | `on` absent = toggle; strict boolean (defect 11) |
| 9 | MK slideshow | Blank reset on navigation | `slideshow.next` `slideshow.goto` `state.slideshow` | Every navigation pushes `blanked:false` |
| 10 | MK slideshow | Tasbih one-page layout | `library.open` `state.slideshow` | `kind: tasbih`, id `tasbih-zahra` |
| 11 | MK slideshow | Single source of truth pushed to wall and phone | `state.snapshot` `state.slideshow` `state.dashboard` `state.tracker` | S13/S14; fixes defect 9 |
| 12 | MK slideshow | Crash-resume of the open deck | `state.snapshot` | Phone sees a new `epoch` and the restored state on reconnect |
| 12a | MK slideshow | Custom deck limits (title 200, body 20,000, id 80, source 120) | `library.open` | Phone opens saved custom duas only (`kind: custom`); creating one, where these limits apply, stays on the wall (open item 7) |
| 13 | MK remote | PIN pairing | `auth.pair` `auth.paired` | Replaced by one-time QR token + 6-digit code (verdict) |
| 14 | MK remote | QR/URL on the wall | `auth.pair` `state.dashboard` | QR carries `#p=<pairToken>`; `dashboard.connection.url` |
| 15 | MK remote | LAN discovery | `NO-MESSAGE` | Server-side: verdict "binds to private IPv4 interfaces only" plus the QR/URL on the pairing screen (S10) |
| 16 | MK remote | Port fallback | `NO-MESSAGE` | 1D: server-side; on EADDRINUSE try the next port, the QR and `connection.url` show the bound port (T1). Not in the verdict; open item 9 |
| 17 | MK remote | IP-change refresh | `state.dashboard` | Re-bind and push the new `connection.url` (S10) |
| 18 | MK remote | Two-tap CLOSE | `slideshow.close` | Confirm UI on the phone; `ifRev` guards a stale screen |
| 19 | MK remote | Library browse | `library.browse` `library.result` | 60 per page |
| 20 | MK remote | Library search | `library.search` `library.result` | Folded server-side search (verdict) |
| 21 | MK remote | GPS handoff | `location.setCoords` `location.searchCities` `location.setCity` | Verdict replaced GPS handoff with city list + coordinates; `source:gps` only where the browser allows it |
| 22 | MK remote | Announcement editing | `announcement.set` `state.dashboard` | 240 code points |
| 23 | MK remote | Tracker controls (rakahs 2/3/4) | `tracker.open` `tracker.setRakahs` `state.tracker` | rakahs limited to 2/3/4 by the schema |
| 24 | MK remote | Same-origin POST check | `NO-MESSAGE` | No POST API remains; replaced by verdict "Origin and Host are checked on upgrade" (S8) |
| 25 | MK remote | CSP | `NO-MESSAGE` | Page header, decision 8 "CSP connect-src self" (S9) |
| 26 | V | Hijri correction | `hijri.correction.set` `state.dashboard` | Current month only (verdict) |
| 27 | V | Location by city | `location.searchCities` `location.cities` `location.setCity` | Offline city DB |
| 28 | V | Location by coordinates | `location.setCoords` | 50 km confirm via `confirm_required` |
| 29 | V | Time sync | `time.sync` `time.synced` | Replaces the NTP check; semantics in open item 5 |
| 30 | V | Device token revocable | `session.closing` `error` | Revocation is done on the wall; the phone gets `revoked` / `token_revoked` |
| 31 | V | Tracker state visible on the phone | `state.tracker` | Fixes renderer-1 defect 9 ("phone tracker commands are blind") |
| 32 | UI :27 | toArabicDigits | `CLIENT-ONLY` | 1D: pure display formatting, no server data |
| 33 | UI :48 | hhmmLocal | `state.dashboard` | Now formats `PrayerTime.local` (mosque zone), not the phone zone |
| 34 | UI :67 | formatRetryDelay | `error` | Uses `retryAfterSec` |
| 35 | UI :77 | countdown | `state.dashboard` | Uses `next.utcMs` and `serverTimeUtcMs` skew |
| 36 | UI :83 | escapeHtml | `CLIENT-ONLY` | 1D: page-side output encoding (the page SHOULD use `textContent` only) |
| 37 | UI :88 | hasValidToken | `auth.resume` `error` | No client-side expiry; the server decides (`auth_failed` closes 4401, and the page shows pairing) |
| 38 | UI :94 | fetchWithTimeout | `NO-MESSAGE` | HTTP API removed: verdict "HTTP serves only fixed embedded resources"; requests go over the WebSocket |
| 39 | UI :104 | authWithPin | `auth.pair` `auth.paired` `error` | `attemptsLeft`, `retryAfterSec` kept |
| 40 | UI :140 | authedPost | `ack` `error` | Generic request/response over the socket |
| 41 | UI :192 | showAuthScreen | `error` `session.closing` | Shown on 4401/4403, `token_revoked`, `forgotten` |
| 42 | UI :197 | showDashboard | `auth.ok` `state.snapshot` | Dashboard shown once the snapshot arrives |
| 43 | UI :203 | switchTab | `CLIENT-ONLY` | 1D: tab UI only, no server data |
| 44 | UI :219 | toast | `ack` `error` | Shows `messageAr` |
| 45 | UI :234 | connectSocket | `auth.resume` | Token in the first message, never in the URL (decision 8) |
| 46 | UI :238 | socket.on('connect' / 'disconnect') | `auth.ok` `session.closing` | Reconnect with backoff except after 4401/4403 |
| 47 | UI :247 | socket.on('slideshow:state' / 'state') | `state.slideshow` `state.dashboard` | Pushes carry the data; no follow-up fetch |
| 48 | UI :251 | disconnectSocket | `CLIENT-ONLY` | 1D: local socket close only; logout is `device.forget` (row 66) |
| 49 | UI :274 | refresh (/api/phone-dashboard) | `state.get` `state.snapshot` | Snapshot replaces `/api/phone-dashboard`; no PIN in it |
| 50 | UI :322 | restartRefreshTimer | `NO-MESSAGE` | 30 s polling replaced by pushes (verdict: phone receives the same pushes) |
| 51 | UI :327 | renderHome | `state.snapshot` `state.dashboard` | mosque, next prayer, events, upcoming, hijri, times |
| 52 | UI :384 | tickCountdown | `state.dashboard` | Client tick on `serverTimeUtcMs` |
| 53 | UI :393 | guardedClick | `CLIENT-ONLY` | 1D: UI debounce kept; the server-side guard is the section 7.2 rate limit |
| 54 | UI :415 | data-tracker="open" | `tracker.open` | Keeps current rakahs |
| 55 | UI :415 | data-tracker="close" (two-tap) | `tracker.close` | Two-tap confirm on the phone |
| 56 | UI :415 | data-tracker="next" | `tracker.next` | Rakah 1..N then tasbih |
| 57 | UI :415 | data-tracker="prev" | `tracker.prev` | `ifRev` optional |
| 58 | UI :415 | data-tracker="reset" (two-tap) | `tracker.reset` | Two-tap confirm on the phone |
| 59 | UI :464 | data-rakahs 2/3/4 (set-rakahs + open) | `tracker.open` `tracker.setRakahs` | One `tracker.open {rakahs}` replaces two requests |
| 60 | UI :476 | data-slide PREV / NEXT / BLANK / CLOSE | `slideshow.prev` `slideshow.next` `slideshow.blank` `slideshow.close` | CLOSE keeps the two-tap confirm |
| 61 | UI :537 | labelFor | `CLIENT-ONLY` | 1D: Arabic button labels, no server data |
| 62 | UI :555 | ensureLibraryLoaded (/api/shia/catalog) | `library.browse` `library.result` | Paged; no whole-catalog download (defect 16) |
| 63 | UI :570 | renderLibrary (filter + paging) | `library.search` `library.browse` | Search moves to the server (folded) |
| 64 | UI :628 | openOnWall | `library.open` | `not_found` for unknown or hidden decks |
| 65 | UI :640 | wireLibrary (tabs, debounced search) | `library.browse` `library.search` | Tabs: dua, ziyarah, taqib (+ tasbih, custom) |
| 66 | UI :913 | btn-logout | `device.forget` | Revokes this phone's own token |
| 67 | UI :683 | renderSettings | `state.dashboard` | mosque, imam, location, method, calendar (`hijri.calendarNameAr`), announcement |
| 68 | UI :699 | refreshSettings | `state.get` | Usually unnecessary: pushes keep it current |
| 69 | UI :735 | PIN reveal on the phone (set-pin) | `NO-MESSAGE` | Dropped: verdict pairing is an on-demand wall screen, and secrets are "never sent to UI, phone or export"; the schema forbids `connection.pin` |
| 70 | UI :765 | btn-save-announce | `announcement.set` | Dirty-draft guard stays on the phone |
| 71 | UI :776 | btn-gps | `location.setCoords` | `source:gps`; city search is the default path (verdict) |
| 72 | UI :830 | requestWakeLock / releaseWakeLock | `CLIENT-ONLY` | Best effort; verdict: wake lock needs a secure context, so it is usually unavailable on the plain-HTTP page |
| 73 | UI :844 | startRefreshLoop / stopRefreshLoop | `state.get` | On becoming visible: refresh or reconnect |
| 74 | UI :858 | onVisibilityChange | `auth.resume` `state.get` | Reconnect if the socket dropped while hidden |
| 75 | UI :876 | onNetworkChange | `auth.resume` | Reconnect on `online` |
| 76 | UI :889 | auth-form submit (4-8 digit PIN) | `auth.pair` | Now a 6-digit code; Arabic-Indic digits converted before sending |
| 77 | UI :913 | btn-refresh | `state.get` | Manual full refresh |
<!-- mapping:end -->

## 10. Open items for the director

1. **Pair token in the QR fragment.** The verdict says "QR with a one-time token", and decision 8 says "token never in URL". 1D reads decision 8 as covering the device token and any long-lived secret. The QR's one-time, 2-minute pair token travels in the URL fragment (not sent to the server, scrubbed on load). The alternative is a QR with the bare URL plus the 6-digit code only, which drops the QR token. Please confirm.
2. **"Every WebSocket message requires the token."** It is met by connection-bound auth plus a per-command live device check and immediate close on revocation (3.3), not by repeating the token in every message. Please confirm.
3. **CSP `connect-src 'self'` and `ws:`.** CSP Level 3 makes `'self'` match `ws://` on the same host and port. I have not verified that on the oldest phone browsers we target (older iOS Safari). If a real-device test shows the socket is blocked, the fallback is to add the exact `ws://<validated Host>` (never a bare scheme). This needs the real-device check that 0c also still owes.
4. **All [P] numbers** in sections 3 and 7. Every number marked [P] in those sections needs approval or a change: the 180-day idle expiry, 16 devices, 2 connections per device, 10-minute pairing screen, auth backoff 5 per 10 min / 30 s to 15 min, global trip 30 per 10 min, 8 KiB message cap, the rate buckets, 512 KiB write cap, 4 pre-auth per IP, and the abuse thresholds.
5. **What `time.sync` changes.** The verdict treats the Windows clock as truth and says the phone "can correct the time in one tap". Setting the Windows clock needs elevation, which a per-user app does not have. 1D proposes that the app stores an offset, uses it for display and prayer state, shows it in settings and clears it when Windows' clock is fixed. This needs a decision: app offset vs. an elevated helper vs. guidance only.
6. **Time zone for `location.setCoords`.** 1D proposes taking it from the nearest bundled city, with the 50 km confirm. A coordinate far from every city (sea, desert) needs a rule.
7. **Custom duas from the phone.** The old app had `openCustom` (title/body) on the wall only. It is not in the phone-allowed list, so it is not in v1. Opening an existing custom dua (`kind: custom`) is allowed.
8. **Settings PIN on the pairing screen.** Should opening the pairing screen require the settings PIN when one is set? 1D assumes yes.
9. **Rows decided by 1D, not by the verdict.** Mapping rows 16, 32, 36, 43, 48, 53 and 61, and the 1D rows of the wall-only table (config export, pairing open, device list/revoke). Please confirm.
10. **Server message cap 128 KiB** follows from the 60-item library page at maximum string lengths (measured 105,592 bytes). The alternative is lower string bounds or a 30-item page.

## 11. Validator provenance

`tools/protocol/validate.mjs` uses ajv **8.20.0** (JSON Schema 2020-12 build, `strict: true`, `allErrors: true`), pinned exactly in `package.json`, with `package-lock.json` committed. The tarballs come from the npm registry. `npm ci` checks the lockfile's sha512 integrity. SHA-256 of the tarballs, measured 2026-12-11:

| Package | Tarball URL | SHA-256 |
|---|---|---|
| ajv 8.20.0 | https://registry.npmjs.org/ajv/-/ajv-8.20.0.tgz | b2f0b3a893bbb8cc5efb6814f08b1499e19e31d5dd73683f5893382f48f6e7b3 |
| fast-deep-equal 3.1.3 | https://registry.npmjs.org/fast-deep-equal/-/fast-deep-equal-3.1.3.tgz | b019a0980f27638dc3f85836b0e478f188e00d7a6e5852c0819fa86f56e47b8f |
| fast-uri 3.1.9 | https://registry.npmjs.org/fast-uri/-/fast-uri-3.1.9.tgz | 4f5a67f7b61110aae7b3ad38e806627f5712f4c150bd38eb804a562e69a9ee5e |
| json-schema-traverse 1.0.0 | https://registry.npmjs.org/json-schema-traverse/-/json-schema-traverse-1.0.0.tgz | 023222622df29fc274bde5d3590e47aa1d4a8e3c1d6e2aba029948ed79799b21 |
| require-from-string 2.0.2 | https://registry.npmjs.org/require-from-string/-/require-from-string-2.0.2.tgz | cb694a4965908f7775a0c757f00cf4e624d193cd71d77988fbcca0f597b88d82 |

Each example file is a wrapper with these fields:
- `description`
- `direction`: `client` or `server`
- `message`: the literal protocol message
- `expect`: invalid examples only; a list of `{keyword, instancePath}` that the rejection must contain.

Phase 5 tests feed `message` to the C++ validator and the phone page.
