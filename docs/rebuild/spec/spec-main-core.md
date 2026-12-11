## main-core spec and defects for Mithnah (Electron 28.3.3, CommonJS main, Vite 7 renderer)

I read every file in scope in full (src/main/{index,lifecycle,preload,ipc-handlers,bridge-ipc,frame-guard,app-features,auto-content,network-policy,network-capabilities}.js, bridge/ipc.js, window/*, config/constants.js, updater/*, __tests__/*, package.json, vite.config.js, scripts/*, build/installer.nsh). I also grepped outward into remote-server.js, prayer-times, shia-content and the renderer, only to confirm cross-coupling.

## Features & behavior

**Boot sequence**
- index.js is the entry (`package.json` `main: src/main/index.js`). At module load it runs in this order:
  1. Install `unhandledRejection` and `uncaughtException` loggers. They only log; the process is not killed or restarted.
  2. Fire `checkClockSkew()` immediately.
  3. Request the single-instance lock (index.js:98). A second instance calls `app.quit()` then `process.exit(0)`. The first instance focuses and restores its window on `second-instance`.
  4. Append the Chromium switches `high-dpi-support=1`, `force-device-scale-factor=1`, `autoplay-policy=no-user-gesture-required`.
  5. Start `prayerTimes.init(userData)` as a promise (index.js:534).
  6. Call `initIpcHandlers({...})`, `remoteServer.initRemoteServer({...})` and `lifecycle.initLifecycle({...})`.
- `initLifecycle` (lifecycle.js:48) does the following:
  - Requests the lock again and registers a second `second-instance` handler.
  - Appends the switches `enable-gpu-rasterization`, `enable-zero-copy`, `ignore-gpu-blocklist`.
  - On `app.whenReady`, runs this chain:
    1. Await `prayerTimesReady`. On failure it only logs "continuing with defaults".
    2. `loadSettings()`.
    3. Register the IPC modules (prayerTimes, hijri, location, shiaContent, slideshow, updater, bridge, marja) and the frame guard. An exception here calls `app.exit(1)`.
    4. `createWindow()`, then `applyZoom`, then `wireSlideshowStateToWindow`.
    5. `remoteServer.startRemoteControlServer()`. Failure is only logged.
    6. Start the updater, but only if `process.env.MITHNAH_AUTO_UPDATE === '1'`.
    7. `autoContent.start()`.
    8. `emitRemoteControlStatus()`.
  - Any fatal error in the chain calls `app.exit(1)`.
- `wireSlideshowStateToWindow` (lifecycle.js:35):
  - Subscribes once to `slideshow.subscribe` and pushes `slideshow:state` to the window.
  - Sends an initial state on `did-finish-load` and again after 250 ms.
- Quit handling:
  - `window-all-closed` sets `isQuitting` and calls `app.quit()`.
  - `before-quit`, when `!isQuitting`, does `preventDefault`, sets `isQuitting`, awaits `gracefulShutdown`, then calls `app.quit()` again.
  - `gracefulShutdown` stops the remote server, stops auto-content and unsubscribes the slideshow.
  - `activate` recreates the window if it is gone (the macOS pattern).

**Window** (window/window-manager.js)
- Settings: title "Mithnah", `fullscreen:true`, `frame:false`, hidden menu bar, background `#0a0a0a`, `show:false`.
- webPreferences: `contextIsolation:true`, `nodeIntegration:false`, `sandbox:false`, `webSecurity:true`.
- It loads `process.env.ELECTRON_START_URL`, otherwise `file://…/dist/renderer/index.html`.
- It shows the window on `ready-to-show`. With `ELECTRON_START_URL` set it also opens detached DevTools.
- `setWindowOpenHandler` denies every new window. Only http/https URLs are opened in the OS browser via `shell.openExternal`.
- There is a single window. `mainWindow` is nulled on `closed`.

**Zoom** (index.js)
- `zoomState = {factor, auto}`, default `{1.0, true}`.
- Persisted file: `<userData>/window-settings.json`, shape `{zoom:{factor,auto}, zoomResetV030:true, …unknown keys preserved}`.
- `ZOOM_LEVELS = [0.5, 0.67, 0.75, 0.8, 0.85, 0.9, 0.95, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0]`.
- `adjustZoomStep(±1)` moves to the first step strictly greater or the last step strictly smaller than the current factor, clamped at the ends.
- `getSmartZoomFactor()` always returns 1.0 (CSS `clamp(vw)` does the scaling).
- Load rules:
  - A file over 256 KB is rejected.
  - On ENOENT: factor 1.0, auto true, file written.
  - A one-time migration (`zoomResetV030`) resets an auto factor above 1.0 to 1.0.
  - Any other error: factor 1.0.
- `setGlobalZoom` sets the state, schedules a debounced save (120 ms), applies it to all windows, and emits the socket event `state` with `{...remoteRendererState, zoom, updatedAt}`.
- Save is atomic: tmp file `<file>.<pid>.<rand>.tmp` then rename.

**Remote-control coupling**
- Port is fixed at 3100.
- Intended PIN logic: `MASJID_REMOTE_PIN` env var, else a 6-digit PIN derived from sha256(hostname + username + 'mithnah-pin-v1' + persisted salt). The salt lives in `<userData>/pin-salt.json` as `{salt, createdAt}`. See defect C1.
- Phone commands: `REMOTE_COMMAND_SET = {'SET_APP_ZOOM'}`. `normalizeRemoteCommandPayload` uppercases and trims the command and returns `{command, payload}`, or null if the command is not in the set or the payload is not an object.
- The main process forwards `remote-control:status` and `remote-control:command` to the renderer.
- Session token constants in index.js: TTL 12 h, `MAX_ACTIVE_SESSIONS = 500`. These are dead (see defects).

**Clock skew**
- One UDP NTP query to `pool.ntp.org:123` with a 3 s timeout.
- If |skew| exceeds 5 min it logs a warning and sends `app:clock-skew {skewMs, thresholdMs}` to the window. Offline, it only logs.

**Settings PIN and kiosk** (ipc-handlers.js, app-features.js)
- PIN format is 4–8 digits.
- Storage is `salt(32hex)$scrypt(64B hex)` with N=16384, r=8, p=1, in config key `settingsPinHash`. The config coerce regex is `^[0-9a-f]{16,64}\$[0-9a-f]{128}$`.
- Legacy SHA-256 hashes are rejected on purpose, so an upgrade forces the operator to re-set the PIN.
- Rate limit: 5 failures per 15 minutes. The sixth attempt throws the Arabic message `تم تجاوز عدد المحاولات المسموح به — انتظر قليلاً`. State is persisted to `os.tmpdir()/mithnah-pin-state.json` and cleared on a successful set or clear.
- `app:set-settings-pin {pin, currentPin}`:
  - If a hash exists, `currentPin` must verify (error `current PIN incorrect`).
  - An empty or null `pin` clears the PIN.
- `app:verify-settings-pin {pin}` returns `{verified, required}`. With no PIN it returns `{verified:true, required:false}`.
- `app:kiosk-quit {pin}`:
  - The env var `MASJID_KIOSK_RESCUE=1` bypasses the PIN.
  - Otherwise, if a PIN is set it must match (error `رمز غير صحيح`).
  - Quit runs via `setImmediate(app.quit)`.
- `app:set-auto-launch {enabled}`:
  - Windows and macOS only; otherwise the error is `الإقلاع التلقائي غير مدعوم على هذا النظام`.
  - Calls `setLoginItemSettings({openAtLogin, openAsHidden:true, args:['--hidden']})`, then reads the value back.
- `app:export-config`: native save dialog. Default filename is `mithnah-config-YYYY-MM-DD.json`; the title and filters are in Arabic. It copies the raw prayer config file.
- `app:import-config`:
  - Open dialog; JSON over 1 MB is rejected.
  - Must be an object. A missing `schemaVersion` only warns.
  - Top-level keys `__proto__`, `constructor` and `prototype` are rejected.
  - The result goes through `prayerTimes.setConfig(parsed)`, which runs coerce and save.
- `app:qibla` computes the great-circle bearing and haversine distance from config `location.lat/lng`. Kaaba is 21.4225, 39.8262; earth radius 6371 km. It returns `{bearingDeg, distanceKm}`.
- `app:get-version` returns `{ok, data: app.getVersion()}`. The preload `getVersion` unwraps it to a string, or `''`.

**Logo**
- Stored at `<userData>/mosque-logo.png`.
- `upload-logo` opens a dialog titled `اختر شعار المسجد — PNG بخلفية شفافة`. It accepts only PNG, up to 2 MB, and checks the 8-byte magic number. Errors are `ليس ملفّاً صالحاً`, `حجم الصورة يتجاوز ٢ ميجا — اختر صورة أصغر`, `الملف ليس PNG صالحاً`.
- On change it sends `app:logo-changed`. `get-logo` returns a `data:image/png;base64,…` URL, or null if the file is missing.

**Bridge snapshot** (bridge-ipc.js)
- `mithnah-bridge:get-snapshot` returns `{ok, data:{today, next, hijri, hijriEffective, config}}`.
- `mithnah-bridge:today-events` returns `{hijri, hijriEffective, events, upcoming (daysAhead 40, limit 3), gregorianToday ISO}`.
- `effectiveHijriForEvents(cfg, todayPT, now)`:
  - Uses `cfg.calendar` (default `'jafari'`) and `cfg.calendarDayOffset`.
  - If `features.maghribPivot !== false` and `now >= times.maghrib`, it uses tomorrow's Hijri date (now + 24 h).
  - That date drives event lookups only. The displayed date follows the Gregorian midnight rollover.

**Auto-content** (auto-content.js)
- Pure `pickAutoDeck(todaysEvents, {now, hijri})`:
  1. Event priority `shahadah > eid > significant > wiladah`, then the `EVENT_TO_DECK` map:
     - ashura → ziyarah:ashura
     - arbaeen → ziyarah:warith
     - arafah → dua:arafah
     - ghadir → dua:kumayl
     - laylat-al-qadr-19, -21, -23 → dua:iftitah
     - ali-shahadah → dua:kumayl
     - mahdi-birth → ziyarah:al-hujja
  2. Hijri month 9 → dua:iftitah.
  3. `WEEKDAY_FALLBACK` by day: Sun sabah, Mon tawassul, Tue ahd, Wed faraj, Thu kumayl, Fri nudbah, Sat jawshan-saghir.
- Gated by the `features.autoContentToday` flag (default false). See defect C3: it is never wired.

**Network policy** (network-policy.js) — intended behavior, currently not installed (see C2)
- Allow loopback, `file:`, `data:`, `blob:`, `devtools:`, `chrome:` and `chrome-extension:` freely.
- Redirect to local vendor files:
  - `transparenttextures.com/patterns/{arabesque,islamic-art,stardust}.png` → `<vendor>/textures/*.png`
  - `fonts.googleapis.com/css2?` → `<vendor>/google-renderer-bundle.css`
  - `fonts.gstatic.com` → cancelled
- Block every other host, logging each host once with a cap of 128. `MITHNAH_ALLOW_NETWORK=1` opens it.
- Geolocation permission is allowed only for local or file origins; every other permission is denied.
- CSP (dev adds `'unsafe-eval'`): `default-src 'self' file: blob: data:`, `script-src 'self' file: blob:`, `style-src … 'unsafe-inline'`, `connect-src 'self' http(s)/ws loopback`, `object-src 'none'`, `frame-ancestors 'none'`, `form-action 'none'`, plus `X-Content-Type-Options: nosniff` and `X-Frame-Options: DENY`.

**Network capabilities** (network-capabilities.js)
- Returns `{platform, lanIpv4, hotspotIpv4, hasHotspotInterface, hasWifiAdapter, hotspotLikelyAvailable, canOpenHotspotSettings, detectedAt}`.
- Constants:
  - Hotspot prefix `192.168.137.`, host `192.168.137.1`.
  - PowerShell timeout 1500 ms, cache TTL 8 s.
  - Concurrent callers share one in-flight detection.
- Wi-Fi detection runs a PowerShell `Get-NetAdapter -Physical` check for `PhysicalMediaType 'Native 802.11'`.
- `openHotspotSettings` opens `ms-settings:network-mobilehotspot` on Windows only.

**Updater** (updater/index.js)
- States are `idle | checking | downloading | ready | error`, broadcast as `updater:state {state, info}`.
- Schedule: first check 10 s after start. After a success, the next check is at local 00:00 (minimum 60 s). After a network-looking error, retry every 2 min. After any other error, resume the daily schedule.
- Hardening: `autoDownload=true`, `autoInstallOnAppQuit=true`, `allowDowngrade=false`, `disableWebInstaller=true`.
- `MITHNAH_UPDATE_FEED` accepts `github:owner/repo`, or `https://…`, or `http://localhost|127.0.0.1…`. Placeholder owners (`REPLACE_ME_BEFORE_RELEASE`, `PLACEHOLDER`, `YOUR_GITHUB_USERNAME`, empty) are refused.
- When packaged, the placeholder check is skipped, because electron-builder strips the `build` field from the shipped package.json.
- On `update-downloaded` it shows a bilingual AR+EN dialog with buttons `إعادة التشغيل الآن / Restart now` and `لاحقاً / Later`. The dialog is shown once only.
- `app:updater-restart-install` is allowed only when the state is `ready`.

**Installer** (build/installer.nsh)
- `%APPDATA%\Mithnah` is never deleted.
- On a full uninstall (not on an upgrade) it removes `%LOCALAPPDATA%\mithnah-updater`, the HKCU Run values `Mithnah`, `mithnah` and `com.squirrel.Mithnah.Mithnah`, and `HKCU\Software\Mithnah|mithnah`.

**Build** (package.json, vite.config.js)
- Vite root is `src/renderer`, `base './'`, `publicDir ../public` (= src/public), output `dist/renderer`.
- `manualChunks: vendor-react`, target es2020, dev server port 5173 with `strictPort`.
- `build:renderer` = `vite build && node scripts/copy-vendor-to-dist.js`, which copies `build-output/vendor` into `dist/renderer/vendor`. `build:main` is a no-op.
- electron-builder:
  - appId `app.mithnah.desktop`, NSIS oneClick, per-user, x64 only, output `dist/electron-builder`.
  - Packaged: `src/main/**`, `src/public/**`, `build-output/{mobile-control.html, mobile-control.js, vendor/**}`, `dist/renderer/**`.
  - asar on; `asarUnpack` is `src/public/icon.ico` and `src/main/shia-content/data/**`.
  - Publish is GitHub `alihus294/mithnah`.
- Runtime dependencies: adhan 4.4.3, electron-updater ^6.3.9, express 5.2.1, qrcode 1.5.4, react and react-dom 18.3.1, socket.io 4.8.3, socket.io-client.
- Version is 0.6.0, but code comments reference 0.8.x versions, so versioning is inconsistent.

## Data model & persistence

All paths are under `app.getPath('userData')` unless noted.

| File | Shape and purpose |
|---|---|
| `window-settings.json` | `{zoom:{factor,auto}, zoomResetV030:true}`, written atomically, unknown keys preserved, 256 KB read cap |
| `pin-salt.json` | `{salt:'16hex', createdAt}` |
| `mosque-logo.png` | PNG ≤ 2 MB |
| prayer config (path from `prayer-times/config.configPath`) | Holds `settingsPinHash`, `calendar`, `calendarDayOffset`, `location{lat,lng}`, `features{maghribPivot, autoContentToday, autoLaunch, kioskLock, settingsPin, configBackup, largeText, qiblaDisplay, announcementBanner, ramadanCountdown}`. Out of scope but relied on. |
| `os.tmpdir()/mithnah-pin-state.json` | Array of failure timestamps (ms) |
| Exported config | `mithnah-config-YYYY-MM-DD.json`, a raw copy of the prayer config including the PIN hash |

Env vars: `NODE_ENV`, `ELECTRON_START_URL`, `MASJID_RENDERER_DEV_PORT`, `MASJID_RENDERER_DEV_URL`, `MASJID_REMOTE_PIN`, `MASJID_KIOSK_RESCUE`, `MITHNAH_ALLOW_NETWORK`, `MITHNAH_AUTO_UPDATE`, `MITHNAH_UPDATE_FEED`.

Migrations: `zoomResetV030` only. The PIN hash format change (SHA-256 to scrypt) is handled by rejection, not by migration.

## Interfaces

**Renderer-to-main invoke channels** (`ipcMain.handle`)

| Channel | Arg | Return | Guarded by `isFromMainWindow` |
|---|---|---|---|
| `zoom:get` | – | raw number | no |
| `zoom:set` | factor | raw number, or `{ok:false,'forbidden'}` | yes |
| `zoom:smart-detect` | – | raw number | no |
| `remote-control:get-status` | – | raw state payload (includes `pin`, see S5) | no |
| `remote-control:get-network-capabilities` | `{force?}` | `{ok,data}` | no |
| `remote-control:open-hotspot-settings` | – | `{ok}` | yes |
| `app:set-settings-pin` | `{pin, currentPin}` | `{ok,data:{set|cleared}}` | yes |
| `app:verify-settings-pin` | `{pin}` | `{ok,data:{verified,required}}` | yes |
| `app:set-auto-launch` | `{enabled}` | `{ok,data:{openAtLogin}}` | yes |
| `app:export-config` | – | `{ok,data:{path|cancelled}}` | yes |
| `app:import-config` | – | `{ok,data:{config,path}}` | yes |
| `app:qibla` | – | `{ok,data:{bearingDeg,distanceKm}}` | yes |
| `app:kiosk-quit` | `{pin}` | `{ok,data:{quitting,rescue?}}` | yes |
| `app:get-version` | – | `{ok,data}` | no |
| `app:updater-restart-install` | – | `{ok}` or `{ok:false,error,state}` | yes |
| `app:upload-logo`, `app:remove-logo`, `app:get-logo` | – | `{ok,…}` | yes |
| `updater:get-state` | – | `{ok,data:{state,info}}` | no |
| `updater:check-now` | – | `{ok,updateAvailable}` or `{ok:false,error}` | no |
| `mithnah-bridge:get-snapshot`, `mithnah-bridge:today-events` | – | `{ok,data}` | no |

`ipcMain.on('remote-control:publish-state', state)` is accepted only when `event.sender.id` equals the main window's webContents id. It calls `setRemoteRendererState`, which merges the state and emits the socket event `state`.

Registered by other modules: `prayer-times:*`, `hijri:*`, `location:*`, `shia:*`, `slideshow:*`, `marja:*`. The preload lists their channel names and signatures.

**Main-to-renderer pushes**
- `remote-control:status`
- `remote-control:command`
- `slideshow:state`
- `updater:state`
- `app:logo-changed`
- `app:clock-skew`
- `zoom-changed` (window-manager.js:21; dead, see D7)

Preload (`window.electron`) exposes the namespaces `zoom`, `remoteControl`, `prayerTimes`, `hijri`, `location`, `shia`, `slideshow`, `updater`, `bridge`, `marja`, `app`. `bindChannel` returns an unsubscribe function.

Exported functions:
- frame-guard: `register(fn)`, `isFromMainWindow(event)`, `requireMainWindow(h)`, `resolveBrowserWindow`, `isLiveBrowserWindow`.
- lifecycle: `initLifecycle`, `getIsQuitting`, `setIsQuitting`.
- window-manager: `createWindow`, `getMainWindow`, `isMainWindowFocused`, `getZoomFactor`, `setZoomFactor`.
- updater: `start({getMainWindow, enabled, logger})`, `stop`, `getState`, `checkNow`, `quitAndInstallIfReady`, `IPC_STATE_CHANNEL`.
- network-capabilities: `getNetworkCapabilities({force})`, `openHotspotSettings`, `invalidateCache`.
- app-features: `makePinHash`, `verifyPinAgainstHash` (async), `resetPinRateLimit`, `computeQibla`, `exportConfigTo`, `importConfigFrom`.

## Dependencies between modules

- index.js is the composition root. It wires everything by hand dependency injection, with large deps bags.
- Modules ipc-handlers, lifecycle and window-manager keep module-level state set via `init`.
- index.js requires many modules it never uses: prayerTimesIpc, hijriIpc, locationIpc, shiaContent(+Ipc), slideshowIpc, bridgeIpc, marjaIpc, updaterIpc, hijri, `effectiveHijriForEvents`, session, protocol, dialog, url, http, express, SocketIOServer, `QRCode` only passed through.
- lifecycle.js requires every `*/ipc` module directly. It requires `./bridge/ipc`, a shim for `../bridge-ipc`; index.js requires `./bridge-ipc` directly.
- ipc-handlers.js also requires `./updater` and `./frame-guard` directly, even though `updater` is also injected.
- bridge-ipc depends on prayer-times, hijri and shia-content.
- remote-server depends on index.js helpers passed as deps: getLan IPs, zoom functions, `normalizeRemoteCommandPayload`, and a pin string.
- `lifecycle.getIsQuitting` is passed to remote-server as `kioskQuitRequested`. remote-server declares and assigns it but never reads it (only lines 21 and 456 reference it).
- `config/constants.js` and `window/settings-io.js` are never imported (dead duplicates of index.js).
- network-policy.js is never imported.
- The renderer is coupled to the preload shape and to the CSS clamp-based zoom assumption.

## Defects & bad design

**Critical / High**

- **C1. The "per-device PIN" never takes effect; the phone-control PIN is the hard-coded `739156`.**
  - index.js:163-166 starts an async IIFE that computes the PIN after `await defaultPin()`.
  - index.js:566 and index.js:599 pass `MOBILE_CONTROL_PIN` by value, synchronously, at module load, while it is still `'739156'`.
  - `deps.MOBILE_CONTROL_PIN` is read once at remote-server.js:458.
  - So unless `MASJID_REMOTE_PIN` is set, every install uses the known PIN `739156`, and anyone on the LAN can control the wall.
  - The code in `defaultPin` and `getOrCreatePinSalt` (index.js:131-161) is effectively dead. It also writes `pin-salt.json` on every first run.
  - Also remote-server.js:390 logs the PIN.
  - The rebuild must generate the PIN once, persist it, and read it from the single source.
- **C2. network-policy.js is dead code, so none of the offline, CSP, permission or geolocation protections are installed.**
  - Nobody requires or calls `installOfflineNetworkPolicy`, `installContentSecurityPolicy` or `installGeolocationPermission`. I found no call site in `src/main`.
  - Consequences: external hosts are not blocked; Google Fonts and texture requests go to the internet instead of the bundled vendor files; there is no CSP; Electron's default permission behavior applies.
  - Even if it were wired, a CSP set through `onHeadersReceived` does not apply to `file://` pages. The rebuild needs a custom protocol such as `app://`, or a CSP meta tag.
  - An onBeforeRequest block on the default session would also break electron-updater, which uses `net` on the default session. Updater and location lookups need an allowlist.
  - The dev CSP would also break the Vite React-refresh inline preamble.
- **C3. `autoContent.start()` and `.stop()` do not exist.**
  - auto-content.js exports only `pickAutoDeck`, `EVENT_TO_DECK` and `WEEKDAY_FALLBACK`.
  - lifecycle.js:128 and 175 call `start`/`stop` inside `try{}catch(_){}`, so the TypeError is silently swallowed.
  - The `features.autoContentToday` toggle ("فتح دعاء اليوم تلقائياً عند الإقلاع") in SettingsOverlay.jsx therefore does nothing. `pickAutoDeck` has no caller.
  - lifecycle.test.js mocks `autoContent` with `start`/`stop`, hiding the bug.
- **C4. The PIN is bypassed because an async function is used synchronously.**
  - `verifyPinAgainstHash` is async (app-features.js:140). It is called without `await` at ipc-handlers.js:118 (`app:verify-settings-pin`) and ipc-handlers.js:195 (`app:kiosk-quit`).
  - Kiosk quit: `ok` is a Promise, which is always truthy, so `!ok` is never true. `app:kiosk-quit` quits with any PIN, or none.
  - Verify: the handler returns `{verified: Promise}`, which cannot be structured-cloned. The renderer's invoke probably rejects, but I did not run it.
  - Nothing awaits that Promise, so a rate-limit throw becomes an unhandled rejection.
  - The only awaited caller is `set-settings-pin` (line 95).
  - tests/features.test.js tests the function in isolation, and the ipc-handlers test mocks it synchronously, so neither catches this.
- **C5. The zoom state reference is stale, so the zoom handlers read the wrong object.**
  - index.js:241 reassigns `zoomState = {...zoomState, ...persisted}` inside `loadSettings`.
  - `initIpcHandlers` received the original object at index.js:544.
  - Afterwards, `zoom:get` and the return value of `zoom:set` (ipc-handlers.js:46, 51) read the old object. `setGlobalZoom` mutates the new one.
  - `zoom:get` therefore returns 1.0 even if the saved factor is, say, 1.5.
  - `settings-io.js` already fixes this with `Object.assign`, but it is dead.
- **C6. The development workflow is broken.**
  - `dev:main` sets `NODE_ENV=development`, but window-manager.js:60 looks only at `ELECTRON_START_URL`, which no script sets.
  - So `npm run dev` loads `dist/renderer/index.html` (a possibly stale build) instead of the Vite server. `RENDERER_DEV_URL` and `IS_DEV` are used only for the remote-server static root.
  - `dev` also starts electron without waiting for vite.
- **C7. `kioskLock` is a dead feature.**
  - SettingsOverlay.jsx:97 advertises "قفل التطبيق (يمنع Alt+F4 بدون PIN)", but main has no `close` or `before-input-event` handler and no `globalShortcut`.
  - A comment in the renderer (SlideshowOverlay.jsx:355) references a `before-input-event` handler in index.js that does not exist.
  - The `app.setLoginItemSettings` args `--hidden` are never read.
  - The preload channels `kiosk:unlock-request`, `tracker:command` and `picker:command` are never sent by anything in main; I found no sender in `src/main`.

**Medium**

- **M1. The graceful shutdown is skipped on the window-close path.**
  - `window-all-closed` sets `isQuitting = true` (lifecycle.js:140) and then calls `app.quit()`. `before-quit` only runs `gracefulShutdown` when `!isQuitting`.
  - Result: the socket server is not stopped cleanly, and no zoom or settings flush happens.
  - The debounced save (120 ms) is also never flushed in `gracefulShutdown`.
  - `before-quit` is also unconditional, so `quitAndInstall` (which calls `app.quit()`) passes through the async shutdown path. I did not verify that this interacts correctly with electron-updater.
- **M2. No crash or load recovery for an always-on display.**
  - There is no `render-process-gone`, `unresponsive`, `did-fail-load` or `crashed` handler.
  - With `show:false`, a failed `loadURL` means `ready-to-show` never fires and the user sees a black screen, or nothing.
  - `loadURL(...)`'s promise (window-manager.js:543) is not caught.
  - `uncaughtException` is only logged, so the app continues in an undefined state.
- **M3. The updater is only half-started.**
  - Start is gated on `MITHNAH_AUTO_UPDATE=1`, which a packaged Windows install never sets.
  - Yet `updater:check-now` still calls `checkForUpdates()`. `wireEvents` is never called, so `autoDownload` defaults to true, an update downloads, and the state never leaves `idle` because no events are wired.
  - Then `app:updater-restart-install` always refuses (state is not `ready`).
  - `checkNow` has no `isFromMainWindow` guard.
  - Also: `stop()` does not clear the initial 10 s timer (updater/index.js:305). `hasShownRestartPrompt` is never reset.
  - The `NETWORK_ERROR_PATTERNS` match substrings of the message (e.g. 'network', 'offline'), which is brittle.
  - The error branch (`setState('error')`) can overwrite a `ready` state.
- **M4. Two "preferred LAN IP" implementations disagree.**
  - index.js:372-403 scores hotspot `192.168.137.x` as best (it starts with `192.168.`).
  - network-capabilities.js:228-245 pushes the hotspot subnet to the bottom.
  - Both pick the QR address, so the pairing QR may point at the hotspot while the capabilities report the real LAN.
- **M5. IPC input validation is missing.**
  - `zoom:set` (ipc-handlers.js:48) does not validate the type or range. NaN, a string or a negative number reaches `setZoomFactor`, throws, and can be persisted.
  - The loaded `zoom.factor` is also not validated, so a corrupt file can break startup zoom.
  - `remote-control:publish-state` merges an arbitrary object, unbounded, into the socket broadcast (index.js:481-497).
  - `app:set-auto-launch` passes `openAsHidden` (macOS-only) while `--hidden` is ignored.
- **M6. Import and export of config.**
  - `app:import-config` has no PIN gate. A user on the wall PC can replace `settingsPinHash` with any value by importing a JSON file.
  - The size check happens after reading the whole file (app-features.js:217-218).
  - The prototype-key check is top-level only.
  - Export writes the PIN hash into a user-chosen file.
  - The snapshot IPC `config: cfg` (bridge-ipc.js:372) sends `settingsPinHash` to the renderer. The hash is brute-forceable offline for a 4–8 digit PIN. remote-server.js:142 strips it for the network, but the IPC path does not.
  - `prayer-times:set-config` can probably set `settingsPinHash` without the current PIN, since coerce accepts the key (config.js:35, 171). I did not read that handler.
- **M7. PIN rate-limit state sits in `os.tmpdir()`.**
  - app-features.js:87: any local user can delete it, and temp cleanup resets it. It should live in userData.
  - The 5-failure lockout is global across `verify`, `set` and `kiosk-quit`.
  - `stored.split('$')` assumes exactly two parts (malformed values yield `hash` undefined and throw in `Buffer.from`).
  - A malformed-hash length mismatch counts as a failure.
- **M8. The frame guard only checks webContents id.** frame-guard.js claims to protect against other frames, but `isFromMainWindow` checks `event.sender.id` only. It does not check `event.senderFrame` (subframes of the main window pass) or the URL/origin. `requireMainWindow` is defined but never used. Several read handlers are unguarded, including `remote-control:get-status`, which carries the remote PIN, and `get-network-capabilities`, which spawns PowerShell.
- **M9. Window hardening is thin.**
  - `sandbox:false` is unnecessary; the preload only uses `contextBridge` and `ipcRenderer`, which work with `sandbox:true`. The test comment "required for preload" is wrong.
  - There is no `will-navigate`, `will-attach-webview` or `webviewTag:false`.
  - `new URL(targetUrl)` in the window-open handler can throw on a malformed URL.
  - `titleBarOverlay` with `frame:false` and `height:0` is meaningless.
  - Electron 28.3.3 is end-of-life and has known CVEs.
  - `signAndEditExecutable:false` skips rcedit, so the exe icon and version info are not embedded. The app is unsigned, so SmartScreen warnings apply.
- **M10. Startup ordering and robustness.**
  - `prayerTimes.init` failure is logged as "continuing with defaults", but every `getConfig()` then throws via `assertInitialized`, so the app runs with all IPC failing.
  - `checkClockSkew()` runs before the window exists, so the `app:clock-skew` push is almost always lost. The channel is also not exposed in the preload, so the renderer cannot receive it. Dashboard.jsx has a clock-skew toast, but nothing feeds it from this channel.
  - NTP 32-bit seconds roll over in 2036 (no era handling).
  - The single-instance lock is acquired twice (index.js:98 and lifecycle.js:52) and `second-instance` is registered twice. Both call `process.exit(0)` after `app.quit()`.
  - `activate` re-calls `createWindow` without remote server or IPC changes (harmless on Windows).

**Low / design**

- **D1. Inconsistent IPC response shapes.** `zoom:*` and `remote-control:get-status` return raw values; `app:*` and bridge return `{ok,data}`; `updater:check-now` and `app:updater-restart-install` return flat `{ok,…}`; `app:get-version` is unwrapped in the preload; `zoom:set` returns either a number or an error object.
- **D2. Many large modules rely on module-level mutable state** and on `initX(deps)` bags with long argument lists. `remoteRendererState` is passed by value (index.js:563) and reassigned, so remote-server sees a stale copy. I did not check whether remote-server keeps its own copy.
- **D3. Duplicated code.** `getSmartZoomFactor` logs a screen width and returns 1.0. `loadSettings`, `persistSettings` and `saveSettings` exist in index.js and again in window/settings-io.js. `defaultPin` exists in index.js and constants.js. `ZOOM_LEVELS` and the dev URLs exist in index.js and constants.js. The scoring function exists twice (M4).
- **D4. Dead code.**
  - Zoom helpers in window-manager.js (`getZoomFactor`, `setZoomFactor`, `isMainWindowFocused`, the `zoom-changed` push). The zoom helpers also reference `mainWindow` before its `let` declaration; this is a temporal-dead-zone hazard only at call time, which is fine in practice.
  - index.js: `createRemoteSessionToken`, `isValidRemoteSessionToken`, `extractRemoteSessionTokenFromRequest`, `MAX_ACTIVE_SESSIONS`, `REMOTE_SESSION_TTL_MS` (remote-server has its own session handling), `getRemoteRendererStatePayload`, and the long import list.
  - ipc-handlers.js: `kioskQuitRequested` is written three times and never read.
  - ipc-handlers.js: the `remoteSocketServer` dep is injected but unused.
  - bridge-ipc.js: `_getMainWindow`.
  - `frame-guard.requireMainWindow`.
  - `updater.stop`.
  - The `checkNow` placeholder gate is moot when packaged.
- **D4b. Misleading comments.** index.js:36-40 mentions "line ~1770", a leftover from the old monolith. frame-guard.js:9-11 shows a usage path `../frame-guard` and says "register in main/index.js", but registration actually happens in lifecycle.js.
- **D5. Tests are weak and mostly not run.**
  - `npm test` globs `tests/**/*.test.js` only, so the four files in `src/main/__tests__` never run.
  - Those four files are mostly string-greps of source ("content.includes(...)") rather than behavior tests, so they pass even with bugs C3, C4 and C5.
  - The quoted glob in `node --test "…"` requires Node ≥ 21, but `engines` allows 20.10.
- **D6. Network capabilities.**
  - The `force` flag is ignored when a detection is already in flight.
  - The error fallback is not cached, so repeated failures repeatedly spawn PowerShell.
  - `-ExecutionPolicy Bypass` is used, though the script is static.
  - Everything depends on the `192.168.137.1` assumption (the Windows ICS hotspot default).
  - `lanIpv4` uses the capabilities' own list, while the status QR uses index.js's.
- **D7. Logo as data URL over IPC.** A 2 MB PNG becomes a ~2.7 MB base64 string on every `get-logo`. The upload check is magic-number only (no dimension or decode validation). The `copyFile` is not atomic.
- **D8. effectiveHijriForEvents** adds a fixed 24 h to `now` rather than a calendar day. DST edges are minor but real. The maghrib pivot is a Shia-tradition feature that must be preserved.
- **D9. Scripts and repo hygiene.**
  - `scripts/normalize-db.py` and `_fix_munajat_kufa.py` hard-code the author's Windows paths (`C:\Users\Ali\…`) and depend on an external, non-repo `mafatih.db`. The provenance and licensing of that scraped content are not documented.
  - The honorific cleanup regex differs between the two scripts. `_fix_munajat_kufa.py:11` strips kasra and shadda `[ِّ]`, while normalize-db uses `[ؑؐ]`. The one-off script likely corrupts titles.
  - `normalize-db.py` has a `LEGACY_IDS` list of 50 hand-curated ids.
  - The repo root is cluttered with planning and audit docs and agent `.bat` files (`agent_a.bat`, `run_agents*.py`, …).
  - `generate-icon.js` is a self-contained pure-Node ICO generator (sizes 16/24/32/48/64/128/256; star in gold #e2b76a on teal #0f1e20). It is fine, and not part of any build step.
  - `copy-vendor-to-dist.js` is fine but could be a Vite static-copy, or the vendor files could go into `src/public`.
- **D10. Installer and publish.**
  - Several comments in the installer script mention `com.squirrel.*`, which is not electron-updater and is dead.
  - The `build.files` list omits `build-output` other than the mobile-control files, so the static root fallback chain depends on `dist/renderer/mobile-control.html` (from `src/public`).
- **S5. The remote-control status payload includes the PIN.** remote-server.js:73 sets `remoteControlState.pin`. The `remote-control:get-status` IPC is unguarded. It is shown on the wall by design, but it is exposed to any frame.

## Must-keep vs droppable

**Must keep**
- Single-instance lock, offline-first network policy (and make it actually run), local zoom persistence with the migration.
- The fullscreen frameless kiosk window and the ready-to-show pattern.
- The `contextIsolation` and no-`nodeIntegration` hardening.
- The settings PIN (scrypt, rate limit) with the 4–8 digit rule, plus the rescue env var.
- Kiosk quit with PIN.
- Config export and import with native dialogs, including the Arabic dialog titles.
- Logo upload with PNG magic and 2 MB limit.
- Qibla computation (Kaaba coordinates).
- `effectiveHijriForEvents` with the maghrib pivot.
- Bridge snapshot and today-events data shapes.
- Auto-content mapping tables (`EVENT_TO_DECK` and weekday fallback), implemented properly.
- Updater state machine: midnight check, 2-min offline retry, HTTPS-only feed override, no-downgrade.
- Network-capabilities hotspot UX (Windows hotspot detection and deep link).
- The installer's data-preservation policy and registry cleanup.
- The renderer-to-main channel names, if the new renderer stays compatible.
- Clock-skew warning, now actually delivered to the renderer.
- Offline vendor redirects (fonts and textures).
- GPU and autoplay switches.

**Droppable or merge**
- index.js dead imports and the three dead session helpers.
- `config/constants.js` and the duplicated `settings-io.js` (keep one implementation).
- The `bridge/ipc.js` shim.
- `getSmartZoomFactor`/`zoom:smart-detect` (returns a constant 1.0).
- window-manager zoom helpers and `zoom-changed`.
- `requireMainWindow`/frame-guard duplication.
- The `kioskQuitRequested` variable.
- `--hidden` and `openAsHidden`.
- The one-off Python scripts (move out of the repo or parameterize paths).
- The string-grep tests (replace with real behavior tests).
- The `pin-salt` per-device PIN scheme (replace with a generated and persisted random PIN).
- Stale version and "0.8.x" comments.
- The `squirrel` registry cleanup.
- Agent plan docs and `.bat` files in the repo root.

## Not checked

- I did not read the bodies of remote-server.js, prayer-times/*, location/*, hijri/*, slideshow/*, marja/*, shia-content/*, or the renderer, beyond targeted greps.
- I did not run the app, tests, builds or electron-updater, so M1's `quitAndInstall` interaction and the exact renderer-side behavior of the C4 rejection are inferred from the code, not observed.
- I did not verify that the `ziyarah` ids (`ashura`, `warith`, `al-hujja`) used by `EVENT_TO_DECK` exist in ziyarat.js.
- I did not check package-lock.json or the contents of `build-output/`.
- I did not confirm the `prayer-times:set-config` PIN-hash handling.
- I did not check whether the Electron 28 CVE list is current.