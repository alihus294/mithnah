## Area renderer-1: functional spec and defects

Scope read in full: `src/renderer/{index.html,main.jsx,App.jsx}`, `lib/{ipc,format,errors,useIdleVisibility,useModalActive,useFocusTrap}.js`, and `components/{Dashboard,DashboardFeatures,PrayerTracker,Ornaments,FloatingMenu,UndoToast}.jsx`. For `styles.css` (4362 lines) I summarised rather than read every rule.

Not read: `build-output/vendor/mithnah-design.css` (248 lines) is the real home of the colour and font tokens, so it is outside the stated scope. I only grepped it.

All paths are relative to `/home/ali/work/mithnah/src/renderer` unless prefixed with `main/`.

### Features & behavior

**Boot**
- `index.html` is `<html lang="ar" dir="rtl" data-theme="dark">`.
- Fonts and CSS are loaded offline from `./vendor/*`: Tajawal, Cairo, Changa/Naskh, Amiri/Scheherazade, Aref Ruqaa/Reem, Material Symbols, Be Vietnam Pro, FontAwesome, and `mithnah-design.css` (tag `data-mithnah-design`).
- Three fonts are preloaded: Scheherazade woff2, `aref-ruqaa-400.ttf`, and a Tajawal woff2. The preloaded file names are hashed.
- `main.jsx` mounts `<StrictMode><App/></StrictMode>` into `#root` and throws if `#root` is missing. It imports `styles.css`.

**`App.jsx`**
- Holds a single piece of state, `slideshow`, fed by `getSlideshowState()` plus `onSlideshowState` (an IPC push), and passes it to `SlideshowOverlay`.
- Renders 13 sibling components, each in its own `ErrorBoundary`, in this order: Dashboard, FloatingMenu, HelpOverlay, SettingsOverlay, DuaPicker, PrayerTracker, SlideshowOverlay, OnboardingOverlay, UndoToast, ErrorToast, PairingModal, FirstRunTour, UpdateBadge.
- The wrapper is `.app-root` with `dir="rtl"`.

**Dashboard** (the wall view; `React.memo(Dashboard)` but it has no props)
- *Clock*: `useClock` ticks every 1 s.
  - `formatClock(now, fmt)` returns `{time, suffix}`. Format `'12'` gives `hh:mm` plus a suffix of `ص` or `م`. Anything else is 24 h.
  - Digits are converted to Arabic-Indic. There are no seconds.
- *Dates*:
  - Hijri text is `${day} ${monthAr} ${year} هـ`, taken from `hijriToday({calendarId: cfg.calendar || 'jafari', dayOffset: Number(cfg.calendarDayOffset)||0})`.
  - Gregorian is `toLocaleDateString('ar-u-ca-gregory-nu-arab', {weekday, day, month long, year})`.
- *Masthead*: the mosque name is `(config.mosqueName || 'مئذنة').trim()`.
  - It shows `location.name` when set.
  - It shows a role="alert" warning `📍 موقع افتراضي — اضغط F3 لضبط موقع مسجدك` when the location name is empty or equals `'النجف'`.
- *Next prayer block* (only if `state.next`):
  - Label `الصلاة القادمة`.
  - Countdown pill `بعد {formatCountdown(next.at, now)}`, with `aria-live` polite.
  - Prayer name from `PRAYER_NAMES_AR`, and time from `hhmmLocal(next.at, clockFmt)`.
- *Prayer row* (Shia 5-cell layout):
  - Wide screens: `fajr, sunrise, dhuhr, maghrib, midnight`.
  - When `window.innerWidth < 1440`: `fajr, dhuhr, maghrib, midnight`. Sunrise is dropped.
  - Asr and isha are not shown as cells.
  - The cell whose key equals `next.name` is highlighted (glow plus star). Grid columns are set inline to `repeat(N,1fr)`.
