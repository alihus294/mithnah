// Records what the phone page's WebSockets did, for the specs that must tell a lost close frame from a wrong behaviour of the page
// (director ruling 302/365, folded in from the removed tests/e2e/diag/revoke-close.spec.mjs).
//
//   const cap = await captureSockets(page);      // BEFORE the first navigation: it installs an init script
//   cap.frames                                   // every frame, both directions, seen by Playwright: {t, ws, dir: 'sent'|'recv', type, id, re, reason}
//   await cap.libraryIdle()                      // waits for the debounced library request armed by the page's last #lib-search input, and its reply
//   cap.pageView()                               // the page's own view: {opened, closes: [{n, code, wasClean, reason}], closing: [{n, revoked}]}
//   await cap.revokeOutcome()                    // {closingRevoked, closeCode, wasClean, ...}: what happened to the socket that was told "revoked"
//   cap.attach(testInfo)                         // the whole capture as an attachment of the test (a failure then carries it)
//
// Frames come from Playwright's passive websocket events; the close events (code, wasClean) exist only inside the page, so a WebSocket subclass in an
// init script records them. The subclass keeps `instanceof WebSocket`, the constants and the page's own handlers intact and its listeners only read.
// Tokens and the pairing code are blanked in everything stored. The pairing code is a "code" member whose value is digits (any digit script) or the
// "code" of an auth.pair frame; error codes such as "auth_failed" stay readable.

const redact = (s) => String(s)
  .replace(/"(deviceToken|pairToken)"\s*:\s*"[^"]*"/g, '"$1":"<redacted>"')
  .replace(/"code"\s*:\s*"[\p{Nd}\s-]+"/gu, '"code":"<redacted>"')
  .replace(/#p=[A-Za-z0-9_-]{43}/g, '#p=<redacted>');

function describeFrame(payload) {
  const text = typeof payload === 'string' ? payload : Buffer.from(payload).toString('latin1');
  let m = null;
  try { m = JSON.parse(text); } catch { /* not JSON: keep the redacted head only */ }
  // an auth.pair frame: whatever its "code" holds is the pairing code
  const clip = redact(m && m.type === 'auth.pair' ? text.replace(/"code"\s*:\s*"[^"]*"/g, '"code":"<redacted>"') : text);
  return {
    type: m && typeof m.type === 'string' ? m.type : null,
    id: m && typeof m.id === 'string' ? m.id : null,
    re: m && typeof m.re === 'string' ? m.re : null,
    reason: m && m.payload && typeof m.payload.reason === 'string' ? m.payload.reason : null,
    head: clip.length > 160 ? `${clip.slice(0, 160)}...[+${clip.length - 160}]` : clip,
  };
}

export async function captureSockets(page) {
  const frames = [];
  let wsCount = 0;
  const t0 = Date.now();

  await page.addInitScript(() => {
    const Native = window.WebSocket;
    const now = () => performance.timeOrigin + performance.now();
    window.__cap = { opened: [], closes: [], closing: [], libInputAt: null };
    // the debounce of remote/web/app.js (#lib-search input -> 350 ms -> library.browse/search) is armed by every input event on the field
    document.addEventListener('input', (e) => { if (e.target && e.target.id === 'lib-search') window.__cap.libInputAt = now(); }, true);
    window.WebSocket = class extends Native {
      constructor(...args) {
        super(...args);
        const n = window.__cap.opened.length;
        window.__cap.opened.push({ n, t: now() });
        this.addEventListener('message', (e) => {
          if (typeof e.data === 'string' && e.data.indexOf('session.closing') !== -1) window.__cap.closing.push({ n, t: now(), revoked: /"reason"\s*:\s*"revoked"/.test(e.data) });
        });
        this.addEventListener('close', (e) => window.__cap.closes.push({ n, t: now(), code: e.code, reason: e.reason, wasClean: e.wasClean }));
      }
    };
  });

  page.on('websocket', (ws) => {
    const n = wsCount++;
    ws.on('framesent', (f) => frames.push({ t: Date.now() - t0, abs: Date.now(), ws: n, dir: 'sent', ...describeFrame(f.payload) }));
    ws.on('framereceived', (f) => frames.push({ t: Date.now() - t0, abs: Date.now(), ws: n, dir: 'recv', ...describeFrame(f.payload) }));
    ws.on('socketerror', (e) => frames.push({ t: Date.now() - t0, abs: Date.now(), ws: n, dir: 'error', type: null, head: String(e).slice(0, 160) }));
  });

  const read = () => page.evaluate(() => window.__cap || { opened: [], closes: [], closing: [], libInputAt: null });

  return {
    frames,

    /**
     * The page's last #lib-search input armed a 350 ms debounce that sends library.browse / library.search. Until 1.0.2 such a frame, sent just
     * after the server's close, made the server reset the TCP connection (the 1006 / wasClean=false seen once in CI; rulings 302, 365). The server
     * now waits for the phone's close frame (rulings 314, 412), so this only keeps the revoke test's timeline unambiguous: wait until a library
     * request was SENT after the last input and its reply (frame with `re` = its id) was RECEIVED.
     */
    async libraryIdle(timeoutMs = 10_000) {
      const deadline = Date.now() + timeoutMs;
      let st = await read();
      if (st.libInputAt === null) throw new Error('libraryIdle: the page never saw an input on #lib-search; nothing to wait for (use it after openDeckViaLibrary)');
      for (;;) {
        st = await read();
        const req = frames.find((f) => f.dir === 'sent' && /^library\.(browse|search)$/.test(f.type || '') && f.abs >= st.libInputAt - 5);
        if (req && frames.some((f) => f.dir === 'recv' && f.re === req.id)) return { sentAtMs: req.t, repliedToId: req.id };
        if (Date.now() > deadline) {
          throw new Error(`libraryIdle: no library request sent after the last #lib-search input (at ${Math.round(st.libInputAt - t0)} ms) and answered within ${timeoutMs} ms`);
        }
        await new Promise((r) => setTimeout(r, 50));
      }
    },

    async pageView() { return read(); },

    /** What happened to the socket that was told session.closing{revoked}: its close code and wasClean as the page saw them. */
    async revokeOutcome() {
      const st = await read();
      const told = st.closing.filter((c) => c.revoked);
      const closeOf = (n) => st.closes.find((c) => c.n === n) || null;
      const first = told.length ? closeOf(told[0].n) : null;
      return {
        closingRevoked: told.length > 0,
        closeCode: first ? first.code : null,
        wasClean: first ? first.wasClean : null,
        socketsOpened: st.opened.length,
        closes: st.closes.map(({ n, code, wasClean, reason }) => ({ n, code, wasClean, reason })),
      };
    },

    async attach(testInfo) {
      const st = await read().catch((e) => ({ error: String(e).slice(0, 120) }));
      await testInfo.attach('ws-capture.json', { body: JSON.stringify({ frames, page: st }, null, 1), contentType: 'application/json' });
    },
  };
}
