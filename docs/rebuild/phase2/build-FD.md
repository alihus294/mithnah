# F-D report: protocol fixes (critical-builder, Opus 5.5 medium)

There are 2 local commits on `rebuild`, both limited to `remote/protocol/**` and `tools/protocol/**`. **Nothing was pushed** (my rules do not allow it), so no CI ran.
- `ad8cea9`: main change, 47 files
- `2af26f8`: follow-up fixes after an advisor review, 4 files

Other sessions' staged and unstaged work (F-B: `tests/content`, `tools/content`, `content/review`) was left alone; I committed with the pathspec form.

## Status
| Check | Result |
|---|---|
| `cd tools/protocol && npm ci && node validate.mjs` | **PASS**, rc=0 |
| Red first: HEAD schema and validator run against the new examples | **FAIL as expected**, 39 problems |
| New invalid example for every probe the reviewer got accepted | **PASS** (mapping below) |
| Validator mutation tests (a broken copy must fail) | **PASS**, 4 of 4 mutations caught, unmodified copy passes |
| Reviewer's original `probe.mjs` / `probe2.mjs` re-run | **PASS**: every wall-text and deck-id probe is now rejected. The 4 remaining ACCEPTED lines are explained below |
| 7.1 byte measurements re-run (`measure.mjs`) | **PASS**: figures unchanged |
| UI line citations in the mapping table, checked by script | **PASS**, 0 mismatches |
| CI | **NOT RUN** (not pushed) |

## Evidence
- Required check (final run):
  ```
  found 0 vulnerabilities
  error table: 23 codes, schema has 23
  examples: valid 57/57 passed, invalid 80/80 rejected as expected
  types: client 26/26 covered, server 12/12 covered
  RESULT: PASS
  ```
- Red run (HEAD `validate.mjs` + HEAD schema + HEAD README, against the new examples via `--root`):
  - `examples: valid 51/56 passed, invalid 46/76 rejected as expected` … `RESULT: FAIL (39 problem(s))`
  - Every new probe example appears as `expected INVALID, but it validated`.
  - This was run before the follow-up commit. An earlier red run before the validator change gave `invalid 47/77`, `RESULT: FAIL (30 problem(s))`.
- Mutation tests on a scratch copy:
  - M1: duplicate key in a valid example file → `FAIL ... duplicate keys`.
  - M2: valid `raw` frame with a duplicate in the payload → `strict JSON rejects it: duplicateKey /payload/a`.
  - M3: old control-char pattern put back into `WallText` → every bidi/C1 example fails.
  - M4: lone surrogate inside a valid message → `loneSurrogate /payload/text`.
  - M0: unmodified copy → `RESULT: PASS`.
- `probe.mjs` after the change:
  - Rejected: `ann_u2028`, `ann_rlo`, `ann_c1`, `ann_lone_surrogate`, `ann_only_spaces_zw`, `devname_spaces`, `devname_rlo`, `search_spaces`, `setcoords_name_rlo`, `coords_null_island_far` (on `const@/payload/source`).
  - Still ACCEPTED, with the reason:
    - `dup_type`: the probe calls `JSON.parse` first, which drops the duplicate before ajv sees it. The new strict scanner catches it: `dup-key-type.json` is rejected with `duplicateKey`.
    - `page_float_int`: `3.0` is the integer 3 under JSON Schema.
    - `timesync_2099`: a legal value; it gets a wall confirmation.
    - `id_dash`: message id `-` is allowed by `MsgId`.
- `probe2.mjs`: junk payload accepted by no type; deck ids `..`, `a:b`, `.`, `a/b` all false; `-` was true before and is now rejected (`library-open-dash-only.json`).
- Sizes, re-measured against the new schema: client max 2995; `library.result` 105592; `location.cities` 23062; `state.snapshot` 18153; `error` 1143; snapshot example 1866. All identical to README 7.1.

