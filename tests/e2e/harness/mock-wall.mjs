// A strict stand-in for the wall app's remote server, used until (and next to) remote-testhost.
//
// "Strict" means it checks the page against the protocol, not the other way round:
//   - every frame the page sends after auth is validated against $defs/ClientMessage;
//   - every frame this server sends is validated against $defs/ServerMessage;
//   - S8 Host/Origin checks, S9 headers, T2 (GET/HEAD only, no query string);
//   - auth state machine of README 3 (pair token + code, attempts, per-IP limiter, resume,
//     revoke, forget, close codes 4400/4401/4403/4409/4503);
//   - one rev counter per epoch, per-topic last change, ifRev conflicts, direct reply before push (S14).
// Violations are collected in wall.violations; the specs assert it stays empty.
// It models behaviour the page can see. It is NOT the C++ server and proves nothing about it.

import http from 'node:http';
import crypto from 'node:crypto';
import { readFileSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { createRequire } from 'node:module';
import { WebSocketServer } from 'ws';
import Ajv2020 from 'ajv/dist/2020.js';

const here = dirname(fileURLToPath(import.meta.url));
const repo = join(here, '..', '..', '..');
const require = createRequire(import.meta.url);
// remote/protocol/vectors.json: the texts the real server sends for the pairing refusals that need a reason (UX-C3, UX-C4; the C++ server test reads the same file).
const PAIRING_MESSAGES = JSON.parse(readFileSync(join(repo, 'remote', 'protocol', 'vectors.json'), 'utf8')).pairingMessages;

export const CSP = "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' data:; font-src 'self'; connect-src 'self' ws://{host}; base-uri 'none'; form-action 'none'; frame-ancestors 'none'";

const schema = JSON.parse(readFileSync(join(repo, 'remote', 'protocol', 'remote-protocol.schema.json'), 'utf8'));
const ajv = new Ajv2020({ strict: true, allErrors: true, unicodeRegExp: true });
ajv.addSchema(schema);
const validateClient = ajv.getSchema(`${schema.$id}#/$defs/ClientMessage`);
const validateServer = ajv.getSchema(`${schema.$id}#/$defs/ServerMessage`);
const core = require(join(repo, 'remote', 'web', 'core.js'));

const MIME = { '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8' };
const ROUTES = { '/': 'index.html', '/index.html': 'index.html', '/app.js': 'app.js', '/core.js': 'core.js', '/app.css': 'app.css' };

const sha256 = (s) => crypto.createHash('sha256').update(s).digest('hex');
const b64url = (n) => crypto.randomBytes(n).toString('base64url');
const arDigits = (v) => String(v).replace(/[0-9]/g, (d) => '٠١٢٣٤٥٦٧٨٩'[d]);
const fold = (s) => s.normalize('NFD').replace(/[ً-ٰٟ]/g, '').replace(/[أإآ]/g, 'ا').replace(/ى/g, 'ي').replace(/ة/g, 'ه');

function distanceKm(a, b) {
  const R = 6371, rad = Math.PI / 180;
  const dLat = (b.lat - a.lat) * rad, dLng = (b.lng - a.lng) * rad;
  const h = Math.sin(dLat / 2) ** 2 + Math.cos(a.lat * rad) * Math.cos(b.lat * rad) * Math.sin(dLng / 2) ** 2;
  return 2 * R * Math.asin(Math.sqrt(h));
}

const CITIES = [
  { cityId: 109435, nameAr: 'القطيف', nameEn: 'Al Qatif', countryCode: 'SA', adminAr: 'المنطقة الشرقية', lat: 26.5196, lng: 50.0115, tz: 'Asia/Riyadh' },
  { cityId: 109436, nameAr: 'الدمام', nameEn: 'Dammam', countryCode: 'SA', adminAr: 'المنطقة الشرقية', lat: 26.4207, lng: 50.0888, tz: 'Asia/Riyadh' },
  { cityId: 109500, nameAr: 'الرياض', nameEn: 'Riyadh', countryCode: 'SA', adminAr: 'منطقة الرياض', lat: 24.7136, lng: 46.6753, tz: 'Asia/Riyadh' },
  { cityId: 200001, nameAr: 'النجف', nameEn: 'Najaf', countryCode: 'IQ', adminAr: 'محافظة النجف', lat: 32.0, lng: 44.3361, tz: 'Asia/Baghdad' },
  { cityId: 200002, nameAr: 'كربلاء', nameEn: 'Karbala', countryCode: 'IQ', adminAr: 'محافظة كربلاء', lat: 32.616, lng: 44.0249, tz: 'Asia/Baghdad' },
  { cityId: 300001, nameAr: 'نيويورك', nameEn: 'New York', countryCode: 'US', adminAr: 'نيويورك', lat: 40.7128, lng: -74.006, tz: 'America/New_York' },
];

// The same library the real testhost builds (remote/server/testhost/fake_wall.cpp builtInPack): 73 visible duas (more than one
// 60-item page), two ziyarat, one taqib, the tasbih and one custom dua. Pages follow the testhost's 2-lines-per-page paginator.
function buildDecks() {
  const dua = [
    { kind: 'dua', id: 'kumayl', titleAr: 'دُعَاءُ كُمَيْل', subtitleAr: 'مفاتيح الجنان', review: 'reviewed', pages: 12 },
    { kind: 'dua', id: 'tawassul', titleAr: 'دعاء التوسل', subtitleAr: 'مفاتيح الجنان', review: 'unreviewed', pages: 9 },
    { kind: 'dua', id: 'short-one', titleAr: 'دعاء قصير', review: 'reviewed', pages: 2 },
  ];
  for (let i = 1; i <= 70; i++) dua.push({ kind: 'dua', id: `test-dua-${String(i).padStart(3, '0')}`, titleAr: `دعاء تجريبي رقم ${i}`, review: i % 2 === 0 ? 'reviewed' : 'unreviewed', pages: 3 });
  return {
    dua,
    ziyarah: [
      { kind: 'ziyarah', id: 'ashura', titleAr: 'زيارة عاشوراء', subtitleAr: 'مفاتيح الجنان', review: 'reviewed', pages: 16 },
      { kind: 'ziyarah', id: 'warith', titleAr: 'زيارة وارث', review: 'unreviewed', pages: 7 },
    ],
    taqib: [{ kind: 'taqib', id: 'taqib-fajr', titleAr: 'تعقيب صلاة الفجر', review: 'reviewed', pages: 4 }],
    tasbih: [{ kind: 'tasbih', id: 'tasbih-zahra', titleAr: 'تسبيح السيدة الزهراء عليها السلام', subtitleAr: 'علّمها رسول الله ﷺ فاطمة الزهراء عليها السلام', review: 'reviewed', pages: 2 }],
    custom: [{ kind: 'custom', id: 'custom-1733900000000', titleAr: 'دعاء مخصص', review: 'reviewed', pages: 2 }],
  };
}

const deckRef = (d) => { const o = { kind: d.kind, id: d.id, titleAr: d.titleAr }; if (d.subtitleAr) o.subtitleAr = d.subtitleAr; return o; };
const pub = (d) => { const o = { kind: d.kind, id: d.id, titleAr: d.titleAr, review: d.review }; if (d.subtitleAr) o.subtitleAr = d.subtitleAr; return o; };

/** The pages of a deck that content/decks holds, as the wall would cut them: the title slide alone, then its text slides two lines to a page. null: a deck made up for the tests. */
function contentPages(id) {
  const file = join(repo, 'content', 'decks', `${id}.json`);
  if (!existsSync(file)) return null;
  const [first, ...rest] = JSON.parse(readFileSync(file, 'utf8')).slides;
  const title = { heading: first.heading || '', lines: (first.ar || '').split('\n').filter((l) => l.trim()) };
  if (first.subtitle) title.subtitle = first.subtitle;   // both only when there is something to say (a title page)
  if (first.latin) title.latin = first.latin;
  const lines = rest.filter((x) => x.kind === 'text').flatMap((x) => (x.ar || '').split('\n').filter((l) => l.trim()));
  const pages = [title];
  for (let i = 0; i < lines.length; i += 2) pages.push({ heading: '', lines: lines.slice(i, i + 2) });
  return pages;
}

/** core/tracker defaultRakahs: a prayer brings its count. */
const DEFAULT_RAKAHS = { fajr: 2, dhuhr: 4, jumuah: 2, asr: 4, maghrib: 3, isha: 4 };

/** core/config kMaxAnnouncement, counted in UTF-16 units. */
const ANNOUNCEMENT_MAX_UNITS = 240;

/** Decision 6 (phase 7): eight paired phones, no time-based expiry. */
export const MAX_DEVICES = 8;
/** README 3.2: how long the wall shows a pair token and a code, and how long the pairing screen stays open without a pairing. */
const PAIR_SECRET_MS = 120000, PAIR_SCREEN_MS = 600000;

export class MockWall {
  constructor(opts = {}) {
    this.webDir = opts.webDir || join(repo, 'remote', 'web');
    this.port = opts.port || 0;
    this.host = '127.0.0.1';
    this.devices = new Map();        // survives restart() like secrets.json
    this.evicted = [];               // names of the devices a ninth pairing removed (the wall tells the operator which one)
    this._useSeq = 0;                // "recently used" is an order of authentications, never a clock time (protocol 3.2)
    this.violations = [];            // protocol violations seen by the mock (specs assert empty)
    this.commands = [];              // authed commands received: {type, payload}
    this.frames = [];                // every raw frame received
    this.httpRequests = [];          // {method, url}
    this.timeProposals = [];
    this.suppressTime = false;
    // Test switch (rulings 301, 305): every close loses its close frame on the way, as when the wall's kernel reset the connection. What
    // was sent before it (session.closing, the refusal) still arrives; then the TCP connection ends and the page sees 1006, wasClean false.
    this.dropCloseFrame = false;
    this.decks = buildDecks();
    this.location = { nameAr: 'القطيف', lat: 26.5196, lng: 50.0115, cityId: 109435 };
    // what the wall keeps over a restart (its settings and prefs)
    this.imamName = 'الشيخ أحمد';
    this.imamList = ['الشيخ أحمد', 'السيد محمد'];
    this.fontPercent = 100;               // the reading size: 70 to 200 in steps of 15
    this.pageTextOf = null;               // test hook: (slideshow) => pageText, instead of the deck's own text
    this.pendingLoc = null;                // the location.setCoords prompt waiting at the wall (one at most)
    this.locSuppressUntil = new Map();     // deviceId -> ms: quiet period after a decline or expiry (ruling 202)
    this.ipFailures = new Map();
    this._seq = 0;
    this.conns = new Set();
    this._boot();
  }

  _boot() {
    this.epoch = crypto.randomBytes(8).toString('hex');
    this.rev = 1 + Math.floor(Math.random() * 5);      // a new epoch need not continue the old rev
    this.topicRev = { dashboard: this.rev, slideshow: this.rev, tracker: this.rev };
    this.pairing = null;
    this.t0 = Date.now();
    this.dash = null;
    this.slideshow = { active: false, deck: null, page: 0, pageCount: 0, blanked: false };
    this.tracker = { open: false, rakahs: 4, phase: 'rakah', rakah: 1, displayOnly: false, prayer: null };
    this.hijri = { year: 1447, month: 6, day: 20, monthNameAr: 'جمادى الآخرة', calendarNameAr: 'أم القرى', correction: 0, nightOf: false };
    this.announcement = { text: '', enabled: false };
    this.supportContact = '';    // who to call, as the wall's settings hold it (UX-C11); '' = none registered
    this.clockFormat = '12';
    this.clockWarning = 'none';
    this.prayerStatus = 'ok';
    this.countdown = null;       // 1.0.4's dashboard.countdown; null: as a wall without a phone's time (true only with no warning)
    this.prayerReason = null;    // 1.0.4's prayer.reason while unavailable; null: clock_unset under clock_behind, else no_data
    this.prayerDate = '2026-12-12';   // the wall's date: a Saturday; the Friday before it is 2026-12-11
  }

  get url() { return `http://${this.host}:${this.port}/`; }

  // ------------------------------------------------------------ lifecycle
  async start() {
    this.server = http.createServer((req, res) => this._http(req, res));
    this.wss = new WebSocketServer({ noServer: true, maxPayload: 8192 });
    this.server.on('upgrade', (req, socket, head) => this._upgrade(req, socket, head));
    await new Promise((resolve, reject) => {
      this.server.once('error', reject);
      this.server.listen(this.port, this.host, resolve);
    });
    this.port = this.server.address().port;
    return this;
  }

  async stop(reason = 'server_shutdown') {
    for (const c of [...this.conns]) {
      if (c.authed) this._send(c, 'session.closing', { reason });
      this._close(c, 1001);
    }
    await new Promise((r) => this.server.close(r));
    this.server.closeAllConnections?.();
  }

  /** Server restart: same port, same device table, new epoch, pairing closed (secrets are memory only). */
  async restart() {
    await this.stop();
    this._boot();
    await this.start();
  }

  // ------------------------------------------------------------ wall-side controls (what an operator or the app does)
  openPairing() {
    this.pairing = this._newPairing();
    return { token: this.pairing.token, code: this.pairing.code };
  }
  closePairing() { this.pairing = null; }
  /** Time passes for the pairing screen (the real wall's monotonic clock), and its timer runs once, as remote-testhost's clock.advance does. */
  advancePairing(ms) { this.pairingShift = (this.pairingShift || 0) + ms; this._tickPairing(); }
  _pairingNow() { return performance.now() + (this.pairingShift || 0); }
  /** Fresh secrets and a fresh 10 minutes: no previous token (README 3.2). */
  _newPairing() {
    const now = this._pairingNow();
    return { token: b64url(32), tokenUntil: now + PAIR_SECRET_MS, previous: null, closesAt: now + PAIR_SCREEN_MS, ...this._newCode(now) };
  }
  _newCode(now) { return { code: String(crypto.randomInt(0, 1000000)).padStart(6, '0'), codeUntil: now + PAIR_SECRET_MS, attemptsLeft: 5 }; }
  /** The pairing screen's timer (remote/server/pairing.cpp tick): only this rotation keeps the token it replaces, for one more period (ruling 726). */
  _tickPairing() {
    const p = this.pairing, now = this._pairingNow();
    if (!p) return;
    if (now >= p.closesAt) { this.pairing = null; return; }
    if (now >= p.tokenUntil) {
      const until = p.tokenUntil + PAIR_SECRET_MS;
      p.previous = now < until ? { token: p.token, until } : null;
      Object.assign(p, { token: b64url(32), tokenUntil: now + PAIR_SECRET_MS, ...this._newCode(now) });
    } else if (now >= p.codeUntil) Object.assign(p, this._newCode(now));
  }

  revoke(nameOrId) {
    for (const [id, d] of [...this.devices]) {
      if (nameOrId === undefined || id === nameOrId || d.name === nameOrId) {
        this.devices.delete(id);
        for (const c of [...this.conns]) {
          if (c.deviceId === id) { this._send(c, 'session.closing', { reason: 'revoked' }); this._close(c, 4403); }
        }
      }
    }
  }

  /** Change the dashboard (wall settings, clock...) and push it. */
  setDashboard(patch) {
    if (patch.location) this.location = { ...this.location, ...patch.location };
    if (patch.announcement) this.announcement = { ...this.announcement, ...patch.announcement };
    if (patch.hijri) this.hijri = { ...this.hijri, ...patch.hijri };
    for (const k of ['clockFormat', 'clockWarning', 'prayerStatus', 'supportContact', 'eventsEmpty', 'countdown', 'prayerReason', 'prayerDate', 'imamName', 'imamList']) if (patch[k] !== undefined) this[k] = patch[k];
    this._commit('dashboard');
  }

  /**
   * The person at the wall answers the pending location.setCoords prompt (README 4.4, rulings 200-202): 'confirmed' saves the point and pushes the
   * dashboard, 'declined' / 'expired' start the 60 s quiet period of that device, 'failed' reports that the wall could not save it.
   * Returns false when nothing was pending.
   */
  decideLocation(outcome) {
    const pend = this.pendingLoc;
    if (!pend) return false;
    this.pendingLoc = null;
    if (outcome === 'confirmed') {
      this.location = { nameAr: pend.point.nameAr || 'موقع مخصص', lat: pend.point.lat, lng: pend.point.lng, cityId: null };
    } else if (outcome === 'declined' || outcome === 'expired') {
      this.locSuppressUntil.set(pend.deviceId, Date.now() + 60000);
    }
    // the outcome first, then the dashboard it caused, as the real wall does (remote_server.cpp confirmLocationProposal holds the pushes; README 4.4 items 3 and 8, S14)
    this._decided(pend.deviceId, outcome, outcome === 'failed' ? 'internal' : undefined);
    if (outcome === 'confirmed') this._commit('dashboard');
    return true;
  }
  /** Ends the quiet period of every device (a test then asks again without waiting 60 s). */
  endLocationQuietPeriod() { this.locSuppressUntil.clear(); }
  _decided(deviceId, outcome, code) {
    for (const x of this.conns) if (x.authed && !x.closing && x.deviceId === deviceId) this._send(x, 'location.decided', code ? { outcome, code } : { outcome });
  }

  /** The wall (keys or another phone) opens a deck / navigates. */
  wallOpen(kind, id) { this._openDeck(kind, id); this._commit('slideshow'); }
  wallSlideshow(fn) { fn(this.slideshow); this._commit('slideshow'); }
  wallTracker(fn) { fn(this.tracker); this._commit('tracker'); }
  /** The wall's own text size buttons. */
  wallFont(percent) { this.fontPercent = percent; this._commit('slideshow'); }

  /** Test hooks: delay the pushes (the phone then acts on a stale screen), release them later. */
  releasePushes() { this.holdPushes = false; const h = [...new Set(this.held || [])]; this.held = []; for (const t of h) this._push(t); }
  /** Push `topic` with an explicit rev, bypassing the counter (tests the page's per-topic rule). */
  pushTopicAt(topic, rev, payload) {
    for (const c of this.conns) if (c.authed && !c.closing) this._send(c, `state.${topic}`, { epoch: this.epoch, rev, [topic]: payload });
  }
  /** Make every current connection silent: frames are read and ignored (a half-dead socket). */
  muteAll() { for (const c of this.conns) c.muted = true; }
  /** Pretend the wall clock is `ms` ahead of the real one (time.sync tests). */
  setWallClockOffset(ms) { this.wallClockOffset = ms; }

  get authedConnections() { return [...this.conns].filter((c) => c.authed); }

  // ------------------------------------------------------------ http
  _hostOk(req) {
    const h = req.headers.host;
    return h === `${this.host}:${this.port}` || h === `localhost:${this.port}`;
  }

  _http(req, res) {
    this.httpRequests.push({ method: req.method, url: req.url });
    const headers = {
      'Content-Security-Policy': CSP.replace('{host}', req.headers.host), 'X-Content-Type-Options': 'nosniff', 'Referrer-Policy': 'no-referrer',
      'Cache-Control': 'no-store', Connection: 'close',
    };
    const end = (code, body = '', extra = {}) => { res.writeHead(code, { ...headers, 'Content-Type': 'text/plain; charset=utf-8', ...extra }); res.end(body); };
    if (!this._hostOk(req)) return end(421);
    if (req.method !== 'GET' && req.method !== 'HEAD') return end(405, '', { Allow: 'GET, HEAD' });
    if (req.url.includes('?')) return end(400);
    const name = ROUTES[req.url];
    if (!name) return end(404);
    const file = join(this.webDir, name);
    if (!existsSync(file)) return end(404);
    const body = readFileSync(file);
    const ext = name.slice(name.lastIndexOf('.'));
    res.writeHead(200, { ...headers, 'Content-Type': MIME[ext], 'Content-Length': body.length });
    res.end(req.method === 'HEAD' ? undefined : body);
  }

  _upgrade(req, socket, head) {
    const refuse = (line) => { socket.write(`HTTP/1.1 ${line}\r\nConnection: close\r\n\r\n`); socket.destroy(); };
    if (!this._hostOk(req)) return refuse('421 Misdirected Request');
    if (req.url !== '/ws') return refuse('404 Not Found');
    if (req.headers.origin !== `http://${req.headers.host}`) return refuse('403 Forbidden');
    this.wss.handleUpgrade(req, socket, head, (ws) => this._accept(ws, req));
  }

  // ------------------------------------------------------------ connections
  _accept(ws, req) {
    const c = { ws, ip: req.socket.remoteAddress, authed: false, deviceId: null, closing: false, firstAt: Date.now(), lastMsgAt: Date.now() };
    this.conns.add(c);
    c.timer = setTimeout(() => {
      if (!c.authed && !c.closing) { this._failure(c.ip); this._error(c, undefined, 'auth_required', 'انتهت مهلة الدخول'); this._close(c, 4401); }
    }, 5000);
    ws.on('message', (data, isBinary) => {
      if (c.closing) return;
      if (isBinary) return this._close(c, 1003);
      this._onFrame(c, data.toString('utf8'));
    });
    ws.on('close', () => { clearTimeout(c.timer); this.conns.delete(c); c.closing = true; });
    ws.on('error', () => {});
  }

  _close(c, code) {
    if (c.closing) return;
    c.closing = true;
    clearTimeout(c.timer);
    if (this.dropCloseFrame) {
      // end() sends what is queued (session.closing, the error), then a FIN; no close frame. The terminate() below is the backstop.
      try { c.ws._socket.end(); } catch { /* ignore */ }
    } else {
      try { c.ws.close(code); } catch { /* ignore */ }
    }
    setTimeout(() => { try { c.ws.terminate(); } catch { /* ignore */ } }, 1000).unref();
  }

  _send(c, type, payload, re) {
    // test hook `delayNext = { type, ms }`: the next frame of that type is sent that late, once (a slow wall; the person has asked for something else meanwhile)
    if (this.delayNext && this.delayNext.type === type) {
      const d = this.delayNext.ms;
      this.delayNext = null;
      setTimeout(() => this._send(c, type, payload, re), d);
      return;
    }
    if (c.closing && type !== 'session.closing' && type !== 'error') return;
    const msg = { v: 1, type, id: `s${++this._seq}`, payload };
    if (re) msg.re = re;
    if (!validateServer(msg)) this.violations.push({ dir: 'server', type, errors: validateServer.errors.map((e) => `${e.instancePath} ${e.message}`).slice(0, 4) });
    try { c.ws.send(JSON.stringify(msg)); } catch { /* ignore */ }
  }

  _error(c, re, code, messageAr, extra = {}) { this._send(c, 'error', { code, messageAr, ...extra }, re); }

  /**
   * Test hook: while `this.cityBusy.left` > 0 the three city commands answer `busy`, as the wall does while it reads its city list in the
   * background (plan 3 of 1.0.2). `cityBusy = { left, retryAfterSec, reason, delayMs }`: retryAfterSec undefined sends none, reason undefined none,
   * delayMs answers the next busy that long after its command, once (a late busy for a request the page has already replaced); offSchema sends retryAfterSec unvalidated.
   * Counts every busy answer in `cityBusySent`. Returns true when it answered.
   */
  _cityListBusy(c, m) {
    const b = this.cityBusy;
    if (!b || b.left <= 0) return false;
    b.left--;
    this.cityBusySent = (this.cityBusySent || 0) + 1;
    const extra = {};
    if (b.retryAfterSec !== undefined) extra.retryAfterSec = b.retryAfterSec;
    if (b.reason !== undefined) extra.reason = b.reason;
    const answer = () => {
      if (!b.offSchema) return this._error(c, m.id, 'busy', 'الشاشة مشغولة الآن. حاول مرة أخرى بعد قليل.', extra);
      // offSchema: a retryAfterSec the schema forbids (0, a string, a fraction), sent as it is: the page's own clamp is under test, not the wall's
      const msg = { v: 1, type: 'error', id: `s${++this._seq}`, payload: { code: 'busy', messageAr: 'الشاشة مشغولة الآن. حاول مرة أخرى بعد قليل.', ...extra }, re: m.id };
      try { c.ws.send(JSON.stringify(msg)); } catch { /* ignore */ }
    };
    if (b.delayMs) { const d = b.delayMs; delete b.delayMs; setTimeout(answer, d); } else answer();   // only the first busy is late
    return true;
  }

  _failure(ip) {
    const f = this.ipFailures.get(ip) || { n: 0, until: 0 };
    f.n++;
    if (f.n >= 5) f.until = Date.now() + 30000;
    this.ipFailures.set(ip, f);
  }

  // ------------------------------------------------------------ frames
  _onFrame(c, text) {
    this.frames.push(text);
    if (c.muted) return;
    c.lastMsgAt = Date.now();
    if (!c.authed) return this._preauth(c, text);
    return this._postauth(c, text);
  }

  _preauth(c, text) {
    const lim = this.ipFailures.get(c.ip);
    if (lim && lim.until > Date.now()) {
      this._error(c, undefined, 'rate_limited', 'محاولات كثيرة، انتظر قليلًا', { retryAfterSec: Math.ceil((lim.until - Date.now()) / 1000) });
      return this._close(c, 4401);
    }
    const r = core.strictParse(text);
    if (!r.ok) { this._failure(c.ip); this._error(c, undefined, 'bad_json', 'رسالة غير صالحة'); return this._close(c, 4400); }
    const m = r.value;
    if (!m || typeof m !== 'object' || (m.type !== 'auth.pair' && m.type !== 'auth.resume')) {
      this._failure(c.ip); this._error(c, m && m.id, 'auth_required', 'يجب الدخول أولًا'); return this._close(c, 4401);
    }
    if (!validateClient(m)) {
      this.violations.push({ dir: 'client', type: m.type, errors: validateClient.errors.map((e) => `${e.instancePath} ${e.message}`).slice(0, 4) });
      this._failure(c.ip); this._error(c, m.id, 'invalid_payload', 'بيانات غير صالحة'); return this._close(c, 4400);
    }
    if (m.type === 'auth.resume') return this._resume(c, m);
    this._tickPairing();
    return this._pair(c, m);
  }

  _refuse(c, m, code, messageAr, extra = {}, closeCode = 4401, count = true) {
    if (count) this._failure(c.ip);
    this._error(c, m.id, code, messageAr, extra);
    this._close(c, closeCode);
  }

  _resume(c, m) {
    const h = sha256(m.payload.deviceToken);
    const dev = [...this.devices.values()].find((d) => d.tokenHash === h);
    if (!dev) return this._refuse(c, m, 'auth_failed', 'لم يُقبل الإقران. افتح شاشة الإقران في المسجد وحاول مرة أخرى.');
    // Test hook (UX-C8): `authTimeout = { retryAfterSec? }` answers auth.resume as a wall whose login window ran out: close 4401, and retryAfterSec only when given.
    if (this.authTimeout) return this._refuse(c, m, 'auth_required', 'انتهت مهلة الدخول', this.authTimeout.retryAfterSec ? { retryAfterSec: this.authTimeout.retryAfterSec } : {}, 4401, false);
    if (this.failAuthWithFull) return this._refuse(c, m, 'server_full', 'الشاشة ممتلئة بالاتصالات الآن', { retryAfterSec: 2 }, 4503, false);
    this._authed(c, dev);
    this._send(c, 'auth.ok', { deviceId: dev.id, deviceName: dev.name, epoch: this.epoch }, m.id);
    this._sendSnapshot(c);
  }

  _pair(c, m) {
    const p = this.pairing, pl = m.payload;
    // Test hook (ruling 558, P2): `internalOnPair = true` answers the next auth.pair as an unexpected fault does, before any dashboard exists. The real server never does
    // (every pre-auth refusal is another code): this is a guard against a future path, and the page must promise no contact if it ever happens.
    if (this.internalOnPair) { this.internalOnPair = false; return this._refuse(c, m, 'internal', 'حدث خلل في شاشة المسجد. حاول مرة أخرى، وإن تكرّر فاتصل بالدعم.', {}, 4401, false); }
    // Test hook (L1 of the page review): `pairBusy = { retryAfterSec }` answers the next auth.pair with `busy`, which uses nothing on the wall (the token stays valid), as a store fault does.
    if (this.pairBusy) { const b = this.pairBusy; this.pairBusy = null; return this._refuse(c, m, 'busy', 'الشاشة مشغولة الآن. حاول مرة أخرى بعد قليل.', { retryAfterSec: b.retryAfterSec }, 4401, false); }
    if (!p) return this._refuse(c, m, PAIRING_MESSAGES.closed.code, PAIRING_MESSAGES.closed.messageAr, { reason: PAIRING_MESSAGES.closed.reason });
    if (pl.method === 'qr') {
      const accepted = p.previous && this._pairingNow() < p.previous.until ? [p.token, p.previous.token] : [p.token];
      if (!accepted.includes(pl.pairToken)) return this._refuse(c, m, 'pair_expired', 'انتهت صلاحية الصورة أو الرمز. امسح الصورة الظاهرة الآن على الشاشة أو اكتب الرمز الجديد.');
    } else {
      if (pl.code !== p.code) {
        p.attemptsLeft--;
        if (p.attemptsLeft <= 0) {
          Object.assign(p, this._newCode(this._pairingNow()));
          return this._refuse(c, m, 'pair_code_locked', 'أُغلق هذا الرمز بعد محاولات خاطئة. استخدم الرمز الجديد.');
        }
        return this._refuse(c, m, PAIRING_MESSAGES.wrongCode.code, PAIRING_MESSAGES.wrongCode.messageAr, { attemptsLeft: p.attemptsLeft, reason: PAIRING_MESSAGES.wrongCode.reason });
      }
    }
    const token = b64url(32);
    const dev = { id: `d_${crypto.randomBytes(8).toString('hex')}`, name: pl.deviceName, tokenHash: sha256(token) };
    this._evictForNewDevice();   // in the same turn as the new record; nothing is evicted unless the pairing succeeded
    this.devices.set(dev.id, dev);
    this.pairing = this._newPairing();
    this.lastPaired = dev.name;
    this._authed(c, dev);
    this._send(c, 'auth.paired', { deviceId: dev.id, deviceName: dev.name, deviceToken: token, epoch: this.epoch }, m.id);
    this._sendSnapshot(c);
  }

  /** Decision 6: at most MAX_DEVICES paired phones; a ninth evicts the least recently used one (one that is not connected, unless all are). */
  _evictForNewDevice() {
    while (this.devices.size >= MAX_DEVICES) {
      const all = [...this.devices.values()];
      const idle = all.filter((d) => ![...this.conns].some((x) => x.authed && x.deviceId === d.id));
      const pool = idle.length ? idle : all;
      const victim = pool.reduce((a, b) => ((a.useSeq || 0) <= (b.useSeq || 0) ? a : b));
      this.evicted.push(victim.name);
      this.revoke(victim.id);
    }
  }

  _authed(c, dev) {
    dev.useSeq = ++this._useSeq;
    c.authed = true; c.deviceId = dev.id; clearTimeout(c.timer);
    this.ipFailures.delete(c.ip);
    dev.lastSeenAt = Date.now();
    // at most 2 connections per device: replace the oldest
    const mine = [...this.conns].filter((x) => x.authed && x.deviceId === dev.id && x !== c).sort((a, b) => a.firstAt - b.firstAt);
    while (mine.length >= 2) { const o = mine.shift(); this._send(o, 'session.closing', { reason: 'replaced' }); this._close(o, 4409); }
  }

  _postauth(c, text) {
    if (!this.devices.has(c.deviceId)) { this._error(c, undefined, 'token_revoked', 'أُلغي إقران هذا الجوال من شاشة المسجد.'); return this._close(c, 4403); }
    const r = core.strictParse(text);
    if (!r.ok) return this._error(c, undefined, 'bad_json', 'رسالة غير صالحة');
    const m = r.value;
    if (!validateClient(m)) {
      this.violations.push({ dir: 'client', type: m && m.type, errors: (validateClient.errors || []).map((e) => `${e.instancePath} ${e.message}`).slice(0, 4) });
      // `field` as the real server names it: the member of the payload that breaks the schema, joined with dots (README 6)
      const bad = (validateClient.errors || []).find((e) => /^\/payload\/[A-Za-z0-9_/-]+$/.test(e.instancePath));
      const extra = bad ? { field: bad.instancePath.slice('/payload/'.length).replace(/\//g, '.') } : {};
      return this._error(c, m && m.id, 'invalid_payload', 'بيانات غير صالحة', extra);
    }
    if (m.type.startsWith('auth.')) return this._error(c, m.id, 'already_authenticated', 'هذا الجوال مقترن بالفعل.');
    this.commands.push({ type: m.type, payload: m.payload });
    const h = this._handlers[m.type];
    if (!h) return this._error(c, m.id, 'unknown_type', 'أمر غير معروف');
    h.call(this, c, m, m.payload);
  }

  // ------------------------------------------------------------ state
  _dashboard() {
    const t0 = this.t0, H = 3600e3, M = 60e3;
    const local = (ms) => { const d = new Date(ms + 3 * H); return `${String(d.getUTCHours()).padStart(2, '0')}:${String(d.getUTCMinutes()).padStart(2, '0')}`; };
    const pt = (ms) => ({ utcMs: ms, local: local(ms) });
    const times = {
      fajr: pt(t0 - 10 * H), sunrise: pt(t0 - 8 * H), dhuhr: pt(t0 + 83 * M + 10e3),
      asr: pt(t0 + 2.5 * H), maghrib: pt(t0 + 4 * H), isha: pt(t0 + 5.5 * H), midnight: pt(t0 + 11 * H),
    };
    const prayer = this.prayerStatus === 'ok'
      ? { status: 'ok', date: this.prayerDate, times, next: { name: 'dhuhr', ...times.dhuhr } }
      : { status: 'unavailable', date: this.prayerDate, next: null, reason: this.prayerReason || (this.clockWarning === 'clock_behind' ? 'clock_unset' : 'no_data') };
    const countdown = typeof this.countdown === 'boolean' ? this.countdown : this.clockWarning === 'none';
    return {
      mosque: { nameAr: 'مسجد الإمام الحسين عليه السلام', imamNameAr: this.imamName, imamListAr: this.imamList },
      clockFormat: this.clockFormat, tz: 'Asia/Riyadh', serverTimeUtcMs: Date.now(), clockWarning: this.clockWarning, countdown,
      prayer, hijri: this.hijri,
      eventsToday: this.eventsEmpty ? [] : [{ id: 'fatima-zahra-birth', kind: 'wiladah', titleAr: 'ولادة السيدة فاطمة الزهراء عليها السلام' }],
      upcoming: this.eventsEmpty ? [] : [{ id: 'imam-ali-birth', kind: 'wiladah', titleAr: 'ولادة الإمام علي عليه السلام', hijri: { year: 1447, month: 7, day: 13 }, daysAway: 23 }],
      location: this.location,
      method: { id: 'Jafari', nameAr: 'الجعفري (معهد الجيوفيزياء، قم)' },
      announcement: this.announcement,
      supportContact: this.supportContact,
      connection: { url: this.url },
    };
  }

  /** The text of the page on the wall: null with no deck or a blanked wall (remote/server/wire.cpp). */
  _pageText() {
    const s = this.slideshow;
    if (!s.active || s.blanked) return null;
    if (this.pageTextOf) return this.pageTextOf(s);
    const pages = contentPages(s.deck.id);
    if (pages) return pages[s.page % pages.length];
    if (s.page === 0) return { heading: '', lines: [s.deck.titleAr] };
    return { heading: '', lines: [`سطر تجريبي من الصفحة ${arDigits(s.page + 1)}`, 'سطر تجريبي ثان'] };
  }

  _slideshowState() { return { ...this.slideshow, pageText: this._pageText(), fontPercent: this.fontPercent }; }

  _topicPayload(topic) { return topic === 'dashboard' ? this._dashboard() : topic === 'slideshow' ? this._slideshowState() : this[topic]; }

  _sendSnapshot(c, re) {
    this._send(c, 'state.snapshot', {
      epoch: this.epoch, rev: this.rev,
      dashboard: this._dashboard(), slideshow: this._slideshowState(), tracker: this.tracker,
    }, re);
  }

  /** One applied change: rev + 1, remember the topic's rev. Returns the new rev. Push is separate (S14). */
  _bump(topic) { this.rev++; this.topicRev[topic] = this.rev; return this.rev; }

  _push(topic) {
    if (this.holdPushes) { (this.held ||= []).push(topic); return; }
    for (const c of this.conns) if (c.authed && !c.closing) {
      this._send(c, `state.${topic}`, { epoch: this.epoch, rev: this.topicRev[topic], [topic]: this._topicPayload(topic) });
    }
  }

  _commit(topic) { this._bump(topic); this._push(topic); }

  /** Apply a command: mutate -> ack(rev) to the sender -> push to everyone. fn returns false for a no-op. */
  _apply(c, m, topic, fn) {
    const before = JSON.stringify(this[topic] || null);
    fn();
    if (topic !== 'dashboard' && JSON.stringify(this[topic]) === before) { this._send(c, 'ack', {}, m.id); return; }
    const rev = this._bump(topic);
    this._send(c, 'ack', { rev }, m.id);
    this._push(topic);
  }

  _stale(c, m, topic) {
    const p = m.payload;
    if (p.ifRev !== undefined && this.topicRev[topic] > p.ifRev) {
      this._error(c, m.id, 'conflict', 'تغيّر العرض قبل وصول طلبك. راجع الحالة الجديدة ثم حاول مرة أخرى.', { currentRev: this.topicRev[topic] });
      return true;
    }
    return false;
  }

  _needDeck(c, m) {
    if (this.slideshow.active) return false;
    this._error(c, m.id, 'no_deck', 'لا يوجد عرض مفتوح');
    return true;
  }

  _openDeck(kind, id) {
    const d = (this.decks[kind] || []).find((x) => x.id === id);
    if (!d) return false;
    this.slideshow = { active: true, deck: deckRef(d), page: 0, pageCount: d.pages, blanked: false };
    return true;
  }

  _nav(fn) {
    return function (c, m) {
      if (this._needDeck(c, m) || this._stale(c, m, 'slideshow')) return;
      this._apply(c, m, 'slideshow', () => { const s = { ...this.slideshow }; fn(s, m.payload); s.blanked = false; this.slideshow = s; });
    };
  }

  _trackerStep(fn) {
    return function (c, m) {
      if (!this.tracker.open) return this._error(c, m.id, 'tracker_closed', 'متابعة الصلاة مغلقة');
      if (this._stale(c, m, 'tracker')) return;
      this._apply(c, m, 'tracker', () => { const t = { ...this.tracker }; fn(t); this.tracker = t; });
    };
  }

  get _handlers() {
    const T = this;
    return {
      'state.get'(c, m) { T._sendSnapshot(c, m.id); },
      'slideshow.next': T._nav((s) => { s.page = Math.min(s.page + 1, s.pageCount - 1); }),
      'slideshow.prev': T._nav((s) => { s.page = Math.max(s.page - 1, 0); }),
      'slideshow.first': T._nav((s) => { s.page = 0; }),
      'slideshow.last': T._nav((s) => { s.page = s.pageCount - 1; }),
      'slideshow.goto': T._nav((s, p) => { s.page = Math.max(0, Math.min(p.page, s.pageCount - 1)); }),
      'slideshow.blank'(c, m) {
        if (T._needDeck(c, m) || T._stale(c, m, 'slideshow')) return;
        T._apply(c, m, 'slideshow', () => { T.slideshow = { ...T.slideshow, blanked: m.payload.on === undefined ? !T.slideshow.blanked : m.payload.on }; });
      },
      'slideshow.close'(c, m) {
        if (T._needDeck(c, m) || T._stale(c, m, 'slideshow')) return;
        T._apply(c, m, 'slideshow', () => { T.slideshow = { active: false, deck: null, page: 0, pageCount: 0, blanked: false }; });
      },
      'slideshow.font'(c, m, p) {
        if (T._needDeck(c, m)) return;
        const next = p.step === 0 ? 100 : Math.max(70, Math.min(T.fontPercent + 15 * p.step, 200));
        if (next === T.fontPercent) return T._send(c, 'ack', {}, m.id);   // either end: nothing changes
        T.fontPercent = next;
        const rev = T._bump('slideshow');
        T._send(c, 'ack', { rev }, m.id);
        T._push('slideshow');
      },
      'library.browse'(c, m, p) {
        const all = T.decks[p.kind] || [];
        T._send(c, 'library.result', { offset: p.offset, total: all.length, items: all.slice(p.offset, p.offset + p.limit).map(pub) }, m.id);
      },
      'library.search'(c, m, p) {
        const q = fold(p.query);
        const kinds = p.kind ? [p.kind] : Object.keys(T.decks);
        const all = kinds.flatMap((k) => T.decks[k]).filter((d) => fold(d.titleAr).includes(q) || d.id.includes(q));
        T._send(c, 'library.result', { offset: p.offset, total: all.length, items: all.slice(p.offset, p.offset + p.limit).map(pub) }, m.id);
      },
      'library.open'(c, m, p) {
        const d = (T.decks[p.kind] || []).find((x) => x.id === p.id);
        if (!d) return T._error(c, m.id, 'not_found', 'العنصر غير موجود');
        T._apply(c, m, 'slideshow', () => { T._openDeck(p.kind, p.id); });
      },
      'tracker.open'(c, m, p) {
        // opening chooses no prayer (core/tracker openUnchosen)
        T._apply(c, m, 'tracker', () => { T.tracker = { ...T.tracker, open: true, displayOnly: false, ...(T.tracker.open ? {} : { prayer: null }), ...(p.rakahs ? { rakahs: p.rakahs } : {}) }; if (T.tracker.rakah > T.tracker.rakahs) T.tracker.rakah = 1; });
      },
      'tracker.close': T._trackerStep((t) => { t.open = false; t.rakah = 1; t.phase = 'rakah'; }),
      'tracker.reset': T._trackerStep((t) => { t.rakah = 1; t.phase = 'rakah'; }),
      'tracker.next': T._trackerStep((t) => { if (t.phase === 'tasbih') return; if (t.rakah < t.rakahs) t.rakah++; else t.phase = 'tasbih'; }),
      'tracker.prev': T._trackerStep((t) => { if (t.phase === 'tasbih') t.phase = 'rakah'; else if (t.rakah > 1) t.rakah--; }),
      'tracker.setRakahs'(c, m, p) {
        T._apply(c, m, 'tracker', () => {
          if (p.rakahs === T.tracker.rakahs) return;
          const prayer = T.tracker.prayer && DEFAULT_RAKAHS[T.tracker.prayer] === p.rakahs ? T.tracker.prayer : null;
          T.tracker = { ...T.tracker, rakahs: p.rakahs, rakah: 1, phase: 'rakah', prayer };
        });
      },
      'tracker.selectPrayer'(c, m, p) {
        if (!T.tracker.open) return T._error(c, m.id, 'tracker_closed', 'متابعة الصلاة مغلقة');
        // the chosen one again: an ack with no new state, the count stays
        T._apply(c, m, 'tracker', () => { if (T.tracker.prayer !== p.prayer) T.tracker = { ...T.tracker, prayer: p.prayer, rakahs: DEFAULT_RAKAHS[p.prayer], rakah: 1, phase: 'rakah' }; });
      },
      'tracker.setImam'(c, m, p) {
        // Test hook: `imamRefusal = 'busy' | 'internal'` refuses the next save, as a locked or unwritable settings file does.
        if (T.imamRefusal) { const code = T.imamRefusal; T.imamRefusal = null; return T._error(c, m.id, code, code === 'busy' ? 'الشاشة مشغولة الآن. حاول مرة أخرى بعد قليل.' : 'حدث خلل في شاشة المسجد. حاول مرة أخرى، وإن تكرّر فاتصل بالدعم.'); }
        if (p.name !== '' && !T.imamList.includes(p.name)) return T._error(c, m.id, 'not_found', 'العنصر غير موجود');
        if (p.name === T.imamName) return T._send(c, 'ack', {}, m.id);
        T._apply(c, m, 'dashboard', () => { T.imamName = p.name; });
      },
      'announcement.set'(c, m, p) {
        const text = p.text.trim();
        // The wall's own bound (core/config kMaxAnnouncement): 240 UTF-16 units, which JavaScript's length is. The schema, counting code points, let
        // more through; the real server answers invalid_payload with the field (ruling 442, X1; remote/protocol/vectors.json).
        if (text.length > ANNOUNCEMENT_MAX_UNITS) return T._error(c, m.id, 'invalid_payload', 'القيمة المدخلة غير مقبولة. راجعها ثم حاول مرة أخرى.', { field: 'text' });
        // Test hook (UX-C11): `internalNext = true` makes the next announcement.set fail as the wall's catalogue text says an unexpected fault does.
        if (T.internalNext) { T.internalNext = false; return T._error(c, m.id, 'internal', 'حدث خلل في شاشة المسجد. حاول مرة أخرى، وإن تكرّر فاتصل بالدعم.'); }
        T._apply(c, m, 'dashboard', () => { T.announcement = { text, enabled: p.enabled !== undefined ? p.enabled : T.announcement.enabled }; });
      },
      'hijri.correction.set'(c, m, p) {
        if (p.forMonth.year !== T.hijri.year || p.forMonth.month !== T.hijri.month) {
          return T._error(c, m.id, 'conflict', 'تغيّر الشهر الهجري', { currentRev: T.topicRev.dashboard });
        }
        T._apply(c, m, 'dashboard', () => { T.hijri = { ...T.hijri, correction: p.delta }; });
      },
      'location.searchCities'(c, m, p) {
        if (T._cityListBusy(c, m)) return;
        const q = fold(p.query);
        const items = CITIES.filter((x) => fold(x.nameAr).includes(q) || x.nameEn.toLowerCase().includes(p.query.toLowerCase())).slice(0, p.limit);
        T._send(c, 'location.cities', { items }, m.id);
      },
      'location.setCity'(c, m, p) {
        if (T._cityListBusy(c, m)) return;
        const city = CITIES.find((x) => x.cityId === p.cityId);
        if (!city) return T._error(c, m.id, 'not_found', 'المدينة غير موجودة');
        const km = distanceKm(T.location, city);
        if (km > 50 && !p.confirmFar) return T._error(c, m.id, 'confirm_required', `الموقع الجديد يبعد ${arDigits(Math.round(km))} كم — هل أنت متأكد؟`, { distanceKm: Math.round(km * 10) / 10 });
        T._apply(c, m, 'dashboard', () => { T.location = { nameAr: city.nameAr, lat: city.lat, lng: city.lng, cityId: city.cityId }; });
      },
      'location.setCoords'(c, m, p) {
        if (T._cityListBusy(c, m)) return;
        const km = distanceKm(T.location, p);
        if (km > 50 && !p.confirmFar) return T._error(c, m.id, 'confirm_required', `الموقع الجديد يبعد ${arDigits(Math.round(km))} كم — هل أنت متأكد؟`, { distanceKm: Math.round(km * 10) / 10 });
        // never saved by the phone alone: the wall asks first (README 4.4)
        if ((T.locSuppressUntil.get(c.deviceId) || 0) > Date.now()) return T._send(c, 'ack', { outcome: 'suppressed' }, m.id);
        if (T.pendingLoc) T._decided(T.pendingLoc.deviceId, 'replaced');
        T.pendingLoc = { deviceId: c.deviceId, point: { lat: p.lat, lng: p.lng, nameAr: p.nameAr } };
        T._send(c, 'ack', { outcome: 'wall_confirm' }, m.id);
      },
      'time.sync'(c, m, p) {
        const offsetMs = p.phoneUtcMs - (Date.now() + (T.wallClockOffset || 0));
        T.timeProposals.push(p.phoneUtcMs);
        // README 4.3 (ruling 544): under 2 minutes is `ignored` unless the wall's time is in Doubt (`timeDoubt`, a test hook): then it asks (the panel
        // asks whether the time shown is right) or, in the quiet window, is suppressed like any other proposal.
        const small = Math.abs(offsetMs) < 120000;
        const outcome = small && !T.timeDoubt ? 'ignored' : (T.suppressTime ? 'suppressed' : 'wall_confirm');
        T._send(c, 'time.synced', { offsetMs, outcome }, m.id);
      },
      'device.forget'(c, m) {
        T.devices.delete(c.deviceId);
        T._send(c, 'ack', {}, m.id);
        for (const x of [...T.conns]) if (x.deviceId === c.deviceId) { T._send(x, 'session.closing', { reason: 'forgotten' }); T._close(x, 4403); }
      },
    };
  }
}
