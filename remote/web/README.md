# remote/web: the phone page (work order 5B)

Plain HTML, CSS and JavaScript. No build step, no framework, no font, no image, no external request. Arabic, right to left, large touch targets.
The contract is `remote/protocol/README.md` + `remote-protocol.schema.json`; tests are in `tests/e2e`.

| File | What it is | Served at |
|---|---|---|
| `index.html` | the page: pairing screen, and the app with the tabs home, controls, library, settings | `/` |
| `app.css` | the only stylesheet (CSP `style-src 'self'`: no inline style, no `style=`) | `/app.css` |
| `core.js` | pure logic, no DOM: strict JSON (duplicate names, lone surrogates), per-topic rev rule, digits, text cleaning, time formats, reconnect rules | `/core.js` |
| `app.js` | UI, socket, commands | `/app.js` |

`remote/server/CMakeLists.txt` embeds every `*.html *.css *.js` file here under its own name and serves it at `/<name>` (`index.html` at `/`). Asset URLs
carry no query string (the server answers a query string with 400). Size: 153,484 bytes in total (gzip 48,930 bytes; `node tests/e2e/size-report.mjs`); budget 150 KB
(a unit test fails above it).

## Rules the page keeps

- Pairing: reads `#p=<token>` first, removes it with `history.replaceState` at once, sends it only inside `auth.pair`, never stores it. The other
  way is the 6-digit code (Arabic-Indic and Persian digits are converted). The device token goes to `localStorage` only and travels only inside
  `auth.resume`.
- A socket is opened only with an auth message ready to send as its first frame.
- Close codes: 4401 and 4403 show the pairing screen (4401 for another reason than a refused token keeps the token and shows a retry button);
  4409 shows a reconnect button and never reconnects by itself; 4503 waits `retryAfterSec`; anything else reconnects with backoff 1, 2, 4, 8, 16, 30 s.
  Coming back to the page (visibility, `online`) probes the socket with `state.get` and replaces it if it stays silent for 4 s.
- State: pushes are applied per topic by `rev`; a snapshot applies to a topic when `rev >= lastRev`; a new `epoch` resets all three.
- Destructive actions (end slideshow, close/reset tracker, clear announcement, forget this phone) need two taps; close and reset carry `ifRev`.
- Ruling 901, on the controls tab: the text of the page on the wall (`pageText`, each string as it came, `textContent`, never trimmed), the text size, the prayer of the open counter and the imam from the wall's list. «الجمعة» is offered on the wall's Friday, when the wall has no date, or when it is the one chosen. Another prayer takes two taps once the count is past the first rakah. A control that waits for its command is `aria-disabled`, so it keeps the focus.
  Blank always sends an explicit `on`. Navigation does not carry `ifRev` (a double tap must not produce a conflict).
- Text is shown with `textContent` only. Free text is cleaned of the code points WallText refuses (bidi marks, zero-width, controls) and trimmed
  before sending; the wall stays the judge of the rest.
- The announcement is counted and clipped in UTF-16 units (`core.js` `utf16Length`, `clipUtf16`), as the wall's config counts it, not in code points
  (ruling 442, X1; protocol README 2.1; the cases are in `remote/protocol/vectors.json`).
- Where an error message says to call support (`core.js` `SUPPORT_CODES`: today `internal`), `errorText` adds a second line with the contact the wall holds
  (`dashboard.supportContact`; the wall's wording, digits in Eastern Arabic inside an LTR isolate), or says that none is written yet (UX-C11, ruling 442;
  protocol README 4.2). The settings tab shows the same contact in its «الدعم» row. The error toast keeps `white-space: pre-line` for the two lines.
- The point (0, 0) is not sent (`core.js` `isProposablePoint`); the schema refuses it too (ruling 442, X2).
- A pin pasted from the phone's map app (ruling 192): the settings card's paste box reads it with `core.js` `parseCoordinateText` (plain numbers in
  Latin or Arabic digits, hemisphere letters, degrees-minutes-seconds, `geo:` links, map links that carry the point, full plus codes) and fills the two
  coordinate boxes for the person to check before `location.setCoords`. A short link needs the internet and a short plus code lacks its town: both are refused
  with a sentence that says what to copy instead. The rules are those of the wall's `core/geo/coordinate_text.cpp`; `tests/data/coordinate_text_vectors.json`
  holds both parsers to the same answers (`tests/e2e/unit/core.test.mjs` here, `tests/unit/geo` there).
- `location.setCoords` is never saved by the phone alone (phase 7 rulings 200-202, `remote/protocol/README.md` 4.4): after `ack {outcome:"wall_confirm"}` the page shows
  «وافق على تغيير الموقع من الشاشة» (`#wall-box`) and says nothing was changed; only `location.decided` ends it (`confirmed`: «تم تغيير الموقع», `declined`, `expired`,
  `replaced`, `failed`: each with its own sentence). `ack {outcome:"suppressed"}` (a decline less than a minute ago) says to try again later. Waits are counted, so a
  `replaced` for an earlier proposal of this phone does not hide the box of the newer one; a 75 s timer clears a wait whose answer never came. `location.setCity` still changes the city at once (a far one asks `confirm_required` first); its only addition is the `busy` retry below.
- City commands and `busy` (plan 3 of 1.0.2, ruling 473): the wall reads its city list in the background, and until it is ready `location.searchCities`,
  `location.setCity` and `location.setCoords` answer `busy` with `retryAfterSec` and no `reason`. Only for that answer the page asks again by itself,
  after the wall's own wait clamped to 1-10 s, with a neutral toast «جارٍ تجهيز قائمة المدن…» that stays until the answer and the control shown busy
  (`aria-busy`); at most 5 sends in all, then the usual red error. One run at a time: the same command again does nothing, another city command or
  a new search text replaces it, leaving the location screen, a dropped connection or a new pairing socket (a QR opened in the loaded page) ends it (nothing is sent after reconnecting; a drop between two sends says «انقطع الاتصال قبل وصول الرد» in red); an answer that arrives for a run that was replaced or left is ignored when it is a `busy` or a city list, and shown when it is a `setCity`/`setCoords` result (a `wall_confirm` must still reach the person). `busy` with a
  `reason` (`restarting`) or without `retryAfterSec` is not retried. No protocol change. Tests: `tests/e2e/specs/city-busy.spec.mjs` (mock only).
- No geolocation, no wake lock, no `fetch`/XHR, no inline script. ES2015 only (no `?.`, `??`, `async`, modules) so older phone browsers work.