## Reviewer probe → new invalid example
| Probe | Example |
|---|---|
| U+2028/2029 | `announcement-line-separator` |
| RLO U+202E / U+2066 | `announcement-bidi-override` |
| C1 U+0085/U+009B | `announcement-c1-control` |
| Lone surrogate `\ud800` | `announcement-lone-surrogate` (plus `-lone-low-surrogate`) |
| Only U+200B/U+FEFF | `announcement-zero-width-only` |
| `deviceName "   "` | `pair-name-spaces` |
| `deviceName` RLO + U+2028 | `pair-name-rlo-linebreak` |
| `nameAr "‮"` | `coords-name-rlo` |
| Deck id `..` / `.` / `a:b` | `library-open-dotdot`, `library-open-dot`, `library-open-colon` |
| Duplicate `type` keys | `dup-key-type` (`raw` frame) |
| `source:"gps"` | `coords-gps-source` |

Extra examples:
- Text rules: `announcement-bidi-mark` (U+200E/200F/061C), `announcement-bidi-isolate-end`, `announcement-spaces-only`, `pair-name-zwj-only`, `search-bidi`, `search-spaces-only`, `cities-zero-width-only`.
- Duplicate keys: `dup-key-escaped-name` (`"type"`), `dup-key-payload`.
- Deck ids: `library-open-old-custom-id`, `-custom-wrong-form`, `-custom-prefix-other-kind`, `-dash-only`.
- Coordinates: `coords-accuracy`.
- Time sync: `time-sync-before-floor`, `server-time-synced-applied`, `-small-confirm`, `-large-ignored`, `-small-suppressed`.
- Other: `server-session-closing-unknown`.

New valid examples: `c-auth-pair-name-zwnj` (ZWNJ + emoji), `c-announcement-set-zwnj`, `s-error-server-full`, `s-error-time-too-early`, `s-session-closing-evicted`, `s-time-synced-ignored`, `s-time-synced-suppressed`.

## What changed
1. **Pairing trip (review item 1).**
   - The token and the code now rotate separately.
   - When the code locks (5 wrong attempts), only the code rotates. The QR token stays valid.
   - The global trip counts **wrong codes only**: `auth.resume` failures, wrong tokens and malformed messages are excluded. It rotates and blocks only `method:"code"` for 60 s; QR pairing is never refused.
   - Residual risk is documented: one host can still cycle the code about every 10 minutes.
2. **Per-topic rev (item 3).**
   - The server keeps one counter; the client compares it per topic (`lastRev[topic]`).
   - Snapshot rule: a topic's part is applied only if `R ≥ lastRev[topic]`.
   - The reviewer's 10/11/12 scenario is written out in the README. No wire change.
3. **Wall-shown strings (item 4).**
   - New `$defs/WallText` and `WallTextOrEmpty`, written as explicit code-point ranges only (portable to C++). They exclude C0/C1, U+061C/200E/200F, U+202A-202E, U+2066-2069, U+2028/2029 and U+D800-DFFF, and require one visible character. ZWNJ/ZWJ are allowed inside text.
   - Applied to `deviceName`, `announcement.set.text`, both search queries, `setCoords.nameAr`, and the server echo `dashboard.announcement.text`.
   - ajv runs with `unicodeRegExp: true`, so the surrogate range matches lone surrogates only (emoji test passes).
4. **Deck ids.**
   - `DeckId` is `^[A-Za-z0-9](?:[A-Za-z0-9-]{0,78}[A-Za-z0-9])?$`. All 560 content ids plus `tasbih-zahra` match.
   - New `CustomDeckId` is `^custom-[a-z0-9]{1,73}$`. `DeckKindIdRule` makes kind custom require that form and other kinds refuse the `custom-` prefix. It applies to `library.open`, `Slideshow.deck` and `library.result` items.
5. **`time.sync` (item 2, ruling 12), README section 4.3.**
   - It never applies by itself.
   - A phone time earlier than the build date gets `error time_too_early`. The schema floor is `TimeSyncUtcMs` ≥ 2026-01-01.
   - `|offset|` under 2 min → `outcome:"ignored"`.
   - Larger → `outcome:"wall_confirm"`: a wall panel shows a live proposed time; Enter applies, Esc or 60 s declines; at most one pending proposal.
   - For 10 min after a decline → `outcome:"suppressed"`.
   - `applied` is removed. The schema enforces the offset bounds for each outcome.
6. **Ninth connection (ruling 12).**
   - Evict the oldest idle connection (idle = 60 s with no client message) of the device holding the most: `session.closing evicted`, close 4409.
   - If that device has no idle connection: `error server_full` + close **4503**.
   - The capacity check runs after the secret compares but before any secret is consumed or a device record is created. It is not counted by any limiter.
