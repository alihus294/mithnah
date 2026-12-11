## renderer-2 report: src/renderer/components (read-only; all 19 files read in full: SettingsOverlay, DuaPicker, SlideshowOverlay, OnboardingOverlay, PairingModal, HelpOverlay, UpdateSection, FirstRunTour, ImamListEditor, Dashboard, DashboardFeatures, PrayerTracker, Ornaments, FloatingMenu, UndoToast, HelpHint, ErrorBoundary, ErrorToast, UpdateBadge). I also read App.jsx, main.jsx, lib/{ipc,format,useModalActive,useFocusTrap,useIdleVisibility}.js, src/main/preload.js and the main-side handlers needed to verify defects.

All paths below are under /home/ali/work/mithnah/src. "R" = renderer/components, "M" = main.

## Features & behavior

**App shell** (renderer/App.jsx): RTL root. Each component is wrapped in its own ErrorBoundary. Mount order: Dashboard, FloatingMenu, HelpOverlay, SettingsOverlay, DuaPicker, PrayerTracker, SlideshowOverlay(state), OnboardingOverlay, UndoToast, ErrorToast, PairingModal, FirstRunTour, UpdateBadge.
- App seeds `slideshow` state from `getSlideshowState()` and then follows `onSlideshowState`.
- main.jsx uses StrictMode.
- ErrorBoundary fallback is a click-to-dismiss toast: «خلل في «name» — انقر للإخفاء» plus the first 140 characters of the message.
- Overlays are independent. Each owns its own document keydown listener, so there is no overlay stack.

**Keys:**
- F1 Help, F3 Settings, F4 Dua picker, F5 Prayer tracker. Each is a toggle. Esc closes.
- FloatingMenu fakes these keys by dispatching a synthetic `KeyboardEvent('keydown',{key,code})` on document.
- Slideshow keys: ArrowLeft, PageDown and Space go next. ArrowRight and PageUp go prev. Home and End jump. `b`, `B` and `.` send BLANK. Esc sends CLOSE. Ctrl/Cmd +/=, -/_ and 0 change the font scale.
- Help text lists "→ / PgDn / Space = التالي" and "← / PgUp = السابق". The code does the opposite (Left = next), so the help rows contradict the handler. The on-screen hint «→ السابق · التالي ←» matches the code.

**Dashboard** (R/Dashboard.jsx), the wall view:
- Header: mosque name (default «مئذنة»), an optional logo pinned top-right, the location name, and the Hijri date plus Gregorian date.
  - Hijri format is `{day} {monthAr} {year} هـ` in Arabic digits.
  - Gregorian uses `toLocaleDateString('ar-u-ca-gregory-nu-arab', …)`.
- Warning «📍 موقع افتراضي — اضغط F3 لضبط موقع مسجدك» when the location name is empty or equals 'النجف'.
- Clock: 12h or 24h from `config.clockFormat` (12h suffix ص/م, no seconds). The component re-renders every 1 s.
- "Next prayer" block:
  - «الصلاة القادمة»
  - A pill reading «بعد {countdown}». The countdown is `h ساعة و m دقيقة`, or `m دقيقة و s ثانية`, or `s ثانية`, and is clamped at 0.
  - Next prayer name and time.
- Prayer row:
  - Cells: fajr, sunrise, dhuhr, maghrib, midnight (labelled «الليل»). Asr and isha are never shown.
  - Below 1440 px width the sunrise cell is dropped.
  - The next prayer's cell is highlighted: `next.name === key`.
- Event strip: today's event (kind label شهادة / ولادة / عيد / مناسبة plus title), cycling every 12 s if several. Otherwise the nearest upcoming event: «المناسبة القادمة», «اليوم» / «غداً» / «بعد N يوم», Hijri day and month.
  - An honorific mark (the circled "ع") is appended when the title matches `HONORIFIC_RE` (Dashboard.jsx:212).
- Occasion theming: sets `html[data-occasion]` to normal, shahadah, wiladah or eid. It comes from `occasionOverride`, or from today's event kind when the override is 'auto'.
- `html[data-large-text]` follows `features.largeText`. The Dashboard fallback is true.
- Clock-skew toast: on `app.onClockSkew`, «ساعة الجهاز متقدّمة/متأخّرة بـ N دقيقة… اضبط ساعة ويندوز». It persists until dismissed.
- Kiosk-unlock modal: «إغلاق التطبيق / هل تريد إيقاف التطبيق؟», or a PIN prompt «قفل التطبيق».
  - Triggered by the window event `mithnah:request-exit` (FloatingMenu) or by the IPC push `kiosk:unlock-request`.
  - It probes `verifySettingsPin('')` to choose confirm mode or PIN mode, then calls `kioskQuit(pin)`.
