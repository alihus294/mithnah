# Spec + defects for area "domain" (prayer-times, hijri, location, marja, tests, renderer/lib/format.js)

All 16 source files and 7 test files in scope were read in full, plus `src/renderer/lib/format.js`. Callers were read only where noted. I ran node (v24.22.1) on the hijri module. `node_modules/adhan` is NOT installed here, so no prayer calculation was run and the adhan behaviour claims below are from memory (marked).

## Features & behavior

### Prayer calculation (`src/main/prayer-times/calculator.js`)
- `calculateForDate({lat,lng,date,method,madhab,adjustmentsMinutes,maghribDelayMinutes})` returns `{date: startOfDay(local).toISOString(), location:{lat,lng}, method, madhab, times:{fajr,sunrise,dhuhr,asr,maghrib,isha,midnight?} (Date objects), timesIso:{...ISO strings}}`.
- `PRAYER_KEYS = ['fajr','sunrise','dhuhr','asr','maghrib','isha']`.
- Errors are `PrayerCalculationError(message, code)`, with codes `BAD_LOCATION`, `POLAR_LAT`, `BAD_METHOD`, `BAD_DATE`, `INVALID_RESULT`.
- Validation order (calculator.js:411-429):
  - lat/lng must be `number` and not NaN.
  - lat is within ±90 and lng within ±180.
  - `|lat| > 65` is rejected as `POLAR_LAT` unless the method is `MoonsightingCommittee` (the only entry in `POLAR_SAFE_METHODS`).
  - The method must pass `isValidMethodId`. `'Auto'` is valid there, but the calculator's `buildParameters` -> `getMethod('Auto')` returns a meta object with no `factory`, so `'Auto'` must be resolved first (cache.js does this).
  - The date must parse.
- `buildParameters`: `method.factory()` returns a fresh params object.
  - `madhab === 'Hanafi'` gives `adhan.Madhab.Hanafi`; anything else gives Shafi.
  - If `adjustmentsMinutes` is given, adhan `.adjustments` is set per prayer (`x || 0`) for fajr, sunrise, dhuhr, asr, maghrib and isha.
- Any NaN or non-Date result for the 6 keys throws `INVALID_RESULT`.
- Shar'i midnight (calculator.js:482-490):
  - `midnight = (today's maghrib + tomorrow's fajr) / 2`, where tomorrow is `when.setDate(+1)` in local time, computed with the same params.
  - It uses the maghrib after adhan adjustments but BEFORE `maghribDelayMinutes`.
  - Any error is swallowed and `midnight` is omitted.
  - It is added to `timesIso` only if valid.
- `maghribDelayMinutes` (calculator.js:498): applied only when > 0 and finite, as `round(n)` minutes added to maghrib AFTER the midnight computation. Negative values are ignored.

### Method catalog (`methods.js`)
Every method has `id, en, ar, region, fiqh, description, factory`. `listMethods()` returns `[Auto, ...16-1 concrete]` with `factory` stripped, 16 entries in total.

| id | angles | Arabic label (`ar`) |
|---|---|---|
| `Auto` (sentinel, fiqh `'auto'`) | resolved per location | تلقائي — من موقع GPS |
| `Jafari` | Fajr 16, Isha 14, maghribAngle 4, ishaInterval 0 | الجعفري — مؤسسة ليوا للأبحاث (قم) |
| `JafariWide` | Fajr 18, Isha 14, maghrib 4 | الجعفري — تقويم الأحساء والقطيف (الفجر الفلكي ١٨°) |
| `QatifShia` | Fajr 15.5, `CalculationParameters('QatifShia',15.5,0)`, maghrib 4, ishaInterval 90 min | جمعية الفلك بالقطيف — الرصد الميداني |
| `Tehran` | adhan built-in; description says 17.7 / 14 / maghrib 4.5 | الجعفري — مؤسسة الجيوفيزياء (طهران) |

- The 11 Sunni methods (fiqh `'sunni'`) are adhan built-ins: UmmAlQura, MuslimWorldLeague, Egyptian, Karachi, Dubai, Qatar, Kuwait, Singapore, Turkey, NorthAmerica, MoonsightingCommittee.
- The `en`/`ar`/`description` strings live in methods.js:57-193 and are part of the UI contract.
- Test-enforced order of the first five entries: `Auto, Jafari, JafariWide, QatifShia, Tehran`.
- `MADHABS`:
  - `Shafi`: en "Standard (Shia Jafari / Shafi / Maliki / Hanbali)", ar الجعفري والشافعي والمالكي والحنبلي (العصر الأول).
  - `Hanafi`: en "Hanafi (later Asr)", ar الحنفي (العصر الثاني).

### Region auto-detect (`defaults.js`)
`detectRegion(lat,lng)` walks `REGION_PRIORITY` over axis-aligned bounding boxes. First match wins; no match returns null.

