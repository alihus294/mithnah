// Spike 0c e2e: real browser engines (Chromium with a Pixel 7, WebKit with an iPhone 14 profile) against the real remote-server.
// Run through run.sh (Playwright docker image, --network host). Needs supervisor.py's control API for the restart test.
import { chromium, webkit, devices } from 'playwright';
import fs from 'node:fs';

const HOST = process.env.HOST || '127.0.0.1';
const PORT = process.env.PORT || '8765';
const CTL = process.env.CTL || 'http://127.0.0.1:9100';
const OUT = process.env.OUT || '/out';
const TOKEN = process.env.TOKEN || 't0k3n-0123456789abcdef-spike0c';
const ROUNDS = Number(process.env.ROUNDS || 1000);
const BASE = `http://${HOST}:${PORT}`;

const results = [];
function check(name, ok, detail = '') {
  results.push([name, !!ok]);
  console.log(`${ok ? 'PASS' : 'FAIL'}  ${name}${detail !== '' ? `  [${detail}]` : ''}`);
  return ok;
}

const targets = [
  { name: 'chromium-pixel7', engine: chromium, device: devices['Pixel 7'] },
  { name: 'webkit-iphone14', engine: webkit, device: devices['iPhone 14'] },
];

async function waitState(page, state, ms = 8000) {
  try {
    await page.waitForFunction((s) => window.mithnahRemote && window.mithnahRemote.state === s, state, { timeout: ms });
    return true;
  } catch { return false; }
}

async function ctl(path) {
  const r = await fetch(CTL + path, { method: path === '/status' ? 'GET' : 'POST' });
  return r.json();
}