- Data refresh:
  - prayer times every 60 s
  - Hijri every 1 h
  - config every 5 min
  - events every 10 min
  - each of these also reloads on any config-changed event

**AnnouncementBanner** (R/DashboardFeatures.jsx):
- Marquee with two copies of the text, a × dismiss button, and an optional auto-hide timer.
- Scroll duration is `clamp(round(len/3), 14, 60)` seconds.
- Direction is chosen by dominance, Arabic count ≥ Latin count meaning RTL.
- It re-appears whenever the text changes.

**FloatingMenu** (R/FloatingMenu.jsx):
- Bottom-corner trigger «القائمة». It auto-fades after 12 s with no mouse, touch or key activity. The click-outside and Esc handlers are attached only while the menu is open.
- Items: الإعدادات (F3, primary), مكتبة الأدعية (F4), الأدعية المفضّلة (event `mithnah:request-favorites`), متابعة الصلاة (F5), إقران الجوال (event `mithnah:request-pairing`), المساعدة (F1), and a danger item «إغلاق التطبيق» (event `mithnah:request-exit`).
- Hint text: «لا حاجة لحفظ هذه الاختصارات…».

**SettingsOverlay** (R/SettingsOverlay.jsx, F3). Four tabs: basics «الأساسية», prayer «الصلاة», location «الموقع», advanced «متقدّم».
- A "current values" summary box (القيم الحاليّة) sits at the top of each tab.
- The title bar says «كل التغييرات تُحفظ فوراً».
- Open flow:
  1. Probe `verifySettingsPin('')`. `required` → PIN-entry card «الإعدادات مُقفلة / ٤ إلى ٨ أرقام». Any IPC failure → no gate ("don't lock out").
  2. After the gate, load getConfig, listMethods, listCalendars, listMarjas and getRemoteStatus in parallel. Each has a 3 s timeout and an independent catch.
  3. While config is null, a skeleton card with a close button is shown.
- Close: F3, Esc, backdrop click or the button. Closing blurs the active element if dirty, so onBlur commits, then flushes the debounced config write.
- Settings the UI exposes, and the backend call each uses (all names are renderer/lib/ipc.js wrappers):

| Setting (Arabic label) | Config key | Control / constraints | Backend call |
|---|---|---|---|
| اسم المسجد | `mosqueName` | text, max 120, commit on blur | setConfigDebounced → `prayer-times:set-config` |
| شعار المسجد | logo file | PNG upload, remove, preview | `app:upload-logo`, `app:remove-logo`, `app:get-logo`, push `app:logo-changed`. Main enforces 2 MB and the PNG magic bytes. |
| قائمة الأئمة + الإمام الحالي | `imamList` (max 40, each ≤120), `imamName` | ImamListEditor | set-config. Removing the current imam falls back to the first remaining name or ''. |
| نظام عرض الساعة | `clockFormat` | '24' / '12' | set-config |
| وضع المناسبة | `occasionOverride` | auto / normal / shahadah / wiladah / eid | set-config |
| نص الإعلان, إخفاء الإعلان تلقائياً | `announcementText` (max 240), `announcementAutoHideSeconds` | shown only if `features.announcementBanner`; text commits on blur; auto-hide options 0/30/60/120/300/600/1800/3600 | set-config |
| طريقة الحساب | `method` | search filter + select; ✦ marks `fiqh === 'auto'` | set-config. Options from `prayer-times:list-methods`. |
| التقويم الهجري | `calendar` | select | set-config. Options from `hijri:list-calendars`. |
| إزاحة التقويم | `calendarDayOffset` | -3..+3 | set-config |
| تعديل أوقات الصلاة | `adjustmentsMinutes.{fajr,sunrise,dhuhr,asr,maghrib,isha}` | ± stepper or number input, clamped to [-30, 30] | set-config. Each keystroke or click writes (debounced 200 ms). |
| الموقع | `location{lat,lng,name}` | server search (400 ms debounce, ≥2 chars, limit 10), 16-city preset list + custom, GPS, phone, nearby, manual coordinates, refresh name | see below |
| الميزات | `features.*` | on/off select per feature | set-config |
| جهة الدعم | `supportContact` (max 200) | text | set-config |
| تحديث التطبيق | updater | UpdateSection | `updater:*` |
| النسخ الاحتياطي | `features.configBackup` | export/import buttons | `app:export-config`, `app:import-config` |
| آخر التغييرات | undo stack | list of the last 10 changes plus a «↶ تراجع آخر تغيير» button | `prayer-times:list-undo-stack`, `prayer-times:undo-last` |
| الاتصال من الجوال | – | shows QR, URL and PIN | `remote-control:get-status` |

  - Location backends:
    - city preset → `location:set` via setLocation, with `alignMethodToRegion:false`
    - search → `location:search`
    - nearby (radius 15 km) → `location:nearby-places`
    - reverse name → `location:reverse-online`
    - timezone seed → `location:detect`
    - GPS → `navigator.geolocation` (8 s), then reverse-geocode, then setLocation, then a separate setConfig of `locationAccuracyMeters`, `locationSource`, `locationFixedAt`
    - phone → dispatches window event `mithnah:request-pairing`
  - The preset list is hard-coded, 16 cities plus «مخصص»: النجف, كربلاء, الكاظمية, سامراء, مشهد, قم, طهران, أصفهان, المنامة, دمشق, السيدة زينب, بيروت, بعلبك, ديربورن, القطيف, الأحساء.
  - If GPS fails, the UI does NOT apply a timezone location. It shows «هذا الجهاز عادةً ليس عنده GPS… استخدم زر «إقران الجوال»» and seeds the search box.
  - Manual coordinates: lat -90..90, lng -180..180. The name is the reverse-geocoded name or "Custom" (Latin, hard-coded).