Priority order: `bahrain, qatar, lebanon, kuwait, uae, iraq, saudi_arabia, azerbaijan, iran`.

| region | method | lat range | lng range |
|---|---|---|---|
| bahrain | JafariWide | 25.7–26.4 | 50.3–50.8 |
| qatar | JafariWide | 24.4–26.2 | 50.7–51.7 |
| lebanon | Jafari | 33.0–34.7 | 35.0–36.6 |
| kuwait | JafariWide | 28.5–30.2 | 46.5–48.5 |
| uae | JafariWide | 22.5–26.5 | 51.0–56.5 |
| iraq | Jafari | 29.0–37.5 | 38.5–48.8 |
| saudi_arabia | JafariWide | 16.0–32.5 | 34.0–56.5 |
| azerbaijan | Jafari | 38.3–41.9 | 44.7–50.5 |
| iran | Tehran | 25.0–39.8 | 44.0–63.5 |

- Every region has `fiqh: 'shia'`.
- `defaultMethodFor(lat,lng)` falls back to `'Jafari'` (global); `defaultFiqhFor` always returns `'shia'`.
- `cache.resolveMethod` (cache.js:346) does the same thing for `config.method === 'Auto'`.

### Caching (`cache.js`)
- `makeCache(maxEntries=60)` is an LRU on a `Map`. `get(config, date)` computes via `calculateForDate` on a miss. It also exposes `clear()` and `size()`.
- Key = `YYYY|MM|DD` (UTC getters) `|lat.toFixed(4)|lng.toFixed(4)|resolvedMethod|madhab|maghribDelay|6 adjustments`.

### Module singleton (`prayer-times/index.js`)
- `init(userDataDir)`:
  - Calls `isFirstRun` BEFORE `load` (load creates the file).
  - Returns `{..._config, _isFirstRun}`.
  - `getConfig()` throws if not initialized.
- `setConfig(partial)`:
  1. Pushes a deep-cloned undo snapshot.
  2. Shallow-merges `partial` over config, with `location`, `adjustmentsMinutes` and `features` merged one level deep.
  3. Runs `save` (which does `coerce`), replaces `_config`, creates a new cache and notifies subscribers.
- Undo stack:
  - In memory, limit 10, wiped on restart.
  - `undoLast()` pops the last snapshot, saves it, resets the cache and notifies. There is no redo.
  - `listUndoStack()` returns `[{ts, summary:{changes:[Arabic diff strings], mosqueName, locationName}}]`, diffing each snapshot against the next one (or the live config for the newest).
  - Diff label maps (index.js:62-90): FIELD_LABELS_AR covers mosqueName اسم المسجد, imamName اسم الإمام, location.name الموقع, method طريقة الحساب, calendar التقويم الهجري, marja المرجعية, hijriShift إزاحة التقويم, clockFormat صيغة الساعة, announcementText نصّ الإعلان, announcementAutoHideSeconds مدّة الإعلان, supportContact جهة الدعم.
  - Also PRAYER_LABELS_AR for the adjustment diff and FEATURE_LABELS_AR for flags.
  - Format: `"<label>: <old> ← <new>"`. Booleans print as مُفعَّل / معطَّل, empty as `—`. Adjustments print as `تعديل <prayer>: a ← b د`.
- `getForDate(date)` returns the cached calc.
- `getTodayAndNext(now)`:
  - Returns `{today, next:{name,at,nextDay?}, now}`.
  - Next-prayer sequence is `['fajr','sunrise','dhuhr','maghrib','midnight']`. Asr and isha are deliberately omitted. The test is `>= now`, so a prayer at exactly `now` counts as current/next.
  - If none is left, it rolls to tomorrow's fajr (`now.setDate(+1)`) and sets `nextDay:true`.
- `subscribe(fn)` returns an unsubscribe function. It fires only from `setConfig` and `undoLast` (not on disk changes, despite the comment at index.js:13). Subscriber exceptions are caught.

### Config (`config.js` + `defaults.js`)
- File: `<userData>/prayer-config.json`, JSON with 2-space indent.
- Atomic write: `<file>.<pid>.<12 hex>.tmp`, then rename. Orphan `.tmp` files older than 1 h are swept on each save.
- `CURRENT_SCHEMA_VERSION = 2`. There are two hand-written migrations:
  - v0->v1: stamp only.
  - v1->v2: force `features.largeText = true` once.
  - A file with schema > current throws, and `load` backs it up and regenerates defaults.
- `coerce(obj)` is strict: unknown top-level keys are dropped. Rules below.

