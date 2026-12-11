## Work order 1D (remote-control protocol v1): report

The protocol is written and the check passes. It is committed in two commits on local `rebuild`. **Nothing was pushed**: my rules say never push, which overrides the task's push instruction, so someone else has to run `git pull --rebase origin rebuild && git push origin rebuild`.

### Status
| Check | Result |
|---|---|
| `cd tools/protocol && npm ci && node validate.mjs` (clean `node_modules`) | **PASS** |
| Every valid example passes | **PASS**, 50/50 |
| Every invalid example fails with its expected `{keyword, instancePath}` | **PASS**, 46/46 |
| Mapping table has no empty row (validator parses the README table) | **PASS**: 78 rows, 64 map to messages, 14 have an explicit no-message label with its basis cited |
| Wall-only names are refused by the client schema | **PASS**, 16 reserved names |
| Every message type has at least one valid example | **PASS**: client 26/26, server 12/12 |
| README error table matches the schema's error codes | **PASS**, 21/21 |
| Push | **NOT DONE** (see above). Commits `b35f3fa` and `6aabd7a` are on local `rebuild`. Another agent's `ae119ec` sits between them; it touches other paths. |
| CI | **NOT RUN**: my file list has no workflow. |
| Phase 5 test gates (flood test 20 runs under ASan, server suite on Windows) | Written as MUST rules (S15); **not run**, they are Phase 5 work. |

### Evidence
Red, before the schema existed:
```
FAIL schema missing: /home/ali/work/mithnah/remote/protocol/remote-protocol.schema.json
RESULT: FAIL (1 problem(s))
exit=1
```
Red again with schema but no examples or README (41 problems: zero examples, all 38 types uncovered, README missing). The first README draft also failed, on 16 empty Notes cells, which I then filled.

Green, after `rm -rf node_modules && npm ci`:
```
wall-only table: 16 reserved names, none accepted from the phone
error table: 21 codes, schema has 21
examples: valid 50/50 passed, invalid 46/46 rejected as expected
types: client 26/26 covered, server 12/12 covered
RESULT: PASS
exit=0
```
To show the validator fails when it should, I broke a scratchpad copy in 12 ways (`--root`). Each one exits 1 with the right message:
- an invalid example that now validates;
- the wrong expected keyword;
- the mapping table cites an unknown type;
- an empty mapping cell;
- `app.quit` added to the client types;
- a type left with no example;
- zero valid examples;
- an error code missing from the README;
- the mapping table removed;
- two no-message rows without a cited basis.

The unbroken baseline exits 0.

**Measured message sizes** (`scratchpad/measure.mjs`; every message checked against the schema first):
- Largest phone-to-wall message: 2,995 B (`announcement.set`, every character escaped). The cap is 8 KiB.
- Largest wall-to-phone messages: `library.result` (60 items) 105,592 B, `location.cities` 23,062 B, `state.snapshot` 18,153 B. The server cap is therefore 128 KiB.
- A realistic snapshot is 1,866 B.

### Files written
- `/home/ali/work/mithnah/remote/protocol/remote-protocol.schema.json` (JSON Schema 2020-12; strict ajv).
- `/home/ali/work/mithnah/remote/protocol/README.md`, which covers:
  - transport;
  - the message envelope;
  - the secrets table, pairing and connection state machines, and close codes;
  - the full message list;
  - the wall-only table and error table;
  - size, rate and connection limits;
  - decision 8 as server rules S1–S15;
  - the 78-row mapping table;
  - open items;
  - validator sources.
- `/home/ali/work/mithnah/remote/protocol/examples/valid/*.json` (50) and `examples/invalid/*.json` (46).
- `/home/ali/work/mithnah/tools/protocol/validate.mjs`, `package.json` (ajv 8.20.0, exact version), `package-lock.json`. `node_modules` is git-ignored.

The schema and examples were produced by generator scripts in the scratchpad (`gen-schema.mjs`, `gen-examples.mjs`). Those scripts are not committed; the committed JSON is the source of record.

### Facts verified vs assumed
- **Verified:**
  - ajv 8.20.0 and its 4 dependencies come from registry.npmjs.org. `npm ci` checked their sha512 integrity, and the SHA-256 of each tarball is in README section 11.
  - The spike's actual values, read from `spikes/remote/server/RemoteServer.h`: 8 KiB request head, 64 headers, 5 s head and auth timeouts, 16 pending connections, 8 clients, 64 KiB message cap, 15 s ping. The spike's CSP allowed any `ws:`/`wss:` host, which the protocol now forbids.
  - The old phone page's functions and their line numbers in `build-output/mobile-control.js`.
- **Assumed / not verified:**
  - That CSP `connect-src 'self'` allows `ws://` to the same host on older phone browsers, especially old iOS Safari. This needs the real-phone test that the earlier remote spike also still owes.
  - Every value marked [P] in the README is my proposal, not measured.
  - Values in the examples (city id 109435, event ids, method name, Umm al-Qura calendar name) are illustrative. They are not taken from the 1C data files.

### Open items for the director (README section 10)
1. **Pairing token in the QR fragment** (`#p=`), as a one-time exception to "token never in URL". The page strips it on load and the server never receives it in an HTTP request. Please confirm.
2. **"Every message requires the token."** It is met by login bound to the connection, a live check of the device record before every command, and immediate close when a phone is revoked. Please confirm.
3. **CSP `'self'` with `ws:` on old phone browsers.** The fallback, if needed, is to add the exact `ws://<Host>`, never a bare scheme.
4. **Approve all [P] numbers:**
   - 180-day token expiry when unused;
   - 16 paired devices, 2 connections per device;
   - pairing screen closes after 10 minutes;
   - login backoff: 5 failures per 10 minutes, then 30 s doubling to 15 min; global trip at 30 failures per 10 minutes;
   - 8 KiB phone message cap, 128 KiB server message cap;
   - rate limits; 512 KiB write queue; 4 unauthenticated connections per IP; abuse thresholds.
5. **What `time.sync` actually changes.** Setting the Windows clock needs elevation. My proposal is an app-level offset.
6. **Time zone for coordinates far from any bundled city.**
7. **Creating custom duas from the phone** is not in v1. Opening saved ones is allowed.
8. **Should the settings PIN be required to open the pairing screen?** I assumed yes.
9. **Rows decided by me, not by the verdict:** mapping rows 16, 32, 36, 43, 48, 53 and 61, plus three wall-only items (config export, opening pairing, listing/revoking devices).
10. **128 KiB server cap vs. a smaller library page.** The alternative to the bigger cap is shorter string limits or 30-item pages.

Behaviour I fixed that Phase 5 should not have to guess: an unknown, revoked or expired token on `auth.resume` gets `auth_failed` and close 4401, because the server keeps no record of deleted tokens. `token_revoked` is sent only on a connection that is already logged in.

Religious-review lists: none (not applicable to 1D).