- Feature toggles in the UI (key: label):
  - `largeText`: وضع الخط الكبير
  - `maghribPivot`: احتساب المناسبات من المغرب إلى المغرب
  - `announcementBanner`: شريط الإعلانات
  - `autoContentToday`: فتح دعاء اليوم تلقائياً عند الإقلاع
  - `autoLaunch`: also calls `app:set-auto-launch`
  - `kioskLock`: «قفل التطبيق (يمنع Alt+F4 بدون PIN)»
  - `settingsPin`: opens a two-stage inline PIN modal, regex `^\d{4,8}$`, then `app:set-settings-pin`
  - `configBackup`
- Feature flags with NO UI: `ramadanCountdown`, `qiblaDisplay`.
- The Marja feature has no UI any more. A comment says it was removed. `listMarjas` is still loaded and `onMarja` still exists, both unused.
- Optimistic apply: local merge first (shallow plus `location`, `adjustmentsMinutes` and `features` deep-merged), then the main-process merged result replaces local state.

**DuaPicker** (R/DuaPicker.jsx, F4):
- Three tabs: الأدعية, الزيارات, التعقيبات, listed via `shia:list-duas`, `shia:list-ziyarat` and `shia:list-taqibat`. The tasbih is deliberately excluded.
- The list is cached at module level and can be force-reloaded with a retry button.
- Search is a 150 ms debounce over title_ar, title, subtitle_ar and id.
- Cards show the page count, the source and a favorite star.
- A favorites section and a recents section (limit 8) appear above «📚 كل العناصر» when there is no query and the favorites-only mode is off.
- Favorites-only mode is entered through the FloatingMenu event.
- Opening a built-in item calls `slideshow:open-shia` with kind dua / ziyarah / taqib. Opening a custom item calls `slideshow:open-custom {id,title,body,source}`.
- Custom content: add, edit and delete per tab. Delete asks «حذف … نهائياً من هذا الجهاز» with the safe default focused.
  - Limits: title ≤200, body ≤20000 (live counter, warning at 18000), ≤100 items per tab.
  - Export is JSON `{format:'mithnah.custom-content',version:2,exportedAt,duas,ziyarat,taqibat}`. Import also accepts v1 `mithnah.custom-duas`.
  - Import is capped at 5 MB and every entry needs `id` starting with `custom:`, `title_ar` and `body`. Existing ids are skipped.
- A welcome strip appears once.
- Phone push `picker:command {action:'open'|'close'}` opens or closes it.

**SlideshowOverlay** (R/SlideshowOverlay.jsx), fullscreen when `state.active`:
- Shows the deck title, subtitle, an optional honorific mark, the slide heading and the Arabic lines. It is dir=rtl with decorative corners and frames.
- Counter «الصفحة X من Y», source «المصدر: …», hint line, and a blank layer when `state.blanked`.
- The close button and the font controls appear on mouse or touch activity and hide after 10 s.
- Font scale 0.7–2.0, step 0.15, saved in localStorage.
- DOM-measured repagination: a hidden measurer is filled with `<p>` per verse. Pages are packed greedily with an 8 px safety margin, then a pull-back rebalance moves the last verse of the previous page forward when a page holds less than half the mean text. It re-runs on slides, scale and resize.
- Renderer-owned `effectiveIndex`:
  - Crossing a base slide sends `slideshow:command GOTO {index: baseIdx}`.
  - It publishes `remote-control:publish-state {slideshow:{effectiveIndex,effectiveLength}}`, or `{slideshow:null}` on close.
  - Other commands used: `BLANK`, `CLOSE`.