Config rules, set in config.js:
- `schemaVersion`: always 2.
- `location`: lat/lng via `finiteOr` (no range check); `name` must be a string, else 'Najaf'.
- `method`: `isValidMethodId` (includes 'Auto'), else region default.
- `madhab`: Hanafi, else Shafi.
- `fiqh`: sunni, else shia.
- `marja`: any string, else null.
- `onboardingCompleted`: must be `=== true`.
- `locationAccuracyMeters`: finite and >= 0, rounded, else null.
- `locationSource` and `locationFixedAt`: string or null.
- `calendar`: valid id, else 'jafari'.
- `calendarDayOffset`: int, unbounded.
- `maghribDelayMinutes`: clamp 0..60.
- `mosqueName`: trim, 120 chars, else 'مئذنة'.
- `hideAsr` and `hideIsha`: boolean `=== true`.
- `occasionOverride`: one of normal|shahadah|wiladah|eid, else 'auto'.
- `clockFormat`: '12', else '24'.
- `adjustmentsMinutes`: 6 ints, unbounded.
- `announcementText`: trim, 240 chars.
- `announcementAutoHideSeconds`: clamp 0..3600.
- `supportContact`: trim, 200 chars.
- `imamName`: trim, 120 chars.
- `imamList`: max 40 entries, strings trimmed to 120, case-insensitive dedupe, 16 KB budget estimated as `len*4`.
- `settingsPinHash`: must match `/^[0-9a-f]{16,64}\$[0-9a-f]{128}$/i` (salt$scrypt-hex); the old SHA-256 format is rejected on purpose.
- `features`: boolean overlay on `defaultFeatures()`; unknown keys dropped.

Default config (`defaultConfig(lat=32.0256, lng=44.3269)`):
- `location` `{32.0256, 44.3269, 'Najaf'}`
- `method` from the region (Jafari for Najaf), `madhab: 'Shafi'`, `fiqh` from the region, `marja: null`
- `onboardingCompleted: false`, `calendar: 'jafari'`, `calendarDayOffset: 0`, `maghribDelayMinutes: 0`
- `mosqueName: 'مئذنة'`, `hideAsr/hideIsha: false`, `occasionOverride: 'auto'`
- `clockFormat: '12'` (NOTE: coerce default is '24', see defects)
- zeroed adjustments, `announcementText: ''`, `announcementAutoHideSeconds: 0`
- `settingsPinHash: null`, `supportContact: ''`, `imamName: ''`, `imamList: []`
- location provenance fields null

Feature defaults:
- true: `maghribPivot`, `ramadanCountdown`, `configBackup`, `largeText`
- false: `announcementBanner`, `qiblaDisplay` (default OFF since 0.8.33), `autoContentToday`, `autoLaunch`, `kioskLock`, `settingsPin`
- Retired and tombstoned (not in config): `fridayKhutbahTimer`, `infalliblesRotator`, `dhikrCounter`.

Load/save behaviour:
- `load`:
  - ENOENT: write defaults (first run).
  - Any other error (parse, >1 MB, future schema, EACCES...): rename to `prayer-config.json.corrupt-<ts>.bak`, then write defaults.
- `loadSync` mirrors it:
  - ENOENT: atomic default write.
  - Any other error: defaults in memory only, no backup.
- `isFirstRun` = `access()` ENOENT.

### Hijri (`hijri/calendars.js`, `index.js`)
Five variants, all via `Intl.DateTimeFormat('en-u-ca-<cal>-nu-latn', {timeZone:'UTC'})`:

| id | intlCalendar | notes |
|---|---|---|
| `jafari` (isDefault, dayOffset 0) | `islamic` | ar الجعفري (الشيعي الإثنا عشري) |
| `umm-al-qura` | `islamic-umalqura` | |
| `islamic-civil` | `islamic-civil` | |
| `islamic-tbla` | `islamic-tbla` | |
| `intl-islamic` | `islamic` | identical to jafari |

- Months: محرم، صفر، ربيع الأول، ربيع الآخر، جمادى الأولى، جمادى الآخرة، رجب، شعبان، رمضان، شوال، ذو القعدة، ذو الحجة (with English names in `HIJRI_MONTHS`).
- `toHijri(date, calendarId='jafari', {dayOffset})` returns `{year,month,day,monthAr,monthEn,calendarId,dayOffset,gregorianIso}`.
  - The offset is applied as `setUTCDate(+offset)` BEFORE Intl conversion. The default offset is the calendar's `dayOffset || 0`. `options.dayOffset` must be `typeof number` to override.
- `fromHijri(y,m,d,calendarId,{dayOffset})`:
  - Parts must be integers; m 1..12, d 1..30.
  - Binary search over UTC days in `[Jan 1 (approxGregYear-2), Dec 31 (approxGregYear+2)]`, with `approxGregYear = round(y*0.970224 + 621.5774)`.
  - Returns a UTC-midnight `Date`, or null if not found (e.g. day 30 of a 29-day month).
- `today(cal, opts) = toHijri(new Date(), ...)`.
- Verified output (node 24):