- *Event strip*: today's event wins over the upcoming one.
  - Today's events cycle every 12 s through `events[cursor % len]`.
  - Today's event shows a kind label from `EVENT_KIND_LABEL_AR` (`شهادة`/`ولادة`/`عيد`/`مناسبة`) plus `title_ar`.
  - The upcoming strip shows `المناسبة القادمة`, a days label (`اليوم` / `غداً` / `بعد N يوم`) and a meta line `{hijriDay} {month}` using a local `MONTHS_AR`.
  - Only `upcoming[0]` is used.
  - If the title matches `HONORIFIC_RE` (Imams, the Prophet, Fatima, and so on), a circled `ع` mark (`AlayhiSalam`) is appended.
- *Footer*: `TileBand`, the prayer row, and `SalawatLine size="md"`. The salawat text is `اللّٰهُمَّ صَلِّ عَلَىٰ مُحَمَّدٍ وَآلِ مُحَمَّد`.
- *Decoration*: `StarPatternBg`, two frames, and four `ArabesqueCorner` ornaments. The top-right ornament is hidden when a logo is present.
- *Logo*: `window.electron.app.getLogo()` returns a data URL. It refreshes on `app.onLogoChanged`.
- *Occasion theming*: `occasionFor(event, config.occasionOverride)`.
  - If the override is set and is not `'auto'`, the override is used.
  - Otherwise `shahadah`, `wiladah` and `eid` pass through; anything else (including `significant`) maps to `normal`.
  - The result is written to `document.documentElement[data-occasion]`.
- *Large text*: `features.largeText` (default true) sets `html[data-large-text=true|false]`.
- *Announcement banner*: shown when `featureOn('announcementBanner', true)`. It receives `announcementText` and `announcementAutoHideSeconds`.
  - Marquee duration is `clamp(14, round(len/3), 60)` seconds.
  - Direction is chosen by dominance of Arabic versus Latin characters. Arabic scrolls right to left; Latin scrolls left to right.
  - Two copies of the text give a seamless loop.
  - A × button hides it. It reappears when the text changes. Auto-hide runs when seconds > 0. It pauses on hover or focus.
  - The `dashboard--with-banner` class pushes the grid down, but only when the text is non-empty and the flag is on.
- *Clock-skew toast*: `app.onClockSkew({skewMs})`, text `ساعة الجهاز متقدّمة|متأخّرة بـN دقيقة. أوقات الصلاة قد تكون خاطئة — اضبط ساعة ويندوز.` It persists until dismissed.
- *Kiosk unlock modal* (`role=dialog`):
  - It opens on `app.onKioskUnlockRequest` (for example an Alt+F4 guard) or on the window event `mithnah:request-exit`.
  - Opening calls `verifySettingsPin('')`, which returns `{required}`.
  - If a PIN is required, it shows `قفل التطبيق / أدخل رمز PIN لإيقاف التطبيق` with a password input (`inputMode=numeric`, pattern `\d{4,8}`). Buttons are `إيقاف` and `إلغاء`.
  - If no PIN is required, it shows `إغلاق التطبيق / هل تريد إيقاف التطبيق؟` with `نعم، إيقاف` and `إلغاء`. Cancel is autofocused.
  - Submit calls `kioskQuit(pin)`. Esc closes the modal. Focus is trapped by `useFocusTrap`.
- *Polling cadence*:

| Data | Refresh |
|---|---|
| Prayer times (`getTodayAndNext`) | 60 s |
| Hijri | 1 h |
| Config | 5 min |
| Today's events | 10 min |

All four also reload on every config-changed event.
- *Error reporting*: each data hook reports only the first failure via `reportIpcFailure` and calls `reportIpcRecovered` on the next success.

**FloatingMenu**
- A fixed trigger at the bottom, inline-end 24 px. It shows an ImamiStar and the label `القائمة`.
- It fades to idle after 12 s without mouse, touch, key or wheel activity. `useIdleVisibility(12000)` listens on `mousemove`, `mousedown`, `touchstart`, `keydown` and `wheel`.
- Items:
  - F3 `الإعدادات` (primary)
  - F4 `مكتبة الأدعية`
  - `الأدعية المفضّلة` (event `mithnah:request-favorites`)
  - F5 `متابعة الصلاة`
  - `إقران الجوال` (event `mithnah:request-pairing`)
  - F1 `المساعدة`
  - a separate danger item `إغلاق التطبيق` (event `mithnah:request-exit`)
