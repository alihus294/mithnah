# Mithnah remote-control protocol, version 1 (normative)

This file and `remote-protocol.schema.json` together define the contract between the wall app (the **server**, Phase 5 `remote/server/`) and the phone page (the **client**, `remote/web/`). Both sides are tested against them. The key words MUST, MUST NOT, SHOULD and MAY are used as in RFC 2119.

- The **schema** (JSON Schema draft 2020-12) defines every message's shape. `$defs/ClientMessage` is phone to wall; `$defs/ServerMessage` is wall to phone.
- This **README** defines everything a schema cannot: the auth state machine, the limits, the server rules and what each command does.
- The **examples** in `examples/valid/` and `examples/invalid/` are executable: `cd tools/protocol && npm ci && node validate.mjs` checks them against the schema. It also checks the three tables in this file (wall-only, error codes, mapping).
- The **vectors** in `vectors.json` (beside `examples/`) are example data for the rules that a schema cannot say alone: what the wall answers (`ack` or the error code and field), not only what the schema accepts. One file, read by every side that applies the rule, so the sides cannot drift (ruling 404): the C++ validator and the real server (`tests/integration/remote`), the wall's dashboard (`tests/unit/integration/test_int_remote.cpp`), the phone page's `core.js` and the mock wall (`tests/e2e/unit`), `tools/protocol/validate.mjs` (the schema verdict of each vector) and `tools/ci/test/test_protocol_vectors.py`. Sections today: `announcement` (2.1, 4.1), `coordinates` (4.1), `supportContact` (4.2), `prayerUnavailable` and `clockDoubt` (the dashboard), and `prayerNames` (the words the page and the wall give the prayer keys).

Each number below is labelled with its source:
- **[D]**: fixed by the director, in `docs/rebuild/spec/DIRECTOR-VERDICT.md` or decision 8 of `docs/rebuild/PHASE1-ORDERS.md`.
- **[0c]**: the value in spike 0c's code (`RemoteLimits` defaults in `spikes/remote/server/RemoteServer.h`). The 0c test runs shortened some timers (3 s head timeout, 1 s ping), so a [0c] timer value is the spike default, not a measured optimum.
- **[R10]**, **[R11]**, **[R12]**: rulings 10, 11 and 12 of `docs/rebuild/PHASE2-ORDERS.md` (director, Phase 1 verdict). They are normative like [D].
- **[P]**: proposed by work order 1D or F-D and not yet approved. Every [P] value is listed under "Open items".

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

A request gets exactly one direct reply, either a success reply (`ack`, or a typed result) or `error`. A state change caused by a command is announced to **all** authenticated connections, the sender included, by a `state.*` push. The server sends the sender's direct reply before that push.

**Revisions are compared per topic.** There are three topics: `dashboard`, `slideshow` and `tracker`. Each push carries `epoch` (a random id per server run) and `rev`.
- The server keeps **one** `rev` counter per epoch. It increases by exactly one for every applied change of any topic, so `rev` values are unique and totally ordered. `ack.rev`, `error.currentRev` and `ifRev` all use this counter.
- The client keeps `lastRev[topic]` for each of the three topics, starting at -1 for a new `epoch`.
- A `state.dashboard`, `state.slideshow` or `state.tracker` push MUST be applied only if its `rev` is greater than `lastRev` of **its own topic**. The client then sets that topic's `lastRev` to the push's `rev`. A push MUST NOT be discarded because of a higher `rev` seen on another topic.
- A `state.snapshot` with revision `R` carries all three topics as of `R`. For each topic, the client applies the snapshot's part only if `R` ≥ that topic's `lastRev`, and then sets that topic's `lastRev` to `R`. So a snapshot that was queued before a newer push of one topic never overwrites that topic with older data.
- Why per topic: S6 coalesces unsent pushes per topic, so the wire order across topics need not follow `rev`. Example: an unsent dashboard push at rev 10, then slideshow rev 11, then dashboard rev 12 replaces rev 10 in place. The phone receives 12 then 11. A single "ignore lower rev" rule would drop the slideshow change; the per-topic rule applies both.
- A new `epoch` means the wall restarted. The client resets all three `lastRev` values to -1 and takes the next snapshot as-is.

### 2.1 Strict JSON and displayed text (normative for server and client)