| input date (UTC 12:00) | jafari / intl-islamic | islamic-civil | islamic-tbla | umm-al-qura |
|---|---|---|---|---|
| 2026-04-19 | 1447/11/2 | 1447/11/2 | 1447/11/3 | 1447/11/2 |
| 2026-06-16 | 1448/1/1 | 1447/12/30 | 1448/1/1 | 1448/1/1 |

  - The two calendars diverge on 2026-06-16, so `islamic` is NOT tabular-civil on this ICU.
  - `fromHijri(1447,12,30,'jafari')` = 2026-06-15; `fromHijri(1447,1,30,'umm-al-qura')` = 2025-07-25; `fromHijri(1447,2,30,'umm-al-qura')` = null.

### Marja (`marja/index.js`)
`MARJAS` is 13 entries. `listMarjas()` and `getMarja()` return copies with the preset copied. `isValidMarjaId` checks the id set. All 12 real marjas share `calendar:'jafari'`, `calendarDayOffset:0`, `maghribDelayMinutes:0`, `fiqh:'shia'`. Only `method` differs:

| id | ar | office | method |
|---|---|---|---|
| sistani | السيد علي السيستاني | النجف الأشرف | Jafari |
| khamenei | السيد علي الخامنئي | طهران | Tehran |
| sadr | السيد محمد الصدر (رض) | النجف (مقلدوه) | Jafari |
| makarem | الشيخ ناصر مكارم الشيرازي | قم | Jafari |
| wahid | الشيخ حسين وحيد الخراساني | قم | Tehran |
| safi | الشيخ لطف الله صافي الگلپايگاني (رض) | قم | Tehran |
| shubairi | السيد موسى شبيري زنجاني | قم | Tehran |
| bashir-najafi | الشيخ بشير النجفي | النجف | Jafari |
| hakim | السيد محمد سعيد الحكيم (رض) | النجف | Jafari |
| fayyadh | الشيخ محمد إسحاق الفياض | النجف | Jafari |
| modarresi | السيد محمد تقي المدرسي | كربلاء | Jafari |
| fadlallah | السيد محمد حسين فضل الله (رض) | بيروت | Jafari |
| custom | إعدادات مخصصة (بدون مرجع محدد) | '' | preset null |

- The English names are in index.js (e.g. "Ayatollah al-Sistani").
- Maghrib-delay history (marja/index.js:225-235): earlier versions used 13-17 min on top of the Jafari angle. This double-delayed maghrib and was flagged by operators, so all presets are now 0. The field is still honoured as an operator iqama delay.

### Location (`location/*`)
- `detectFromTimezone()`:
  - Reads `Intl.DateTimeFormat().resolvedOptions().timeZone`.
  - Looks it up in `TIMEZONES`; a hit returns `{...match, timezone, source:'timezone'}`.
  - A miss, or a null timezone, returns `{...GLOBAL_FALLBACK (Najaf 32.0256,44.3269), timezone, source:'fallback'}`.
- `TIMEZONES`: 58 IANA keys mapping to `{lat,lng,name,nameAr,country}`.
  - Shia-biased choices: Asia/Baghdad -> Najaf, Asia/Kolkata -> Mumbai.
  - Also Tehran, Riyadh, Dubai, Doha, Manama, Kuwait City, Beirut, Damascus, Amman, Muscat, Aden, Jerusalem, Gaza, Hebron, Cairo, Khartoum, Algiers, Tunis, Casablanca, Tripoli, Karachi, Kabul, Baku, Yerevan, Tashkent, Dushanbe, Ashgabat, Almaty, Bishkek, Dhaka, Colombo, Istanbul, London, Paris, Berlin, Rome, Madrid, Moscow, Amsterdam, Brussels, Stockholm, Jakarta, Kuala Lumpur, Singapore, New York, Los Angeles, Chicago, Toronto, Vancouver, Lagos, Nairobi, Johannesburg, Sydney.
- City DB (`cities.js`): `CITIES = [{lat,lng,name,nameAr,country(ISO-2)}]`, about 110 entries grouped by country (Iraq 15, Iran 14, Lebanon 5, Syria 4, Saudi 11, Bahrain 4, Qatar 2, UAE 4, Kuwait 2, Oman/Yemen 3, Jordan/Palestine 5, Egypt 3, Turkey 3, Azerbaijan 2, South Asia 15, Central Asia 3, SE Asia 3, N. Africa 5, Sub-Saharan 2, Europe 10, North America 9, Oceania 2).
  - `approxDistanceKm` is flat-earth: `dLat*111`, `dLng*111*cos(meanLat)`.
  - `nearestCity(lat,lng)` returns `{city:{...}, distanceKm}`, or null on non-finite input. It does a linear scan and always returns a result however far away.
- `validateCoordinates(lat,lng)`:
  - Rejects null, undefined, booleans, objects and arrays.
  - Coerces numeric strings, requires finite values, lat ±90, lng ±180, and rejects exactly (0,0).
  - Returns `{lat,lng}` as numbers.