- The F-key items dispatch a synthetic `KeyboardEvent('keydown', {key, code})` on `document`. The event-type items dispatch a window `CustomEvent`.
- The menu closes on outside mousedown or Esc. Its hint text is `لا حاجة لحفظ هذه الاختصارات — هذه القائمة دائماً متاحة في زاوية الشاشة`.

**UndoToast**
- It appears on `onConfigChanged`, except the first event after mount. That first event is swallowed as an "initial load".
- It shows `تم حفظ التغيير`, a `↶ تراجع` button and a close button.
- It lasts 15 000 ms, with a countdown bar ticking every 100 ms. It pauses on mouse enter or focus.
- Undo calls `undoLastConfig()`. On error it shows `friendlyError(err).title`.

**PrayerTracker** (F5 overlay)
- *Opening and closing*: F5 toggles, Esc closes. A phone can also open or close it via `app.onTrackerCommand`.
- *Imam*: the imam name and list come from config (`imamName`, `imamList`). A `<select>` picker writes via `setConfig({imamName})`.
  - On failure it reverts the value and shows `تعذّر حفظ اختيار الإمام — حاول مرة أخرى` for 4 s.
  - When there is no roster and no name it shows `أضف الأئمة من F3 → الأساسية لتظهر القائمة هنا`.
  - A current name that is not in the roster is shown with the suffix `(غير محفوظ)`.
- *Prayer presets*:

| Prayer | Rakahs |
|---|---|
| Fajr | 2 |
| Maghrib | 3 |
| Dhuhr, Asr, Isha | 4 each |
| Jumu'ah (Friday only, the whole day) | 2 |

- *Auto-select on open*: from `today.timesIso` it picks the latest of `fajr, dhuhr, asr, maghrib, isha` whose time is `<= now`, then sets the rakah count from `DEFAULT_RAKAHS`.
- *Sequence*: `rakah 1..N`, then `tasbih`. The rakah names are `الأولى, الثانية, الثالثة, الرابعة`.
  - The tasbih screen shows `تسبيح السيدة الزهراء عليها السلام`, three tiles (`اللهُ أَكْبَر` ×34, `الْحَمْدُ للهِ` ×33, `سُبْحانَ اللهِ` ×33) and a hadith. The hadith is attributed `الإمام جعفر الصادق عليه السلام · الكافي، ج٣ ص٣٤٣`.
- *Modes*: `تتبّع الركعات` and `عرض فقط` (display-only). In display-only the prayer name and imam are shown, with no rakah tracking and no step keys.
- *Keys*:
  - ArrowLeft, PageDown and Space go to the next step.
  - ArrowRight and PageUp go back.
  - Home resets and End jumps to the last step.
  - The keys are RTL-native, matching the main-process slideshow map.
- *Chrome*: the controls band, presets and footer buttons are revealed on mouse or touch, and hidden after 10 s idle. They stay visible while the imam `<select>` has focus. They are also forced visible when the save error shows.
- *Footer*: the on-screen buttons are `→ السابق`, `التالي ←` and `⟲ إعادة`, and the help line is `→ السابق · التالي ← · Home إعادة · Esc إغلاق`.
- *Modal flag*: `useModalActive(open)` tells main so it stops swallowing arrow keys.
- *Phone commands*: `open`, `close`, `next`, `prev`, `reset`, `set-rakahs` (the payload must be 2, 3 or 4).

**`lib/errors.js`**
- `friendlyError(err)` returns `{title, hint, raw}` using regexes over the message. Categories are network, geolocation (denied, unavailable, timeout), filesystem (`EACCES|EPERM`, `ENOSPC`, `ENOENT`), PIN (forbidden or wrong, rate-limited, wrong format), corrupt config, coordinates and updater.
- The fallback is `حدث خطأ غير متوقّع`.
- `friendlyErrorTitle` returns just the title.

**`lib/format.js`**
- `toArabicDigits`, `hhmmLocal(iso, '24'|'12')`, `formatClock`, `formatCountdown`.
- `formatCountdown` returns three shapes: `N ساعة و M دقيقة` (hours > 0, no seconds), `M دقيقة و S ثانية`, or `S ثانية`.
- Constants: `PRAYER_NAMES_AR` (fajr, sunrise, dhuhr, asr, maghrib, isha, midnight=`الليل`), `PRAYER_ICONS` (Material Symbols names), `EVENT_KIND_LABEL_AR`.

