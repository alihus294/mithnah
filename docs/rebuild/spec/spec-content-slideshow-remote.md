## Area content-slideshow-remote: functional spec + defects
(Read-only. All files in scope read fully. Paths relative to /home/ali/work/mithnah. Counts below were computed by running node/python read-only against the data.)

## Features & behavior

### Shia content registry (src/main/shia-content/)
- **Duas** (duas.js:9-86): every file in data/*.json is a "dua" deck. 542 files, 12,866 slides after chunking (24,450 before), 4.6 MB.
  - Order is `LEGACY_ORDER` (51 hard-coded ids, duas.js:31-47, filtered to files that exist), then the remaining ids sorted alphabetically.
  - Each file is loaded at require time (duas.js:84 `ORDER.map(load)`) and passed through `chunkSlides(raw.slides)`.
  - A bad JSON file yields a placeholder deck: id and title = id, a title slide, and a text slide reading `تعذّر تحميل هذا الدعاء — الملف ${id}.json غير صالح. راجع سجل التطبيق.`
- **Ziyarat** (ziyarat.js): 12 hard-coded decks, not read from data/ and not chunked. Fields: `id`, `title`, `subtitle`, `occasion`, `source`, `fiqh`, `slides`.
  - ids: ashura (96 slides), warith (71), aal-yasin (95), arbaeen (3), al-hujja (2), ameenullah (53), rasul (11), hujja-friday (30), bibi-fatima (48), imam-reza (25), jamia-saghira (24), jamia-kabira (3).
  - Slide kinds in ziyarat.js: text 436, title 12, note 6, context 4, opening 3. A title slide also carries `latin`.
- **Taqibat** (taqibat.js): 6 hard-coded decks, not chunked. Fields `id`, `title`, `subtitle`, `source`, `fiqh:'shia'`, `slides`.
  - ids: common (7 slides), fajr (4), dhuhr (9), asr (2), maghrib (6), isha (7).
  - Kinds are `title` and `step`. A step carries `heading` and `ar`.
  - Source is مفاتيح الجنان.
- **Tasbih al-Zahra** (tasbih.js): one object.
  - id `tasbih-zahra`, phrases 34 اللهُ أَكْبَرُ, 33 الْحَمْدُ لِلّٰهِ, 33 سُبْحانَ اللهِ.
  - Each phrase has `order`, `count`, `phrase`, `phraseLatin`, `meaning`.
  - `totalCount: 100`, a `note`, and `virtue {text, attribution: الإمام جعفر الصادق عليه السلام, source: الكافي، الكليني، ج٣ ص٣٤٣}`.
- **Hijri events** (hijri-events.js): 37 events.
  - Shape: `{id, month, day, kind: wiladah|shahadah|eid|significant, title_ar, description_ar, figure?, shiaSpecific?}`.
  - The header comment says "title (ar, en)", but only `title_ar` and `description_ar` exist.
- **Public API** (index.js:24-71): every call JSON-clones and deep-freezes its result.
  - `listDuas()`, `getDua(id)`, `listZiyarat()`, `getZiyarah(id)`, `listTaqibat()`, `getTasbihZahra()`, `listEvents()`, `eventsForHijriDate(year, month, day)` (year ignored), `upcomingEvents(today, {daysAhead=40, limit=3})`.
  - `getDua` resolves legacy aliases (index.js:9-20): dua-kumail→kumayl, dua-arafa→arafah, dua-iftatah→iftitah, friday-dua→yawm-jumua, monday-ziarat→monday-ziyarah, salawat-imam-zamaan→salawat-imam-zaman, dua-ehed→ahd, dua-sabaah→sabah, dua-simat→samat, dua-thumali→abu-hamza.
  - `upcomingEvents` returns `[{event, hijriTarget:{year,month,day}, daysAway}]`.
  - It returns `[]` if month is not in 1..12, day is not in 1..30, or the values are not integers.
  - Today's events (delta 0) are skipped. A negative delta rolls over by +354 days. Results are sorted by `daysAway` and cut to `limit`.
- **Chunker** (chunker.js): merges consecutive `kind:'text'` slides into pages.
  - Defaults: `DEFAULT_MAX_LINES=2`, `DEFAULT_MAX_CHARS=160`, `DEFAULT_WRAP_CHARS=90`.
  - Each slide's `ar` is split on `\n`, trimmed, and any line over 90 chars is word-wrapped. Lines are packed until the line limit or the char budget (`chars+len+1`) would be exceeded.
  - Non-text slides (title, section, context, note, opening, step) flush the buffer and pass through unchanged. Empty text slides are dropped. Output pages are `{kind:'text', ar: lines.join('\n')}`.
  - The renderer mirrors the constants (`DuaPicker.jsx:216-217`: 90 and 2, but no mirror of the 160 char cap).

### Slideshow state machine (src/main/slideshow/index.js)
- **Module state**: a single module-level object `{active, deck:{kind,id,title,subtitle,source,fiqh}, slides[], index, blanked, updatedAt}`.
- **Commands** via `dispatch(cmd, payload)`: OPEN {deck}, CLOSE, NEXT, PREV, FIRST, LAST, GOTO {index}, BLANK {on?}.
  - Any other command throws `Unknown slideshow command: X`.
  - `open` requires a non-empty `slides` array. It resets to index 0 and unblanked, and defaults kind/id to 'custom' and fiqh to 'shia'.
  - `goto` is a no-op when inactive. It throws if the index is not an integer, clamps to [0, len-1], and clears `blanked`.
  - `blank(on)` toggles when `on` is not a boolean.
- **Broadcast**: every command calls `emit()`, which sets `updatedAt`, deep-clones the whole state (all slides) and calls each subscriber. It runs even when the command changed nothing (for example NEXT at the last slide).
- **Persistence**: `init(stateFile, reopenDeck)` and `persistAsync` write a pointer file atomically (tmp + rename).
  - The pointer is `{active, deck, index, blanked, updatedAt}`, plus `slides` only for kind 'custom'.
  - Restore re-resolves non-custom decks through `reopenDeck(kind,id)`, clamps the index and restores `blanked`.
  - **`init()` is never called in production code** (see defects).
- **Slideshow IPC** (slideshow/ipc.js): see Interfaces.
  - Navigation commands allowed over IPC are `NEXT, PREV, FIRST, LAST, GOTO, BLANK, CLOSE`. OPEN is excluded.
  - `openShia` kinds are `dua`, `ziyarah`, `taqib`, `tasbih-zahra`. The tasbih deck is built as a title slide plus ONE text slide: `"<arabic-digit count> × <phrase>"` joined by `\n`. The deck's kind is overwritten to the requested kind.
  - `openCustom` applies these limits: title ≤200 chars, body ≤20,000, id ≤80, source ≤120.
    - It splits the body on newlines, trims, drops empty lines, and chunks the result.
    - It prepends a title slide with subtitle `دعاء مضاف من القائم`. The default source is `مضاف من القائم`, and the id defaults to `custom:${Date.now()}`.
    - Errors: `title and body required`, `empty body`.
  - The three mutating handlers are wrapped in `requireMainWindow` (frame-guard). `getState` is not.
- **State to the wall**: `lifecycle.js:30-40` subscribes once and sends `wc.send('slideshow:state', state)` to the main window.
  - It also sends the initial state on `did-finish-load` and again after 250 ms.
  - The subscription is not re-wired if the main window is re-created. The `activate` handler calls `wireSlideshowStateToWindow`, which only adds the initial send.

### Remote server (src/main/remote-server.js)
- **Server**: Express plus Socket.IO bound to `0.0.0.0`. Base port is `MOBILE_CONTROL_PORT` (3100 injected; the module default is 3456). It tries 10 consecutive ports and moves on only for EADDRINUSE.
- **Published state**: `getState()` returns `{running, clientCount, url:"http://<preferredLAN>:<port>", ipAddress, port, pin, qrCodeDataUrl}`. The QR is a 320 px PNG data URL (margin 1, error correction M) of the URL.
- **Background timers**: an 8 s IP watcher regenerates the URL and QR when the preferred LAN address changes, then calls `emitRemoteControlStatus`. A 60 s session pruner is also set. Both are `unref`'d.
- **Middleware order**:
  - CSP header on every response: `default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; font-src 'self'; img-src 'self' data:; connect-src 'self'; object-src 'none'; base-uri 'self'; frame-ancestors 'none'; form-action 'self'`.
  - Same-origin check for non-GET/HEAD: a missing `Origin` returns 403 `origin header required`. An Origin other than `http(s)://<Host header>` returns 403 `cross-origin request rejected`.
  - `express.json({limit:'16kb'})`.
  - `/mobile` static mount, only if the static root exists.
- **Static root** (index.js:405-417): the first of these directories that contains `mobile-control.html`.
  - Dev order: `src/public`, `dist/renderer`, `build-output`. Prod order: `dist/renderer`, `build-output`, `src/public`.

### Pairing / PIN / auth flow, exactly as implemented
1. The PIN is `MOBILE_CONTROL_PIN`, injected once at `initRemoteServer` (index.js:559-566).
   - index.js:163-166 sets it from `MASJID_REMOTE_PIN` or an async `defaultPin()` (sha256 of hostname + username + salt from `userData/pin-salt.json`, first 6 hex → mod 1e6, zero-padded; fallback '739156').
   - Because that IIFE awaits file IO and `initRemoteServer` runs synchronously afterwards, the PIN passed to the server is `'739156'` unless the env var is set (see defects).
2. The wall shows the PIN and QR via `remote-control:status`, which carries `getState()` including `pin`.
3. The phone opens the URL, and the page sends `POST <origin>/api/auth {pin}`. This route does not exist on the server (the server has `/api/pin`).
4. On the server, `POST /api/pin {pin}` does the following.
   - It reads the client key from header `x-mithnah-client` (must match `^[a-f0-9]{32}$`). Otherwise it generates a random 32-hex key and returns it in the `X-Mithnah-Client` response header.
   - The lockout key is `ip#clientToken`. After 5 failures within 30 s the response is 429 `{success:false,error:'too many attempts, try again later'}`. The count is reset when `now - lastAttempt >= 30 s`.
   - A correct PIN (strict `===`) clears the failures, creates a 64-hex token with `crypto.randomBytes(32)`, stores `{createdAt,lastUsed}` and returns `{success:true, token}`. A wrong PIN returns 401 `{success:false,error:'invalid pin'}`.
5. Token use: the header must be `Authorization: Bearer <token>` (`auth.replace('Bearer ','')`).
   - It is checked only on `POST /api/command` and `POST /api/slideshow/:cmd`.
   - It is NOT checked on `GET /api/state`, `GET /api/config`, `GET /api/health`, or any Socket.IO event.
6. Token expiry: none enforced inside remote-server.js. `lastUsed` is updated on `/api/command` only.
   - `REMOTE_SESSION_TTL_MS` (12 h) is used only by dead helpers in index.js.
   - `stopRemoteControlServer` clears all tokens.

### Routes (server)
| Method and path | Auth | Behavior |
|---|---|---|
| GET `/api/health` | none | `{status:'ok', version: require('../../package.json').version}` |
| GET `/api/state` | none | `getRemoteRendererStatePayload()`, which is `{...remoteRendererState, zoom:{factor,auto}}` |
| GET `/api/config` | none | Mirror of prayerTimes config. Drops `settingsPinHash`, keeps primitives, string arrays and shallow objects (primitive members only) |
| POST `/api/pin` | none | Described above |
| POST `/api/command` | bearer | `normalizeRemoteCommandPayload(body)` (index.js:508) accepts only `command==='SET_APP_ZOOM'`, then `emitRemoteControlCommand({command,payload,source:'http-api',receivedAt})`, which sends `remote-control:command` to the renderer. Returns `{success:true}`, or 400 `invalid command` |
| POST `/api/slideshow/:cmd` | bearer | `cmd` is uppercased and must be in NAV_COMMANDS = {NEXT, PREV, FIRST, LAST, BLANK, CLOSE}. Calls `slideshow.dispatch(cmd, req.body\|\|{})`. Returns `{success:true}`, 400 `unknown command`, or 500 `{error}` |
| `/mobile/*` | none | `express.static(staticRoot)` |

No `/` route and no `/api/auth` route exist.

### Socket.IO events
- **Server settings**: `cors:{origin:'*'}`, `pingTimeout 10000`, `pingInterval 5000`. There is no `io.use` handshake auth, and the token the client sends in `auth` is ignored.
- **Server → client on connect**: `state` (renderer state payload) and `slideshow:state` (full slideshow snapshot including all slides).
- **Server → all clients**: `state`, emitted from `index.js:346, 495` (`setGlobalZoom`, `setRemoteRendererState`).
  - Slideshow changes are never pushed to sockets after the initial connect.
- **Client → server `command`**: normalized (SET_APP_ZOOM only) and forwarded to the renderer with `source: socket.id`.
- **Client → server `slideshow-command`** `{command, payload}`:
  - The command is uppercased and must be in NAV_COMMANDS. The payload is sanitized to `{index?: floor(finite number), on?: boolean}`.
  - `GOTO` is not in NAV_COMMANDS, so `index` can never be used.
  - Errors are only logged.
- **Client → server `disconnect`**: updates `clientCount` and emits the status.

### Phone UI (build-output/mobile-control.html + .js)
- **Structure**: single page, RTL Arabic, with an auth screen and four tabs (Home, Controls, Library, Settings).
  - Auth screen: PIN field, `type=password`, 4-8 digits, `autocomplete=one-time-code`.
  - Auth hint text: `أدخل رمز PIN المعروض في إعدادات الشاشة (F3 على الكمبيوتر)`.
  - Scripts loaded: `/vendor/socket.io.min.js`, `/mobile-control.js`. CSS: `/vendor/google-*.css`, `/vendor/mithnah-design.css`.
- **Client constants**: token stored in sessionStorage keys `mithnah-gps-token` and `mithnah-gps-token-exp`. `hasValidToken` requires more than 60 s of validity left.
  - 8 s fetch timeout. Home polls every 30 s with doubling backoff up to 5 min. If the socket drops, polling speeds up to ≥5 s.
  - The poller stops when the tab is hidden. It requests a screen wake lock. The PIN reveal auto-masks after 20 s.
  - `guardedClick` adds a 150 ms cooldown.
  - CLOSE, tracker `close` and `reset` need a two-tap confirm with a 4 s window (labels `تأكيد؟` and `تأكيد الإنهاء؟`).
  - The Library renders 60 items per page (`LIB_PAGE_SIZE`) with a "load more" button. Its catalog cache TTL is 5 min and search is debounced 150 ms.
- **Server contract the client expects** (none of it exists in remote-server.js):
  - `POST /api/auth` → `{token, expiresInMs}`; 429 with `retryAfterSec`; 401 with `attemptsLeft`.
  - `POST /api/phone-dashboard` → `{data:{config, prayerTimes:{next:{name,at}, today:{timesIso}}, hijri, events, upcoming, connection:{pin,url}}}`.
  - `POST /api/tracker/command {action: open|close|next|prev|reset|set-rakahs, rakahs}`.
  - `POST /api/slideshow/command {command}`; `POST /api/slideshow/open {kind,id}`; `GET /api/slideshow/state` (used by the vendor script).
  - `POST /api/shia/catalog` → `{catalog:{dua,ziyarah,taqib,tasbih}}`. Items use `title_ar`/`subtitle_ar`, while the registry uses `title`/`subtitle`.
  - `POST /api/config {announcementText}` (maxlength 240); `POST /api/location/set {lat,lng,accuracy,source:'phone-gps'}`.
  - Other 409/401/429 UI messages: `الجلسة منتهية — أعد إدخال PIN`, `تم حظر المحاولات مؤقتاً`, `رمز PIN غير صحيح — تبقّى N محاولة`.
- **Vendor** (`build-output/vendor`, listing only): `fa-webfonts/`, `fonts/` (woff2), `textures/` (arabesque, islamic-art, stardust png), `font-awesome.css`, `google-{amiri-scheherazade, aref-reem, be-vietnam-pro, cairo, changa-naskh, inter-noto-arabic, material-symbols, renderer-bundle, tajawal}.css`, `manifest.json`, `mithnah-design.css`, `mithnah-gps.js`, `mithnah-onboarding.js`, `mithnah-slideshow.js`, `socket.io.min.js`. Total 4.6 MB.
  - Only `socket.io.min.js` and the css files are referenced by the phone page. The three `mithnah-*.js` files are not referenced by mobile-control.html. Their endpoints are `/api/auth`, `/api/location/set`, `/api/marja/list`, `/api/marja/set`, `/api/onboarding/complete`, `/api/config`, `/api/shia/catalog`, `/api/slideshow/{open,state,command}`.

## Data model & persistence
- **Dua file schema** (`src/main/shia-content/data/<id>.json`, 542 files, ONE shape).
  - Top-level keys, identical in all 542: `{id, title, subtitle, source, fiqh, slides}`.
  - `id` always equals the file name. `fiqh` is always `"shia"`. No empty `ar`, no empty subtitle, no duplicate ids.
  - Slide shapes across 24,450 slides:
    - `{kind, ar}` ×23,907
    - `{kind, ar, subtitle}` ×541 (title slides)
    - `{kind, ar, heading}` ×2 (`context` in munajat-shabaniya, `note`)
  - Slide kinds: text 23,890, title 542, section 16, context 1, note 1.
  - Examples read: kumayl (261 chunked slides, first title slide has `subtitle`), abu-hamza (614), arafah (624), munajat-shabaniya (kind `context`, heading `متى تُقرأ`), salawat-14 and monday-ziyarah (`section` slides such as `١. الصلوات على رسول الله ﷺ`), saturday-ziyarah.
  - Largest decks: dua-joshan-kabir 674, arafah 624, abu-hamza 614, ziarat-ghadeer 495, jawshan-saghir 337. Smallest have 2 slides.
  - Filename prefix families (top): ziarat 84, ramadan 64, dua 57, namaz 37, munajat 29, taweez 25, sura 19, salawat 18, taqibat 16, masjid 14.
  - Source strings: مفاتيح الجنان (517 files), plus a few variants.
- **Code-defined shapes** (in-memory only):
  - Ziyarah deck: dua shape plus `occasion`.
  - Taqib deck: dua shape with `step` slides carrying `heading`.
  - Event: described above. Tasbih object: described above.
- **Slideshow state file**: path comes from the unused `init(stateFile)`, so effectively **no file is persisted today**. The intended pointer is `{active, deck, slides?(custom only), index, blanked, updatedAt}`, written with a unique tmp name `${file}.${pid}.${rand12hex}.tmp`.
- **Remote server memory only**: `remoteSessionTokens: Map<token, {createdAt, lastUsed}>`, `pinFailures: Map<"ip#clientToken", {count, lastAttempt}>`, `remoteControlState`.
- **Config keys the remote layer touches**: `prayerTimes.getConfig()` fields exposed by `/api/config` (`settingsPinHash` is stripped). The `announcementText` ≤240 cap is enforced in `prayer-times/config` coerce (tests/features.test.js:80).
- **Other constants**: `REMOTE_SESSION_TTL_MS` is 12 h and `MAX_ACTIVE_SESSIONS` is 500 (both only in index.js, dead code). The remote-server default port 3456 is overridden to 3100 by index.js.
- **PIN files**: `userData/pin-salt.json` = `{salt (16 hex), createdAt}`.
- **Migrations**: only the ID alias table (`DUA_ID_ALIASES`) in index.js.

## Interfaces
**Main-process IPC (ipcMain.handle, all return `{ok, data|error}`)**

| Channel | Payload | Behavior |
|---|---|---|
| `shia:list-duas` | none | All 542 decks with slides (about 1.6 MB JSON) |
| `shia:get-dua` | `{id}` | Alias-aware. Error `Unknown dua: id` |
| `shia:list-ziyarat` | none | |
| `shia:get-ziyarah` | `{id}` | Error `Unknown ziyarah: id` |
| `shia:list-taqibat` | none | |
| `shia:get-tasbih-zahra` | none | |
| `shia:list-events` | none | |
| `shia:events-for-date` | `{month, day}` | Integers required, else `month/day must be integers` |
| `slideshow:get-state` | none | Not frame-guarded |
| `slideshow:command` | `{command, payload}` | Guarded. Allowed commands are NEXT, PREV, FIRST, LAST, GOTO, BLANK, CLOSE |
| `slideshow:open-shia` | `{kind, id}` | Guarded. kind is dua, ziyarah, taqib or tasbih-zahra |
| `slideshow:open-custom` | `{title, body, id?, source?}` | Guarded |

- **Renderer push**: `slideshow:state` (full snapshot) via lifecycle.js.
- **Preload** (`preload.js:68-84`): `shia.*` and `slideshow.{getState, command, openShia, openCustom, onState}`.
- **Other main→renderer channels**: `remote-control:status` (`getState()`) and `remote-control:command`.
- **remote-server exports**: `initRemoteServer(deps)`, `startRemoteControlServer()`, `stopRemoteControlServer()`, `getState()`, `getServer()`, `getSocketServer()`, `getSessionTokens()`, `pruneExpiredRemoteSessions()`, `clearAllTimers()`, and the setters `setIpRefreshTimer`, `setRemoteSessionCleanupTimer`, `setPinFailuresSweeper`.
- **`initRemoteServer` deps**: mainWindow, slideshow, prayerTimes, remoteRendererState, kioskQuitRequested, MOBILE_CONTROL_PORT, MOBILE_CONTROL_PIN, PROJECT_ROOT, IS_DEV, RENDERER_DEV_URL, getLanIPv4Addresses, getPreferredLanIPv4Address, getRemoteControlStaticRoot, emitRemoteControlStatus, emitRemoteControlCommand, getRemoteRendererStatePayload, normalizeRemoteCommandPayload, pruneExpiredRemoteSessions, adjustZoomStep, getSmartZoomFactor, setGlobalZoom, applyZoom.
- **slideshow exports**: `init, subscribe, getState, dispatch, open, close, next, prev, first, last, goto, blank`. **chunker exports**: `chunkSlides, DEFAULT_MAX_LINES, DEFAULT_MAX_CHARS, DEFAULT_WRAP_CHARS`.
- **Who calls whom**:
  - lifecycle.js registers `shiaContentIpc` and `slideshowIpc`, then starts and stops the remote server.
  - bridge-ipc.js:69-70 calls `eventsForHijriDate` and `upcomingEvents`.
  - auto-content.js maps event ids to decks (`EVENT_TO_DECK`, `WEEKDAY_FALLBACK`). It does not call the slideshow directly.
  - Renderer `DuaPicker` and `SlideshowOverlay` consume the IPC channels.

## Dependencies between modules
- `shia-content/index` requires duas, ziyarat, taqibat, tasbih and hijri-events. `duas` requires `chunker`. `ipc` requires `index`.
- `slideshow/ipc` requires `slideshow/index`, `shia-content` (index), `shia-content/chunker` and `frame-guard`.
- `slideshow/index` is standalone. It uses fs, path and crypto.
- `remote-server` is dependency-injected for almost everything (the slideshow and prayerTimes modules plus about 17 callbacks). It also requires express, socket.io, qrcode and `../../package.json`.
- `index.js` holds the remote auth helpers, zoom state, remoteRendererState and PIN generation, and `config/constants.js` duplicates them.
- Cross-area coupling:
  - The phone UI depends on routes that now live nowhere (prayer-times, tracker, location, marja, onboarding).
  - NAV_COMMANDS is defined in remote-server.js:63. `SLIDESHOW_COMMANDS` is defined in slideshow/ipc.js:261. index.js:203 mentions a third in a comment.
  - `DuaPicker.jsx` mirrors the chunker constants.
  - `auto-content` depends on ids in hijri-events and in the duas and ziyarat registries (tests/features.test.js:265 checks this).

## Defects & bad design

**Critical or high**
1. **Phone UI and server are disconnected**: the shipped phone UI cannot work.
   - The client uses `/api/auth` and `/api/phone-dashboard` (mobile-control.js:107, 280), plus `/api/tracker/command`, `/api/slideshow/command`, `/api/slideshow/open`, `/api/shia/catalog`, `/api/location/set` and POST `/api/config`. None of these routes exists. The server only has `/api/pin` (remote-server.js:166), and `/api/slideshow/command` would match `:cmd='COMMAND'` and return 400.
   - There is also no `/` route (QR URL is the bare root), and the HTML asks for `/mobile-control.js` and `/vendor/...` at the root while static files are mounted at `/mobile` only (remote-server.js:123). So even the page assets 404.
   - `/api/pin` returns no `expiresInMs`, which makes the client's `hasValidToken()` always false (mobile-control.js:136).
   - Tests mock Express/Socket.IO and all pass, so none of this is caught (tests/remote-server.test.js).
2. **Hardcoded default PIN** (index.js:163-166, 559-566).
   - `initRemoteServer` copies `MOBILE_CONTROL_PIN` by value synchronously, before the async `defaultPin()` resolves. Without `MASJID_REMOTE_PIN` every install therefore uses the literal `'739156'`, even though the file comments say it is per-device.
   - Separately, `src/main/config/constants.js` has an unused second `defaultPin()` implementation with a different fallback.
3. **Socket.IO is completely unauthenticated** (remote-server.js:249-279). The `command` and `slideshow-command` events need no token, and `cors:'*'` is set. Anyone on the LAN can NEXT, PREV, BLANK or CLOSE the wall slideshow, and send SET_APP_ZOOM. The client's `auth:{token}` is ignored. The test acknowledges this (it.skip at tests/remote-server.test.js:660).
4. **PIN brute-force limiter is bypassable** (remote-server.js:166-198).
   - The lockout key includes a client-supplied header, and a request without the header gets a fresh random key each time.
   - Combined with the hardcoded or 6-digit PIN, brute force is trivial.
   - The code comment about an "HttpOnly cookie" is false, since it is a response header.
   - `pinFailures` is never swept, because `pinFailuresSweeper` is never set (lines 37, 404), so the map grows without bound under attack.
   - The PIN comparison is not constant-time.
5. **Infinite mutual recursion in session pruning**: remote-server.js:484 exports `pruneExpiredRemoteSessions: () => pruneExpiredRemoteSessions()`, which calls the injected `deps.pruneExpiredRemoteSessions`. That is index.js:421-423, which calls `remoteServer.pruneExpiredRemoteSessions()` again.
   - The `setInterval(pruneExpiredRemoteSessions, 60s)` at line 342 therefore throws RangeError every 60 s. index.js:53 catches it as `uncaughtException` and logs it.
   - Sessions are never pruned (token expiry is not enforced) and the log spams.
6. **Token shape mismatch**: the server stores `{createdAt, lastUsed}` objects, while index.js `isValidRemoteSessionToken`/`createRemoteSessionToken` (lines 430-452) store and compare numeric expiry timestamps. Those helpers and `extractRemoteSessionTokenFromRequest` are never called (dead code), so tokens never expire.
7. **Unauthenticated information leak**: `GET /api/config` and `GET /api/state` need no token (remote-server.js:132-160). They expose mosque name, imam, location coordinates and other config. The "no secrets" claim in the CORS comment is not true.
8. **Slideshow crash-resume is dead code**: `slideshow.init()` is never called (grep shows no call in src/). The persistence and restore logic (`persistAsync`, `_lastPersistError`) is therefore never exercised, and the comment promising power-cut recovery is false.

**Medium**
9. **Slideshow state never reaches phones**: `slideshow:state` is emitted to sockets only once at connect (remote-server.js:253). No subscriber forwards later changes, so phones can only poll (mobile-control.js:247 handles the event but nothing emits it).
10. **NAV_COMMANDS excludes GOTO** (remote-server.js:63), but the socket handler sanitizes and forwards `index` (lines 269-273). That is dead code, and the phone cannot jump to a slide. IPC allows GOTO, so the two input paths disagree.
11. **HTTP route passes the raw body** to `dispatch` (remote-server.js:235), while the socket sanitizes it. A non-boolean `on` makes BLANK toggle. `GOTO` with `NaN` throws (500). Responses are `{success:true}` with no state, even when no deck is open.
12. **Event data accuracy** (needs review by a religious authority; I did not verify against sources): `imam-hadi-shahadah` is month 12 day 3 (hijri-events.js:201), whereas the commonly cited date is 3 Rajab (month 7).
    - `masumah-shahadah` is 11/10 (line 194, commonly 10 Rabi al-Thani). `prophet-hijra` (Laylat al-Mabit) is 3/8 (line 155, commonly 1 Rabi al-Awwal).
    - Section comments are wrong. `zahra-wiladah` (line 163) sits under "جمادى الأولى" and `zahra-shahadah` (line 166) under "جمادى الآخرة", although both are month 6 (Jumada al-Thani).
    - Obvious events are missing, such as the shahadah of Imam Hasan al-Askari.
    - Events are not in date order (`imam-rida-birth` 11/11 before `masumah-shahadah` 11/10; `imam-hadi-shahadah` placed after `mubahalah`).
13. **`upcomingEvents` is approximate and inconsistent** (index.js:35-55).
    - It uses 29.5-day months for the delta but alternating 30/29 months for the target date, which gives fractional output. Checked with `{month 2, day 5}`: `imam-mahdi-imamate` gives `daysAway 32.5` and `hijriTarget.day 8.5`.
    - Events on day 30 of a 29-day month roll to the next month. With today = 20 Safar, `imam-rida-shahadah` (2/30) shows `hijriTarget {month 3, day 1}`. The phone UI would print "1 ربيع الأول".
    - The `+354` rollover also applies to the Dhu al-Hijjah → Muharram wrap.
    - It is not real Hijri arithmetic; a proper date-based implementation is needed.
14. **Content gaps**: ziyarat.js and taqibat.js are incomplete hand-typed stubs and are never chunked.
    - `arbaeen` has 3 slides, `al-hujja` 2, `jamia-kabira` 3 (the text ends with `…`), and `asr` taqib has 2. They have ellipses in place of the text (e.g. آية الكرسي `…`).
    - The phone catalog sections and data/ hold 84 `ziarat-*` files that overlap in purpose.
    - Ziyarat decks bypass the chunker, so Ashura is 96 one-line slides while the same text in data/ would be paged two lines at a time.
    - Taqib `dhuhr` repeats the heading `تابع الدعاء` (4×), and `fajr` points at the "ahd" dua by id in prose.
15. **Mixed Arabic and Persian/Urdu letters in data/**: 1,382 slides in 11 files contain `ھ`, `ی` or `ہ` instead of Arabic `ه` or `ي` (for example kumayl, abu-hamza). That breaks search (the phone library search uses substring matching on `title_ar`, `title`, `subtitle_ar`, `id`) and may render with the wrong font shaping.
16. **Perf**: every `listDuas`/`getDua`/`getZiyarah` call does JSON clone plus recursive freeze of up to ~1.6 MB (`index.js:24-30`; 5 calls to `listDuas()` took about 65 ms).
    - IPC `shia:list-duas` sends all 12,866 slides to the renderer just to list titles.
    - `emit()` deep-clones the full slide array on every keypress (slideshow/index.js:156-167). A 674-slide deck is cloned and sent over IPC each time, even for no-op moves.
    - Module load reads and chunks 542 JSON files synchronously at startup.
17. **Persist races** (slideshow/index.js:106-145): out-of-order async rename writes can leave an older pointer on disk, with no write queue. A custom deck persists the whole slides array on every keypress. Restore trusts file shape (slide objects are not validated).
18. `initRemoteServer` copies `remoteRendererState` and `kioskQuitRequested` by value or reference at startup. The first becomes stale because index.js reassigns the variable on every update. Those two values, `mainWindow`, `PROJECT_ROOT`, `RENDERER_DEV_URL` and the zoom helpers (adjustZoomStep, getSmartZoomFactor, setGlobalZoom, applyZoom) are all unused inside remote-server.js.
19. `/api/health` calls `require('../../package.json')` on every request. The PIN is logged to the console in non-dev builds (remote-server.js:389-391, and the dev branch "not logged" is inverted from usual practice). Auth hint says "F3", but this was not verified against the renderer.
20. Duplication: `NAV_COMMANDS` and `SLIDESHOW_COMMANDS`; `config/constants.js` versus index.js constants (PIN, ports, TTL); PIN logic in 3 places; the chunker constant mirror in DuaPicker.jsx; kind naming differs across layers (`ziyarah`, `taqib`, `tasbih-zahra`, `tasbih`) and `taqibat`/`ziyarat` are spelled differently from the `ziyarah`/`taqib` kinds.
21. **Ports**: remote-server default 3456, injected 3100, fallback range of 10 ports. The URL/QR still points at the base port until the bind succeeds, then it is corrected; test fixtures use 3456.
22. Duas `LEGACY_ORDER` (51 ids) is a hand-maintained list with no consistency check against ALL_FILES. The comment `3-line pages` in ipc.js:327/337 is outdated (default is 2 lines).
23. The `kind` stored in slideshow state is overwritten by the IPC layer (`{...deck, kind}`) and so loses the real kind (`tasbih`→`tasbih-zahra`), and it is the key used for reopen after restore.

## Must-keep vs droppable
**Must keep (behavior):**
- The 542-file dua corpus (the data/ JSON shape: id, title, subtitle, source, fiqh, slides[kind, ar, subtitle|heading]) and all Arabic text, including titles and kinds.
- The chunker rules and defaults (2 lines, 160 chars, 90-char wrap, text-only merge, order preserved). The slide kinds title, text, section, context, note, opening and step must stay renderable.
- Alias table, `LEGACY_ORDER` (as an explicit display order), taqibat/ziyarat decks (but completed, see below), Tasbih al-Zahra (34/33/33 and the virtue text), the event list with corrected dates, and `upcomingEvents` semantics (daysAhead 40, limit 3, skip today, year rollover).
- Slideshow commands and semantics: OPEN, CLOSE, NEXT, PREV, FIRST, LAST, GOTO (clamped), BLANK (toggle or explicit), reset of blank on navigation, custom deck limits, the tasbih one-page layout and the single-source-of-truth state pushed to wall and phone.
- Crash-resume (it was the intent), and atomic writes.
- Phone remote: PIN pairing, QR/URL on the wall, LAN discovery, port fallback and IP-change refresh, two-tap CLOSE, the library browse and search, the GPS handoff, the announcement editing, and the tracker controls (tracker rakahs 2/3/4).
- Same-origin POST check and the CSP.

**Rebuild rather than port:**
- All of remote-server.js auth, the route set (one authenticated API, Socket.IO handshake auth), the phone UI wiring, PIN generation, session expiry, and the Hijri date arithmetic.

**Droppable:**
- Dead code: index.js token helpers, `config/constants.js` duplicate, `setIpRefreshTimer`/`setRemoteSessionCleanupTimer`/`setPinFailuresSweeper`, unused injected deps, vendor `mithnah-*.js` (unless wired into the new phone UI), vendor fonts and CSS not used (`font-awesome`, `be-vietnam-pro`, `changa-naskh`, `inter-noto-arabic`, `google-renderer-bundle`, `material-symbols` have no reference in the phone HTML), the hard-coded 12 ziyarat and 6 taqibat stubs once the data/ equivalents are complete, and most of the root-level AGENT_*/AUDIT_* markdown.

## What I did not check
- Renderer side: SlideshowOverlay.jsx, DuaPicker.jsx, PrayerTracker.jsx and HelpOverlay.jsx, and how the F3/F4 keyboard shortcuts feed the slideshow.
- prayer-times (config, defaults, coerce), app-features (`makePinHash`, `verifyPinAgainstHash`), hijri and location modules, and the rest of index.js beyond the remote/PIN parts (zoom, window creation).
- `frame-guard.js` beyond its header, `network-policy.js`, `bridge-ipc.js` beyond the two shia calls, auto-content.js beyond what is quoted, and preload.js beyond the shia and slideshow blocks.
- The vendor `mithnah-*.js` internals beyond their endpoint strings, the CSS in mobile-control.html, and `mobile-control.html` lines 30-660 (styles).
- The Arabic text correctness of the data files and event dates. I only compared structure and flagged obvious anomalies.
- Whether the Electron app ever worked end to end with the phone UI; I did not run it.
- tests/remote-server.test.js lines 60-328 (harness) and the full body of the shia-content, shia-upcoming and slideshow tests beyond their test names and the portions quoted. features.test.js sections on maghrib-pivot, qibla and PIN hashing belong to other areas.