- Online (all return `[]` or null on any failure and never throw on network errors):
  - `reverseGeocodeNominatim`: GET `https://nominatim.openstreetmap.org/reverse` with `zoom=14`, `accept-language=ar,en`, `addressdetails=1`, UA `Mithnah/1.0 (mosque display)`, timeout 5 s, body cap 64 KB.
    - Name preference: village, hamlet, neighbourhood, suburb, town, city, municipality, county, state, `json.name`.
    - Returns `{name(<=120), components{village,hamlet,neighbourhood,suburb,town,city,county,state,country,countryCode}, source:'nominatim'}`.
  - `nearbyPlacesOverpass`: POST `https://overpass-api.de/api/interpreter`.
    - Query `[out:json][timeout:10]` for nodes with `place` in city|town|village|hamlet|suburb|neighbourhood|isolated_dwelling, within `radiusKm` (default 25) of the point.
    - Timeout 12 s, 1 MB cap, first 40 results sorted by distance.
    - Each result is `{id,name,nameAr,place,lat,lng,distanceKm,rank}`.
  - `searchPlacesNominatim(q, {limit=10})`: GET `/search`, `q.length>=2`, limit clamped 1..20, `dedupe=1`, timeout 8 s, 512 KB cap.
    - Returns `{id,name,displayName(200),lat,lng,type,category,components{country,countryCode,state,region,city,village,neighbourhood}}`.

### Renderer format helpers (`src/renderer/lib/format.js`, tested by renderer.format.test.js)
- `toArabicDigits` maps 0-9 to ٠-٩.
- `hhmmLocal(iso, '24'|'12')` uses the renderer's LOCAL timezone, zero-padded. In 12-hour mode it appends ' ص' or ' م'.
- `formatClock(dateOrIso, fmt)` returns `{time, suffix}`, or `''` on an invalid date.
- `formatCountdown(targetIso, nowMs)` is clamped at 0:
  - h>0: "H ساعة و M دقيقة"
  - m>0: "M دقيقة و S ثانية"
  - otherwise "S ثانية"
- `PRAYER_NAMES_AR` is fajr الفجر, sunrise الشروق, dhuhr الظهر, asr العصر, maghrib المغرب, isha العشاء, midnight الليل.
- `PRAYER_ICONS` (Material names, no midnight): nights_stay, wb_twilight, light_mode, wb_sunny, dark_mode, bedtime.
- `EVENT_KIND_LABEL_AR`: shahadah شهادة, wiladah ولادة, eid عيد, significant مناسبة.

## Data model & persistence
- Single persisted file `<userData>/prayer-config.json`, flat config shape as in the coerce rules above. Nothing else in scope is persisted.
- The undo stack, the cache and the subscribers are RAM only.
- Backups: `prayer-config.json.corrupt-<Date.now()>.bak` (never pruned). Temp files: `prayer-config.json.<pid>.<hex>.tmp`.
- Migrations: v0->v1 (stamp), v1->v2 (largeText forced on). Version > current throws; load then backs up and resets.
- Static data: methods table, regions, marja presets, hijri calendars and months, cities (about 110), timezones (58), and the Arabic label maps in prayer-times/index.js.

## Interfaces

IPC channels:
- Prayer times (`prayer-times/ipc.js`):
  - `prayer-times:list-methods`, `:list-madhabs`, `:get-config` return raw values (no ok-wrapper).
  - `:set-config` takes a partial and returns `{ok,config}` or `{ok:false,error,code}`; guarded by `requireMainWindow`.
  - `:get-today-and-next(isoNow?)` returns `{ok,data}`.
  - `:get-for-date(isoDate?)` returns `{ok,data}`.
  - `:undo-last` takes no args and returns `{ok,config}` or `{ok:false,error:'لا يوجد تغيير سابق للتراجع عنه'}`; guarded.
  - `:list-undo-stack` returns `{ok,data}`.
- Hijri (`hijri/ipc.js`):
  - `hijri:list-calendars` and `hijri:list-months` return raw arrays.
  - `hijri:today({calendarId,dayOffset})`, `hijri:convert({isoDate,calendarId,dayOffset})` and `hijri:from-hijri({year,month,day,calendarId,dayOffset})` return `{ok,data}` or `{ok:false,error}`. `from-hijri` returns an ISO string or null.
- Location (`location/ipc.js`):
  - `location:detect`, `:get-timezone`, `:nearest-city({lat,lng})`, `:search({q,limit})`, `:nearby-places({lat,lng,radiusKm})`, `:reverse-online({lat,lng})` are all unguarded.
  - `location:set({lat,lng,name,alignMethodToRegion})` is guarded. It rejects a move of more than 50 km from the saved location (haversine, R=6371). The name defaults to 'Custom'. With `alignMethodToRegion===true` it also patches `method` and `fiqh` from the region.
- Marja (`marja/ipc.js`): `marja:list` returns `{ok,data}`; `marja:get` returns `{ok,data:{marjaId}}`; `marja:set({marjaId})` is guarded and applies `{marja:id, ...preset}` via `prayerTimes.setConfig`.