**`lib/useFocusTrap`**
- It listens for Tab in the capture phase and cycles focus among visible focusable elements. It scopes to the deepest nested `[role=dialog]`.
- It leaves Esc to each overlay, and it does not auto-focus a child on mount.

**CSS and design**
- *Tokens*:
  - `styles.css` `:root` defines the spacing scale (4/8/12/16/24/32/48), radius (6/10/14/full), z-index tokens, and motion (150/220/320 ms, ease `cubic-bezier(.2,.8,.2,1)`).
  - Colours and fonts are not here. They come from `mithnah-design.css`.
  - Z-order, high to low: critical 110, help 105, inline-modal 100, tracker 96, settings 95, dua-picker 94, slideshow 90, pin-badge 86, onboarding 84, tour 82, toast 75, menu 70.
- *Colour tokens* (`mithnah-design.css`):
  - Dark theme: teal oklch bases, ivory text `#f5ecd2`, turquoise primary `#4ec1b6`, gold accent `#e2b76a`.
  - Occasion palettes via `[data-occasion]`: normal (accent `#d4a574`), shahadah (burgundy, `#b25656`), wiladah (green, accent `#3dd47a`), eid (`#e6b84a`).
  - `[data-theme="light"]` exists.
- *Fonts*:
  - `--m-font-body`: Tajawal, Cairo, Noto Sans Arabic.
  - `--m-font-display`: Aref Ruqaa, Amiri.
  - `--m-font-quranic`: Scheherazade New, Amiri.
  - `--m-font-numeral`: Aref Ruqaa.
  - Also kufi (Reem Kufi), latin (Inter) and mono (JetBrains Mono).
- *Global rules*:
  - Selection is disabled, except for inputs.
  - All scrollbars are hidden.
  - `prefers-reduced-motion` zeroes all animation and transition durations.
  - `html, body, #root` have `overflow: hidden`.
- *Layout*:
  - The dashboard is an absolute grid `auto / minmax(0,1fr) / auto / auto` with a clamped gap and insets in vw and vh (`clamp(...)`).
  - Everything is sized with `clamp(min, vw, max)`. The clock is `clamp(180px, 15vw, 320px)`.
  - The clock zone drifts ±8 px on a 300 s `clock-burn-in-drift` animation for burn-in protection.
- *RTL*: logical properties are used in 29 places (`inset-inline-*`, `margin-inline`, `padding-inline`), against 50 physical `left`/`right` uses.
- *Responsiveness*:
  - CSS media queries are few: `prefers-reduced-motion`, `max-height: 780px` (tracker tasbih), and `max-width: 480px` (pairing).
  - The only width breakpoint that matters is the JS 1440 px in `useIsNarrow`.
- *Large text*: `html[data-large-text=true]` is a block of per-selector font overrides at `styles.css:3722-3824`. It covers the dashboard, settings, help, menu, modals, onboarding, dua picker and tracker.

### Data model & persistence

This area has no persistence of its own. It reads the shared config from main via `getConfig()`, which returns the raw object (no `{ok}` wrapper). Keys read in this scope:
- `mosqueName`
- `clockFormat` (`'12'` or other, meaning 24)
- `location.name`
- `calendar` (default `'jafari'`)
- `calendarDayOffset`
- `occasionOverride` (`'auto'` or an occasion name)
- `features.{largeText, announcementBanner}`
- `announcementText`
- `announcementAutoHideSeconds`
- `imamName`
- `imamList: string[]`

Written from this scope: `setConfig({imamName})` from `PrayerTracker`. There is no localStorage, sessionStorage or file access in these files.

Defaults are duplicated in the renderer. `featureOn('largeText', true)` and `featureOn('announcementBanner', true|false)` restate `main/prayer-times/defaults.js` (`largeText: true` at `defaults.js:159`).

Transient renderer state is lost on restart: tracker `displayOnly`, selected prayer, undo history (the history lives in main), and the toast's remaining time.

