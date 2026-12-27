/* Mithnah phone page: UI, socket and commands. Protocol: remote/protocol/README.md.
 * Rules this file follows:
 *  - text goes in with textContent only (never innerHTML);
 *  - the #p= pairing fragment is read first, removed at once and never stored (3.1);
 *  - the device token is in localStorage only and travels only inside auth.resume (3.1);
 *  - a socket is opened only when there is an auth message to send as its first frame (3.3);
 *  - close 4401/4403: no automatic reconnect; 4409: reconnect button only; 4503: wait (3.3);
 *  - pushes are applied per topic by rev (2). */
(function () {
  'use strict';
  var C = window.MithnahCore;

  var LS_TOKEN = 'mithnah.deviceToken';
  var LS_NAME = 'mithnah.deviceName';
  var REQUEST_TIMEOUT_MS = 10000;
  var PROBE_TIMEOUT_MS = 4000;
  var LIB_PAGE = 60;

  var PRAYER_AR = { fajr: 'الفجر', sunrise: 'الشروق', dhuhr: 'الظهر', asr: 'العصر', maghrib: 'المغرب', isha: 'العشاء', midnight: 'منتصف الليل' };
  var LIST_PRAYERS = ['fajr', 'sunrise', 'dhuhr', 'maghrib', 'midnight'];   // the five the wall shows; «next» is one of them (no Asr, no Isha)
  var EVENT_KIND_AR = { shahadah: 'شهادة', wiladah: 'ولادة', eid: 'عيد', significant: 'مناسبة' };
  var TRACKER_PRAYER_AR = { fajr: 'الفجر', dhuhr: 'الظهر', jumuah: 'الجمعة', asr: 'العصر', maghrib: 'المغرب', isha: 'العشاء' };

  function $(id) { return document.getElementById(id); }

  // ---------------------------------------------------------------- storage
  function lsGet(k) { try { return window.localStorage.getItem(k); } catch (e) { return null; } }
  function lsSet(k, v) { try { window.localStorage.setItem(k, v); } catch (e) { /* private mode */ } }
  function lsDel(k) { try { window.localStorage.removeItem(k); } catch (e) { /* ignore */ } }

  // ---------------------------------------------------------------- state
  var sock = null;            // current WebSocket
  var authed = false;         // the current socket passed auth
  var authMode = null;        // 'resume' | 'pair'
  var authReplyErr = null;    // last pre-auth error received on this socket
  var closingReason = null;   // from session.closing
  var pending = {};           // id -> {cb, timer}
  var revs = new C.RevTracker();
  var data = { dashboard: null, slideshow: null, tracker: null };
  var skewMs = 0;             // wall clock minus phone clock
  var attempt = 0;            // reconnect attempt counter
  var reconnectTimer = null;
  var probeTimer = null;
  var manualStop = false;     // no automatic reconnect (4409, 4401 after rate limit)
  var currentScreen = null;
  var lastRetryAfter = 0;
  var lostRuns = 0;           // lost-connection waits since the wall last answered: the loss itself, then one per failed retry (not reset by reconnectSoon, which only restarts the delays)
  function lostText() { return lostRuns > 3 ? C.CONN_LOST_LONG : C.CONN_LOST; }

  // ---------------------------------------------------------------- UI helpers
  var toastTimer = null;
  var toastHeld = false;      // the neutral toast that stays until its work is done (holdToast)
  /** Fills `el` with a drawn contact text (ruling 739): a telephone number the rule found is its own tel: link with plain digits, the rest stays text. DOM calls only, never innerHTML. */
  function fillContact(el, text) {
    var parts = C.contactSegments(text);
    for (var i = 0; i < parts.length; i++) {
      if (parts[i].number) {
        var a = document.createElement('a');
        a.href = parts[i].tel;
        a.textContent = parts[i].number;
        if (/\s/.test(parts[i].number)) a.className = 'num';   // a number with spaces: one unit on its line (A1), see fitNumbers
        el.appendChild(a);
      } else el.appendChild(document.createTextNode(parts[i].text));
    }
  }
  /** A1: a telephone number never breaks across lines while it fits one; a longer one gets `long` and wraps. It stays inline (WebKit will not select an atomic box by a drag). Measured, so only in a visible panel. */
  function fitNumbers() {
    var nums = document.querySelectorAll('a.num');
    for (var i = 0; i < nums.length; i++) {
      var a = nums[i], host = a.parentElement;
      a.classList.remove('long');
      if (!host || !host.clientWidth) continue;   // in a hidden panel: not measurable yet
      var cs = window.getComputedStyle(a);   // the 4 px of side padding are taken back by the negative margin: the number itself is the box minus them
      var own = a.getBoundingClientRect().width - (parseFloat(cs.paddingLeft) || 0) - (parseFloat(cs.paddingRight) || 0);
      if (own > host.clientWidth + 1) a.classList.add('long');
    }
  }
  window.addEventListener('resize', fitNumbers);
  /** Fills `el` with the lines of `text` (separated by "\n"), one block each; the support detail line is muted (ruling 559). textContent only. */
  function fillLines(el, text, blocks) {
    var lines = String(text).split('\n');
    if (lines.length === 1 && !blocks) { el.textContent = text; return; }
    el.textContent = '';
    for (var i = 0; i < lines.length; i++) {
      var d = document.createElement('div');
      if (lines[i] === C.SUPPORT_NONE_DETAIL) d.className = 'muted support-none';
      else if (C.isContactLine(lines[i])) d.className = 'support';
      else if (C.isSupportLine(lines[i])) d.className = 'support-none';
      if (d.className === 'support') fillContact(d, lines[i]); else d.textContent = lines[i];
      el.appendChild(d);
    }
  }
  /** `ms`: how long a neutral line stays, when three seconds are too short for its words. */
  function toast(text, isErr, ms) {
    var t = $('toast');
    toastHeld = false;
    fillLines(t, text, isErr);
    if (isErr) {
      // UX-C12: an error stays as long as its words take to read (the wall's rule, UX-D2), or until it is tapped; it says so
      var how = document.createElement('div');
      how.className = 'muted';
      // the copy clause only where a contact line is really there: the «call whoever installed the screen» lines carry no number to copy, and a tap on them hides the message (F8b)
      how.textContent = C.messageHint(text);   // ruling 770: by case; «linked» is decided by the function that makes the link
      t.appendChild(how);
    }
    t.className = 'toast show' + (isErr ? ' err' : '');
    fitNumbers();
    placeToast();
    if (toastTimer) clearTimeout(toastTimer);
    toastTimer = setTimeout(function () { endToast(isErr); }, isErr ? C.errorReadingMs(text) : ms || 3000);
  }
  /** Under the header, which holds «إعادة الاتصال»: the button may come, and the header grow or scroll, while the toast is up. */
  function placeToast() {
    var t = $('toast');
    if (!t.classList.contains('show')) return;
    t.classList.remove('toast--tall');
    t.style.maxHeight = '';
    // a tall header that scrolls with the page (head--flow) may still be in view: the toast goes under what is left of it
    var head = $('head');
    var headBottom = head.classList.contains('head--flow') ? head.getBoundingClientRect().bottom : 0;
    t.style.top = headBottom > 0 ? Math.ceil(headBottom) + 8 + 'px' : '';
    var nav = document.querySelector('.nav');
    if (t.offsetTop + t.offsetHeight <= window.innerHeight - (nav ? nav.offsetHeight : 0) - 8) return;
    t.classList.add('toast--tall');   // too long for its place: it covers the tabs and scrolls inside, still under the header
    var room = window.innerHeight - t.offsetTop - 8;
    if (room < window.innerHeight * 0.4) {   // the header leaves no room to read it: over the header, until it is tapped
      t.style.top = '8px';
      room = window.innerHeight - 16;
    }
    t.style.maxHeight = room + 'px';
  }
  window.addEventListener('scroll', function () { if ($('head').classList.contains('head--flow')) placeToast(); });
  /** The reading time is over. An error whose text somebody is holding selected (to copy the support number) stays up, and is asked again in 5 s (ruling 596). */
  function endToast(isErr) {
    var t = $('toast');
    var sel = window.getSelection && window.getSelection();
    if (isErr && sel && !sel.isCollapsed && sel.anchorNode && t.contains(sel.anchorNode)) {
      toastTimer = setTimeout(function () { endToast(isErr); }, 5000);
      return;
    }
    t.className = 'toast' + (isErr ? ' err' : '');
  }
  // A copy of the support text yields plain digits with no direction mark (ruling 739); the drawn text stays as it is.
  document.addEventListener('copy', function (ev) {
    var sel = window.getSelection && window.getSelection();
    if (!sel || sel.isCollapsed || !ev.clipboardData) return;
    // whenever the selection touches the contact, not only when it starts in it (N7): a selection from the message line into the contact line carries direction marks too
    var touches = false, els = document.querySelectorAll('.support, #set-support');
    for (var k = 0; k < sel.rangeCount && !touches; k++) {
      for (var m = 0; m < els.length; m++) { try { if (sel.getRangeAt(k).intersectsNode(els[m])) { touches = true; break; } } catch (e) { /* ignore */ } }
    }
    if (!touches) return;
    ev.clipboardData.setData('text/plain', C.plainForCopy(sel.toString()));
    ev.preventDefault();
  });
  // Whether the selection was empty when the press began (pointerdown, with touchstart and mousedown for engines without pointer events): the click that follows is judged by it.
  var pressBeganCollapsed = true;
  function notePress() { var s = window.getSelection && window.getSelection(); pressBeganCollapsed = !s || s.isCollapsed; }
  ['pointerdown', 'touchstart', 'mousedown'].forEach(function (n) { $('toast').addEventListener(n, notePress, true); });
  $('toast').addEventListener('click', function (e) {
    var t = $('toast');
    if (t.className.indexOf('err') < 0 || t.className.indexOf('show') < 0) return;
    // Rulings 596, 770, 776 (R1): a tap on the linked number calls and keeps the message; a tap elsewhere hides it, but not the click that ends a selection he has just dragged inside it.
    if (e.target && e.target.closest && e.target.closest('a')) return;
    var sel = window.getSelection && window.getSelection();
    if (pressBeganCollapsed && sel && !sel.isCollapsed && sel.anchorNode && t.contains(sel.anchorNode)) return;
    if (toastTimer) { clearTimeout(toastTimer); toastTimer = null; }
    t.className = 'toast err';
  });
  /** A neutral toast with no timeout, until releaseToast() or any other toast replaces it. */
  function holdToast(text) {
    toast(text, false);
    if (toastTimer) { clearTimeout(toastTimer); toastTimer = null; }
    toastHeld = true;
  }
  function releaseToast() {
    if (!toastHeld) return;
    toastHeld = false;
    $('toast').className = 'toast';
  }

  var applyNavHeight = function () {};   // set by keepRoomForTheTabBar
  var applyHeadHeight = function () {};  // set by keepRoomForTheHeader
  function showScreen(name) {
    currentScreen = name;
    $('screen-pair').hidden = name !== 'pair';
    $('screen-app').hidden = name !== 'app';
    if (name === 'app') { applyNavHeight(); applyHeadHeight(); }   // the bars have a height only now (F10)
  }

  var noNetworkShown = false;   // the «no network» banner is up while the socket may still be alive (F5): the next answer from the wall takes it down
  function setConn(text, bad, showBtn) {
    noNetworkShown = false;
    var c = $('conn');
    c.textContent = text;
    c.className = 'conn' + (bad ? ' bad' : '');
    $('screen-app').classList[bad ? 'add' : 'remove']('off');   // P-8: the controls look as they are
    $('btn-reconnect').hidden = !showBtn;
    applyHeadHeight();
  }

  // Scroll a message into view only when it is not wholly visible with a little room (a status that touches the bottom edge, or by a fraction of a pixel under it, is not seen).
  function bringIntoView(el) {
    if (!el || !el.scrollIntoView) return;
    var r = el.getBoundingClientRect();
    if (r.top < 0 || r.bottom > window.innerHeight - 16) el.scrollIntoView({ block: 'center' });
  }

  function pairStatus(text, isErr) {
    var s = $('pair-status');
    fillLines(s, text);
    s.className = 'status' + (isErr ? ' err' : '');
  }

  // A button ignores taps while its own request is still in flight (a double tap sends once).
  var busy = {};
  function inFlight(key) { return !!(busy[key] && pending[busy[key]]) || !!(cityRun && cityRun.owner === key); }
  // decides: the handler itself ignores the same command again and replaces a different one (cityCmd, whose typed text or numbers may have
  // changed since the tap that is still waiting), so the in-flight check does not stand in front of it.
  function onTap(id, fn, decides) {
    var el = $(id);
    el.addEventListener('click', function () {
      if (!decides && inFlight(id)) return;
      var rid = fn(el);
      if (typeof rid === 'string') busy[id] = rid;
    });
  }

  // The armed state, said for a screen reader (F4). One note for all two-tap buttons, with an owner: a disarm clears only its own sentence (N2).
  var armNoteOwner = null;
  function announceArmed(text, owner) {
    var n = $('arm-note');
    if (!n) return;
    if (text) { n.textContent = text; armNoteOwner = owner; }
    else if (armNoteOwner === owner) { n.textContent = ''; armNoteOwner = null; }
  }
  // After arming, the armed sentence must be in view: at a large font it can sit under the fold of the tab (F4).
  function showArmed(el) { if (el.scrollIntoView) el.scrollIntoView({ block: 'nearest' }); }

  // Two-tap confirm for destructive actions: the first tap arms the button, the second acts. A second tap sooner than C.TWO_TAP_MIN_GAP_MS after arming is ignored (a double tap must not
  // act before the sentence is read; ruling 737) and the button stays armed.
  // `needs`, when given, says whether this tap has something to confirm; when not, it acts at once. Returns the disarm.
  function onTwoTap(id, armedLabel, fn, needs) {
    var el = $(id);
    var label = el.textContent;
    var timer = null;
    var guard = C.tapGuard(C.TWO_TAP_MIN_GAP_MS, true);   // a clock step back must not let the second tap act at once
    function disarm() {
      if (timer) { clearTimeout(timer); timer = null; }
      if (el.classList.contains('armed')) announceArmed('', el);
      el.classList.remove('armed');
      el.textContent = label;
    }
    el.addEventListener('click', function () {
      if (held(el)) return;
      if (el.classList.contains('armed')) {
        if (guard.tooSoon()) return;
        disarm(); fn(el); return;
      }
      if (needs && !needs()) { fn(el); return; }
      el.classList.add('armed');
      el.textContent = armedLabel;
      guard.mark();
      announceArmed(armedLabel, el);
      showArmed(el);
      timer = setTimeout(disarm, C.TWO_TAP_MS);
    });
    el.addEventListener('blur', disarm);
    // a tap elsewhere disarms too: a button taps do not always focus (Safari), so blur alone is not enough
    document.addEventListener('click', function (ev) { if (el.classList.contains('armed') && ev.target !== el && !el.contains(ev.target)) disarm(); });
    return disarm;
  }

  var pairBlockTimer = null;   // set while the wall asked this phone to wait

  // ---------------------------------------------------------------- socket
  function wsUrl() {
    return (window.location.protocol === 'https:' ? 'wss://' : 'ws://') + window.location.host + '/ws';
  }

  function failPending(text) {
    var ids = Object.keys(pending);
    for (var i = 0; i < ids.length; i++) clearTimeout(pending[ids[i]].timer);
    pending = {};
    if (ids.length) renderControls();   // nothing waits any more
    if (ids.length && text) toast(text, true);
  }

  function clearTimers() {
    if (reconnectTimer) { clearTimeout(reconnectTimer); reconnectTimer = null; }
    if (probeTimer) { clearTimeout(probeTimer); probeTimer = null; }
  }

  function detach(ws) {
    if (!ws) return;
    ws.onopen = ws.onmessage = ws.onclose = ws.onerror = null;
    try { ws.close(); } catch (e) { /* ignore */ }
  }

  /** Opens a socket and sends authMsg as its first frame. */
  function openSocket(authMsg) {
    clearTimers();
    detach(sock);
    sock = null;
    authed = false;
    cancelCityRun();   // a retry waiting on the old socket must not go out on the new one
    authReplyErr = null;
    closingReason = null;
    authMode = authMsg.type === 'auth.resume' ? 'resume' : 'pair';
    var ws;
    try { ws = new WebSocket(wsUrl()); } catch (e) { onSocketClosed(null, 1006); return; }
    sock = ws;
    ws.onopen = function () {
      if (ws !== sock) return;
      try { ws.send(JSON.stringify(authMsg)); } catch (e) { /* onclose follows */ }
    };
    ws.onmessage = function (ev) { if (ws === sock) onFrame(ev.data); };
    ws.onclose = function (ev) { if (ws === sock) onSocketClosed(ws, ev.code); };
    ws.onerror = function () { /* onclose carries the outcome */ };
  }

  function resumeNow() {
    var token = lsGet(LS_TOKEN);
    // start() opens the pairing screen itself when there is no token: here this page was paired, and the token is gone: another tab cleared it (the tabs share the storage), or the browser never kept it. Say why, never a silent screen (UX-C21)
    if (!token) { showPair(C.PAIR_UNKNOWN_PHONE); return; }
    manualStop = false;
    setConn(lostRuns > 3 ? C.CONN_LOST_LONG : 'جارٍ الاتصال…', true, false);   // P-2: the advice stays up while the page keeps trying
    openSocket({ v: 1, type: 'auth.resume', id: C.newId('a'), payload: { deviceToken: token } });
  }

  function scheduleReconnect(ms, busyWall) {
    clearTimers();
    lostRuns = busyWall ? 0 : lostRuns + 1;   // a busy wall answered: its address is right
    setConn(busyWall ? C.CONN_BUSY : lostText(), true, false);   // UX-C9, ruling 742: what happened, then the commonest cause; a busy wall gets no Wi-Fi advice
    reconnectTimer = setTimeout(function () { reconnectTimer = null; resumeNow(); }, ms);
  }

  function onSocketClosed(ws, code) {
    var wasAuthed = authed;
    var mode = authMode;
    sock = null;
    authed = false;
    if (probeTimer) { clearTimeout(probeTimer); probeTimer = null; }
    var cutText = 'انقطع الاتصال قبل وصول الرد';
    var betweenRetries = !!(cityRun && cityRun.active && cityRun.timer);   // no request is pending then, so failPending has nothing to say
    cancelCityRun();   // a retry waiting for the city list is not re-sent on the next connection
    failPending(wasAuthed ? cutText : null);
    if (betweenRetries && wasAuthed) toast(cutText, true);   // else the person thinks the city was set

    if (mode === 'pair' && !wasAuthed) {
      // pairing attempt ended: the reply (if any) was already shown
      if (!pairBlockTimer) $('pair-submit').disabled = false;
      if (!authReplyErr) pairStatus('تعذّر الاتصال بالشاشة. تأكّد أنك على نفس الواي فاي ثم حاول مرة أخرى.', true);
      return;
    }

    code = C.effectiveClose(code, closingReason, authReplyErr);  // a lost close frame does not hide the reason already heard
    var action = C.closeAction(code);
    if (action === 'pair') {
      if (code === 4403 || (authReplyErr && authReplyErr.code === 'auth_failed')) {
        lsDel(LS_TOKEN);
        clearWallState();
        showPair(closingReason === 'forgotten'
          ? 'أُلغي إقران هذا الجوال. أقرنه من جديد عند الحاجة.'
          : (code === 4403
            ? 'أُلغي إقران هذا الجوال من الشاشة. أقرنه من جديد.'
            : C.PAIR_UNKNOWN_PHONE));   // UX-C21: true after an eviction, a removal or a reset; a pairing never expires by time
      } else {
        // 4401 for another reason (rate limited, auth timeout): keep the token, no automatic retry
        manualStop = true;
        // UX-C8: always a whole sentence that says what to do (it used to end at «حاول»)
        setConn((authReplyErr && authReplyErr.retryAfterSec)
          ? 'تعذّر الدخول. حاول مرة أخرى بعد ' + C.formatRetry(authReplyErr.retryAfterSec) + '.'
          : 'تعذّر الدخول. اضغط «إعادة الاتصال» للمحاولة مرة أخرى.', true, true);
      }
      return;
    }
    if (action === 'manual') {
      manualStop = true;
      setConn(closingReason === 'evicted'
        ? 'قُطع اتصال هذا الجوال لإفساح المجال لجوال آخر.'
        : 'فُتحت الصفحة من مكان آخر على هذا الجوال.', true, true);
      return;
    }
    if (action === 'wait') {
      var sec = (authReplyErr && authReplyErr.retryAfterSec) || lastRetryAfter || 10;
      lastRetryAfter = sec;
      attempt++;
      scheduleReconnect(Math.max(sec * 1000, C.backoffDelay(attempt - 1)), true);
      return;
    }
    attempt++;
    scheduleReconnect(C.backoffDelay(attempt - 1));
  }

  function reconnectSoon() {
    // network came back or the page became visible
    if (manualStop || currentScreen === 'pair') return;
    if (sock || !lsGet(LS_TOKEN)) return;
    attempt = 0;
    resumeNow();
  }

  // ---------------------------------------------------------------- frames
  function sendRaw(msg) {
    if (!sock || sock.readyState !== 1) return false;
    try { sock.send(JSON.stringify(msg)); return true; } catch (e) { return false; }
  }

  /** Sends a command; cb(msg) gets the direct reply (ack, error or a typed result). */
  function send(type, payload, cb, onTimeout) {
    if (!authed) { toast('لا يوجد اتصال بالشاشة', true); return null; }
    var id = C.newId('c');
    var msg = { v: 1, type: type, id: id, payload: payload || {} };
    if (!sendRaw(msg)) { toast('لا يوجد اتصال بالشاشة', true); return null; }
    var timer = setTimeout(function () {
      if (pending[id]) {
        delete pending[id];
        if (onTimeout) onTimeout();
        toast('لم تصل استجابة من الشاشة', true);
      }
    }, REQUEST_TIMEOUT_MS);
    pending[id] = { cb: cb || null, timer: timer, type: type };
    return id;
  }

  function errorText(m) {
    var p = m.payload;
    var t = p.messageAr || 'حدث خطأ';
    if (p.code === 'rate_limited' && p.retryAfterSec) t += ' (بعد ' + C.formatRetry(p.retryAfterSec) + ')';
    // UX-C11: a message that says "call support" also says whom (the contact the wall's settings hold, from the dashboard)
    if (C.pointsToSupport(p.code)) {
      var who = C.supportLine(data.dashboard ? data.dashboard.supportContact : undefined);
      if (who) t += '\n' + who;
    }
    return t;
  }

  /** A command with the standard reaction: ok text on ack, messageAr on error. */
  function cmd(type, payload, okText, onResult, onTimeout) {
    return send(type, payload, function (m) {
      if (m.type === 'error') {
        if (onResult && onResult(m) === true) return;
        toast(errorText(m), true);
      } else {
        if (okText) toast(okText, false);
        if (onResult) onResult(m);
      }
    }, onTimeout);
  }

  function onFrame(text) {
    var r = C.strictParse(String(text));
    if (!r.ok) return;                       // not a conforming frame: ignore
    var m = C.checkEnvelope(r.value);
    if (!m) return;
    var p = m.payload;
    switch (m.type) {
      case 'auth.paired':
        qrToken = null;
        lsSet(LS_TOKEN, p.deviceToken);
        lsSet(LS_NAME, p.deviceName);
        data.deviceName = p.deviceName;
        onAuthed(p);
        break;
      case 'auth.ok':
        data.deviceName = p.deviceName;
        onAuthed(p);
        break;
      case 'state.snapshot': onSnapshot(m); break;
      case 'state.dashboard':
        if (revs.acceptPush('dashboard', p.epoch, p.rev)) { setDashboard(p.dashboard); renderControls(); }
        break;
      case 'state.slideshow':
        if (revs.acceptPush('slideshow', p.epoch, p.rev)) { data.slideshow = p.slideshow; renderControls(); }
        break;
      case 'state.tracker':
        if (revs.acceptPush('tracker', p.epoch, p.rev)) { data.tracker = p.tracker; renderControls(); }
        break;
      case 'location.decided': onLocationDecided(p); break;
      case 'session.closing':
        closingReason = p.reason;
        break;
      case 'error':
        if (!authed) {
          authReplyErr = p;
          if (authMode === 'pair') onPairError(p);
          break;
        }
        // fall through
      case 'ack':
      case 'library.result':
      case 'location.cities':
      case 'time.synced':
        if (m.re && pending[m.re]) {
          var rec = pending[m.re];
          delete pending[m.re];
          clearTimeout(rec.timer);
          if (rec.cb) rec.cb(m);
        } else if (m.type === 'error') {
          toast(errorText(m), true);
        }
        break;
      default: break;
    }
  }

  function onAuthed(p) {
    authed = true;
    attempt = 0;
    lostRuns = 0;
    manualStop = false;
    if (revs.epoch !== null && revs.epoch !== p.epoch) { revs.reset(); }
    showScreen('app');
    setConn('متصل', false, false);
    $('set-device').textContent = data.deviceName || '—';
    pairStatus('', false);
  }

  function onSnapshot(m) {
    var p = m.payload;
    var take = revs.acceptSnapshot(p.epoch, p.rev);
    if (take.dashboard) setDashboard(p.dashboard);
    if (take.slideshow) data.slideshow = p.slideshow;
    if (take.tracker) data.tracker = p.tracker;
    renderControls();
    if (m.re && pending[m.re]) {
      var rec = pending[m.re];
      delete pending[m.re];
      clearTimeout(rec.timer);
      if (rec.cb) rec.cb(m);
    }
    if (probeTimer) { clearTimeout(probeTimer); probeTimer = null; }
    // The wall answered, so the network is back: the «no network» banner (set by the browser's offline event) must not outlive the proof, when the socket survived the outage (F5).
    if (noNetworkShown && authed) setConn('متصل', false, false);
    // library data may be stale after a reconnect with a new epoch
    if (!lib.loaded && currentTab === 'lib') loadLib(true);
  }

  function clearWallState() {
    data.dashboard = data.slideshow = data.tracker = null;
    revs.reset();
    lib.items = []; lib.total = 0; lib.loaded = false;
  }

  // ---------------------------------------------------------------- pairing screen
  function showPair(message) {
    showScreen('pair');
    clearTimers();
    detach(sock);
    sock = null;
    authed = false;
    cancelCityRun();
    // L2: a back-off countdown ends with the screen it was counting on, or it writes over the fresh one.
    if (pairBlockTimer) { clearInterval(pairBlockTimer); pairBlockTimer = null; }
    $('pair-submit').disabled = false;
    qrToken = null;
    setQrMode(false);
    $('pair-name').value = C.typedDeviceName(lsGet(LS_NAME));
    if (message) {
      pairStatus(message, true);
      // the message that sends the person here (removed, cut off) must not sit under the fold at a large font
      bringIntoView($('pair-status'));
    } else pairStatus('', false);
  }

  function onPairError(p) {
    var t = p.messageAr || 'تعذّر الإقران';
    // Before pairing is done there is no dashboard, so no contact: a message that says to call support gets only the card's line (ruling 558, P2)
    if (C.pointsToSupport(p.code)) t += '\n' + C.supportLine(undefined);
    if (p.code === 'auth_failed' && typeof p.attemptsLeft === 'number') {
      t += ' (المحاولات المتبقية: ' + C.toArabicDigits(p.attemptsLeft) + ')';
    }
    if (p.code === 'pair_expired') { qrToken = null; setQrMode(false); }   // the QR is spent or the screen closed: the code field returns, to type the code instead
    pairStatus(t, true);
    // At a large font the status sits under the fold: the operator taps «إقران» and sees nothing happen. Bring the refusal into view once (not on the
    // per-second countdown below, which must not fight the reader's scrolling).
    bringIntoView($('pair-status'));
    if (p.retryAfterSec) {
      var left = p.retryAfterSec;
      $('pair-submit').disabled = true;
      if (pairBlockTimer) clearInterval(pairBlockTimer);
      pairBlockTimer = setInterval(function () {
        left--;
        if (left <= 0) {
          clearInterval(pairBlockTimer); pairBlockTimer = null;
          $('pair-submit').disabled = false;
          pairStatus('يمكنك المحاولة الآن.', false);
        } else {
          pairStatus(t + ' — المحاولة بعد ' + C.formatRetry(left), true);
        }
      }, 1000);
    }
  }

  // The name the person typed, or '' (ruling 738): there is no fallback to an invented name, because a phone called «هاتف ٤٢٧» fails the operator exactly when he must remove one.
  function pairName() {
    var n = C.sanitizeWallText($('pair-name').value);
    if (!n || !C.hasLetterOrDigit(n)) return '';
    return C.clipCodePoints(n, 40);
  }
  // An empty name is refused here: nothing is sent, so nothing counts toward the wall's pairing limit.
  function refuseEmptyName() {
    pairStatus(C.PAIR_NAME_REQUIRED, true);
    bringIntoView($('pair-status'));
    try { $('pair-name').focus(); } catch (e) { /* ignore */ }
  }

  // UX-C15: the QR route stops on the pairing screen with the name field, and pairs on «إقران». The token waits in memory only.
  var qrToken = null;
  var PAIR_HELP = $('pair-help').textContent;
  var PAIR_HELP_QR = 'اكتب اسماً يعرفه القائم على الشاشة، ثم اضغط الزر أدناه.';
  function setQrMode(on) {
    $('pair-code').hidden = on;
    $('pair-code-label').hidden = on;
    $('pair-help').textContent = on ? PAIR_HELP_QR : PAIR_HELP;
  }

  function startQrPairing(token) {
    showPair();            // also ends any session and any wait of this page, as the QR used to by opening its socket
    qrToken = token;
    setQrMode(true);
  }

  $('pair-form').addEventListener('submit', function (ev) {
    ev.preventDefault();
    if ($('pair-submit').disabled) return;
    if (qrToken) {
      var qrName = pairName();
      if (!qrName) { refuseEmptyName(); return; }
      lsSet(LS_NAME, qrName);
      var token = qrToken;       // kept (in this variable only) until success or pair_expired: a busy, a full wall, a back-off or a dropped socket use nothing, so the next tap sends it again
      $('pair-submit').disabled = true;
      pairStatus('جارٍ إقران الجوال…', false);
      openSocket({ v: 1, type: 'auth.pair', id: C.newId('a'), payload: { method: 'qr', pairToken: token, deviceName: qrName } });
      return;
    }
    var code = C.cleanCode($('pair-code').value);
    if (code.length !== 6) { pairStatus('اكتب الرمز المكوّن من ستة أرقام الظاهر على الشاشة.', true); return; }
    var codeName = pairName();
    if (!codeName) { refuseEmptyName(); return; }
    lsSet(LS_NAME, codeName);
    $('pair-submit').disabled = true;
    pairStatus('جارٍ إقران الجوال…', false);
    openSocket({ v: 1, type: 'auth.pair', id: C.newId('a'), payload: { method: 'code', code: code, deviceName: codeName } });
  });

  // ---------------------------------------------------------------- tabs
  var currentTab = 'home';
  function switchTab(name) {
    if (name !== 'set') cancelCityRun();   // leaving the location screen
    currentTab = name;
    var tabs = ['home', 'ctrl', 'lib', 'set'];
    for (var i = 0; i < tabs.length; i++) {
      $('panel-' + tabs[i]).hidden = tabs[i] !== name;
      $('tab-' + tabs[i]).setAttribute('aria-selected', tabs[i] === name ? 'true' : 'false');
    }
    if (name === 'lib' && !lib.loaded) loadLib(true);
    window.scrollTo(0, 0);
    fitNumbers();
  }
  // The tab bar's height changes with the text size and with a second row of tabs (UX-C7): the page keeps exactly that much room under its content
  (function keepRoomForTheTabBar() {
    var nav = document.querySelector('.nav');
    if (!nav) return;
    // Through the stylesheet's own rules (CSSOM), never a style attribute: the page allows no inline style (page.spec, CSP).
    var sheet = null;
    for (var si = 0; si < document.styleSheets.length && !sheet; si++) if (/app\.css/.test(document.styleSheets[si].href || '')) sheet = document.styleSheets[si];
    if (!sheet) return;
    var rule = sheet.cssRules[sheet.insertRule(':root { --nav-h: 76px; }', sheet.cssRules.length)];
    // A hidden tab bar (the pairing screen) measures 0: that is no height to keep, so the default stays until the bar shows (F10 of the page review); showScreen asks again then.
    var apply = function () {
      var h = Math.ceil(nav.getBoundingClientRect().height);
      if (h > 0) rule.style.setProperty('--nav-h', h + 'px');
    };
    applyNavHeight = apply;
    apply();
    if (window.ResizeObserver) new ResizeObserver(apply).observe(nav);
    window.addEventListener('resize', apply);
  })();
  // P-8 and P-M4: the header with the connection line stays at the top, and the toast goes under it. A header taller than 2/5 of the screen (a long warning at a large text size) scrolls away
  // with the page instead of covering it. --top-h is what stays at the top.
  (function keepRoomForTheHeader() {
    var head = $('head');
    var sheet = null;
    for (var si = 0; si < document.styleSheets.length && !sheet; si++) if (/app\.css/.test(document.styleSheets[si].href || '')) sheet = document.styleSheets[si];
    if (!sheet) return;
    var rule = sheet.cssRules[sheet.insertRule(':root { --top-h: 76px; }', sheet.cssRules.length)];
    var apply = function () {
      var h = Math.ceil(head.getBoundingClientRect().height);
      if (h <= 0) return;
      var flow = h > window.innerHeight * 0.4;
      head.classList[flow ? 'add' : 'remove']('head--flow');
      rule.style.setProperty('--top-h', (flow ? 0 : h) + 'px');
      placeToast();
    };
    applyHeadHeight = apply;
    apply();
    if (window.ResizeObserver) new ResizeObserver(apply).observe(head);
    window.addEventListener('resize', apply);
  })();
  var navBtns = document.querySelectorAll('[data-tab]');
  for (var ni = 0; ni < navBtns.length; ni++) {
    navBtns[ni].addEventListener('click', function (ev) { switchTab(ev.currentTarget.getAttribute('data-tab')); });
  }

  // ---------------------------------------------------------------- home
  function clear(el) { while (el.firstChild) el.removeChild(el.firstChild); }
  function mk(tag, cls, text) {
    var e = document.createElement(tag);
    if (cls) e.className = cls;
    if (text !== undefined) e.textContent = text;
    return e;
  }

  function wallNow() { return Date.now() + skewMs; }

  function setDashboard(d) {
    data.dashboard = d;
    skewMs = d.serverTimeUtcMs - Date.now();
    renderHome();
    renderSettings();
  }

  function hijriText(h) {
    return C.toArabicDigits(h.day) + ' ' + h.monthNameAr + ' ' + C.toArabicDigits(h.year) + ' هـ';
  }

  function renderHome() {
    var d = data.dashboard;
    if (!d) return;
    $('mosque-name').textContent = d.mosque.nameAr || 'مئذنة';
    var pr = d.prayer;
    var next = pr.next;
    $('next-name').textContent = next ? PRAYER_AR[next.name] : '—';
    $('next-time').textContent = next ? C.formatLocal(next.local, d.clockFormat) : '—';
    if (!next) $('next-countdown').textContent = pr.status === 'ok' ? '—' : 'أوقات الصلاة غير متاحة';   // ruling 710 (G46)
    tickCountdown();
    var doubt = C.timeUncertain(d);   // ruling 696: no ticking countdown and no highlight while the wall's time is in doubt

    var warn = $('warn');
    if (d.clockWarning === 'tz_mismatch') { warn.hidden = false; warn.textContent = 'المنطقة الزمنية لجهاز الشاشة تختلف عن موقع المسجد. اضغط للمراجعة.'; }
    else if (d.clockWarning === 'clock_behind') { warn.hidden = false; warn.textContent = C.CLOCK_DOUBT_BANNER; }   // ruling 697
    else warn.hidden = true;

    var ev = $('events-today-list');
    clear(ev);
    $('events-today').hidden = d.eventsToday.length === 0;
    for (var i = 0; i < d.eventsToday.length; i++) {
      var e = d.eventsToday[i];
      var li = mk('li');
      var kind = C.eventKindLabel(EVENT_KIND_AR[e.kind] || 'مناسبة', e.titleAr);
      if (kind) li.appendChild(mk('span', 'when', kind + ': '));
      li.appendChild(mk('span', null, e.titleAr));
      ev.appendChild(li);
    }

    $('hijri-date').textContent = hijriText(d.hijri);
    $('hijri-card').hidden = C.clockUnknown(d);   // rulings 624, 681: no date computed from a time the wall does not know

    var list = $('prayer-list');
    clear(list);
    if (pr.status === 'ok' && pr.times) {
      for (var k = 0; k < LIST_PRAYERS.length; k++) {
        var name = LIST_PRAYERS[k];
        var row = mk('div', 'p' + (!doubt && next && next.name === name ? ' next' : ''));
        row.appendChild(mk('span', null, PRAYER_AR[name]));
        row.appendChild(mk('span', null, C.formatLocal(pr.times[name].local, d.clockFormat)));
        list.appendChild(row);
      }
    } else {
      list.appendChild(mk('div', 'muted', C.prayerNotice(pr, d.clockWarning) || C.PRAYER_UNAVAILABLE));
    }

    var up = $('upcoming-list');
    clear(up);
    $('upcoming').hidden = d.upcoming.length === 0;
    for (var j = 0; j < d.upcoming.length; j++) {
      var u = d.upcoming[j];
      var l2 = mk('li');
      l2.appendChild(mk('div', null, u.titleAr));
      l2.appendChild(mk('div', 'when', C.dayCountText(u.daysAway)));
      up.appendChild(l2);
    }
  }

  function tickCountdown() {
    var d = data.dashboard;
    if (!d || !d.prayer.next) return;
    $('next-countdown').textContent = C.timeUncertain(d) ? C.TIME_UNCERTAIN : C.formatCountdown(d.prayer.next.utcMs - wallNow());
  }
  setInterval(tickCountdown, 1000);

  // UX-C16 (ruling 801): the banner over a doubtful time leads to «ضبط الوقت» and focuses its button, clear of both bars. Nothing is sent: the proposal is the button's own press.
  var timeCardGuard = C.tapGuard(C.TIME_CARD_TAP_GAP_MS, false);   // the banner's tap stamps it: a second tap of the same double tap may land on the button that is now under the finger; a clock step back only ends the guard
  function showTimeCard() {
    switchTab('set');
    timeCardGuard.mark();
    var card = $('time-card'), btn = $('time-sync');
    if (!card || !btn) return;
    var top = $('head'), nav = document.querySelector('.nav');
    var topH = top && !top.classList.contains('head--flow') ? Math.ceil(top.getBoundingClientRect().height) : 0;
    var navH = nav ? Math.ceil(nav.getBoundingClientRect().height) : 0;
    var base = window.pageYOffset || 0;
    var cardAtTop = base + card.getBoundingClientRect().top - topH - 8;                         // the card's top just under the bar
    var buttonShown = base + btn.getBoundingClientRect().bottom + 8 - (window.innerHeight - navH);   // the least scroll that clears the tab bar below the button
    window.scrollTo(0, Math.max(0, Math.max(cardAtTop, buttonShown)));
    try { btn.focus({ preventScroll: true }); } catch (e) { btn.focus(); }
  }
  // Only a doubtful clock (clock_behind) goes to the card: its button proposes the phone's time. A wrong zone is mended in Windows, not by the phone's time, so a tap on that banner only opens the
  // settings tab, as it always did, and leaves the focus where it was.
  onTap('warn', function () {
    var d = data.dashboard;
    if (d && d.clockWarning === 'clock_behind') showTimeCard();
    else switchTab('set');
  });

  // ---------------------------------------------------------------- controls
  function setBtn(id, enabled) { $(id).disabled = !enabled; }
  /** A button or list that waits for its command, or can do no more: marked disabled, not `disabled`, so it keeps the focus. Its taps are ignored by who reads it (held). */
  function hold(id, waiting, off) {
    var el = $(id);
    if (waiting) el.setAttribute('aria-busy', 'true'); else el.removeAttribute('aria-busy');
    el.setAttribute('aria-disabled', waiting || off ? 'true' : 'false');
  }
  function held(el) { return el.getAttribute('aria-disabled') === 'true'; }
  /** Sends a command that holds its controls until the wall answers (or does not). */
  function sendHolding(key, type, payload, onResult) {
    var rid = cmd(type, payload, null, function (m) { var r = onResult && onResult(m); renderControls(); return r; }, renderControls);
    if (rid) busy[key] = rid;
    renderControls();
  }
  function onFontTap(id, step) {
    $(id).addEventListener('click', function (ev) {
      if (!held(ev.currentTarget) && !inFlight('ss-font')) sendHolding('ss-font', 'slideshow.font', { step: step });
    });
  }
  onFontTap('ss-smaller', -1);
  onFontTap('ss-larger', 1);
  $('tr-imam').addEventListener('change', function () {
    var sel = $('tr-imam');
    if (inFlight('tr-imam')) { sel.value = imamSent; return; }
    var name = imamSent = sel.value;
    sendHolding('tr-imam', 'tracker.setImam', { name: name }, function (m) {
      if (m.type !== 'error') { data.dashboard.mosque.imamNameAr = name; return; }   // taken: shown at once, the push follows
      if (m.payload.code !== 'not_found') return;
      toast('هذا الاسم ليس في قائمة الأئمة. اضغط «تحديث» ثم اختر من جديد.', true);
      return true;
    });
  });

  // The page on the wall (ruling 901). Sacred text: each string goes in as it came, never trimmed, cut or changed.
  var pageShown = '';
  function renderPageText(p) {
    var key = p ? JSON.stringify(p) : '';
    if (key === pageShown) return;
    pageShown = key;
    var box = $('ss-text');
    var frame = $('ss-textbox');
    var was = frame.offsetHeight;
    clear(box);
    function put(text, cls) {
      if (!text) return null;
      return box.appendChild(mk('div', cls, text));
    }
    if (p) {
      put(p.heading, 'pagetext__h');
      for (var i = 0; i < p.lines.length; i++) put(p.lines[i]);
      put(p.subtitle, 'pagetext__s');
      var latin = put(p.latin, 'pagetext__s');
      if (latin) { latin.dir = 'ltr'; latin.lang = 'en'; }
    }
    frame.hidden = !box.firstChild;
    if (frame.offsetHeight !== was) textGuard.mark();
  }

  // The imam (ruling 901): one of the wall's list, or none; the phone adds no name. One who is chosen but no longer listed is shown and not offered. Names travel as they came.
  var imamDrawn = '';
  var imamSent = '';
  function renderImam() {
    var m = data.dashboard && data.dashboard.mosque;
    var list = (m && m.imamListAr) || [];
    $('tr-imam-box').hidden = !list.length;
    if (!list.length) return;
    var sel = $('tr-imam');
    var cur = m.imamNameAr;
    var key = JSON.stringify([list, cur]);
    if (key !== imamDrawn) {   // redrawn only on a change: the minute's push must not close an open list
      imamDrawn = key;
      clear(sel);
      var add = function (name, text) {
        var o = sel.appendChild(mk('option', '', text || name));
        o.value = name;
        return o;
      };
      add('', '— اختر الإمام —');
      list.forEach(function (n) { add(n); });
      if (cur && list.indexOf(cur) < 0) add(cur).disabled = true;
    }
    var waiting = inFlight('tr-imam');
    hold('tr-imam', waiting);
    var want = waiting ? imamSent : cur;
    if (sel.value !== want) sel.value = want;
  }

  function renderControls() {
    var s = data.slideshow;
    var has = !!(s && s.active && s.deck);
    $('ss-title').textContent = has ? s.deck.titleAr : 'لا يوجد عرض مفتوح';
    $('ss-page').textContent = has ? 'الصفحة ' + C.toArabicDigits(s.page + 1) + ' من ' + C.toArabicDigits(s.pageCount) + (s.blanked ? ' — الشاشة مخفية' : '') : '';
    $('ss-hint').hidden = has;
    if ($('ss-controls').hidden === has) {                                  // UX-C18: no dead buttons over the prayer card
      $('ss-controls').hidden = !has;
      if (!$('panel-ctrl').hidden) movedGuard.mark();
    }
    renderPageText(has ? s.pageText : null);
    var pct = has ? s.fontPercent : 100;
    var size = C.toArabicDigits(pct) + '٪';
    if ($('ss-font').textContent !== size) $('ss-font').textContent = size;
    hold('ss-smaller', inFlight('ss-font'), pct <= 70);
    hold('ss-larger', inFlight('ss-font'), pct >= 200);
    var ids = ['ss-prev', 'ss-next', 'ss-goto', 'ss-blank', 'ss-close'];
    for (var i = 0; i < ids.length; i++) setBtn(ids[i], has);
    $('ss-goto-input').disabled = !has;
    $('ss-blank').setAttribute('aria-pressed', has && s.blanked ? 'true' : 'false');
    $('ss-blank').textContent = has && s.blanked ? 'إظهار الشاشة' : 'إخفاء الشاشة';

    var t = data.tracker;
    var open = !!(t && t.open);
    var txt = 'مغلقة';   // the heading above it says of what
    if (open) {
      txt = t.phase === 'tasbih' ? 'تسبيح الزهراء' : 'الركعة ' + C.toArabicDigits(t.rakah) + ' من ' + C.toArabicDigits(t.rakahs);
      if (t.displayOnly) txt += ' (عرض فقط)';
    }
    $('tr-status').textContent = txt;
    setBtn('tr-open', !(open && !t.displayOnly));   // open already: nothing to press; from «عرض فقط» it is the way back
    if ($('tr-controls').hidden === open) {                                  // as the dua's: a closed counter shows «فتح» and the rakah choice only
      $('tr-controls').hidden = !open;
      $('tr-close').hidden = !open;
      if (!$('panel-ctrl').hidden) movedGuard.mark();
    }
    renderImam();
    var waiting = inFlight('tr-prayer');
    [].forEach.call(prayerBtns, function (el, i) {
      var key = el.getAttribute('data-prayer');
      var chosen = open && t.prayer === key;
      var hide = key === 'jumuah' && !chosen && !mayBeFriday(data.dashboard);
      if (el.hidden !== hide) { el.hidden = hide; if (open && !$('panel-ctrl').hidden) movedGuard.mark(); }
      el.setAttribute('aria-pressed', chosen ? 'true' : 'false');
      hold(el.id, waiting);
      if (!losesCount(key)) disarmPrayer[i]();
    });
    var rb = document.querySelectorAll('[data-rakahs]');
    for (var r = 0; r < rb.length; r++) {
      rb[r].setAttribute('aria-pressed', t && Number(rb[r].getAttribute('data-rakahs')) === t.rakahs ? 'true' : 'false');
    }
  }

  function rev(topic) { return revs.last[topic]; }

  // As the wall offers it (tracker_overlay.cpp shownPresets): «الجمعة» on the wall's Friday, when the wall has no date, or when it is the one chosen.
  function mayBeFriday(d) {
    if (!d || C.clockUnknown(d)) return true;
    var p = d.prayer.date.split('-');
    return new Date(Date.UTC(+p[0], p[1] - 1, +p[2])).getUTCDay() === 5;
  }
  /** Another prayer sends the count back to the first rakah: with a count to lose it takes two taps, as «إعادة» does. */
  function losesCount(key) {
    var t = data.tracker;
    return !!(t && t.open && t.prayer !== key && (t.rakah > 1 || t.phase === 'tasbih'));
  }
  var prayerBtns = document.querySelectorAll('[data-prayer]');
  var disarmPrayer = [].map.call(prayerBtns, function (btn) {
    var key = btn.getAttribute('data-prayer');
    btn.textContent = TRACKER_PRAYER_AR[key];
    return onTwoTap(btn.id, TRACKER_PRAYER_AR[key] + ': اضغط مرة أخرى', function () {
      var t = data.tracker;
      if (t && t.prayer !== key && !inFlight('tr-prayer')) sendHolding('tr-prayer', 'tracker.selectPrayer', { prayer: key });
    }, function () { return losesCount(key); });
  });

  // The controls can appear or move under a finger (UX-C17, UX-C18): for the length of a double tap after that, a press here does nothing (as ruling 801's time card).
  // A page's text of another height moves only the counter's card.
  var movedGuard = C.tapGuard(C.TIME_CARD_TAP_GAP_MS, false);
  var textGuard = C.tapGuard(C.TIME_CARD_TAP_GAP_MS, false);
  $('panel-ctrl').addEventListener('click', function (ev) {
    if (movedGuard.tooSoon() || (textGuard.tooSoon() && !$('ss-controls').contains(ev.target))) { ev.preventDefault(); ev.stopPropagation(); }
  }, true);

  // P-1: previous and next of the two cards. One guard per button, so «previous» right after «next» is never swallowed; counted from the last tap that was sent.
  // The button is dimmed for the gap and never disabled.
  function onStepTap(id, type) {
    var guard = C.tapGuard(C.NAV_TAP_GAP_MS, false);
    var dim = null;
    onTap(id, function (el) {
      if (guard.tooSoon()) return;
      var rid = cmd(type, {});
      if (!rid) return;
      guard.mark();
      el.setAttribute('aria-busy', 'true');
      if (dim) clearTimeout(dim);
      dim = setTimeout(function () { el.removeAttribute('aria-busy'); }, C.NAV_TAP_GAP_MS);
      return rid;
    });
  }
  onStepTap('ss-prev', 'slideshow.prev');
  onStepTap('ss-next', 'slideshow.next');
  onTap('ss-blank', function () {
    var s = data.slideshow;
    return cmd('slideshow.blank', { on: !(s && s.blanked) });     // explicit, never a blind toggle
  });
  onTap('ss-goto', function () {
    var n = parseInt(C.toAsciiDigits($('ss-goto-input').value).replace(/[^0-9]/g, ''), 10);
    var s = data.slideshow;
    if (!isFinite(n) || n < 1) { toast('اكتب رقم الصفحة', true); return; }
    if (s && n > s.pageCount) n = s.pageCount;
    return cmd('slideshow.goto', { page: n - 1 }, null, function (m) { if (m.type !== 'error') $('ss-goto-input').value = ''; });
  });
  onTwoTap('ss-close', 'اضغط مرة أخرى للإغلاق', function () {
    cmd('slideshow.close', { ifRev: rev('slideshow') });
  });

  onTap('tr-open', function () { return cmd('tracker.open', {}); });
  onStepTap('tr-prev', 'tracker.prev');
  onStepTap('tr-next', 'tracker.next');
  onTwoTap('tr-close', 'اضغط مرة أخرى للإغلاق', function () { cmd('tracker.close', { ifRev: rev('tracker') }); });
  onTwoTap('tr-reset', 'اضغط مرة أخرى للإعادة', function () { cmd('tracker.reset', { ifRev: rev('tracker') }); });
  var rakahBtns = document.querySelectorAll('[data-rakahs]');
  for (var ri = 0; ri < rakahBtns.length; ri++) {
    rakahBtns[ri].addEventListener('click', function (ev) {
      var n = Number(ev.currentTarget.getAttribute('data-rakahs'));
      if (data.tracker && data.tracker.open) cmd('tracker.setRakahs', { rakahs: n });
      else cmd('tracker.open', { rakahs: n });
    });
  }

  // ---------------------------------------------------------------- library
  var lib = { kind: 'dua', query: '', items: [], total: 0, reqId: null, loaded: false };
  var libTimer = null;

  function loadLib(reset) {
    if (!authed) return;
    if (reset) { lib.items = []; lib.total = 0; }
    var q = C.sanitizeWallText($('lib-search').value);
    lib.query = q;
    var offset = lib.items.length;
    var payload = q
      ? { query: C.clipCodePoints(q, 80), kind: lib.kind, offset: offset, limit: LIB_PAGE }
      : { kind: lib.kind, offset: offset, limit: LIB_PAGE };
    var myKind = lib.kind;
    var id = send(q ? 'library.search' : 'library.browse', payload, function (m) {
      if (m.type === 'error') { toast(errorText(m), true); return; }
      if (lib.reqId !== id || lib.kind !== myKind) return;    // superseded by a newer request
      var p = m.payload;
      lib.items = lib.items.concat(p.items);
      lib.total = p.total;
      lib.loaded = true;
      renderLib();
    });
    lib.reqId = id;
    if (reset) renderLib();
    return id;
  }

  function renderLib() {
    var list = $('lib-list');
    clear(list);
    for (var i = 0; i < lib.items.length; i++) {
      var it = lib.items[i];
      var li = mk('li');
      var b = mk('button', 'item');
      b.type = 'button';
      var t = mk('div', 'item__t', it.titleAr);
      if (it.review === 'unreviewed') t.appendChild(mk('span', 'item__b', 'غير مراجع'));
      b.appendChild(t);
      if (it.subtitleAr) b.appendChild(mk('div', 'item__s', it.subtitleAr));
      b.setAttribute('data-deck-id', it.id);
      b.setAttribute('data-deck-kind', it.kind);
      li.appendChild(b);
      list.appendChild(li);
    }
    $('lib-count').textContent = lib.loaded ? ('العدد: ' + C.toArabicDigits(lib.total)) : '';
    $('lib-empty').hidden = !(lib.loaded && lib.items.length === 0);
    $('lib-more').hidden = !(lib.items.length < lib.total);
  }

  $('lib-list').addEventListener('click', function (ev) {
    var b = ev.target;
    while (b && b !== this && !(b.getAttribute && b.getAttribute('data-deck-id'))) b = b.parentNode;
    if (!b || b === this) return;
    if (inFlight('lib')) return;
    var title = b.querySelector('.item__t');
    var name = title ? title.firstChild.nodeValue : '';
    busy.lib = cmd('library.open', { kind: b.getAttribute('data-deck-kind'), id: b.getAttribute('data-deck-id') }, 'فُتح على الشاشة: ' + name, function (m) {
      // UX-C17: on success he goes to the dua's controls, unless he has already gone elsewhere; an error leaves him on the list
      if (m.type === 'error' || currentTab !== 'lib') return;
      switchTab('ctrl');
      $('tab-ctrl').focus();   // the pressed row is hidden now: without this a keyboard or a screen reader starts from the top of the page
      movedGuard.mark();
    });
  });
  onTap('lib-more', function () { return loadLib(false); });
  var tabBtns = document.querySelectorAll('[data-libtab]');
  for (var ti = 0; ti < tabBtns.length; ti++) {
    tabBtns[ti].addEventListener('click', function (ev) {
      lib.kind = ev.currentTarget.getAttribute('data-libtab');
      for (var j = 0; j < tabBtns.length; j++) tabBtns[j].setAttribute('aria-pressed', tabBtns[j] === ev.currentTarget ? 'true' : 'false');
      loadLib(true);
    });
  }
  $('lib-search').addEventListener('input', function () {
    if (libTimer) clearTimeout(libTimer);
    libTimer = setTimeout(function () { loadLib(true); }, 350);
  });

  // ---------------------------------------------------------------- settings
  var annDirty = false;
  var annBoxChosen = false;     // he set the «show» box himself in this draft: editing the text leaves it alone

  function updateAnnCount() {
    // UTF-16 units, as the wall counts them (ruling 442, X1): an emoji is two, so 240 of them would be refused
    $('ann-count').textContent = C.toArabicDigits(C.utf16Length($('ann-text').value)) + ' / ' + C.toArabicDigits(C.ANNOUNCEMENT_MAX_UNITS);
  }

  function renderSettings() {
    var d = data.dashboard;
    if (!d) return;
    $('set-mosque').textContent = d.mosque.nameAr || '—';
    $('set-imam').textContent = d.mosque.imamNameAr || '—';
    $('set-method').textContent = d.method.nameAr;
    $('set-calendar').textContent = d.hijri.calendarNameAr;
    $('set-url').textContent = d.connection.url;
    // a contact that is blank once drawn (only spaces or marks) is no contact: the same words as none (F14)
    var sup = $('set-support');
    sup.textContent = '';
    var supText = d.supportContact ? C.supportContactText(d.supportContact) : '';
    if (supText) fillContact(sup, supText); else sup.textContent = 'لم يُكتب بعد';
    fitNumbers();
    $('set-loc').textContent = d.location.nameAr || (C.toArabicDigits(d.location.lat) + '، ' + C.toArabicDigits(d.location.lng));
    if (!annDirty) {
      $('ann-text').value = d.announcement.text;
      // UX-C1: a wall with no text has nothing to hide, so the box offers to show the next one (ticked); with a text it shows the wall's own choice
      $('ann-enabled').checked = d.announcement.text ? d.announcement.enabled : true;
      updateAnnCount();
    }
    var unknownClock = C.clockUnknown(d);
    var ok = d.hijri.year >= 1356 && d.hijri.year <= 1500 && !unknownClock;
    var hb = document.querySelectorAll('[data-hijri]');
    for (var i = 0; i < hb.length; i++) {
      hb[i].disabled = !ok;
      hb[i].setAttribute('aria-pressed', Number(hb[i].getAttribute('data-hijri')) === d.hijri.correction ? 'true' : 'false');
    }
    $('hj-help').textContent = unknownClock ? C.HIJRI_UNSET_HELP : (ok ? 'لهذا الشهر فقط، ثم يعود تلقائياً.' : 'التصحيح غير متاح لهذه السنة.');
  }

  $('ann-text').addEventListener('input', function () {
    annDirty = true;
    // a new text is for showing: the wall switches an ended notice off, and a text saved under an unticked box would never appear
    if (!annBoxChosen) $('ann-enabled').checked = true;
    var t = $('ann-text');
    if (C.utf16Length(t.value) > C.ANNOUNCEMENT_MAX_UNITS) t.value = C.clipUtf16(t.value, C.ANNOUNCEMENT_MAX_UNITS);
    updateAnnCount();
  });
  $('ann-enabled').addEventListener('change', function () { annDirty = true; annBoxChosen = true; });

  onTap('ann-save', function () {
    var text = C.sanitizeWallText($('ann-text').value);
    if (text && !C.hasLetterOrDigit(text)) { toast('اكتب نصاً يحتوي على حرف أو رقم', true); return; }
    var enabled = text ? $('ann-enabled').checked : false;
    return cmd('announcement.set', { text: text, enabled: enabled }, 'تم حفظ نص الإعلان', function (m) {
      if (m.type !== 'error') { annDirty = false; annBoxChosen = false; }
    });
  });
  onTwoTap('ann-clear', 'اضغط مرة أخرى للمسح', function () {
    cmd('announcement.set', { text: '', enabled: false }, 'تم مسح الإعلان', function (m) {
      if (m.type !== 'error') { annDirty = false; annBoxChosen = false; $('ann-text').value = ''; updateAnnCount(); $('ann-enabled').checked = true; }
    });
  });

  var hjBtns = document.querySelectorAll('[data-hijri]');
  for (var hi = 0; hi < hjBtns.length; hi++) {
    hjBtns[hi].addEventListener('click', function (ev) {
      var d = data.dashboard;
      if (!d) return;
      cmd('hijri.correction.set', { delta: Number(ev.currentTarget.getAttribute('data-hijri')), forMonth: { year: d.hijri.year, month: d.hijri.month } }, 'تم تصحيح الشهر الهجري الحالي');
    });
  }

  // location
  var farPending = null;
  function hideFar() { farPending = null; $('far-box').hidden = true; }

  // Rulings 200, 202: setCoords is asked at the screen (ack wall_confirm); «confirm on the screen» stays until location.decided, over a reconnect, or the safety timer. `suppressed`: told no a moment ago.
  var wallWaits = 0;
  var wallWaitTimer = null;
  var WALL_WAIT_MS = 75000;   // the wall gives up after 60 s
  function showWallWait() {
    $('wall-box').hidden = wallWaits <= 0;
    clearTimeout(wallWaitTimer);
    if (wallWaits > 0) {
      wallWaitTimer = setTimeout(function () {
        wallWaits = 0;
        showWallWait();
        toast('لم يصل ردّ من الشاشة. انظر إلى الشاشة.', true);
      }, WALL_WAIT_MS);
    }
  }
  var DECIDED_TEXT = {
    confirmed: ['تم تغيير الموقع', false],
    declined: ['رُفض الموقع على الشاشة. لم يتغير شيء.', true],
    expired: ['انتهت المهلة ولم يجب أحد على الشاشة. لم يتغير شيء.', true],
    replaced: ['حلّ محله اقتراح أحدث.', false],
    failed: ['لم تستطع الشاشة حفظ الموقع. حاول مرة أخرى.', true]
  };
  function onLocationDecided(p) {
    if (wallWaits > 0) wallWaits--;
    showWallWait();
    var t = DECIDED_TEXT[p.outcome];
    if (t) toast(t[0], t[1]);
  }

  // Ruling 473: while the wall still reads its city list it answers `busy` with retryAfterSec and no `reason`; only then does the page ask again itself (1-10 s, 5 sends), one run at a time.
  var CITY_BUSY_SENDS = 5;
  var cityRun = null;          // the latest city command from the tap to its final answer: {key, owner, el, sends, timer, active, cancelled, token}
  var cityTokenSeq = 0;
  function isCityBusy(m) {
    var p = m.payload;
    return m.type === 'error' && p.code === 'busy' && typeof p.retryAfterSec === 'number' && isFinite(p.retryAfterSec) && p.reason === undefined;
  }
  function setCityBusyUi(run, on) {
    if (!run.el) return;
    if (on) run.el.setAttribute('aria-busy', 'true'); else run.el.removeAttribute('aria-busy');
  }
  function endCityRun(run) {
    if (run.timer) { clearTimeout(run.timer); run.timer = null; }
    var wasActive = run.active;
    run.active = false;
    if (wasActive) setCityBusyUi(run, false);   // a replaced run's late reply must not strip aria-busy from the run that replaced it
    if (cityRun === run) cityRun = null;
    if (wasActive && run.held) { run.held = false; releaseToast(); }
  }
  function cancelCityRun() {
    if (!cityRun) return;
    var run = cityRun;
    run.cancelled = true;
    endCityRun(run);
  }
  /** type + payload as one command; owner: the id of the button (for inFlight), el: what is shown as busy. Returns the pending id or a token. */
  function cityCmd(type, payload, okText, onResult, owner, el) {
    var key = type + '|' + JSON.stringify(payload);
    if (cityRun && cityRun.active && cityRun.key === key) return cityRun.token;   // the same control again: nothing
    cancelCityRun();                                                                // another one replaces it
    var run = { key: key, owner: owner || null, el: el || null, sends: 0, timer: null, active: true, cancelled: false, held: false, token: 'city-run-' + (++cityTokenSeq) };
    cityRun = run;
    setCityBusyUi(run, true);
    function answered(m) {
      if (run.cancelled) {
        if (isCityBusy(m)) return;   // replaced or left behind by the person: its busy is nobody's news
        if (m.type === 'location.cities') return;   // nor does its list replace the one the person asked for last; a setCity/setCoords result still shows
      } else if (isCityBusy(m) && run.sends < CITY_BUSY_SENDS) {
        if (!toastHeld) { run.held = true; holdToast('جارٍ تجهيز قائمة المدن…'); }
        var wait = Math.min(10, Math.max(1, m.payload.retryAfterSec));
        run.timer = setTimeout(function () { run.timer = null; if (!run.cancelled) attempt(); }, wait * 1000);
        return;
      }
      endCityRun(run);
      if (m.type === 'error') {
        if (onResult && onResult(m) === true) return;
        toast(errorText(m), true);
      } else {
        if (okText) toast(okText, false);
        if (onResult) onResult(m);
      }
    }
    function attempt() {
      run.sends++;
      var rid = send(type, payload, answered, function () { endCityRun(run); });
      if (rid === null) { endCityRun(run); return null; }   // no connection: send() said so
      return rid;
    }
    var first = attempt();
    return first === null ? undefined : first;
  }

  function sendLocation(type, payload, owner, el) {
    var coords = type === 'location.setCoords';
    return cityCmd(type, payload, coords ? null : 'تم تغيير الموقع', function (m) {
      if (m.type !== 'error' && coords) {
        hideFar();
        var o = m.payload.outcome;
        if (o === 'wall_confirm') { wallWaits++; showWallWait(); }
        else if (o === 'suppressed') toast('رُفض الموقع على الشاشة قبل قليل. حاول بعد دقيقة.', true);
        else toast('تم تغيير الموقع', false);   // a wall that saves at once
        return false;
      }
      if (m.type === 'error' && m.payload.code === 'confirm_required') {
        farPending = { type: type, payload: payload };
        $('far-text').textContent = 'الموقع الجديد يبعد ' + C.toArabicDigits(Math.round(m.payload.distanceKm)) + ' كم عن الموقع الحالي. هل تريد تغييره؟';
        $('far-box').hidden = false;
        return true;
      }
      if (m.type !== 'error') hideFar();
      return false;
    }, owner, el);
  }
  onTap('far-yes', function () {
    if (!farPending) return;
    var p = {};
    for (var k in farPending.payload) if (Object.prototype.hasOwnProperty.call(farPending.payload, k)) p[k] = farPending.payload[k];
    p.confirmFar = true;
    var t = farPending.type;
    hideFar();
    return sendLocation(t, p, 'far-yes', $('far-yes'));
  });
  onTap('far-no', hideFar);

  function searchCities() {
    var q = C.sanitizeWallText($('city-q').value);
    if (!q || !C.hasLetterOrDigit(q)) { toast('اكتب اسم المدينة', true); return; }
    return cityCmd('location.searchCities', { query: C.clipCodePoints(q, 60), limit: 20 }, null, function (m) {
      if (m.type === 'error') return false;
      var ul = $('city-list');
      clear(ul);
      var items = m.payload.items;
      $('city-empty').hidden = items.length !== 0;
      for (var i = 0; i < items.length; i++) {
        var c = items[i];
        var li = mk('li');
        var b = mk('button', 'item');
        b.type = 'button';
        b.appendChild(mk('div', 'item__t', c.nameAr));
        var sub = [c.adminAr, c.countryCode].filter(function (x) { return !!x; }).join(' · ');
        if (sub) b.appendChild(mk('div', 'item__s', sub));
        b.setAttribute('data-city-id', String(c.cityId));
        li.appendChild(b);
        ul.appendChild(li);
      }
      return false;
    }, 'city-search', $('city-search'));
  }
  onTap('city-search', searchCities, true);
  $('city-q').addEventListener('keydown', function (ev) { if (ev.key === 'Enter') { ev.preventDefault(); searchCities(); } });
  // UX-C2 (ruling 295): a city result takes a second tap, and the armed result names the city.
  var armedCity = null;
  var armedCityTimer = null;
  var armedCityGuard = C.tapGuard(C.TWO_TAP_MIN_GAP_MS, true);   // as the two-tap buttons: a step back never lets the second tap act at once
  function disarmCity() {
    if (armedCityTimer) { clearTimeout(armedCityTimer); armedCityTimer = null; }
    if (armedCity) {
      announceArmed('', 'city');
      armedCity.classList.remove('armed');
      var q = armedCity.querySelector('.item__ask');
      if (q) armedCity.removeChild(q);
    }
    armedCity = null;
  }
  $('city-list').addEventListener('click', function (ev) {
    var b = ev.target;
    while (b && b !== this && !(b.getAttribute && b.getAttribute('data-city-id'))) b = b.parentNode;
    if (!b || b === this) return;
    if (b.getAttribute('aria-busy') === 'true') return;   // its own request is still waiting: a tap does nothing, it does not arm
    if (armedCity !== b) {
      disarmCity();
      armedCity = b;
      b.classList.add('armed');
      // names the place with its second line (the region and country) when there is one: two cities can carry one name (F4)
      var s = b.querySelector('.item__s');
      var ask = 'اضغط مرة أخرى لتغيير الموقع إلى ' + b.querySelector('.item__t').textContent + (s && s.textContent ? '، ' + s.textContent : '');
      b.appendChild(mk('div', 'item__ask', ask));
      armedCityGuard.mark();
      announceArmed(ask, 'city');
      showArmed(b);
      showArmed(b.querySelector('.item__ask') || b);   // at a very large text size the row is taller than the room left: then its question is what must be seen
      armedCityTimer = setTimeout(disarmCity, C.TWO_TAP_MS);
      return;
    }
    if (armedCityGuard.tooSoon()) return;   // too soon after arming (ruling 737): ignored, still armed
    disarmCity();
    hideFar();
    sendLocation('location.setCity', { cityId: Number(b.getAttribute('data-city-id')) }, null, b);
  });
  document.addEventListener('click', function (ev) { if (armedCity && !$('city-list').contains(ev.target)) disarmCity(); });

  function parseCoord(s) {
    var t = C.toAsciiDigits(s).replace(/[٫،]/g, '.').replace(/\s+/g, '').replace('−', '-');
    if (!/^-?[0-9]+(\.[0-9]+)?$/.test(t)) return NaN;
    return Number(t);
  }
  // "paste anything" (ruling 192): a pin copied from the phone's map app. The numbers land in the two fields below for the person to check,
  // and the wall asks before it keeps them (a name near the point). Parsed offline by core.js, the same rules as the wall's parser.
  var GEO_MESSAGES = {
    'geo.empty': 'الصق الموقع أولاً',
    'geo.too_long': 'النص طويل جداً. انسخ الموقع فقط',
    'geo.short_link': 'هذا رابط مختصر يحتاج إلى الإنترنت. افتحه في الخرائط وانسخ الإحداثيات أو الرابط الكامل',
    'geo.short_plus_code': 'هذا رمز قصير غير كامل. انسخ الرمز الكامل أو الإحداثيات',
    'geo.no_coordinates': 'لم أجد إحداثيات في هذا النص',
    'geo.out_of_range': 'الأرقام خارج حدود خط العرض أو الطول'
  };
  onTap('coord-read', function () {
    var r = C.parseCoordinateText($('coord-paste').value);
    if (r.error) { toast(GEO_MESSAGES[r.error] || GEO_MESSAGES['geo.no_coordinates'], true); return; }
    $('coord-lat').value = String(Math.round(r.lat * 1e6) / 1e6);
    $('coord-lng').value = String(Math.round(r.lng * 1e6) / 1e6);
    toast('قرأت الموقع. راجع الرقمين ثم اضغط «تعيين الموقع»', false);
  });
  $('coord-paste').addEventListener('keydown', function (ev) { if (ev.key === 'Enter') { ev.preventDefault(); $('coord-read').click(); } });

  onTap('coord-save', function () {
    var lat = parseCoord($('coord-lat').value);
    var lng = parseCoord($('coord-lng').value);
    if (!isFinite(lat) || lat < -90 || lat > 90) { toast('خط العرض يجب أن يكون بين -٩٠ و ٩٠', true); return; }
    if (!isFinite(lng) || lng < -180 || lng > 180) { toast('خط الطول يجب أن يكون بين -١٨٠ و ١٨٠', true); return; }
    if (!C.isProposablePoint(lat, lng)) { toast('خط العرض وخط الطول لا يكونان صفراً معاً. اكتب موقع المسجد', true); return; }
    var p = { lat: lat, lng: lng, source: 'manual' };
    var nm = C.sanitizeWallText($('coord-name').value);
    if (nm && C.hasLetterOrDigit(nm)) p.nameAr = C.clipCodePoints(nm, 60);
    hideFar();
    return sendLocation('location.setCoords', p, 'coord-save', $('coord-save'));
  }, true);

  onTap('time-sync', function () {
    if (timeCardGuard.tooSoon()) return;   // the other half of a double tap on the banner: it proposes nothing (ruling 801: the button's own press does)
    return cmd('time.sync', { phoneUtcMs: Date.now() }, null, function (m) {
      if (m.type === 'error') return false;
      var o = m.payload.outcome;
      if (o === 'ignored') toast(C.timeIgnoredText(m.payload.offsetMs), false, C.errorReadingMs(C.timeIgnoredText(m.payload.offsetMs)));
      else if (o === 'wall_confirm') toast('وصل اقتراح الوقت إلى الشاشة. اطلب من القائم على الشاشة أن يوافق عليه.', false);
      else toast('سبق رفض اقتراح الوقت قبل قليل. حاول لاحقاً.', false);
      return false;
    });
  });

  onTwoTap('btn-forget', 'اضغط مرة أخرى لإلغاء الإقران', function () {
    cmd('device.forget', {}, null, function (m) {
      if (m.type !== 'error') { lsDel(LS_TOKEN); }
      return false;
    });
  });

  onTap('btn-refresh', function () { return cmd('state.get', {}, 'تم التحديث'); });
  onTap('btn-reconnect', function () { attempt = 0; manualStop = false; resumeNow(); });

  // ---------------------------------------------------------------- lifecycle
  function probe() {
    // After the page was hidden the socket may be dead without telling us: ask, and drop it if mute.
    if (!authed || !sock) return;
    var ws = sock;
    if (!sendRaw({ v: 1, type: 'state.get', id: C.newId('p'), payload: {} })) return;
    if (probeTimer) clearTimeout(probeTimer);
    probeTimer = setTimeout(function () {
      probeTimer = null;
      if (ws !== sock) return;
      detach(ws);
      onSocketClosed(ws, 1006);
    }, PROBE_TIMEOUT_MS);
  }
  document.addEventListener('visibilitychange', function () {
    if (document.visibilityState !== 'visible') return;
    if (sock && authed) probe(); else reconnectSoon();
  });
  window.addEventListener('online', function () { if (sock && authed) probe(); else reconnectSoon(); });
  window.addEventListener('offline', function () {
    if (currentScreen !== 'app') return;
    setConn('لا توجد شبكة. شغّل الواي فاي وتأكّد أنه نفس واي فاي الشاشة.', true, false);
    noNetworkShown = true;
  });

  // ---------------------------------------------------------------- start
  /** Reads the pairing fragment and removes it from the address bar and history entry at once. */
  function takeFragment() {
    var h = window.location.hash || '';
    if (!h) return null;
    var m = /^#p=([A-Za-z0-9_-]{43})$/.exec(h);
    try { window.history.replaceState(null, '', window.location.pathname); } catch (e) { /* ignore */ }
    return m ? m[1] : null;
  }

  function start() {
    var token = takeFragment();
    $('pair-name').value = C.typedDeviceName(lsGet(LS_NAME));
    updateAnnCount();
    renderControls();
    if (token) { startQrPairing(token); return; }
    if (lsGet(LS_TOKEN)) { showScreen('app'); setConn('جارٍ الاتصال…', true, false); resumeNow(); return; }
    showPair();
  }
  // the QR opened in a page that is already loaded (same document, new fragment)
  window.addEventListener('hashchange', function () {
    var token = takeFragment();
    if (token) startQrPairing(token);
  });
  start();
})();