Module call graph:
- lifecycle.js:86-93 registers prayerTimes/hijri/location/marja IPC.
- main/index.js:534 runs `prayerTimes.init(USER_DATA_PATH)`.
- bridge-ipc.js uses `prayerTimes.getConfig/getTodayAndNext` and `hijri.toHijri/today`. `effectiveHijriForEvents` pivots to tomorrow's Hijri date after maghrib when `features.maghribPivot !== false`.
- Renderer entry points: preload.js and renderer/lib/ipc.js. Onboarding calls `setLocation({...alignMethodToRegion:true})` and then `setConfig({onboardingCompleted,...})`.

## Dependencies between modules
- `prayer-times/config` requires `defaults`, `methods` and `../hijri/calendars` (for `isValidCalendarId`). This is a cross-area dependency.
- `defaults` has a duplicated hard-coded `schemaVersion: 2` and hard-codes the feature list (the comment says to keep it in sync with SettingsOverlay.jsx and `KNOWN_FEATURES`).
- `cache` requires `calculator` and `defaults` (for `detectRegion`).
- `index` is the singleton hub and is required by `marja/ipc` and `location/ipc` (each calls `prayerTimes.setConfig`).
- `location/ipc` requires `prayer-times/defaults` directly.
- `location/index` requires `timezone-table` and `cities`.
- All guarded handlers depend on `../frame-guard`.
- `bridge-ipc` and `main/index.js` consume these modules, but both `main/index.js` and `lifecycle.js` require the IPC modules.
- The `renderer.format` test loads the ESM file by regex-stripping `export` and running it in `vm`.

## Defects & bad design

### Correctness
1. **Cache day key uses the UTC date but adhan computes from the local date** (cache.js:352-374; the comment at 353-355 asserts the opposite).
   - From memory, adhan 4.x `PrayerTimes` reads `date.getFullYear()/getMonth()/getDate()` in local time. This is not verified here because the package is not installed.
   - Effect in UTC+3 (the Gulf), from 00:00 to 03:00 local: the key is the previous day, so a hit returns YESTERDAY's times. All prayers are then "passed", and `getTodayAndNext` rolls to `now+1d`, i.e. day D+1's fajr, skipping the real fajr of day D.
   - In UTC-5 the reverse happens: the 19:00-24:00 window poisons the next day with the wrong day's times.
   - Needs a unit test under `TZ=Asia/Baghdad` and `TZ=America/New_York`.
2. **Hijri day rolls at UTC midnight, not local midnight or maghrib** (hijri/index.js:123-131, `timeZone:'UTC'` with `toHijri(new Date())`).
   - In Baghdad, Hijri shows yesterday's date from 00:00 to 03:00 local; in Tehran, until 03:30.
   - bridge-ipc `effectiveHijriForEvents` also feeds UTC instants.
3. **First-run location setup is probably blocked by the 50 km guard** (location/ipc.js:107-122).
   - The saved default is Najaf, and `OnboardingOverlay.finish` calls `setLocation` (-> `location:set`) before anything else.
   - Any mosque more than 50 km from Najaf (Ahsa, Tehran, ...) gets `{ok:false,'location jump too large'}`. Only `finish`'s catch runs, so onboarding fails.
   - I did not check whether `unwrap` throws on `ok:false`; the likely outcome is an error toast.
   - The guard also blocks a legitimate relocation. The same change is allowed via `prayer-times:set-config`, which has no check at all.
4. **Location validation is bypassable and nullish values become 0.**
   - config.js:68-69 and 196-199 use `finiteOr` with no range check. `Number(null)` is 0, so `location:{lat:null}` becomes lat 0, the exact bug `validateCoordinates` is documented to prevent.
   - `{lat:200}` is accepted, and every tick then throws `BAD_LOCATION`.
   - `prayer-times:set-config` is the unguarded back door to coordinates, and also to `settingsPinHash`.
5. **Unbounded `calendarDayOffset` and `adjustmentsMinutes`** (config.js:87, 103-108).
   - `calendarDayOffset: 1e12` makes `applyOffset` build an Invalid Date, and `Intl.formatToParts` throws `RangeError`. `bridge:get-snapshot` fails on every call. Setting it (e.g. via `set-config`) bricks the Hijri display.
   - Adjustments are unbounded too.
6. **`location:reverse-online` fallback is broken** (location/ipc.js:86-87). `nearestCity` returns `{city,distanceKm}`, but the code reads `near.nameAr || near.name`, which is undefined, so the offline fallback name is always `undefined`.
7. **`clockFormat` default mismatch.** `defaultConfig()` says '12' (defaults.js:330) but `coerce` maps missing or other values to '24' (config.js:101).
   - A fresh install on the first-run path returns the raw default object ('12') and writes '12'.
   - An existing config that lacks the key gets '24', so behaviour depends on the path.