`html[data-occasion]`, `[data-large-text]` and `[data-theme]` are the only DOM-level state.

### Interfaces

**`window.electron` surface used (from `lib/ipc.js` and direct calls)**

- `prayerTimes.getTodayAndNext(iso)` returns `{ok, data:{today:{timesIso}, next:{name, at}}}`.
- `prayerTimes.getConfig()` returns the raw config.
- `prayerTimes.setConfig(patch)` returns `{ok, config}`.
- `prayerTimes.onConfigChanged(cb)`, `prayerTimes.undoLast()` returning `{ok, config}`, `prayerTimes.listUndoStack()`.
- `prayerTimes.listMethods()`.
- `hijri.today(opts)`, `hijri.listCalendars()`.
- `slideshow.getState()`, `slideshow.onState(cb)`.
- `remoteControl.getStatus()`, `remoteControl.getNetworkCapabilities({force})`, `remoteControl.openHotspotSettings()`, `remoteControl.publishState({modalActive})`.
- `bridge.todayEvents()`, `bridge.getSnapshot()`.
- `marja.list()`, `marja.set(id)` (returns the full config).
- `location.setManual`, `detect`, `reverseOnline`, `nearestCity`, `nearbyPlaces`, `search`.
- `app.setSettingsPin`, `verifySettingsPin` (returns `{verified, required}`), `setAutoLaunch`, `exportConfig`, `importConfig`, `qibla`, `kioskQuit` (returns `{quitting}`), `onKioskUnlockRequest`.
- Direct calls in components: `app.getLogo`, `app.onLogoChanged`, `app.onClockSkew`, `app.onTrackerCommand`.

**Exports of `lib/ipc.js`** (all async and throwing, unless noted):
- Unwrap `{ok, data}` and throw `Error('<channel> failed: <msg>')`:
  - `getTodayAndNext`, `hijriToday`, `getSlideshowState`
  - `getNetworkCapabilities`, `getTodayEvents`, `getSnapshot`
  - `listMarjas`, `setMarja`, `setLocation`
  - `detectLocationFromTimezone`, `reverseGeocodeOnline`, `nearestCity`, `nearbyPlaces`, `searchPlaces`
  - `setSettingsPin`, `verifySettingsPin`, `setAutoLaunch`, `exportConfig`, `importConfig`, `getQibla`, `kioskQuit`
  - `listConfigUndoStack`
- Return the IPC response raw: `getConfig`, `listMethods`, `listCalendars`, `getRemoteStatus`, `openHotspotSettings`. `openHotspotSettings` never throws.
- Unwrap `{ok, config}` and also dispatch `mithnah:config-changed`: `setConfig`, `undoLastConfig`.
- `setConfigDebounced(partial)`: a 200 ms merge buffer with deep merge for `location`, `adjustmentsMinutes` and `features`. `flushPendingConfig()` forces it out.
- Subscriptions: `onSlideshowState(cb)` (a no-op outside Electron), `onConfigChanged(cb)` (see Dependencies), `onKioskUnlockRequest(cb)`.
- `reportIpcFailure(err)` and `reportIpcRecovered()` dispatch `mithnah:ipc-failed` and `mithnah:ipc-recovered`, which `ErrorToast` consumes.