**PrayerTracker** (R/PrayerTracker.jsx, F5):
- On open it picks the latest prayer whose time has passed, using `getTodayAndNext`, and sets the rakah count (fajr 2, maghrib 3, dhuhr/asr/isha 4, jumuah 2).
- Preset buttons: الفجر, المغرب, الظهر, العصر, العشاء, plus «الجمعة» on every Friday (the comments are inconsistent about a 10:00–14:00 window).
- Modes: «تتبّع الركعات» or «عرض فقط». Sequence is rakah 1..N then tasbih. Ordinal names are الأولى, الثانية, الثالثة, الرابعة.
- Tasbih screen: 34 اللهُ أَكْبَر / 33 الْحَمْدُ للهِ / 33 سُبْحانَ اللهِ plus a hadith from al-Kafi 3:343.
- Imam dropdown writes `setConfig({imamName})` with revert and a 4 s error chip.
- Controls auto-hide after 10 s.
- Phone push `tracker:command {action: open|close|next|prev|reset|set-rakahs(2|3|4)}`.

**OnboardingOverlay** (R/OnboardingOverlay.jsx), shown while `config.onboardingCompleted === false`:
- Stages: probing, confirm, search, coords, saving, done.
- Probe: GPS (8 s, `maximumAge:0`) then reverse-geocode.
  - Confirm: «رصدنا موقعك في» with «✓ نعم» or «✗ لا، اختر يدوياً».
  - If GPS fails: search stage, seeded from timezone detect.
  - Coords stage: manual lat/lng.
- The skip button «تخطّي (ستعمل بإعدادات افتراضية — النجف)» sets `onboardingCompleted:true`.
- An offline banner uses `navigator.onLine`.
- finish() calls `setLocation({…alignMethodToRegion:true})`, so the first run picks the regional method (JafariWide / Leva / Tehran in the main defaults). Then it calls setConfig with `onboardingCompleted:true`, `locationAccuracyMeters`, `locationSource` and `locationFixedAt`.
- The file's header comment promises "dismissable via Esc / X button". Neither exists.

**FirstRunTour** (R/FirstRunTour.jsx): four steps, started 1.2 s after onboarding completes if the localStorage flag `mithnah:first-run-tour:seen` is not 'true'.
- Highlight selectors `.dashboard__clock-zone`, `.prayer-row` and `.floating-menu__trigger` use four blurred panels around the target.
- Skip asks for confirmation: «هل تريد إخفاء الجولة؟».

**PairingModal** (R/PairingModal.jsx): opened by event `mithnah:request-pairing`. It needs no Settings PIN.
- Modes: loading / stopped / offline / hotspot (url on 192.168.137.x) / lan.
- QR, URL and PIN are shown only in the lan and hotspot modes.
- Offline mode gives Windows Mobile Hotspot guidance and a button calling `remote-control:open-hotspot-settings`. The messages depend on `caps.platform`, `caps.hotspotLikelyAvailable` and `caps.hasWifiAdapter`.
- Refresh: status pushes, plus a 12 s poll of `remote-control:get-network-capabilities`.

**HelpOverlay** (R/HelpOverlay.jsx): a keyboard cheat sheet plus current-config rows. The rows are اسم المسجد, اسم الإمام, طريقة الحساب, المنطقة, الإحداثيات, دقة GPS (✓ ممتازة ≤50 m, جيدة ≤200, متوسطة ≤1000, else ضعيفة), مصدر الموقع (gps / phone-gps / manual / timezone), التقويم, إزاحة التقويم, تعديل المغرب, نظام الساعة. It also shows `supportContact` in a callout «📞 للمساعدة الفنية اتصل».

**UpdateSection** (R/UpdateSection.jsx), inside Settings → متقدّم:
- Shows the app version, a status line and one button. The button label is «افحص الآن» (check now) when idle, and «تثبيت التحديث {version}» (install the update) when an update is ready. Other labels: جاري الفحص / جاري التثبيت / افحص مرة أخرى.
- A progress bar appears during download.
- It calls `updater:check-now` and `app:updater-restart-install`, and subscribes to `updater:state`.
- UpdateBadge is the ambient pill: «جاري تحميل التحديث · N٪», or «يوجد تحديث {v} — سيُثبَّت عند الإغلاق».

**UndoToast** (R/UndoToast.jsx): shown for 15 s after every config-changed event, except the first event after mount.
- Hovering or focusing pauses the countdown. A button «↶ تراجع» calls `undoLastConfig`.

**ErrorToast** (R/ErrorToast.jsx): shows `friendlyError` for the window event `mithnah:ipc-failed` and auto-hides after 6 s. It clears on `mithnah:ipc-recovered`. The only emitters are the Dashboard polling hooks.