8. **`setConfig` race and phantom undo.**
   - There is no serialization (index.js:173-192). Two concurrent callers (renderer, marja, location, mobile control) both merge onto the same `_config`, so the last save wins and a field can be lost.
   - `_pushUndo` runs before `save`, so a failed save leaves a phantom undo entry.
   - Every call, including no-ops and per-keystroke announcement edits, consumes 1 of the 10 undo slots.
   - `undoLast` restores `settingsPinHash` and `features.settingsPin`/`kioskLock` snapshots, so it can undo a PIN change. The undo handler has no PIN check.
9. **Data loss on transient errors.** config.js:252-258: any read error other than ENOENT (EBUSY/EACCES from antivirus, a future-schema file, oversize) renames the config to `.bak` and silently resets to defaults, which re-triggers onboarding. The `.corrupt-*.bak` backups are never pruned. A future-schema config is treated the same way ("refuse to load" actually means "move aside and reset").
10. **`settingsPinHash` is exposed.** `prayer-times:get-config` (ipc.js:275) returns the full config, including the salted scrypt hash, to the renderer with no guard.
    - `set-config` lets the renderer overwrite the hash (or null it).
    - The PIN is effectively a UI-only gate here.
11. **Test fragility.**
    - Calculator tests build dates with `Date.UTC(2026,3,18)` and hard-code ISO outputs. In any TZ with a negative offset (CI in the US) the local date is Apr 17 and the tests fail.
    - hijri `today()` test and renderer format tests also depend on the local TZ.
    - Hijri tests run on Node 24 ICU, not Electron 28's ICU.

### Design and duplication
12. **Wrong claim about the Hijri calendar.** The `jafari` and `intl-islamic` entries (calendars.js:29-36, 65-69) claim ICU `islamic` is tabular-civil. My run shows `islamic` != `islamic-civil` on 2026-06-16 (1448/1/1 vs 1447/12/30).
    - Results therefore depend on the ICU/Electron version.
    - `jafari` and `intl-islamic` are functionally identical (same `intlCalendar`, offset 0), so one is redundant and its Arabic text is misleading.
    - A real Shia calendar (moon sighting per marja) is not implemented; only a manual `±N` day offset exists.
13. **Marja presets are 12 copies of the same data.**
    - Only `method` (Jafari vs Tehran) varies; calendar, offset, delay and fiqh are identical.
    - Comments contradict the values: Sistani's "~15 min Maghrib delay" and "islamic-umalqura", Khamenei's "~14 min", but both set delay 0 and calendar 'jafari'.
    - `marja:set` OVERWRITES the operator's chosen method (for example JafariWide for an Ahsa mosque or 'Auto') with Jafari/Tehran, and `fiqh` too.
    - Deceased marjas carry "(رض)". All the marja data is unsourced best effort, so verify it with the owner.
14. **City DB data errors and gaps** (from my own geographic knowledge; unverified, spot-check against a gazetteer):
    - 'Karaj' (cities.js:50) has Tehran's exact coordinates.
    - 'Tyre (Sour)' (:57) has Nabatieh's coordinates 33.377,35.484 (Tyre is about 33.27,35.20).
    - 'Hail' (:79) is 28.40,36.57, which is next to Tabuk (Hail is about 27.5,41.7).
    - 'Kerman' (:53) is 29.11,58.36 (Kerman is about 30.28,57.08).
    - 'Ahvaz' (:49) looks off (about 31.3,48.7).
    - The header says "all provincial capitals" for Iran, but only 14 cities exist.
    - Names in `timezone-table` differ from `cities` for the same place (النجف vs النجف الأشرف). The data is duplicated in two files.
    - `nearestCity` always returns something, even for the Sahara (tested as ">500 km").
15. **Bounding-box regions are too coarse.**
    - The Saudi box (lat 16–32.5, lng 34–56.5) captures Amman, Jerusalem, Gaza and Sinai edges, giving them JafariWide.
    - The Iran box includes Herat and eastern Turkey; the Iraq box includes Khuzestan (Ahvaz -> Jafari instead of Tehran) and eastern Syria.
    - `REGIONS[].fiqh` and `defaultFiqhFor` are constant 'shia', i.e. dead data.