async function runTarget(t) {
  const tag = t.name + ': ';
  const browser = await t.engine.launch();
  try {
    const ctx = await browser.newContext({ ...t.device });
    const page = await ctx.newPage();
    const consoleErrors = [];
    page.on('pageerror', (e) => consoleErrors.push(String(e)));

    // 1. page loads, RTL, no horizontal overflow, connects with the token from the fragment
    const resp = await page.goto(`${BASE}/#t=${TOKEN}`);
    check(tag + 'HTTP page loads (200, text/html)', resp.status() === 200 && (resp.headers()['content-type'] || '').startsWith('text/html'), resp.status());
    check(tag + 'document is Arabic RTL', await page.evaluate(() => document.documentElement.dir === 'rtl' && document.documentElement.lang === 'ar'));
    check(tag + 'WebSocket authenticates on the same port (state=open)', await waitState(page, 'open'));
    const geo = await page.evaluate(() => ({ sw: document.documentElement.scrollWidth, iw: window.innerWidth, ua: navigator.userAgent, touch: navigator.maxTouchPoints, coarse: matchMedia('(pointer: coarse)').matches, mobileUA: /Android|iPhone/.test(navigator.userAgent) }));
    check(tag + 'mobile emulation active, no horizontal overflow', geo.sw <= geo.iw && geo.mobileUA && geo.iw <= 450, `${geo.sw}<=${geo.iw} mobileUA=${geo.mobileUA} touchPoints=${geo.touch} coarse=${geo.coarse}`);
    await page.screenshot({ path: `${OUT}/${t.name}-open.png` });

    // 2. through the real UI
    await page.fill('#msg', 'السلام عليكم ورحمة الله');
    await page.click('#send');
    await page.waitForSelector('.reply', { timeout: 5000 });
    check(tag + 'UI echo shows reply', (await page.textContent('.reply')) === 'الرد: السلام عليكم ورحمة الله');

    // 3. 1,000 sequential round trips through the page's own request() path
    const rt = await page.evaluate(async (n) => {
      const t0 = performance.now(); let bad = 0, first = '';
      for (let i = 0; i < n; i++) {
        const data = (i % 7 === 0 ? 'أدعية ' : 'msg ') + i + ' ' + 'x'.repeat(i % 500);
        try {
          const r = await window.mithnahRemote.request({ type: 'echo', data });
          if (r.data !== data || r.type !== 'echo') { bad++; if (!first) first = `mismatch at ${i}`; }
        } catch (e) { bad++; if (!first) first = String(e); }
      }
      return { ms: performance.now() - t0, bad, first };
    }, ROUNDS);
    check(tag + `${ROUNDS} round trips, all echoes identical`, rt.bad === 0, `bad=${rt.bad} ${rt.first} in ${rt.ms.toFixed(0)} ms`);

    // 4. restart: server is stopped gracefully and started again; the page must reconnect by itself
    const before = await page.evaluate(() => window.mithnahRemote.opens);
    const t0 = Date.now();
    const restart = await ctl('/restart');
    check(tag + 'server restarted (supervisor)', restart.starts >= 2, JSON.stringify(restart));
    const back = await waitState(page, 'open', 25000);
    const info = await page.evaluate(() => ({ opens: window.mithnahRemote.opens, reconnects: window.mithnahRemote.reconnects, last: window.mithnahRemote.lastClose }));
    check(tag + 'page reconnects and re-authenticates after server restart', back && info.opens > before && info.reconnects >= 1, `${Date.now() - t0} ms, ${JSON.stringify(info)}`);
    const after = await page.evaluate(async () => { const r = await window.mithnahRemote.request({ type: 'echo', data: 'after-restart ✓' }); return r.data; });
    check(tag + 'echo works after reconnect', after === 'after-restart ✓');

    // 5. wrong token: rejected, page says so and does not hammer the server
    const bad = await ctx.newPage();
    let wsCount = 0;
    bad.on('websocket', () => wsCount++);
    await bad.goto(`${BASE}/#t=wrong-wrong-wrong-wrong`);
    const rejected = await waitState(bad, 'unauthorized', 6000);
    await bad.waitForTimeout(2500);
    const bst = await bad.evaluate(() => ({ s: window.mithnahRemote.state, opens: window.mithnahRemote.opens, last: window.mithnahRemote.lastClose }));
    check(tag + 'wrong token -> unauthorized, close 1008, no retry loop', rejected && bst.s === 'unauthorized' && bst.opens === 0 && bst.last.code === 1008 && wsCount === 1, JSON.stringify(bst) + ' sockets=' + wsCount);
    await bad.screenshot({ path: `${OUT}/${t.name}-unauthorized.png` });
    await bad.close();

    // 6. missing token: no socket is even opened
    const none = await ctx.newPage();
    let wsNone = 0;
    none.on('websocket', () => wsNone++);
    await none.goto(`${BASE}/`);
    check(tag + 'missing token -> needs-token, no WebSocket opened', (await waitState(none, 'needs-token', 4000)) && wsNone === 0, 'sockets=' + wsNone);
    await none.close();

    // 7. raw browser WebSockets from a same-origin page: no auth / wrong auth / query token
    const raw = await page.evaluate(async ([port, host, token]) => {
      const run = (url, first) => new Promise((res) => {
        const out = { opened: false, msgs: [], code: null };
        const w = new WebSocket(url);
        w.onopen = () => { out.opened = true; if (first !== null) w.send(first); };
        w.onmessage = (e) => out.msgs.push(e.data);
        w.onclose = (e) => { out.code = e.code; res(out); };
        setTimeout(() => { try { w.close(); } catch {} res(Object.assign(out, { timeout: true })); }, 6000);
      });
      const base = `ws://${host}:${port}/ws`;
      return {
        noAuth: await run(base, JSON.stringify({ type: 'echo', id: 1, data: 'x' })),
        wrongAuth: await run(base, JSON.stringify({ type: 'auth', token: 'nope-nope-nope-nope' })),
        wrongQuery: await run(base + '?token=nope-nope-nope-nope', null),
        silent: await run(base, null),
      };
    }, [PORT, HOST, TOKEN]);
    check(tag + 'browser socket without token: closed 1008, nothing echoed', raw.noAuth.code === 1008 && raw.noAuth.msgs.length === 0, JSON.stringify(raw.noAuth));
    check(tag + 'browser socket with wrong token: closed 1008', raw.wrongAuth.code === 1008 && !raw.wrongAuth.msgs.includes('{"type":"authed"}'), JSON.stringify(raw.wrongAuth));
    check(tag + 'browser socket with wrong query token: handshake refused', !raw.wrongQuery.opened && raw.wrongQuery.code !== null, JSON.stringify(raw.wrongQuery));
    check(tag + 'browser socket that never authenticates is dropped by the server', !raw.silent.timeout && raw.silent.code !== null, JSON.stringify(raw.silent));

    // 8. cross-origin page (Origin: http://evil.example) must not be able to open the socket
    await ctx.route('http://evil.example/**', (route) => route.fulfill({ status: 200, contentType: 'text/html', body: '<!doctype html><title>evil</title>' }));
    const evil = await ctx.newPage();
    await evil.goto('http://evil.example/');
    const cross = await evil.evaluate(([host, port]) => new Promise((res) => {
      const w = new WebSocket(`ws://${host}:${port}/ws`);
      let opened = false;
      w.onopen = () => { opened = true; };
      w.onclose = (e) => res({ opened, code: e.code });
      setTimeout(() => res({ opened, code: 'timeout' }), 6000);
    }), [HOST, PORT]);
    check(tag + 'cross-origin page cannot open the WebSocket (Origin check)', !cross.opened && cross.code !== 'timeout', JSON.stringify(cross));
    await evil.close();

    // 9. same page through the hostname localhost (Host/Origin allowlist)
    const lh = await ctx.newPage();
    await lh.goto(`http://localhost:${PORT}/#t=${TOKEN}`);
    check(tag + 'page + socket work via http://localhost:PORT', await waitState(lh, 'open', 8000));
    await lh.close();

    check(tag + 'no uncaught page errors', consoleErrors.length === 0, consoleErrors.join(' | '));
  } finally {
    await browser.close();
  }
}

fs.mkdirSync(OUT, { recursive: true });
for (const t of targets) {
  try { await runTarget(t); } catch (e) { check(t.name + ' ran to completion', false, String(e && e.stack || e)); }
}
const failed = results.filter(([, ok]) => !ok);
console.log(`RESULT: ${failed.length ? 'FAIL' : 'PASS'} (${results.length} checks, ${failed.length} failed)`);
for (const [n] of failed) console.log('  failed: ' + n);
process.exit(failed.length ? 1 : 0);