**Ornaments** (R/Ornaments.jsx): pure SVG and style helpers: ImamiStar, ArabesqueCorner, MihrabFull and MihrabHairline, MinaretGlyph, AlayhiSalam, TileBand, SalawatLine (اللّٰهُمَّ صَلِّ عَلَىٰ مُحَمَّدٍ وَآلِ مُحَمَّد), BrandMark and StarPatternBg. Colors are hard-coded: `#e2b76a` and `#0a1f1c`.

## Data model & persistence

**Config.** All of this lives in the main-process `prayer-config.json` under userData. The renderer holds no config persistence itself, except the localStorage keys below. Keys the UI reads or writes:
- `mosqueName`, `location{lat,lng,name}`, `method`, `calendar`, `calendarDayOffset`
- `clockFormat`, `occasionOverride`
- `adjustmentsMinutes{fajr,sunrise,dhuhr,asr,maghrib,isha}`
- `announcementText`, `announcementAutoHideSeconds`, `supportContact`
- `imamName`, `imamList`
- `locationAccuracyMeters`, `locationSource`, `locationFixedAt`
- `onboardingCompleted`, `features.*`
- `settingsPinHash` (this key reaches the renderer; see defects)
- The undo stack is in main memory (10 snapshots).
- Not touched by the UI, though they exist in config: `maghribDelayMinutes`, `hideAsr`, `hideIsha`, `marja`, `madhab`, `fiqh`.
- Main defaults (M/prayer-times/defaults.js):
  - `clockFormat` '12'
  - default location `{lat 32.0256, lng 44.3269, name 'Najaf'}`
  - `occasionOverride` 'auto'
  - `schemaVersion` 2
  - features: largeText true, configBackup true, maghribPivot true, ramadanCountdown true, the rest false.
- Coerce quirk: M/prayer-times/config.js:101 maps any value other than '12' to '24'.

**Renderer localStorage:**
- `mithnah:dua-picker:custom:{duas|ziyarat|taqibat}`: arrays of `{id:'custom:…',title_ar,source,body}`
- `mithnah:dua-picker:custom` (legacy duas key, migrated)
- `mithnah:dua-picker:custom…:backup:<ts>` (corrupt-data backups)
- `mithnah:dua-picker:recent` and `:favorites` (strings `tab:id`, 50 max, recents sliced to 8)
- `mithnah:dua-picker:welcomed`
- `mithnah:slideshow:font-scale`
- `mithnah:first-run-tour:seen`
- Custom duas are therefore NOT in the config export and NOT in the Settings backup. They are lost with the browser profile. A separate JSON export and import exists in F4.

## Interfaces

**Preload API** (M/preload.js, `window.electron.*`) and callers:
- `prayerTimes.getConfig` (raw object, NOT `{ok,data}`), `setConfig` (returns `{ok,config}`), `getTodayAndNext`, `listMethods` (raw), `undoLast`, `listUndoStack`, `onConfigChanged` (channel `prayer-times:config-changed`)
- `hijri.listCalendars` (raw), `hijri.today`
- `location.detect|setManual|reverseOnline|nearbyPlaces|search|nearestCity`
- `remoteControl.getStatus` (raw), `getNetworkCapabilities`, `openHotspotSettings`, `onStatus`, `publishState` (send)
- `slideshow.getState|command|openShia|openCustom|onState`
- `shia.listDuas|listZiyarat|listTaqibat`
- `bridge.getSnapshot` (HelpOverlay) and `bridge.todayEvents` (Dashboard)
- `marja.list|set`
- `updater.getState|checkNow|onState`
- `app.*`: setSettingsPin, verifySettingsPin, setAutoLaunch, exportConfig, importConfig, kioskQuit, getVersion (unwrapped in the preload), restartAndInstall, uploadLogo / removeLogo / getLogo / onLogoChanged, onKioskUnlockRequest, onTrackerCommand, onPickerCommand, and `onClockSkew` (used at Dashboard.jsx:376; not found in preload.js, so the clock-skew toast cannot work).
- Response shapes are inconsistent: raw, `{ok,data}`, `{ok,config}`, and the preload-unwrapped getVersion.

**In-renderer window events** (custom event bus):
- `mithnah:config-changed` (also fired by setConfig, setLocation, setMarja and undo)
- `mithnah:request-pairing`
- `mithnah:request-favorites`
- `mithnah:request-exit`
- `mithnah:ipc-failed`
- `mithnah:ipc-recovered`

**Shared hooks:**
- `useModalActive(active)`: a ref-counted flag sent through `remote-control:publish-state {modalActive}`.
- `useFocusTrap(ref, active)`: capture-phase Tab trap that picks the deepest `[role=dialog]`.
- `useIdleVisibility(ms)`.

## Dependencies between modules