16. **Overpass `rank` is computed but unused** (location/index.js:204-221). The comment promises "place-rank/distance ordering" but the sort is by distance only.
17. **Online location handlers.** `location:search`, `location:nearby-places` and `location:reverse-online` are unguarded (no `requireMainWindow`). They call external services from the main process using raw `https`, outside any shared HTTP wrapper. There is no rate limiting even though Nominatim allows 1 req/s, and no caching.
18. **Timezone model.** The config stores no IANA timezone. Prayer instants are correct UTC, but they are displayed in the machine's local TZ (format.js:10 uses `getHours()`), and adhan's date selection depends on the machine TZ. If the PC clock is not set to the mosque's TZ, everything is wrong. The timezone-table fallback also gives only a coarse city (Asia/Riyadh -> Riyadh, 400+ km from Ahsa).
19. **Dead and stale items.**
    - The `FIELD_LABELS_AR.hijriShift` label (index.js:69) matches no config key; `calendarDayOffset`, `madhab`, `hideAsr/hideIsha` and `imamList` are not diffed.
    - `MADHABS` description "Standard (Shia Jafari...)" mislabels the Asr factor.
    - Stray PIN-hash comment sits above `supportContact` (config.js:122-125).
    - Stale reference "backs up (existing path at line ~177)" and version labels "0.1.6/0.2.x/0.8.x" that conflict.
    - `listCalendars` map spreads `({...c})` oddly.
    - The `PRAYER_ICONS` map has no `midnight` key.
    - `formatClock` returns '' (string) vs an object on success (format.js:24 vs 30-32).
    - Both `main/index.js` and `lifecycle.js` import the IPC modules.
20. **Performance/other.**
    - The cache returns the same mutable object (Dates inside) to every caller.
    - `getTodayAndNext` returns both `Date` objects and `timesIso` (double payload over IPC).
    - A new cache is created per `setConfig`, even for fields that do not affect times (announcement text and similar).
    - `imamList` byte budget uses a `length*4` estimate.

### Test coverage gaps
There are no tests for `cache.js`, `index.js` (setConfig/undo/subscribe), `getTodayAndNext`, `Auto` resolution, JafariWide/QatifShia values, the maghrib delay, shar'i midnight, any IPC file (including the 50 km rule), `reverseGeocode`/`overpass`/`search`, or hijri with `dayOffset` at month boundaries.

## Must-keep vs droppable

Must keep:
- The calculation algorithm and parameters, exactly: `Jafari 16/14/4`, `JafariWide 18/14/4`, `QatifShia 15.5/90min/4`, `Tehran 17.7/14/4.5`.
- The Arabic strings of the method catalog.
- Shar'i midnight = (maghrib + next-day fajr)/2, computed before the delay.
- The post-angle `maghribDelayMinutes` 0..60 and manual adjustments.
- Madhab Shafi/Hanafi.
- `Auto` with the region priority list.
- The polar guard.
- The five-item next-prayer sequence (fajr, sunrise, dhuhr, maghrib, midnight) with roll to tomorrow's fajr and the `>=` rule.
- Config schema, coerce limits and the PIN regex.
- Atomic writes with unique temp names.
- First-run detection.
- Undo-10 with Arabic diff summaries.
- The `occasionOverride` and `maghribPivot` semantics.
- Hijri via Intl with `dayOffset`, `fromHijri` by search, the month names, and the 5 calendar ids (or at least `jafari` and `umm-al-qura`).
- The offline-first city DB plus the timezone fallback to Najaf.
- `validateCoordinates` (strict types, rejects 0,0).
- The marja preset mechanism and the 12 ids, since the stored `marja` id must survive.
- Format helpers (Arabic digits, ص/م, countdown wording).

Droppable or redesign:
- The UTC `dayKey` (fix to local or a tz-aware date).
- `intl-islamic` as a duplicate.
- Region `fiqh` and `defaultFiqhFor`.
- `loadSync` duplicate.
- The `hijriShift` label.
- The 12 near-identical marja presets as code (make them data).
- Overpass `rank` or use it.
- The 50 km guard in its current form (allow when `onboardingCompleted===false`, or confirm in the UI instead).
- The duplicated city and timezone tables (merge).
- The ad-hoc `typeof` guards, in favour of schema validation (add numeric bounds for `calendarDayOffset`, adjustments, lat/lng).
- `.corrupt` backup accumulation.

## What I did not check
- adhan's actual date handling and its Tehran params (package not installed; no calculation run). The 4.4.3 pin is from package.json.
- Real Electron 28 ICU behaviour for `islamic`.
- Renderer consumers beyond Onboarding (SettingsOverlay, Dashboard) and the `remote-server` PIN-gated `/api/location` route.
- `frame-guard` beyond `requireMainWindow`.
- `preload.js` surface and `renderer/lib/ipc.js` `unwrap` semantics.
- Accuracy of the geographic and marja facts (flagged above).
- Whether `shia-content`/`auto-content` depend on the `occasionOverride` and Hijri outputs.
- Performance numbers.

Key paths: /home/ali/work/mithnah/src/main/prayer-times/{calculator,cache,config,defaults,index,ipc,methods}.js; /home/ali/work/mithnah/src/main/hijri/{calendars,index,ipc}.js; /home/ali/work/mithnah/src/main/location/{cities,index,ipc,timezone-table}.js; /home/ali/work/mithnah/src/main/marja/{index,ipc}.js; /home/ali/work/mithnah/src/renderer/lib/format.js; /home/ali/work/mithnah/tests/{prayer-times.calculator,prayer-times.config,hijri,location,cities,marja,renderer.format}.test.js