**Window CustomEvents (the renderer's internal bus)**

| Event | Dispatched by | Consumed by |
|---|---|---|
| `mithnah:config-changed` (detail = full config) | `setConfig`, `setMarja`, `setLocation`, `undoLastConfig` | every `onConfigChanged` subscriber |
| `mithnah:request-favorites` | FloatingMenu | DuaPicker |
| `mithnah:request-pairing` | FloatingMenu, SettingsOverlay | PairingModal |
| `mithnah:request-exit` | FloatingMenu | Dashboard |
| `mithnah:ipc-failed`, `mithnah:ipc-recovered` | `lib/ipc.js` | ErrorToast |

F1, F3, F4 and F5 are handled by each overlay's own document `keydown` listener. FloatingMenu triggers them by synthetic events.

### Dependencies between modules

- `App` imports 13 components and `lib/ipc.js`. There is no router and no shared store. Components communicate via window events and the document `keydown` bus.
- `Dashboard` imports `ipc`, `errors`, `useFocusTrap`, `format`, `Ornaments` and `DashboardFeatures`.
- `PrayerTracker` imports `Ornaments` (`BrandMark`, `SalawatLine`), `format`, `ipc`, `useModalActive` and `useFocusTrap`.
- `FloatingMenu` imports `Ornaments` and `useIdleVisibility`.
- `UndoToast` imports `ipc` and `errors`.
- Cross-area coupling:
  - CSS classes are shared across components. `PrayerTracker` reuses `.help-overlay__close` for its close button, and `Dashboard` uses `.inline-modal*`, which are defined for other overlays.
  - `useModalActive` and `useFocusTrap` are used by the unread overlays (Settings, Help, DuaPicker, Pairing, Onboarding).
  - Main-process counterparts: `main/ipc-handlers.js` handles `app:kiosk-quit` and `app:verify-settings-pin`. I confirmed the PIN is enforced in main, not only in the UI.
- `onConfigChanged` is a dual subscription: the IPC broadcast plus the window event. Every `setConfig` therefore fires every subscriber twice, because main also broadcasts. `React` does not dedupe the resulting loads.

### Defects & bad design

**High and medium**

1. **Config-change event storm** (`lib/ipc.js:59,241-252`, `Dashboard.jsx:69,105,137,174`). Each save fires the window event and the IPC broadcast, so each of the 4 Dashboard hooks reloads twice. That is up to about 8 IPC round-trips per save, plus `getConfig` three times. `useConfig` already holds the full config in the event payload, yet `usePrayerTimes`, `useHijri` and `useTodayEvents` re-fetch anyway. The rebuild needs one store and one subscription path.
2. **UndoToast swallows the first change and misbehaves after undo** (`UndoToast.jsx:483`).
   - `initRef` suppresses the first event as "initial load". Nothing emits a startup event, so the first real save in a session shows no undo toast.
   - After undo, `undoLastConfig` dispatches the window event (which calls `setVisible(true)`), then the component calls `setVisible(false)`. The later IPC broadcast can re-show the toast right after an undo.
   - Every config write, including the imam picker, a remote phone write, and the 5 min poll, flashes "تم حفظ التغيير" with no way to tell who changed what.
   - The progress effect depends on `remaining`, so the interval is torn down and recreated every 100 ms.
3. **Global key handling collides with focused controls** (`PrayerTracker.jsx:236-265`).
   - Space, arrows and Home/End are `preventDefault`ed on `document` while the tracker is open. This blocks Space activation of buttons, and Space and Arrow on the imam `<select>`.
   - The F5 handler is global and has no guard, so F5 opens the tracker on top of Settings, Help and DuaPicker. It toggles on key repeat.
   - `setOpen(v=>!v); if(!open) setIndex(0)` reads a stale closure.
4. **Dead and inconsistent default for the banner** (`Dashboard.jsx:417` vs `:422`). `bannerActive` uses `featureOn('announcementBanner', false)` while rendering uses `featureOn(..., true)`. When config is not yet loaded, or the flag is undefined, the banner component renders but the grid is not shifted, so it overlaps the masthead.
5. **`isDefaultLocation` hardcodes `'النجف'`** (`Dashboard.jsx:364`). A mosque that really is in Najaf permanently shows the "default location" warning.
6. **Hijri date stale around midnight and maghrib** (`Dashboard.jsx:106`). It refreshes only hourly or on a config event, so the date can be wrong for up to 60 min. The comment at `:170` says the maghrib pivot needs faster refresh, and only events (10 min) get that.
7. **1 s whole-dashboard re-render** (`Dashboard.jsx:23-30,331`). The clock state lives at the top of `Dashboard`, so all children re-render every second. The `React.memo` wrappers are only partly effective, and `Dashboard` itself has no props, so `React.memo(Dashboard)` does nothing.
8. **Tracker auto-select ignores the previous day's isha** (`PrayerTracker.jsx:203-211`). After midnight and before fajr, `best` is null and the old prayer sticks. On Fridays the auto-select picks `dhuhr`, never `jumuah`. `displayOnly` persists across opens. The comment at `:102` still says "10:00 to 14:00", while the code (`isJumuahWindow`, `:70-72`) is whole-day.
9. **Phone tracker commands are blind** (`PrayerTracker.jsx:270-284`). `set-rakahs` does not update the prayer name, `open` does not reset `displayOnly`, and the phone cannot read the tracker state. Only `modalActive` is published.

**Low**

10. **Duplicate constants**: `PRAYER_NAMES_AR` is redefined in `PrayerTracker.jsx:51` (with `jumuah` added) while `format.js:178` has the canonical one. `PRAYER_PRESETS` repeats the rakah count as `id`. `MONTHS_AR` is rebuilt on every `EventStrip` render, and the Hijri month names are probably duplicated in main. `Dashboard.jsx` uses `config.calendar`, and the settings overlay has its own list.
11. **Dead code and unused values**:
    - `hijriEffective` is destructured in `Dashboard.jsx:335` and never used.
    - `MinaretGlyph`, `MihrabHairline`, `ArabesqueCorner`, `BrandMark` and `StarPatternBg` are used only in part (`MihrabHairline` is not used in my scope).
    - `PRAYER_ICONS` has no consumer in my scope. `reportIpcFailure`'s duplicate-display caveat is not enforced.
    - `if (!res?.quitting)` in `submitKioskQuit` (`Dashboard.jsx:349`) is unreachable, because `unwrap` already throws on `ok:false`.
    - The skew toast dismiss `<button ...></button>` at `Dashboard.jsx:574-579` has no visible content or glyph.
    - `kind` and `shortcut` fields in `ITEMS` are inconsistent and partly unused.
    - Tombstone comments (FridayKhutbahTimer, InfalliblesRotator, dhikr) litter `DashboardFeatures.jsx` and `Dashboard.jsx`. They belong in git history.
12. **Hardcoded colours break theming**: `Ornaments.jsx:190-191` (`#0a1f1c`) and `:217-219,289-291` (the `%23e2b76a` data URIs) are fixed gold. `StarPatternBg` and `TileBand` ignore the occasion accent and the light theme. `styles.css` has about 34 hex values and 157 `rgba(` uses, many of them gold `rgba(226,183,106,..)`. Examples are `.next__countdown--pill` and the banner text-shadow. The `.undo-toast__error` colour `#ff8a8a` is also hardcoded. The wiladah palette uses accent `#3dd47a` (green) although its token comment says "warm celebration gold".
13. **Light theme is dead**: `data-theme` is hardcoded `"dark"` in `index.html`, and no renderer code ever sets `data-theme="light"` (grep found `data-occasion` only in `Dashboard.jsx`). `[data-theme="light"]` in the design CSS is unreachable.
14. **Design tokens live outside `src/`**: `mithnah-design.css` is in `build-output/vendor/` and is copied at build time. `styles.css` redeclares overlapping tokens (`--m-radius-*` with different values: 6/10/14 vs the design file's 4/8/12/18/24), so the same token name has two definitions and the winner depends on load order. Any rebuild must make one file the source of truth.
15. **Large-text mode is a patch layer**: 100+ `html[data-large-text="true"]` overrides at the end of `styles.css`. The comment at `:3716-3719` says "defaults off" and 18 px base, while the config default is true.
16. **Fixed-pixel and magic numbers**: the 1440 px breakpoint lives in JS (`Dashboard.jsx:36-46`) and has no CSS counterpart. `.prayer-row` declares `repeat(6, 1fr)` but the JS overrides it inline to 4 or 5. `dashboard__frame` insets are 32/40 px with corners at 26 px. There are 9 `!important`. Z-indexes are tokenised in places and literal in others (19 `z-index: N` declarations; for example `.undo-toast__progress` area uses `--m-z-menu`).
17. **`friendlyError` regexes are ordered and loose** (`errors.js`). `/forbidden|غير صحيح|wrong PIN|invalid PIN/` turns the kiosk-quit failure `رمز غير صحيح` into the title `رمز PIN غير صحيح`, which is correct, but `/timeout|انتهى الوقت/` and `/JSON|Unexpected token/` can mislabel unrelated failures as "config corrupt". The `/lat.*range|.../` and `/coords|coordinates/` patterns are broad.
18. **Hook duplication**: `usePrayerTimes`, `useHijri`, `useConfig` and `useTodayEvents` repeat the same load / failedRef / interval / `onConfigChanged` skeleton four times. `useIdleVisibility` and the tracker's own hide timer implement the same idea separately (12 s vs 10 s).
19. **`useFocusTrap` issues** (`useFocusTrap.js`): it uses `getBoundingClientRect` for visibility, which is a layout read on every Tab. It does not focus the first child on mount (the doc comment says it does). Overlays all stay mounted, and the first-child jump only happens on the first Tab. `useModalActive` uses a module-level counter, which StrictMode double-invoke can desync until the cleanup runs.
20. **Security and robustness**:
    - `verifySettingsPin('')` is used as a probe to learn whether a PIN is set. That is fine, but the probe path and the rate limiter share state with real attempts.
    - `kiosk-quit` in main has no per-attempt rate limit that I saw, and the `MASJID_KIOSK_RESCUE=1` env bypass skips the PIN entirely (`main/ipc-handlers.js:187`). This is main-process territory, noted here for completeness.
    - `ipc.js` `e()` throws synchronously when `window.electron` is absent, while `onSlideshowState` silently no-ops. This gives mixed error behaviour in Vite previews.
21. **Accessibility**: the idle FloatingMenu stays focusable, which is good. The announcement banner has `aria-live` polite on a continuously scrolling element, so it re-announces. `role="menu"` is used without arrow-key navigation. The tracker uses `role=dialog` with `aria-modal` but gives no label.

### Must-keep vs droppable

**Must-keep behavior**
- 5-cell Shia prayer row (fajr, sunrise, dhuhr, maghrib, midnight), the "narrow drops sunrise" rule, and the highlighted next prayer.
- Arabic-Indic digits and 12/24 h with `ص`/`م`, and the countdown formats.
- `data-occasion` theming driven by today's event kind or an override. Hijri plus Gregorian dates with calendar and day offset. Event strip (today wins over upcoming) with the honorific rule.
- Offline-only assets. Auto-hiding menu with an F-key and click path. 15 s undo toast with a pause on hover, the Esc-closable kiosk-exit confirm, and the PIN modal that probes for `required`.
- PrayerTracker: rakah sequence plus Zahra tasbih (34/33/33 with the hadith), imam roster picker, display-only mode, RTL key map, phone commands, and `modalActive` publishing.
- Announcement marquee with script-aware direction, auto-hide and dismissal. Clock-skew toast. Logo placement and burn-in drift. The large-text default and error strings in `errors.js`.
- Reduced-motion override, hidden scrollbars, and no-select kiosk behavior.
- The defects above flagged for fixing: banner default mismatch (#4), first-change undo toast (#2), key collisions (#3), config event storm (#1), and the Najaf default check (#5).

**Droppable or restructure**
- The 4 copy-pasted polling hooks (replace with one config and state store plus push events).
- The double IPC plus window event bus.
- Duplicate `PRAYER_NAMES_AR`, `MONTHS_AR`, preset tables, and tombstone comments.
- The unused ornaments, the unreachable `light` theme (unless intentionally wanted), the large-text override layer (replace with a scale token), the hardcoded gold, the JS-only 1440 breakpoint, and the duplicate radius tokens.
- Keep `Ornaments` as pure SVG, but make them token-driven.

### What I did not check
- `SlideshowOverlay`, `SettingsOverlay`, `DuaPicker`, `HelpOverlay`, `OnboardingOverlay`, `FirstRunTour`, `PairingModal`, `UpdateBadge`, `ErrorToast`, `ErrorBoundary`, `ImamListEditor`, `UpdateSection` and `HelpHint` (all outside this scope, or in another area's scope).
- `preload.js` channel exposure and main-side broadcast payloads (only the PIN, marja and location handlers were spot-checked).
- `mithnah-design.css` was only grepped. `styles.css` rules were not read line by line, so cascade conflicts and dead selectors beyond the few I grepped are unverified.
- No running app, no tests, no visual or contrast checks.