- Every overlay imports `lib/ipc.js`, `lib/format.js` (toArabicDigits), `lib/errors.js`, `useFocusTrap`, `useModalActive` and the Ornaments.
- Settings → UpdateSection and ImamListEditor.
- Settings, PairingModal and FloatingMenu are coupled through window events and synthetic key events (FloatingMenu → F3/F4/F5/F1).
- Dashboard ↔ Onboarding / FirstRunTour / UndoToast via the dual config-changed bus.
- FirstRunTour depends on Dashboard and FloatingMenu CSS class names (`.dashboard__clock-zone`, `.prayer-row`, `.floating-menu__trigger`).
- DuaPicker ↔ main chunker: constants `CHUNK_MIRROR_WRAP_CHARS` 90 and `LINES_PER_PAGE` 2 are mirrored by hand (DuaPicker.jsx:216-217).
- Slideshow ↔ main slideshow state machine (GOTO round-trip) ↔ remote-control state (`slideshow:{effectiveIndex}`, `modalActive`).
- Dashboard defaults (`featureOn` fallbacks) ↔ M/prayer-times/defaults.js.
- ImamListEditor cap (40) ↔ main `imamList` coerce.
- Help text ↔ actual keyboard handlers (no code link).
- The stale comments in Slideshow and `useModalActive` reference a main `before-input-event` handler. A grep of M finds none and no consumer of `modalActive`.

## Defects & bad design

Severity: H, M, L.

**H, PIN security**
1. `app:verify-settings-pin` and `app:kiosk-quit` do not await the async `verifyPinAgainstHash` (M/app-features.js:71 is `async`; M/ipc-handlers.js:118 and :195 call it without await).
   - Quit: `!ok` is never true for a Promise, so any PIN quits the app.
   - Verify: the handler returns `verified: <Promise>`. It either rejects on structured clone (then SettingsOverlay.jsx:341 fails open and shows no gate) or is truthy. Either way the Settings PIN is not enforced.
   - The test stubs the function as sync `() => false` (M/__tests__/ipc-handlers.test.js:42), which hides the bug.
2. A rate-limit hit also fails open (SettingsOverlay.jsx:341). The probe `verifySettingsPin('')` (SettingsOverlay.jsx:338, Dashboard.jsx:291) counts as a wrong attempt against the 5-in-15-min limit (M/app-features.js:14,15,89). Opening F3 five times would lock the legitimate owner out, and the throw then fails open.
3. The UI can never change or clear a PIN. `setSettingsPin(pin)` sends only `{pin}` (renderer/lib/ipc.js:273) but main requires `currentPin` when a hash exists (M/ipc-handlers.js:94-97).
   - Disable path, SettingsOverlay.jsx:601: the error is swallowed with `catch(_){}` and the `settingsPin` flag is then set false while the hash stays. The gate remains, the toggle shows off, and re-enabling fails with 'current PIN incorrect'.
   - Enable path, finishPinSetup (:794): the same error shows in the modal.
4. The renderer can clear the PIN without knowing it. `prayer-times:set-config {settingsPinHash:null}` is accepted (`settingsPinHash` is in KNOWN_KEYS, M/prayer-times/config.js:35), and `getConfig` returns the hash to the renderer.
   - The undo stack stores full snapshots, so UndoToast «↶ تراجع» right after PIN setup (or via the F3 undo) removes the PIN with no PIN check.
5. PairingModal shows the phone-remote PIN and QR with no gate. This is intentional (REVIEW F-005), but it makes the Settings PIN moot for pairing.

**H/M, dead or placebo features**
6. `features.kioskLock` (label «يمنع Alt+F4 بدون PIN», SettingsOverlay.jsx:97) has no main-side consumer. A grep of M shows no Alt+F4 guard and no emitter of `kiosk:unlock-request`. It is a placebo setting.
7. The Ctrl+= / Ctrl+- / Ctrl+0 "UI zoom" listed in HelpOverlay.jsx:30-32 has no renderer handler. `electron.zoom.*` is never called from the renderer and there is no main before-input-event handler. Only the slideshow font scale is bound.
8. `onClockSkew` is not in the preload (grep shows none). The clock-skew toast at Dashboard.jsx:376-382 is dead; main is never shown to send it either. Its dismiss button has an empty body (Dashboard.jsx:579), so it has no visible glyph.

**M, keyboard / modality**
9. The slideshow keydown handler (SlideshowOverlay.jsx:361-389) fires even when F3, F4, F1, F5 or Pairing are open on top.
   - It ignores the modal count and calls `preventDefault` on Space, `b`, `B` and `.`.
   - Typing a space, `b` or `.` in the F4 search or a Settings field while a deck is active is blocked, and `b`/`.` blank the wall. Esc also closes the deck as well as the overlay on top.