7. **State machine (item 5).**
   - The served HTTP response has a 10 s write timer and a cap of the resource size (≤ 512 KiB), with `Connection: close`.
   - Pre-auth failure counting is defined per limiter, so `bad_json` before auth counts for the per-IP limiter only.
   - Pre-auth and post-auth evaluation orders are written normatively. Before auth, `auth_required` wins over `wall_only`; `busy` before auth closes 4401.
8. **Duplicate keys (item 6).**
   - README 2.1: servers MUST reject duplicate names, compared after unescaping, and lone surrogates, with `bad_json`.
   - `validate.mjs` has a strict RFC 8259 scanner. Example wrappers can carry the frame as `raw` text. Every example file and the schema are scanned.
   - The disposition regex now also accepts "ruling N".
9. **Item 7.**
   - `source` is now `const "manual"`.
   - Mapping row 66 now cites :914. Row 75 cites :954/:955 and describes the offline handling. Rows 54-58 now cite :419.
   - Row 71 becomes NO-MESSAGE (verdict). Row 21 is reworded.
10. **Rulings 10 and 11** are written normatively in 3.1 (fragment only, scrubbed, never stored; the device token never in any URL) and 3.3 (connection-bound auth; revocation closes connections in the same event-loop turn). Open items 1 and 2 are marked resolved; open item 5 is narrowed to *what* a confirmed correction changes.

## Beyond the literal order (please confirm)
- `accuracyM` removed (it only made sense for GPS).
- The `custom-` prefix is reserved for kind custom.
- `DeckId` must start and end with a letter or digit.
- Rows 54-58 moved from :415 (`wireControls`) to :419.
- The `suppressed` outcome was added.
- Pasted-text guidance: the phone page SHOULD strip excluded code points; the server refuses and never strips.

## Files written
- `/home/ali/work/mithnah/remote/protocol/README.md`
- `/home/ali/work/mithnah/remote/protocol/remote-protocol.schema.json`
- `/home/ali/work/mithnah/tools/protocol/validate.mjs`
- `/home/ali/work/mithnah/remote/protocol/examples/invalid/*.json`: 34 new, 1 changed (`coords-old-source`)
- `/home/ali/work/mithnah/remote/protocol/examples/valid/*.json`: 7 new, 4 changed. `c-location-setcoords-gps.json` was renamed to `c-location-setcoords.json`.

## Facts verified vs assumed
- **Verified:**
  - All checks above, with real output.
  - 30 Arabic city names in `content/data/cities.json` end in U+200E.
  - `dua-tawassul-2` slide text contains U+200F; this is not a protocol field.
  - No deck title or id has an excluded code point.
  - No file outside my paths reads `remote/protocol/examples`; ci.yml and `.gitattributes` only run eol checks.
- **Assumed / not verified:**
  - Qt 5.15 `QJsonDocument` handling of duplicate keys and lone surrogates (the README makes the server detect both itself).
  - The prose rules have no executable check until Phase 5: trip, evaluation orders, capacity, per-topic rev, time.sync panel.
  - The build timestamp mechanism for `time_too_early`.
  - No Windows/CI run.

## Open items for the director (README section 10)
- **11:** confirm the per-topic reading (one counter, compared per topic) over three counters.
- **12:** Qt JSON strictness must be tested in Phase 5.
- **13:** strip U+200E/200F from city names at build time (F-B), then tighten `location.cities.nameAr` and `dashboard.location.nameAr` to `WallText`.
- **14:** the importer must rename old `custom:<ms>` ids to `custom-<ms>`. This code is outside my paths and is not implemented.
- **15:** new [P] numbers to approve: idle 60 s, SERVED 10 s / 512 KiB, panel 60 s, suppression 10 min, close code 4503.
- **16:** my reading of ruling 12 for the ninth connection: "oldest idle" = the idle connection accepted first; a tie goes to the device whose oldest idle connection was accepted first; no fall-through to other devices.
- **17:** the legacy announcement import must apply `WallText`.
- **Not done:** the routing skill was loaded, but I dispatched no agents and asked for no separate reviewer. The planned critical-reviewer 2 pass on F-D is still owed.