- **Duplicate member names.** A message in which any object, at any depth, has two members with the same name MUST be rejected with `bad_json`. Names are compared after unescaping, so `"type"` and `"type"` are the same name. A parser that silently keeps the first or the last value is not conforming: the C++ server, the phone page and the test harness would otherwise disagree on what was sent. The server MUST detect duplicates itself (for example a pre-scan of the frame text) and MUST NOT rely on `QJsonDocument`, whose behaviour with duplicate keys is untested (open item 12).
- **Encoding.** A frame that is not well-formed UTF-8, or whose JSON contains a string or name with a lone surrogate (an escaped `\uD800`-`\uDFFF` that is not part of a valid pair), MUST be rejected with `bad_json`.
- **Displayed text (`$defs/WallText`).** Every free-text field a phone sends, and that the wall or another phone may display, uses `WallText`: `deviceName`, `announcement.set.text`, `library.search.query`, `location.searchCities.query` and `location.setCoords.nameAr`. The server echoes of those values (`deviceName` in `auth.ok`/`auth.paired`, `dashboard.announcement.text`) use the same definition. The rule, in code points:
  - **Allowed (Phase 3 ruling 13, an allowlist):** letters, marks, numbers, punctuation, symbols and plain spaces (Unicode general categories L, M, N, P, S and Zs), plus ZWNJ (U+200C) and ZWJ (U+200D), which Persian and Arabic words need.
  - **Never allowed, anywhere in the string:** every other code point. That is: controls (C0, C1); format characters, among them the bidi controls (U+061C, U+200E, U+200F, U+202A-U+202E, U+2066-U+2069), U+200B, U+00AD, U+2060-U+2064, U+206A-U+206F, U+FEFF, U+FFF9-U+FFFB, U+0600-U+0605, U+06DD and the tags U+E0000-U+E007F; lone surrogates; private use; unassigned code points and the noncharacters (U+FDD0-U+FDEF, U+xFFFE, U+xFFFF); U+2028 and U+2029 (a `QTextLayout` line break inside the marquee); and five characters that render as nothing although they are letters or symbols: U+115F, U+1160, U+3164, U+FFA0 (Hangul fillers) and U+2800 (blank Braille pattern).
  - **At least one letter or number** (L or N). Marks, punctuation, symbols (emoji included), spaces and the joiners are allowed inside text but do not count, so a name of spaces, of an emoji alone, or of a lone shadda is refused.
  - One table, `remote/protocol/wall-text-ranges.json` (generated by `tools/protocol/gen-walltext.mjs` from a stated Unicode version, 17.0 now), is the rule. The schema pattern and the C++ validator (`core/common/wall_text.{h,cpp}`) are both generated from it, so they cannot drift and do not depend on the Unicode version of the JavaScript engine or of Qt. `validate.mjs` sweeps every code point through the schema pattern against the table; `tests/unit/common/test_common_wall_text.cpp` sweeps the C++ validator the same way and checks every WallText field of every example file.
  - Consequences worth knowing: Quranic text pasted with U+06DD (end of ayah) is refused; so is text carrying a zero-width space or a soft hyphen (both were allowed inside text before ruling 13).
  - Text pasted from chat apps often carries U+200E, U+200F, U+202A-U+202C or U+200B. The phone page SHOULD remove the refused code points from these fields before sending (and trim), so the operator does not get a refusal for characters they cannot see. The server never strips: it refuses (`invalid_payload`).
  - Stored text that predates this rule (an announcement imported from the old app's config) MUST be cleaned with the same rule on import, or the server would push a `dashboard` its own schema refuses (open item 17).
  - `announcement.set.text` and `dashboard.announcement.text` use `WallTextOrEmpty`: the empty string (clear the announcement) or `WallText`. A text of spaces only is refused; the phone sends `""` to clear.
  - The schema expresses this with explicit code-point ranges only (no `\s`, `\p{..}`), generated from the table above. The wall's own editors (announcement, device names shown in settings) MUST apply the same rule (`common::isWallText`), so the server never has to emit text it would refuse.
  - Server-originated strings from content (deck titles, city names, `messageAr`) keep the older rule (no C0 controls and no U+007F). See open item 13 for city names.
  - **Length is counted the way the wall stores the field, and the schema's `maxLength` is the outer bound (ruling 442, X1).** JSON Schema counts code points; the wall's config counts UTF-16 code units (`QString::size`, which is JavaScript's `String.length`) for the announcement: 240 units (`core/config` `kMaxAnnouncement`). Text with emoji or other characters outside the BMP therefore has more units than code points, and `announcement.set` with 240 code points of them passes the schema and is refused by the wall: `invalid_payload` with `field: "text"`, nothing changed. The phone page counts, shows and clips the announcement in UTF-16 units, never splitting a surrogate pair, so what it sends is never refused for length. The device name is stored in code points (`kDeviceNameMaxChars`) and the other limits of the "Strings" row of 7.1 are not stored, so for them the schema's count is the wall's. `vectors.json` section `announcement` holds the boundary cases (`schemaAccepts` against `reply`).

## 3. Pairing and authentication

### 3.1 Secrets

| Secret | Size | Lifetime | Where it travels | Where it is stored |
|---|---|---|---|---|
| Pair token | 256 bits from the CSPRNG, base64url (43 chars) | On the wall **2 min** [D]; then accepted for at most 2 min more if time alone replaced it (3.2, "The previous QR token"); one use | QR code, **in the URL fragment only** [R10]: `http://<ip>:<port>/#p=<pairToken>`. Browsers do not send the fragment in HTTP requests. The page reads it, removes it at once with `history.replaceState`, and sends it in `auth.pair` | Server memory only |
| Pair code | 6 decimal digits, uniform (CSPRNG, rejection sampling) | **2 min** [D], its own timer (it can rotate without the token, 3.2); **5 attempts per code** [D] | Shown on the wall, typed by the operator, sent in `auth.pair` | Server memory only |
| Device token | 256 bits from the CSPRNG [D], base64url (43 chars) | Until revoked on the wall, forgotten by the phone, or evicted because a ninth device was paired (3.2). It never expires by time (phase 7, decision 6): the clock of a wall with a dead battery jumps by years | Sent to the phone exactly once, in `auth.paired`; then only inside `auth.resume` | Server: `secrets.json` keeps only `SHA-256(token)`, never the token [D]. A fast hash is enough for a 256-bit random value. Phone: `localStorage`, so the phone stays paired across browser restarts |

**[D] [R10]** A token is never placed in a URL, a query string, a command line, an environment variable, a log line, a config export or a diagnostics bundle, with exactly one exception, allowed by ruling 10:
- The pair token, and only the pair token, MAY travel in the URL **fragment** `#p=<pairToken>` of the QR code. It MUST NOT appear in a path or a query string, ever.
- The phone page MUST read the fragment before doing anything else, MUST remove it from the address bar and history entry at once (`history.replaceState` to the bare `/`), and MUST send the token only inside `auth.pair`. The page MUST NOT store it (no `localStorage`, no cookie).
- The token is one-use. The wall shows it for 2 minutes and may accept it for at most 2 more (3.2). The server never receives it in an HTTP request, because browsers do not send fragments.
- The **device token** MUST NEVER appear in any URL, fragment included.

### 3.2 Pairing state machine (one per wall app)

```
            operator opens "إقران الجوال" on the wall (settings PIN applies if set)
  CLOSED ─────────────────────────────────────────────────► OPEN(token T, tokenExpiresAt=now+120s,
    ▲                                                             code C, attemptsLeft=5, codeExpiresAt=now+120s,
    │ operator closes it, or 10 min [P]                           codeBlockedUntil=0)
    │ without a successful pairing                                  │
    └───────────────────────────────────────────────────────────────┤
        ROTATE BOTH (new T and C):  pairing success · T expires     │
             only "T expires" keeps the old T, as the previous      │
             token P (below)                                        │
        ROTATE CODE ONLY (new C, attemptsLeft=5; T unchanged):      │
             C expires · attemptsLeft reaches 0 · global code trip (3.4)
```

The pair token and the pair code are **separate secrets with separate rotation**. The token is 256 bits and cannot be guessed; the code is 6 digits and can. So only events about the code rotate the code, and nothing a LAN host can send rotates or blocks the QR token.

- In CLOSED, no pair secret exists, and every `auth.pair` gets `pair_expired` with `reason:"pairing_closed"`: there is no code or picture on the wall, so its `messageAr` says how to open the pairing screen and never «scan the one now shown» (UX-C3).
- A correct pair token **or** a correct code consumes **both** secrets (one pairing per QR), and the server rotates both at once. The wall shows "تم إقران <deviceName>" and keeps the screen open for the next phone.
- A wrong code decrements `attemptsLeft`, whichever IP sent it. At 0, the reply is `pair_code_locked`, **only the code** is rotated, and the wall shows the new code. The QR token stays valid, so the QR on the wall keeps working.
- While `now < codeBlockedUntil` (global code trip, 3.4), every `auth.pair` with `method:"code"` gets `rate_limited` with `retryAfterSec`, and the code is not compared. `method:"qr"` is not affected.
- A pair token that is wrong, used or no longer accepted gets `pair_expired`. It counts for the per-IP limiter (3.4) only: not against `attemptsLeft` and not for the global code trip.
- When the token's 2 minutes on the wall end, both secrets rotate (the QR and the code on the wall are always issued together after a token rotation). When only the code expires, only the code rotates.
- **The previous QR token** (ruling 726). The phone page asks for a name between the scan and `auth.pair`, so a token can leave the wall while the operator types. The server therefore accepts in `auth.pair {method:"qr"}`, besides the current token T, the one token P that T replaced, within all of these limits:
  - **Only after a timed rotation.** P exists only if the rotation that replaced it was the timer's, that is, the token reached its 2 minutes. A rotation for any other reason (a successful pairing, the pairing screen opened again) keeps no previous token.
  - **Dead after any successful pairing.** A pairing with P or with T ends both, and so does a pairing with the code, which consumes every pair secret. One QR never pairs two phones, whichever period it is used in. An attempt that consumes nothing (`busy`, `server_full`: 3.3) leaves P as it was.
  - **Dead when the pairing screen closes,** by the operator, by its 10 minutes or because the server stops. Opening it again does not bring P back.
  - **Dead at the second timed rotation,** and in any case 4 minutes after P was issued, measured on the monotonic clock even if the server's timer ran late. From the scan's point of view that is 2 to 4 minutes, never more. A token whose 4 minutes are already over when the late timer runs is not kept at all.
  - **Only one is ever kept.** A timed rotation puts the token it replaces in P's place; the P before it is dead.
  - **The limit on failures is not loosened.** A wrong token, or a P that is dead for any reason above, gets `pair_expired` and counts as one failure toward the 5 per 10 minutes of 3.4, exactly as a wrong token does. A P that is still accepted is not a failure.
  - **The QR token only.** The six digits get no second period: from the moment the code rotates the old code is a wrong code, also when it rotated together with the token. The person typing it sees it change, and a second live code would double what a guess can hit.

  Nothing else changes: the wall shows only T and never P, P is compared in constant time as T is, a rotation of the code alone neither creates nor ends P, and the phone gets the same `auth.paired` with either token.
- Comparisons of pair token, code and device-token hash MUST be constant-time.
- At most **8** paired devices (phase 7, decision 6). Pairing a ninth evicts the **least recently used** one, in the same write that creates the new record: its connections close at once (`session.closing {reason:"revoked"}`, 4403), its token answers `auth_failed` from then on, and the wall shows which device was removed. Nothing is evicted unless the pairing succeeds. "Recently used" is the order in which the devices last authenticated, kept as an order and never computed from clock times; a device with an open connection is only chosen when all eight have one. The order is written to disk at most once per device and day, and once per device after the wall starts.
- Residual risk (accepted): one LAN host can still use its 5 per-IP failures to lock and rotate the **code** about once per 10 minutes. The QR path stays usable throughout, and the operator pairs with the QR in the normal case.

### 3.3 Connection state machine (one per TCP connection)

```
 ACCEPTED ──head ok, GET page──► SERVED (write timer 10 s [P]) ──► closed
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

- **SERVED (plain HTTP response).** After a complete head for a fixed resource, the server writes the response with `Connection: close` (no keep-alive) and then closes. The whole response MUST be written within **10 s [P]** of the head completing; otherwise the connection is marked closing and aborted. The bytes queued for one response are capped at the size of that resource (the largest embedded resource, at most **512 KiB [P]**); nothing else is ever queued on a SERVED connection. A SERVED connection counts toward the pre-auth limits of section 7.3 until it is closed.
- In WS_PREAUTH, the only accepted message is one `auth.pair` or `auth.resume`. Every message is evaluated in the **pre-auth order** below; the first step that refuses ends the evaluation, and nothing after it runs.
- One auth message per connection. A second `auth.*` after success gets `already_authenticated`, and the connection stays open.

**Pre-auth evaluation order (normative).** For each frame received in WS_PREAUTH:
1. The connection is closing: drop the frame, do nothing (S2).
2. Frame over the size limit: Qt closes with 1009. Counts as one **pre-auth failure** for the per-IP limiter.
3. Per-IP limiter (3.4) is in backoff for this source IP: `rate_limited` with `retryAfterSec`, close 4401. The frame is not parsed.
4. Strict JSON parse (2.1: syntax, UTF-8, duplicate names, lone surrogates): `bad_json`, close 4400.
5. Envelope: not an object, missing or malformed field, extra field: `bad_envelope`, close 4400. `v` not 1: `unsupported_version`, close 4400.
6. Type is not `auth.pair` or `auth.resume` (a schema-valid command, an unknown name **or a reserved wall-only name**): `auth_required`, close 4401. The `wall_only` reply of section 5 applies only after auth; before auth, this step wins.
7. Payload against the schema: `invalid_payload` with `field`, close 4400.
8. The auth itself, in this order:
   - `auth.pair`: (a) pairing CLOSED → `pair_expired` with `reason:"pairing_closed"`. (b) The device store cannot be read now → `busy`. (There is no refusal for the device limit: 3.2.) (c) `method:"code"` while the global code trip is active → `rate_limited`. (d) Compare: `method:"qr"` with a token that is neither the current one nor a previous one still accepted (3.2) → `pair_expired`; `method:"code"` with a wrong code → `auth_failed` with `attemptsLeft`, or `pair_code_locked` when it reaches 0. (e) Connection capacity (below) has no room → `server_full`, nothing consumed. (f) Consume both secrets, and the previous token with them, and rotate them.
   - `auth.resume`: (a) token hash matches no record → `auth_failed`. (b) Connection capacity has no room → `server_full`.
   - Every refusal in step 8 closes 4401, except `server_full` (close 4503).
9. Success: the device record is created (pair) or `lastSeenAt` updated (resume), any eviction from the capacity rule runs, `auth.paired` or `auth.ok` is sent, then `state.snapshot`.

**What counts as a failure, and for which limiter.**
- **Per-IP limiter (3.4):** every pre-auth refusal in steps 2 and 4-8 counts as one failure for the source IP, and so does an auth timeout (5 s without an auth message). Exceptions that do not count: `busy`, `server_full` (the wall is full, the client did nothing wrong) and the `rate_limited` of an active global code trip (an operator typing the code during the 60 s block is not penalised).
- **Global code trip (3.4):** counts **only** a wrong code in `auth.pair {method:"code"}`. It does not count `auth.resume` failures, wrong or expired pair tokens, malformed messages, timeouts or anything else.
- **`attemptsLeft`:** counts only a wrong code against the current code.

An `auth.resume` whose token matches no record always gets `auth_failed`. The server deletes revoked and evicted records (no tombstones), so it cannot and does not say why.

**Connection-bound auth [R11] (normative).** "Every WebSocket message requires the token" [D] is met by binding auth to the connection:
- A connection becomes AUTHED only through one successful `auth.pair` or `auth.resume`, and stays bound to that one `deviceId` for its whole life. No other message carries a token, and the server MUST refuse every non-auth message on a connection that is not AUTHED (step 6).
- Before every command on an AUTHED connection, the server MUST look up the connection's `deviceId` in the live device table. If the device is gone, it MUST refuse with `token_revoked` and close 4403, and nothing is executed.
- Revoking a device on the wall (or its eviction by a ninth pairing, or `device.forget`) MUST close **all** of that device's open connections **in the same event-loop turn** as the removal: `session.closing {reason:"revoked"}` (or `forgotten`), then close 4403. No message from that device is processed after the turn in which it was removed.
- So no message is ever executed for a token that is no longer valid.

**Post-auth evaluation order (normative).** For each frame on an AUTHED connection:
1. Connection closing: drop (S2).
2. Live device check (above): `token_revoked`, close 4403.
3. "All messages" rate bucket (7.2): `rate_limited`. The frame is not parsed.
4. Strict JSON parse (2.1): `bad_json`.
5. Envelope: `bad_envelope`, or `unsupported_version` (close 4400).
6. Type: `auth.*` → `already_authenticated`; a reserved wall-only name (section 5) → `wall_only`; any other non-client type → `unknown_type`.
7. Per-type rate bucket (7.2): `rate_limited`.
8. Payload against the schema: `invalid_payload` with `field`.
9. Wall cannot take remote changes now (mutating commands only): `busy`; with `reason: "restarting"` while an update is armed or the app is exiting (ruling 142).
10. State preconditions: `no_deck`, `tracker_closed`.
11. Staleness: `ifRev` stale or `forMonth` not current → `conflict` with `currentRev`.
12. Command-specific checks: `not_found`, `confirm_required`, `time_too_early`.
13. Apply, send the direct reply, then the push (S14).

Steps 4, 5, 6 (`unknown_type` only) and 8 count toward the S12 bad-message abuse rule; steps 3 and 7 toward the 7.2 abuse rule.

**Connection capacity (normative; numbers [P]).** At most **8** AUTHED connections in total and at most **2** per device. When an auth in step 8 succeeds its secret check, the server makes room *before* it consumes any pair secret or creates a device record:
1. **Same device already has 2** (resume only): the oldest connection of that device is replaced: `session.closing {reason:"replaced"}`, close 4409. The total does not grow, so rule 2 is not needed.
2. **Total is already 8** [R12]: pick the device that holds the most AUTHED connections. Evict that device's **oldest idle** connection (the idle one that was accepted first): `session.closing {reason:"evicted"}`, close 4409. A connection is **idle** when the server has received no client message on it for at least **60 s [P]** (pings and pongs do not count). Tie between devices holding the same most: among them, take the one whose oldest idle connection was accepted first (F-D reading, open item 16).
3. **That device has no idle connection** [R12]: refuse. The server does not look at other devices (F-D reading of ruling 12, open item 16). The new connection gets `error {code:"server_full", retryAfterSec}`, then close **4503**. Nothing is consumed: the pair token and code stay valid, no device record is created, `attemptsLeft` is unchanged, and no limiter counts it.

For `auth.pair`, "succeeds its secret check" means the token or code compared equal; the secrets are consumed only after room is made. The pairing device is new, so it never triggers rule 1.

Close codes (the server sends no other; no server path sends 1000): 1001 server shutdown (after `session.closing {reason:"server_shutdown"}`); 1002 protocol error, 1007 bad UTF-8 and 1009 message too large (sent by QWebSocket itself on a frame it refuses); 1003 binary frame; **4400** malformed message before auth, or bad-message abuse after auth; **4401** auth required, failed or timed out, or pre-auth rate-limited; **4403** token revoked or forgotten; **4409** replaced by a newer connection of the same device, or evicted for a new device (`session.closing` says which); **4429** rate-limit abuse; **4503** connection capacity full (`server_full`). The phone page MUST NOT auto-reconnect after 4401 or 4403; it shows the pairing screen instead (0c showed the "no retry loop" pattern). After 4503 it MAY retry once `retryAfterSec` has passed, with backoff. After 4409 it MUST NOT reconnect by itself (that would evict the newer connection in turn); it shows a "reconnect" button.

### 3.4 Auth rate limits (decision 8 [D]; numbers [P])

- **Per source IP:** after 5 pre-auth failures (as defined in 3.3: failed auth, malformed message, non-auth type, oversized frame or auth timeout) within 10 minutes, every pre-auth frame from that IP gets `rate_limited` with `retryAfterSec`, and the connection is closed 4401. Nothing is evaluated. The backoff doubles from 30 s and is capped at 15 min. A successful auth from that IP resets the count.
- **Global code trip:** more than 30 **wrong codes** (`auth.pair {method:"code"}` only) within 10 minutes, across all IPs, rotates **the code only** and refuses `auth.pair {method:"code"}` for 60 s (`codeBlockedUntil`, 3.2). It bounds a code guess spread over many addresses: each code gives at most 5 guesses in 10^6 before it rotates. `auth.resume` failures, wrong pair tokens and malformed messages are **not** counted, and QR pairing is **never** refused by this trip, so junk messages cannot deny pairing.
- **Per code:** 5 attempts [D] (3.2). Locking the code rotates the code only.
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
| `slideshow.font` | `step` -1/0/+1 | The reading text one step smaller or larger, as the wall's own buttons and keys: steps of 15 points between 70 and 200 %; 0 goes back to 100 %. Kept by the wall over a restart. At either end nothing changes and the reply is an `ack` without `rev` (ruling 901) | `ack` |
| `library.browse` | `kind`, `offset`, `limit` ≤ 60 | List decks of a kind in display order (alias table and `LEGACY_ORDER`). Hidden (incomplete) decks are never listed | `library.result` |
| `library.search` | `query`, `kind?`, `offset`, `limit` ≤ 60 | Search on the folded form (no tashkeel, unified alef/ya/ha), so كميل finds كُميل | `library.result` |
| `library.open` | `kind`, `id` | Open the deck on the wall at page 0 and replace any open deck. `tasbih` uses the one-page layout. Unknown or hidden id: `not_found`. Ids are `[A-Za-z0-9-]` only, starting and ending with a letter or digit (never `.`, `:`, `/`), so an id can never act as a path; the server MUST still look ids up in its deck index and never build a file path from one. Kind `custom` ids have the form `custom-[a-z0-9]{1,73}`, and that prefix is reserved for kind `custom` (`$defs/DeckKindIdRule`) | `ack` |
| `tracker.open` | `rakahs?` (2/3/4) | Open the rakah tracker, set rakahs if given, clear "display only" | `ack` |
| `tracker.next` / `.prev` | `ifRev?` | Step: rakah 1..N, then tasbih | `ack` |
| `tracker.reset` / `.close` | `ifRev?` | Destructive; the phone asks for a two-tap confirm first | `ack` |
| `tracker.setRakahs` | `rakahs` | Change rakahs without opening | `ack` |
| `tracker.selectPrayer` | `prayer` (`fajr` `dhuhr` `jumuah` `asr` `maghrib` `isha`) | Choose the prayer of the open tracker: its rakahs, from the first one. The count is lost as with `tracker.reset`, so the phone asks for a second tap when it is past the first rakah. The prayer that is already chosen: `ack` without `rev`, the count stays, as on the wall. The phone SHOULD offer `jumuah` only when the wall does: on a Friday, or when it is the one chosen, or when the wall has no date (ruling 901) | `ack` |
| `tracker.setImam` | `name` | Choose the imam: the empty string (none) or, exactly, an entry of `dashboard.mosque.imamListAr`; any other name: `not_found`, and nothing is stored. Goes through ConfigStore, as the wall's own choice; works while the tracker is closed. A phone never adds a name to the list (ruling 901) | `ack` |
| `announcement.set` | `text` ≤ 240 code points, `enabled?` | Goes through ConfigStore: validated, undoable, persisted. The server trims surrounding whitespace. At most 240 UTF-16 code units after trimming (the wall's bound, 2.1); the schema counts code points, so a text of emoji can pass it and still get `invalid_payload` `field:"text"` | `ack` |
| `hijri.correction.set` | `delta` -1/0/+1, `forMonth {year, month}` | Correction for the current Hijri month only; it expires at month end [D]. `forMonth.year` is 1356..1500, the years with month data (Phase 3 ruling 10; outside them the calendar is the civil arithmetic, which takes no correction). If `forMonth` is not the current base month: `conflict` | `ack` |
| `location.searchCities` | `query`, `limit` ≤ 20 | Search the bundled offline city database [D] | `location.cities` |
| `location.setCity` | `cityId`, `confirmFar?` | Set location and time zone from the city. Farther than 50 km from the current location without `confirmFar:true` gives `confirm_required` with `distanceKm`. It asks, never blocks [D] | `ack` |
| `location.setCoords` | `lat`, `lng`, `source` (always `manual`), `nameAr?`, `confirmFar?` | Coordinates typed by the operator. The point (0, 0) exactly (also `-0`) is refused by the schema, `invalid_payload` with `field: "lng"`: the wall never keeps it as a mosque (`core/config` `validLatLng`), so it is not asked at the wall and never ends as `internal` (ruling 442, X2; `vectors.json` section `coordinates`). The 50 km question as above. The time zone comes from the nearest bundled city (open item 6). **Never saved by the phone alone**: the wall asks first (section 4.4, phase 7 rulings 193 and 200-202). There is no GPS source: browser geolocation needs a secure context and the page is plain HTTP (verdict) | `ack {outcome:"wall_confirm"}` then `location.decided`, or `ack {outcome:"suppressed"}` |
| `time.sync` | `phoneUtcMs` | Proposes the phone's clock to the wall. **Never applies by itself** [R12]; section 4.3 | `time.synced`, or `error` `time_too_early` |
| `device.forget` | `{}` | Logout: delete this phone's own device record | `ack`, then `session.closing {forgotten}` and close 4403 |

`ifRev` (optional on navigation and tracker steps): if the command's topic (slideshow or tracker) changed after revision `ifRev` (its last change has a `rev` greater than `ifRev`), the command is not executed and the reply is `conflict` with `currentRev` (the `rev` of that topic's last change). This replaces the old 409 path. A phone that acts on a stale screen, for example CLOSE after someone else opened a new deck, gets the fresh state instead of a surprise.

Commands that need state: slideshow navigation, blank, close and font with no open deck get `no_deck`. Tracker steps and `tracker.selectPrayer` while the tracker is closed get `tracker_closed`. While the wall is in a state where remote changes must wait (onboarding; an update armed or the app exiting, with `reason: "restarting"`), every mutating command gets `busy`. The three city commands (`location.searchCities`, `location.setCity`, `location.setCoords`) also get `busy` with `retryAfterSec: 2` while the city list is still being read in the background (the wall's thread never reads it); if that read failed they get `internal`.

### 4.2 Wall to phone (`$defs/ServerType`)

| Type | When | Payload |
|---|---|---|
| `auth.paired` | Reply to a successful `auth.pair` | `deviceId`, `deviceName`, `deviceToken` (the only time it is sent), `epoch` |
| `auth.ok` | Reply to a successful `auth.resume` | `deviceId`, `deviceName`, `epoch` |
| `ack` | Command accepted and applied; for `location.setCoords`, accepted and waiting at the wall | `rev?`: the revision of the change it caused (section 2). `outcome?` only on the reply to `location.setCoords`: `wall_confirm` or `suppressed` (section 4.4) |
| `error` | Any refusal; `re` when it answers a request | `code` (section 6), `messageAr` (friendly Arabic, shown as-is), optional `retryAfterSec`, `attemptsLeft`, `distanceKm`, `currentRev`, `field`, `reason` |
| `state.snapshot` | After auth; reply to `state.get` | `epoch`, `rev`, `dashboard`, `slideshow`, `tracker` |
| `state.dashboard` | Prayer, Hijri, location, announcement, config or clock-warning change; the minute tick when the next prayer changes | `epoch`, `rev`, `dashboard` |
| `state.slideshow` | Any slideshow change from any source (wall keys, another phone, crash-resume) | `epoch`, `rev`, `slideshow` (pages of the deterministic paginator: `page` of `pageCount`; `pageText`, `fontPercent`: below). A new text size is such a change even where the page numbers stay |
| `state.tracker` | Any tracker change from any source | `epoch`, `rev`, `tracker` |
| `library.result` | Reply to browse or search | `offset`, `total`, `items` ≤ 60 (`kind`, `id`, `titleAr`, `subtitleAr?`, `review`) |
| `location.cities` | Reply to `location.searchCities` | `items` ≤ 20 |
| `time.synced` | Reply to `time.sync` | `offsetMs` (phone minus wall), `outcome`: `ignored` (\|offset\| < 2 min, and only then; the wall's time is not in doubt), `wall_confirm` (the wall now asks; any offset, because in doubt even a phone time within 2 minutes asks) or `suppressed` (a proposal was declined a short while ago, 10 min or 1 min; any offset; section 4.3). The schema checks only that `ignored` has a small offset; what decides between `ignored` and `wall_confirm` under 2 minutes is the wall's state, in 4.3 (ruling 544). There is no `applied` |
| `location.decided` | Unprompted (no `re`), to the connections of the device whose `location.setCoords` was waiting, when the wall's prompt ends | `outcome`: `confirmed` (saved; a `state.dashboard` follows), `declined`, `expired` (60 s), `replaced` (a newer `location.setCoords`), `failed` with `code` (`busy` or `internal`: the operator said yes but it could not be saved) |
| `session.closing` | Just before the server closes an authenticated socket | `reason`: `revoked` (removed on the wall, or evicted by the pairing of a ninth device), `forgotten` (after `device.forget`), `server_shutdown`, `replaced`, `evicted` (section 3.3) |

`dashboard.supportContact` is who to call, as the operator wrote it in the wall's settings («النسخ والدعم»): trimmed, at most 200 code points, the empty string when none is registered; it is always present, so the phone never has to guess (UX-C11, ruling 414 Q4b, 442; the wall half is the toast of 1.0.2, ruling 354). Where a message says to call support the page adds a line with the contact (the wall's wording «للمساعدة اتصل بالدعم:» with the contact as `contactText` gives it: Eastern Arabic digits, a telephone number kept in typed order, no isolate), or, when it is empty, two lines (ruling 559): «اتصل بمن ثبّت جهاز الشاشة.» (the card's own sentence in the page's word for the wall's PC, glossary G30) and, muted, «لم يُكتب رقم أو اسم للدعم بعد. اكتبه من إعدادات الشاشة ثم «النسخ والدعم»». **Nothing before authentication carries the contact** (ruling 558, P2), so a message of that list that reached the phone before it has a dashboard would get only the first line, which is true whoever is registered and promises no contact the page cannot show; the page never claims "none written" when it simply does not know. Today the server never sends `internal` before authentication (every pre-auth refusal is another code), so this is a guard against a future path, not a case that happens. Which messages those are is a list (today only `internal`, section 6): `vectors.json` section `supportContact` holds it, with the lines and the contact-to-dashboard cases, and a C++ test fails when a `messageAr` starts or stops saying «الدعم» without the list changing. `error.messageAr` itself stays fixed and contact-free (it is catalogue text and crosses no personal data); the contact travels only in the dashboard. **How a number is shown (the rule the page and the wall share, rulings 629, 630, 653):** the contact's digits are Eastern Arabic (a script the user typed in Persian digits keeps them), and the line is drawn in a right-to-left paragraph with NO outer isolate: a name comes first, at the right, and the number whole after it. Digits are bidi class AN, so the groups of one telephone number would be drawn right to left (`055 123 4567` as `4567 123 055`); a TELEPHONE NUMBER, and only that, is therefore wrapped in U+202D ... U+202C. A telephone number is an optional leading `+`, then two or more groups of digits (a group may be in brackets and may hold a single `.` or `/` between digits) joined by ONE space or ONE hyphen each, 7 to 15 digits in all (a leading `+` alone is enough for one group); it is not one when every group has one or two digits (a list), when it is three groups shaped like a date, when every group is a year, or when it is joined to more digits by `:` or a comma. The exact bound and its rows are in `tests/data/phone_number_vectors.json` (`freeText` for the announcement and other free text, `contact` for the support contact), read by the wall's C++ test and by the page's unit test; `core.js` `keepPhoneNumbers` and `contactText` (the page's one helper for the toast line and the settings row) are ports of the wall's `app/text/arabic_digits.cpp`. The announcement's edit field on the page shows the text exactly as typed and stored; the controls are only added where text is drawn.

`slideshow.pageText` is the text of the page on the wall (ruling 901): `{heading, lines, subtitle?, latin?}`, the heading (empty when the page has none), the lines as the wall cut them and, on the title page only and only when not empty, the line under the title and its Latin line, **letter for letter**. It is sacred text: the server never cuts, trims, filters or corrects it, and the page MUST show it as it came, whole. A line may end with the space at which it was cut. It is `null` when no deck is open, while the wall is blanked, and when the page does not fit `$defs/PageText` (a line, heading, subtitle or Latin line over 600 code points, more than 12 lines, or a control character, which only an odd custom text can have): the whole text or none of it. No page of the library is near the limit: the longest paragraph has 260 code points, a page of cut text has at most 3 lines, a page that is never cut at most 6. It is not `WallText`, which refuses U+06DD. `slideshow.fontPercent` is the reading size `slideshow.font` moves, 70 to 200, and is present with no deck open too.

`dashboard.mosque.imamListAr` is the wall's list of imams, whole names in the wall's order, at most 40 of at most 120 characters (`core/config`); `imamNameAr` is the one chosen now, empty for none. It can be a name that is no longer in the list; then it can be shown but not chosen again.

`dashboard` carries prayer times as `{utcMs, local:"HH:MM"}`, with `local` in the mosque's time zone. The phone therefore needs no time-zone data, and it formats 12/24 h itself from `clockFormat`. `serverTimeUtcMs` lets the phone run its countdown against the wall's clock and not its own. The pairing code and the settings PIN are never part of any push. The old `connection.pin` leak is gone: the schema rejects it, as `examples/invalid/server-snapshot-pin-leak.json` shows.

`dashboard.countdown` and `dashboard.prayer.reason` (1.0.4; ruling 854 D7, item 70, ruling 695; `v` stays 1). `countdown` is required: the wall's own `countsDown()`, true for a confirmed time and for a phone's time that is kept under a zone warning, false in Doubt and Unset and for a plain wall under a zone warning. The page counts down and highlights the next prayer exactly when it is true; the banners still follow `clockWarning`. `prayer.reason` is required while `status` is `unavailable` and absent while it is `ok`: `clock_unset` (the wall's time is Unset: no times, no events, the page hides the Hijri day), `not_here` (the sun does not rise or set at the place) or `no_data` (the region or zone data, or a time the wire cannot carry). A page that meets a wall of 1.0.3 or older, which sends neither, falls back on `clockWarning` and on the pair `unavailable` + `clock_behind`, as before. `vectors.json` sections `clockDoubt` and `prayerUnavailable` hold the rows, both forms.

### 4.3 `time.sync` [R12] (normative; timers [P])

The phone can **propose** a time; only a person at the wall can **apply** it.

1. On `time.sync {phoneUtcMs}`, the server reads the wall's current effective UTC `W` (the OS clock plus any correction already applied, from the injected clock of `core/time`) and computes `offsetMs = phoneUtcMs - W`.
2. **Before the build date:** if `phoneUtcMs` is earlier than the app's build timestamp (compiled into the binary), the reply is `error {code:"time_too_early"}` and nothing else happens. The schema also has a static floor of 2026-01-01T00:00:00Z (`$defs/TimeSyncUtcMs`), below every build date.
3. **Small difference:** if `|offsetMs| < 120000` (2 minutes), the reply is `time.synced {offsetMs, outcome:"ignored"}` and nothing changes, **unless the wall's time is in Doubt** (ruling 544, from M-G5 Phase 1; ruling 377). The wall's time is in Doubt when it shows «الوقت غير مؤكد»: a correction that was not confirmed again after a restart, or a clock earlier than the last time the wall saw (a dead clock battery). Then a phone time that agrees within 2 minutes is not ignored: the reply is `wall_confirm` (or `suppressed`, below), and the wall's panel asks whether the time shown is right. Confirming that moves no clock and no correction, it only ends the doubt, as the operator's own «نعم» in the settings does (`ackOnly` in `core/time`, logged as `event=time.acknowledged`, not `time.confirmed`). When the time is not in Doubt, or is certainly wrong (before the build date: point 2), a small difference is `ignored` as before. The schema cannot see the wall's state, so it accepts `wall_confirm` and `suppressed` with any offset and requires only that `ignored` have a small one; this point carries the rule and `tests/integration/remote/test_remote_server.cpp` pins it (under 2 minutes: `ignored`, unless the time is in Doubt).
4. **Larger difference** (and no suppression window, below): the reply is `time.synced {offsetMs, outcome:"wall_confirm"}`, and the wall shows a confirmation panel with the **proposed** local date and time (in the mosque's time zone, Arabic digits, with the device name that sent it) next to the wall's current time. It changes nothing yet.
   - The proposed time on the panel keeps running: it is `phoneUtcMs + (monotonic time elapsed since the message arrived)`, so a slow key press adds no error.
   - **Apply** only by a key press at the wall (Enter on the panel's «نعم، اضبط الوقت» button). The correction then goes through the one confirmed path of `core/time` (the app-level offset of open item 5), is logged with the device id, and a `state.dashboard` push follows.
   - **Decline**: Esc or the "لا، اترك الوقت" button, or **60 s [P]** without a key press: a proposal is valid through 60 s inclusive (the server expires it when its age is more than 60 s), on the monotonic clock, so setting Windows' clock neither ends nor prolongs it (ruling 554, 564). Nothing changes.
   - **At most one pending proposal.** A new `time.sync` while one is pending replaces it in place, from the same device or another: the panel shows the newer proposal, and it keeps the first one's 60 s (ruling 728, as 4.4 point 5). While a chain of proposals is pending the 60 s never restarts, so phones that keep proposing cannot hold the panel on the wall. A question already answered in the wall's settings is over: the next `time.sync` that asks is a first one, with its own 60 s.
   - **No nagging:** for **10 min [P]** after a proposal is declined or times out, **1 min [P]** when the wall's time was not Trusted at that moment (in Doubt, or its zone is wrong: ruling 377, R11; a time that is in doubt must be able to ask again soon), every `time.sync` that would ask at the wall, whatever its difference, is answered `time.synced {offsetMs, outcome:"suppressed"}`, from any device, and the panel is not shown. (`core/time` returns `ProposalOutcome::Suppressed`; `remote/protocol/time_sync_reply.h` maps every core outcome to its reply, Phase 3 ruling 6. A proposal left unanswered for 60 s counts as timed out from receipt + 60 s even if the app never reports the timeout (one that replaced another times out with the first one's 60 s, above); confirming the clock at the wall ends the window.) Together with the 1 per 10 s rate limit (7.2), a stolen device token cannot keep the panel on the wall. The operator can still set the time from the wall's own settings during that window.
   - The panel never takes focus from the settings PIN prompt or an open dialog; it waits behind them.
5. The phone learns the result from the next `state.dashboard` push (changed `clockWarning` and `serverTimeUtcMs`). It is not sent a separate reply when the operator presses a key.

### 4.4 `location.setCoords`: the wall confirms (phase 7 rulings 193, 200-202; timers [P])

Typed or pasted coordinates are checked by a name the operator can read before anything is saved, so a typo or a paste that lands in another country is caught at the wall.

1. After the schema (which refuses (0, 0), 4.1) and the 50 km question (`confirm_required`, section 4.1), the reply is `ack {outcome:"wall_confirm"}` and nothing is saved yet.
2. The wall shows «قرب: {الاسم}، {المسافة} كم», the nearest named place from the bundled city table and the build's region profile (`core/geo` `nearestPlace`), and the day's five prayer times for the point. The prompt opens with the focus on «لا» (ruling 166): Enter or Space on a fresh prompt never saves.
3. **Keep** only by a key press at the wall. The point is then saved through ConfigStore as the phone's (`locationSource: "phone"`), the proposing device gets `location.decided {outcome:"confirmed"}` and a `state.dashboard` push follows. If it cannot be saved: `location.decided {outcome:"failed", code}` and nothing changes.
4. **Decline**: «لا», Esc, or **60 s** without an answer: `location.decided {outcome:"declined"}` or `{outcome:"expired"}`. Nothing changes.
5. **At most one pending.** A newer `location.setCoords`, from any device, replaces it: the earlier device gets `location.decided {outcome:"replaced"}`. A replacement, from the same device or another, keeps the first point's 60 s: while a chain of proposals is pending the 60 s never restarts, so re-sending (by one phone or several taking turns) never keeps the prompt up longer. When such a chain expires, every device that proposed in it is quiet for 60 s (item 6), not only the last one. If the wall cannot show the question at all (another prompt holds its place), the device gets `location.decided {outcome:"failed", code:"busy"}` at once.
6. **No nagging (ruling 202):** for **60 s** after a decline or an expiry (for an expiry: every device of the chain, item 5), that device's next `location.setCoords` is answered `ack {outcome:"suppressed"}`; nothing is shown or saved. Other devices are not affected.
7. While the prompt is up the wall does not close it or anything under it for idle time, and it does not restart for an update (phase 7 ruling 146). A device removed at the wall takes its pending prompt with it; a server stop ends it without a reply (the phones get `session.closing`).
8. **Nothing is promised about what arrives between the `ack` and `location.decided`** except the order of S14: a `state.dashboard` may arrive at any moment, between those two included (a clock or prayer change, the offline city list becoming ready so that `location.cityId` is no longer null, a change from the wall), and a client must read on to `location.decided`. The dashboard that the decision itself caused (item 3) comes after `location.decided`.

`location.setCity` is not asked at the wall: a city is chosen by its name already.

## 5. Phone-allowed vs wall-only

**Phone-allowed [D]:** slideshow; library browse, search and open; tracker, with its prayer and the imam from the list; the reading text's size; announcement text; Hijri correction; location by city or coordinates; time sync. Section 4.1 is the complete list. The server dispatches through one allowlist table keyed by `type`, and **any type not in `ClientType` is refused**. The names below are reserved. Because they are not client types, the schema rejects them. A server that sees one on an **authenticated** connection MUST answer `wall_only` (other unknown names get `unknown_type`); before auth, every non-auth type gets `auth_required` (3.3 step 6). The server and MUST have no code path from the remote server to these actions.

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
| `bad_json` | Frame is not valid JSON, is not well-formed UTF-8, has a duplicate member name at any depth, or has a lone surrogate (2.1) | Pre-auth: close 4400. Authed: stays (abuse rule S12) |
| `bad_envelope` | JSON is not an object, or `v`/`type`/`id`/`payload` is missing or malformed, or an extra field | As `bad_json` |
| `unsupported_version` | `v` is not 1 | Close 4400 |
| `unknown_type` | `type` is not a client type and not a reserved wall-only name | As `bad_json` |
| `invalid_payload` | Payload breaks the schema; `field` names the first bad field | As `bad_json` |
| `too_large` | Message over the size limit (Qt closes with 1009) | Closed |
| `auth_required` | Non-auth message before auth (including an unknown or reserved wall-only name; 3.3 step 6), or auth timeout | Close 4401 |
| `auth_failed` | Wrong pair code (`attemptsLeft` set; `reason:"wrong_code"`: the screen is open, so `messageAr` says to type the code now shown and that it changes every 2 minutes, UX-C4), or an `auth.resume` token that matches no device record. Unknown, revoked, forgotten and evicted tokens are indistinguishable here, because the server keeps no tombstones | Close 4401 |
| `pair_expired` | No pairing open (`reason:"pairing_closed"`, UX-C3), or the pair token is wrong, used or no longer accepted (3.2) | Close 4401 |
| `pair_code_locked` | 5 wrong attempts on this code; the wall now shows a new one | Close 4401 |
| `token_revoked` | Only on an **authenticated** connection: its device record disappeared (revoked on the wall, or evicted) and the per-command live check caught it, or the revocation itself is being announced | Close 4403 |
| `already_authenticated` | Second auth message on an authenticated connection | Stays |
| `wall_only` | Reserved wall-only name (section 5), on an authenticated connection only | Stays |
| `rate_limited` | Section 7.2 limit hit; `retryAfterSec` set; nothing executed | Stays, unless abuse (4429) or pre-auth (4401) |
| `not_found` | Unknown or hidden deck id, unknown city id, or an imam name that is not in the list | Stays |
| `no_deck` | Slideshow command with no open deck | Stays |
| `tracker_closed` | Tracker step while the tracker is closed | Stays |
| `conflict` | `ifRev` stale, or `forMonth` is not the current month; `currentRev` set. `reason: "hijri_month_edge"` when an active correction moved the shown day into the neighbouring month and the phone sent that month: `messageAr` then says the correction is changed at the wall's own settings that day (ruling 117) | Stays |
| `confirm_required` | Location move over 50 km without `confirmFar`; `distanceKm` set | Stays |
| `busy` | Wall cannot take remote changes now (onboarding; an update armed or the app exiting: `reason: "restarting"`, `messageAr` "the screen is restarting, try again in a minute", ruling 142), or its settings file is locked by another program or not loaded yet (nothing was changed; the save waits at most 250 ms), or its device store cannot be read or written (pre-auth), or the city list is still loading (`location.searchCities`, `location.setCity` and `location.setCoords` only: the wall reads it in the background once a phone is on its way; `retryAfterSec: 2`, nothing was changed, ask again; the phone page asks again by itself for this answer only, up to 5 sends, never for a `busy` with a `reason` or without `retryAfterSec`) | After auth: stays. Pre-auth: close 4401 |
| `time_too_early` | `time.sync` with a phone clock earlier than the app's build date (4.3) | Stays |
| `server_full` | No room for another authenticated connection and no idle one to evict (3.3); `retryAfterSec` set. Nothing was consumed | Close 4503 |
| `internal` | Server fault; details only in the wall log with a support code | Stays |
<!-- errors:end -->

## 7. Limits

### 7.1 Size limits

| Item | Limit | Source |
|---|---|---|
| HTTP request head | 8 KiB, 64 header lines, complete within 5 s | [0c] |
| Client to server WebSocket message (frame and message) | 8 KiB. Largest schema-valid client message **measured** at 2,995 bytes (`announcement.set` with 240 four-byte code points, all `\u`-escaped, 36-char id). Whitespace padding beyond the cap is simply rejected. Set with `setMaxAllowedIncomingFrameSize/MessageSize` | [P] (0c used 64 KiB) |
| JSON nesting depth of a client message | 4 levels or fewer (the schema needs 3); deeper gives `bad_envelope` | [P] |
| Server to client message | 128 KiB or less. **Measured** worst cases of schema-valid messages (compact UTF-8, every string at its maximum with four-byte code points): `library.result` 105,592 bytes, `location.cities` 23,062, `state.snapshot` 74,583 (18,973 before ruling 901: `pageText` and `fontPercent` add 36,115, of which 4,825 worked out for the two optional strings of a title page, `imamListAr` 19,335, the longer `imamNameAr` 160), `error` 1,143. A realistic snapshot (`examples/valid/s-state-snapshot.json`) is 2,258 bytes | [P] |
| Strings | Per schema, in code points: announcement 240, device name 40, search 80, deck id 80, message id 36. The announcement is also bounded at 240 UTF-16 units by the wall (2.1) | Must-keep (240) / [P] |
| Library page | 60 items | Old `LIB_PAGE_SIZE` |
| Paired devices | 8, no expiry by time; a ninth evicts the least recently used | phase 7, decision 6 |

### 7.2 Rate limits (per authenticated connection, token bucket; nothing executes when refused)

| Class | Rate | Burst | Source |
|---|---|---|---|
| All messages | 10/s | 20 | [P] |
| `library.search`, `location.searchCities` | 3/s | 5 | [P] |
| `announcement.set`, `hijri.correction.set`, `location.setCity`, `location.setCoords`, `tracker.setImam` | 1/s | 2 | [P] |
| `time.sync` | 1 per 10 s | 1 | [P] |
| Abuse: more than 100 refused (rate-limited or invalid) messages in 10 s | close 4429 | n/a | [P] |
| Auth attempts | Section 3.4 | n/a | [D] rule, [P] numbers |

### 7.3 Connection limits and timers

| Item | Limit | Source |
|---|---|---|
| Pre-auth connections (head pending or `WS_PREAUTH`) per source IP | 4. A 5th from that IP is refused at once; other IPs' connections are never evicted for it. Connections in their close handshake (below) are not counted | [D] rule, [P] number |
| Pre-auth connections total | 16. Beyond that, one is evicted by the **eviction rule** below, so one LAN host cannot starve the others (fixes the 0c starvation note). Connections in their close handshake are not counted | [0c] number, [P] policy |
| Authenticated connections total | 8. A 9th evicts the oldest idle connection of the device holding the most; if that device has none idle, the newcomer gets `server_full` and close 4503 (3.3) | [0c] number, [R12] rule |
| Authenticated connections per device | 2 (section 3.3) | [P] |
| Idle (for eviction) | No client message for 60 s; pings and pongs do not count | [P] |
| SERVED HTTP response | Written within 10 s of the head, else aborted; queued bytes capped at the resource size (largest embedded resource ≤ 512 KiB); `Connection: close` | [P] |
| `time.sync` wall confirmation | Panel times out after 60 s, counted from the first proposal of a chain; re-prompt for a similar time suppressed for 10 min after a decline | [R12] rule, [P] numbers |
| `location.setCoords` wall confirmation | Prompt times out after 60 s; that device's coordinates answered `suppressed` for 60 s after a decline or expiry | phase 7 rulings 193, 202 |
| Auth timeout | 5 s | [0c] |
| Ping | every 15 s; dropped after two intervals without any frame or pong | [0c] |
| Close handshake (linger) | The server writes its close frame itself, then reads and skips what the phone still sends until the phone's close frame or EOF, and only then closes TCP, with nothing unread, so with a FIN, not a reset (rulings 301, 314, 412). At most 2 s; then it drains once more and aborts. A closing connection holds no pre-auth or authenticated place | [P] number, ruling 412 |
| Closing connections total | 16 at once (as many as pre-auth connections: at most 16 read buffers of 64 KiB and 16 sockets). Beyond that, one is aborted by the **eviction rule** below, so a host that provokes closes evicts its own, not a revoked phone's close handshake | rulings 412, 452 |
| Outbound queue per connection | 512 KiB of `bytesToWrite()` (S6), at least four worst-case messages | [D] rule, [P] number |

**Eviction rule** (pre-auth and closing connections alike; ruling 452): when one of these totals is exceeded, the server aborts the **oldest** connection of that kind **of the source IP holding the most** of them. Between IPs holding as many, the one whose oldest connection is older loses it. "Oldest" is the order of acceptance for pre-auth connections and the order of entering the close handshake for closing ones.

## 8. Server requirements (decision 8 [D], normative for Phase 5)

- **S1 Ownership.** The server owns every connection object (a QObject parent or an owning container in the server). Each connection has a server-assigned id. Every lambda, timer, queued signal and worker-thread completion refers to a connection by that id (looked up again when it runs) or by `QPointer`, never by a raw pointer that can outlive it. Destruction goes only through `deleteLater()`.
- **S2 Closing is terminal and checked first.** Each connection has a one-way `closing` flag. It is set **before** `close()` or `abort()` is called. Every handler (head read, upgrade, text message, auth timer, ping timer, write-progress, error, disconnected, and any async completion) MUST return early when the connection is closing or its lookup fails. This is the fix for the crash found in the 0c review (`review-0a0b0c.md`: the flood test crashed the server).
- **S3 Auth attempts are rate-limited** as in section 3.4. Failed and successful attempts are counted before any expensive work.
- **S4 No token in a URL or command line.** The server MUST NOT accept any token from a URL, query string, header, cookie, command-line argument or environment variable. The only accepted places are the `auth.pair` and `auth.resume` payloads in the first WebSocket message. Any request target with a query string gets 400 (T2). Logs record `deviceId` and a support code, never a token, a pair code or a hash.
- **S5 Secrets.** All secrets come from `QRandomGenerator::system()`. Comparisons are constant-time. `secrets.json` holds only `SHA-256(deviceToken)` plus `deviceId`, `deviceName`, `createdAt` and `lastSeenAt`. It is written atomically and never included in snapshots, config export or diagnostics.
- **S6 Bounded write queues.** State pushes are coalesced per topic: only the newest unsent `state.dashboard`, `state.slideshow` or `state.tracker` is kept per connection. If a connection's `bytesToWrite()` exceeds 512 KiB, the server marks it closing and aborts it. Memory per connection is therefore bounded. The 0c "authenticated non-reader" grew to about 12 MB. Because a coalesced push is replaced in place, pushes of different topics can leave in an order that does not follow `rev`; the client's per-topic rule (section 2) makes that safe.
- **S7 Pre-auth connections are capped per IP** and in total (section 7.3). The head timer and the auth timer run from accept.
  - Accepting is bounded too. The server takes at most 16 waiting connections per listening address in one event-loop turn, and never inside the socket library's own accept loop. A PC that connects faster than the server can accept delays other new connections, but it never stops timers, the wall, or phones that are already connected.
- **S8 Origin and Host checks** on every request, before any routing:
  - `Host` MUST equal `<bound private IPv4>:<port>`, `127.0.0.1:<port>` or `localhost:<port>` (DNS-rebinding guard). Otherwise the reply is 421 or 400.
  - On upgrade, `Origin` MUST be present and equal `http://` + the validated Host. Otherwise the reply is 403 with no handshake.
- **S9 CSP** on the page: `default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self' ws://<validated Host>; base-uri 'none'; form-action 'none'; frame-ancestors 'none'`, plus `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer` and `Cache-Control: no-store`.
  - No inline script.
  - `ws://<validated Host>` is the request's own `Host` value, only after it passed the allow-list (S8), for browsers whose `'self'` does not cover `ws://`. Error responses, which run nothing, carry `connect-src 'self'` alone.
  - `connect-src` MUST NOT contain a bare `ws:` or `wss:` scheme (the 0c spike did; that is not allowed here).
  - The page tests' mock wall repeats this string (`tests/e2e/harness/mock-wall.mjs`); `test_remote_units` compares the two.
  - The page then reaches only its own server. See open item 3.
- **S10 Binding [D].** Listen only on private IPv4 interface addresses (10/8, 172.16/12, 192.168/16) and loopback. Re-bind when the address changes (the old 8 s IP watcher behaviour) and push the new `connection.url`.
- **S11 Deny by default.** One dispatch table maps each `ClientType` to a handler. There is no reflection and no generic "set config key". Wall-only actions (section 5) have no remote handler.
- **S12 Validation.** Every client message is fully validated before dispatch, with rules equal to the schema: closed field sets, bounds, patterns, code-point lengths, and the strict JSON rules of 2.1 (duplicate names and lone surrogates rejected with `bad_json`).
  - Evaluation follows the pre-auth and post-auth orders of 3.3.
  - The C++ validator's tests MUST run against every file in `examples/` (valid: accepted; invalid: rejected).
  - After auth, a bad message gets an `error` reply. The connection closes 4400 after 10 bad messages within 60 s [P].
- **S13 Single source of truth.** Commands go through the same `AppState`/`ConfigStore` paths as the wall keyboard, so validation, undo and persistence apply. Every change, from any source, is pushed to all authenticated connections. This fixes old defect 9, where slideshow state was never pushed.
- **S14 Order.** The server sends the direct reply to a command before the push it caused. The one `rev` counter increases by one for each applied change of any topic; clients compare it per topic (section 2).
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
| 12a | MK slideshow | Custom deck limits (title 200, body 20,000, id 80, source 120) | `library.open` | Phone opens saved custom duas only (`kind: custom`, id `custom-<a-z0-9>`); creating one, where these limits apply, stays on the wall (open item 7). Old `custom:<ms>` ids are renamed on import (open item 14) |
| 13 | MK remote | PIN pairing | `auth.pair` `auth.paired` | Replaced by one-time QR token + 6-digit code (verdict) |
| 14 | MK remote | QR/URL on the wall | `auth.pair` `state.dashboard` | QR carries `#p=<pairToken>`; `dashboard.connection.url` |
| 15 | MK remote | LAN discovery | `NO-MESSAGE` | Server-side: verdict "binds to private IPv4 interfaces only" plus the QR/URL on the pairing screen (S10) |
| 16 | MK remote | Port fallback | `NO-MESSAGE` | 1D: server-side; on EADDRINUSE try the next port, the QR and `connection.url` show the bound port (T1). Not in the verdict; open item 9 |
| 17 | MK remote | IP-change refresh | `state.dashboard` | Re-bind and push the new `connection.url` (S10) |
| 18 | MK remote | Two-tap CLOSE | `slideshow.close` | Confirm UI on the phone; `ifRev` guards a stale screen |
| 19 | MK remote | Library browse | `library.browse` `library.result` | 60 per page |
| 20 | MK remote | Library search | `library.search` `library.result` | Folded server-side search (verdict) |
| 21 | MK remote | GPS handoff | `location.setCoords` `location.searchCities` `location.setCity` | Verdict replaced GPS handoff with city list + typed coordinates; no GPS source (geolocation needs a secure context, the page is plain HTTP) |
| 22 | MK remote | Announcement editing | `announcement.set` `state.dashboard` | 240 code points |
| 23 | MK remote | Tracker controls (rakahs 2/3/4) | `tracker.open` `tracker.setRakahs` `state.tracker` | rakahs limited to 2/3/4 by the schema |
| 24 | MK remote | Same-origin POST check | `NO-MESSAGE` | No POST API remains; replaced by verdict "Origin and Host are checked on upgrade" (S8) |
| 25 | MK remote | CSP | `NO-MESSAGE` | Page header, decision 8 "CSP connect-src self", plus the wall's own `ws://` address since phase 7 (S9) |
| 26 | V | Hijri correction | `hijri.correction.set` `state.dashboard` | Current month only (verdict) |
| 27 | V | Location by city | `location.searchCities` `location.cities` `location.setCity` | Offline city DB |
| 28 | V | Location by coordinates | `location.setCoords` | 50 km confirm via `confirm_required` |
| 29 | V | Time sync | `time.sync` `time.synced` | Replaces the NTP check; never applies by itself, the wall confirms (ruling 12, section 4.3) |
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
| 41 | UI :192 | showAuthScreen | `error` `session.closing` | Shown on 4401/4403, `token_revoked`, `forgotten`; not on 4503 (`server_full`: retry later) |
| 42 | UI :197 | showDashboard | `auth.ok` `state.snapshot` | Dashboard shown once the snapshot arrives |
| 43 | UI :203 | switchTab | `CLIENT-ONLY` | 1D: tab UI only, no server data |
| 44 | UI :219 | toast | `ack` `error` | Shows `messageAr` |
| 45 | UI :234 | connectSocket | `auth.resume` | Token in the first message, never in the URL (decision 8) |
| 46 | UI :238 | socket.on('connect' / 'disconnect') | `auth.ok` `session.closing` | Reconnect with backoff except after 4401/4403/4409; after 4503 wait `retryAfterSec` |
| 47 | UI :247 | socket.on('slideshow:state' / 'state') | `state.slideshow` `state.dashboard` | Pushes carry the data; no follow-up fetch |
| 48 | UI :251 | disconnectSocket | `CLIENT-ONLY` | 1D: local socket close only; logout is `device.forget` (row 66) |
| 49 | UI :274 | refresh (/api/phone-dashboard) | `state.get` `state.snapshot` | Snapshot replaces `/api/phone-dashboard`; no PIN in it |
| 50 | UI :322 | restartRefreshTimer | `NO-MESSAGE` | 30 s polling replaced by pushes (verdict: phone receives the same pushes) |
| 51 | UI :327 | renderHome | `state.snapshot` `state.dashboard` | mosque, next prayer, events, upcoming, hijri, times |
| 52 | UI :384 | tickCountdown | `state.dashboard` | Client tick on `serverTimeUtcMs` |
| 53 | UI :393 | guardedClick | `CLIENT-ONLY` | 1D: UI debounce kept; the server-side guard is the section 7.2 rate limit |
| 54 | UI :419 | data-tracker="open" | `tracker.open` | Keeps current rakahs |
| 55 | UI :419 | data-tracker="close" (two-tap) | `tracker.close` | Two-tap confirm on the phone |
| 56 | UI :419 | data-tracker="next" | `tracker.next` | Rakah 1..N then tasbih |
| 57 | UI :419 | data-tracker="prev" | `tracker.prev` | `ifRev` optional |
| 58 | UI :419 | data-tracker="reset" (two-tap) | `tracker.reset` | Two-tap confirm on the phone |
| 59 | UI :464 | data-rakahs 2/3/4 (set-rakahs + open) | `tracker.open` `tracker.setRakahs` | One `tracker.open {rakahs}` replaces two requests |
| 60 | UI :476 | data-slide PREV / NEXT / BLANK / CLOSE | `slideshow.prev` `slideshow.next` `slideshow.blank` `slideshow.close` | CLOSE keeps the two-tap confirm |
| 61 | UI :537 | labelFor | `CLIENT-ONLY` | 1D: Arabic button labels, no server data |
| 62 | UI :555 | ensureLibraryLoaded (/api/shia/catalog) | `library.browse` `library.result` | Paged; no whole-catalog download (defect 16) |
| 63 | UI :570 | renderLibrary (filter + paging) | `library.search` `library.browse` | Search moves to the server (folded) |
| 64 | UI :628 | openOnWall | `library.open` | `not_found` for unknown or hidden decks |
| 65 | UI :640 | wireLibrary (tabs, debounced search) | `library.browse` `library.search` | Tabs: dua, ziyarah, taqib (+ tasbih, custom) |
| 66 | UI :914 | btn-logout | `device.forget` | Revokes this phone's own token |
| 67 | UI :683 | renderSettings | `state.dashboard` | mosque, imam, location, method, calendar (`hijri.calendarNameAr`), announcement |
| 68 | UI :699 | refreshSettings | `state.get` | Usually unnecessary: pushes keep it current |
| 69 | UI :735 | PIN reveal on the phone (set-pin) | `NO-MESSAGE` | Dropped: verdict pairing is an on-demand wall screen, and secrets are "never sent to UI, phone or export"; the schema forbids `connection.pin` |
| 70 | UI :765 | btn-save-announce | `announcement.set` | Dirty-draft guard stays on the phone |
| 71 | UI :776 | btn-gps | `NO-MESSAGE` | Dropped: verdict, browser geolocation needs a secure context and the page is plain HTTP; the operator uses city search or types coordinates (`location.setCoords`, `source:manual`) |
| 72 | UI :830 | requestWakeLock / releaseWakeLock | `CLIENT-ONLY` | Best effort; verdict: wake lock needs a secure context, so it is usually unavailable on the plain-HTTP page |
| 73 | UI :844 | startRefreshLoop / stopRefreshLoop | `state.get` | On becoming visible: refresh or reconnect |
| 74 | UI :858 | onVisibilityChange | `auth.resume` `state.get` | Reconnect if the socket dropped while hidden |
| 75 | UI :876 | onNetworkChange | `auth.resume` | Reconnect on `online` (listener :954); on `offline` (listener :955) the page shows "no network" in its status line and sends nothing |
| 76 | UI :889 | auth-form submit (4-8 digit PIN) | `auth.pair` | Now a 6-digit code; Arabic-Indic digits converted before sending |
| 77 | UI :913 | btn-refresh | `state.get` | Manual full refresh |
| 78 | Ruling 901 | Text size from the phone | `slideshow.font` `state.slideshow` | Same steps and bounds as the wall's buttons |
| 79 | Ruling 901 | Text of the page on the phone | `state.slideshow` `state.snapshot` | `pageText`: whole or null, never cut |
| 80 | Ruling 901 | Prayer and imam from the phone | `tracker.selectPrayer` `tracker.setImam` `state.tracker` `state.dashboard` | An imam only from the wall's own list |
<!-- mapping:end -->

## 10. Open items for the director

1. **Resolved by ruling 10.** The one-use pair token MAY travel in the QR's URL fragment `#p=`; section 3.1 is normative.
2. **Resolved by ruling 11.** Connection-bound auth is allowed; section 3.3 ("Connection-bound auth") is normative.
3. **CSP `connect-src 'self'` and `ws:`.** CSP Level 3 makes `'self'` match `ws://` on the same host and port. I have not verified that on the oldest phone browsers we target (older iOS Safari). Phase 7 therefore adds the exact `ws://<validated Host>` (never a bare scheme). It still needs the real-device check that 0c also owes.
4. **All [P] numbers** in sections 3 and 7. Every number marked [P] in those sections needs approval or a change: 2 connections per device, 10-minute pairing screen, auth backoff 5 per 10 min / 30 s to 15 min, global trip 30 per 10 min, 8 KiB message cap, the rate buckets, 512 KiB write cap, 4 pre-auth per IP, and the abuse thresholds.
5. **What a confirmed `time.sync` changes.** Ruling 12 fixed *when* a correction applies (never by itself; section 4.3). Still open is *what* it changes: setting the Windows clock needs elevation, which a per-user app does not have. 1D proposes that the app stores an offset, uses it for display and prayer state, shows it in settings and clears it when Windows' clock is fixed (the `core/time` confirmed path of work order 2B).
6. **Time zone for `location.setCoords`.** 1D proposes taking it from the nearest bundled city, with the 50 km confirm. A coordinate far from every city (sea, desert) needs a rule.
7. **Custom duas from the phone.** The old app had `openCustom` (title/body) on the wall only. It is not in the phone-allowed list, so it is not in v1. Opening an existing custom dua (`kind: custom`) is allowed.
8. **Settings PIN on the pairing screen.** Should opening the pairing screen require the settings PIN when one is set? 1D assumes yes.
9. **Rows decided by 1D, not by the verdict.** Mapping rows 16, 32, 36, 43, 48, 53 and 61, and the 1D rows of the wall-only table (config export, pairing open, device list/revoke). Please confirm.
10. **Server message cap 128 KiB** follows from the 60-item library page at maximum string lengths (measured 105,592 bytes). The alternative is lower string bounds or a 30-item page.
11. **Per-topic `rev` reading (F-D).** Critical review 1D-3 allowed either per-topic comparison or "a replaced push moves to the tail". F-D chose per-topic comparison with the **one** existing counter (section 2): no wire change, `ack.rev`, `currentRev` and `ifRev` stay unambiguous, and the 7.1 byte measurements stay valid. The alternative (three counters, `revs` in the snapshot, `topic` in `ack`) was not taken. Please confirm.
12. **Qt 5.15 `QJsonDocument` and strict JSON.** Untested: whether it rejects or merges duplicate keys, and how it handles an escaped lone surrogate. Section 2.1 therefore makes the server detect both itself. Phase 5 must test it against `examples/invalid/dup-key-*.json` and `announcement-lone-*.json`.
13. **City names with U+200E.** 30 Arabic names in `content/data/cities.json` end in U+200E (LRM), for example `/cities/2231/2` "حفر الباطن" + LRM. City names therefore keep the old server-side rule, and `location.setCoords.nameAr` (phone input) uses `WallText`. Proposal for F-B / the city builder: strip U+200E/U+200F from names at build time, then tighten `location.cities.nameAr` and `dashboard.location.nameAr` to `WallText`.
14. **Custom deck ids.** The old app made `custom:<Date.now()>` (`src/main/slideshow/ipc.js:106`). The protocol now allows only `custom-[a-z0-9]{1,73}`. The importer of the old `mithnah.custom-content` v2 export (outside `remote/`) must rename `custom:<x>` to `custom-<x>` (lowercased, other characters dropped) and resolve collisions. Not implemented here.
15. **New [P] numbers from F-D:** idle = 60 s without a client message; SERVED write timer 10 s and 512 KiB resource cap; `time.sync` panel timeout 60 s and 10-min suppression after a decline; close code 4503 for `server_full`.
16. **Ninth connection, F-D reading of ruling 12.** "Oldest idle" is read as the idle connection accepted first; ties between devices with the same count go to the device whose oldest idle connection was accepted first; if the chosen device has no idle connection the newcomer is refused, even if another device has one (literal reading). Please confirm or prefer "fall through to the next device".
17. **Legacy announcement text.** The config importer (outside `remote/`) must apply the `WallText` rule to an imported announcement. Not implemented here.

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
- exactly one of:
  - `message`: the literal protocol message, or
  - `raw`: the exact frame text as a JSON string. Used when the frame cannot be written as a JSON value inside the wrapper, for example with a duplicate member name (`examples/invalid/dup-key-*.json`).
- `expect`: invalid examples only; a list of `{keyword, instancePath}` that the rejection must contain. Besides ajv keywords, `validate.mjs` reports the strict JSON rules of 2.1 as `duplicateKey` (path of the object with the repeated name) and `loneSurrogate` (path of the string).

`validate.mjs` scans every example file and the schema file with its own strict parser and fails on any duplicate key in them. Before ajv runs, it scans each `raw` frame and each `message` for duplicate names and lone surrogates.

Phase 5 tests feed `message` (or `raw`, byte for byte) to the C++ validator and the phone page.