10. Esc fires two handlers: the inner modal's onKeyDown and the document listener. Esc inside DuaPicker's editor / confirm modal (DuaPicker.jsx:977,943 plus :336), Settings' PIN / coords modal (SettingsOverlay.jsx:1474 plus :322) or Dashboard's unlock modal closes the whole parent overlay as well, and a pasted draft is lost.
11. HelpOverlay and FirstRunTour call no `useModalActive`. FirstRunTour has no Esc and keeps F3 and other keys live underneath it.
12. OnboardingOverlay's header comment promises Esc and an X button; neither exists (OnboardingOverlay.jsx:12-17). There is no way out except «تخطّي».
13. The Settings PIN card and backdrop use `setOpen(false)` directly (SettingsOverlay.jsx:442,462); the dirty-blur is in requestClose only. Minor.

**M, state and logic**
14. Settings does not subscribe to config changes. After `undoLastConfig()` (:629-632), phone edits or an import, the displayed `config` is stale until reopen. The undo-stack effect depends on `config`, so it also won't refresh.
15. The load-retry button in the skeleton card is unreachable. Loader failures only `console.warn` and then `setMsg('')` (SettingsOverlay.jsx:395-405). `msgKind` is never 'err' there, so the retry at :491-499 never shows, and a 3 s timeout leaves an indefinite "loading…" card.
16. `isDefaultLocation` (Dashboard.jsx:364) compares the name to the Arabic 'النجف', but the default location name is the Latin 'Najaf' (M/prayer-times/defaults.js:85) and M/location/cities.js has 'النجف الأشرف'.
    - A fresh install, or a skipped onboarding, shows the Latin "Najaf" in the masthead and never shows the warning.
    - A real Najaf mosque picking the «النجف» preset (SettingsOverlay.jsx:25) always sees the "default location" warning.
17. `featureOn('announcementBanner', true)` (Dashboard.jsx:422) vs `featureOn('announcementBanner', false)` (:417) disagree on the fallback. Settings reads `=== true`, whereas the Dashboard `largeText` fallback is true, so the Settings toggle shows off while the Dashboard is on until config loads.
18. `useTodayEvents` etc. each fetch independently. Every config change triggers 4 Dashboard hooks (prayer times, Hijri with an extra `getConfig`, config, events) plus UndoToast, Onboarding and FirstRunTour, and the dual event bus (IPC plus the window event) fires each twice.
    - The 1 s clock re-renders the whole Dashboard.
    - `usePrayerTimes` polls every 60 s, so after a prayer time passes, the "next" prayer stays stale for up to 60 s (the countdown clamps at 0).
19. UndoToast suppresses the first config-changed event as "initial load". Nothing emits on load, so it swallows the first real change. Its interval is recreated every 100 ms because `remaining` is in the effect deps (UndoToast.jsx:47-54). It toasts for every change, including phone-driven ones and the onboarding save, and undoing the onboarding save re-flags onboarding.
20. Slideshow pagination re-runs on every `state.slides` identity change (SlideshowOverlay.jsx:334), which is every IPC broadcast, so each NEXT / GOTO / BLANK re-measures the whole deck. Cost is O(verses²) layout reads (`writeVerses` per verse); a long ziyarah can stutter.
    - Going back across a base-slide boundary: `GOTO(N)` makes `firstIdxForBase` reset to the FIRST sub-page of slide N (:341-351), not the last, so backward paging jumps to the start of the previous multi-page slide.
    - Phone NEXT/PREV skip the remaining sub-pages (main only knows base slides).
21. The fallback `repaginate()` (:34-88) is dead apart from the unmeasurable-container fallback, and has `maxLines 999` and `wrapChars 999` no-op parameters.
22. DuaPicker's custom opener fixes the title slide's subtitle as «دعاء مضاف من القائم» even for ziyarat and taqibat (M/slideshow/ipc.js:102) and defaults the title to 'دعاء' (DuaPicker.jsx:426). `openCustom` carries no kind, so a custom زيارة is labelled "دعاء". The page badge mirrors a "2 lines per page" chunker, while the main comment says ≤3-line pages, and the renderer then re-paginates, so the badge does not match what is seen.
23. DuaPicker: a button nested inside a button (card contains star, edit and delete buttons, DuaPicker.jsx:826-873) is invalid DOM nesting and a keyboard / a11y hazard. The aria-label «تعديل الدعاء» / «حذف الدعاء» is wrong on ziyarat and taqibat. Arabic search ignores diacritics. The search also matches the internal `id`.
24. PairingModal: after opening hotspot settings, the delayed `getNetworkCapabilities({force:true})` result is dropped (`.catch(()=>{})`, no setCaps), and the `setTimeout` is not cleared on unmount (:138-141). `computePairingMode(status, caps)` ignores `caps`.
25. OnboardingOverlay: the stage 'coords' name is the raw `"lat°، lng°"` string. A repeated finish after a save failure can re-enter 'search' without clearing detected state. `runOnceRef` plus the effect cleanup (cancelled=true) means a StrictMode or re-entry before the probe ends can leave it stuck in 'probing'.
26. SettingsOverlay: the manual-coordinates name 'Custom' is Latin (:818). The location-name refresh `setLocation` call omits `alignMethodToRegion`. `Number(loc.lat).toFixed(4)` prints NaN if the location is missing (:1285). `setSaving(false)` in the GPS flow is skipped if the overlay closes mid-flow. `supportContact`/`announcementText` are only committed on blur. The `withTimeout` timers are never cleared.
27. UpdateSection:
    - The message colour is decided by `.includes('تعذّر')` or `'خطأ'` (UpdateSection.jsx:172).
    - Its inline styles hard-code light-theme colors (#e5e7eb, #10b981, #6b7280, :180-198) on a dark theme.
    - Its hint text hard-codes updater behavior («كلّ يوم في منتصف الليل… كلّ دقيقتين»).
28. FirstRunTour and `TourHighlight` return null when the target element is not found, so the card shows with no scrim. The panels use physical `left/right` in an RTL layout.

**L, dead code and duplication**
- HelpHint.jsx is dead (not imported anywhere).
- Unused in SettingsOverlay: `marjas`, `marjaFilter`, `listMarjas`, `setMarja`, `onMarja`, `MAGHRIB_DELAY_OPTIONS` (:44), `nearestCity`, `getQibla` in ipc.js, and `MihrabHairline`.
- Tombstone comments for the removed Friday timer, infallibles rotator and dhikr counter.
- Duplicated overlay boilerplate in each overlay (focus capture, 30 ms focus tick, four corner stars, key handler).
- Duplicated location flows in Settings and Onboarding.
- The honorific regexes differ (`HONORIFIC_RE` in Dashboard.jsx:212 vs the Slideshow subtitle regex at SlideshowOverlay.jsx:442).
- `PRAYER_NAMES_AR` is duplicated in PrayerTracker (includes asr/isha/jumuah) and format.js.
- The Dashboard fetches config three times, and `getSnapshot`'s only caller is HelpOverlay.
- `onKioskUnlockRequest` is guarded and then called through the wrapper.
- Hard-coded hex colors in Ornaments and UpdateSection bypass the CSS tokens.

## Must-keep vs droppable

**Must keep (behavior):**
- Dashboard core: clock, Hijri + Gregorian, next-prayer countdown, 5-cell Shia row (fajr/sunrise/dhuhr/maghrib/midnight, sunrise dropped below 1440 px), event strip, occasion theming and large-text mode.
- Announcement banner with auto-hide.
- F1/F3/F4/F5 overlays reachable from the FloatingMenu, with Esc.
- Settings in the four tabs above, with immediate save, debounced and coalesced writes, and the undo stack with its 15 s toast.
- Onboarding with GPS → confirm → search → coordinates, and the regional-method auto-alignment.
- Location search / nearby / city presets, and the explicit rule of NO timezone auto-apply.
- PairingModal with hotspot guidance and automatic refresh.
- Custom dua / ziyarah / taqib library (localStorage, export/import, favorites, recents) and the slideshow with DOM-measured pagination, font scale, blank, remote GOTO sync and chrome auto-hide.
- Prayer tracker (rakahs → tasbih al-Zahra), the imam roster, and phone tracker / picker commands.
- Inline modals instead of native prompt/confirm (not usable in packaged kiosk).
- Focus trap, an ErrorBoundary per overlay, the update panel with the badge, the logo upload, and config export/import.
- The constants listed above (clamps, limits, timings).

**Fix or redo in the rebuild:**
- A real PIN flow: awaited verification, no fail-open, separate probe vs attempt, change/clear with current PIN, no renderer write to the hash, an undo that excludes security fields.
- One config store, with a single subscription and a single config-changed channel instead of the window-event plus IPC pair.
- A global overlay and modal manager (one keyboard owner, stack, Esc order).
- Persist custom library in the main process, so backup covers it.
- Consistent IPC envelope.
- Drop mirrored constants.

**Droppable:** kioskLock placebo (or implement it), UI zoom row in Help, HelpHint, marja UI remnants, the unused `repaginate`, tombstones, `hideAsr`/`hideIsha`/`maghribDelayMinutes` UI paths, and the unreachable retry.

## Not checked
- CSS (styles.css, 4362 lines), the remote-control HTTP/socket server and phone SPA, the updater internals, and the shia-content registry and chunker contents.
- I did not run anything: the Electron structured-clone behavior for the Promise-returning handler (defect 1) is inferred from the code, not observed.
- Whether any `preload` `onClockSkew` exists elsewhere: grep found none in M/preload.js, and I did not find a main emitter.
- The exact location of the remaining unlisted preload channels in M/index.js.