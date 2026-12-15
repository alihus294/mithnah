// DIAGNOSTIC ONLY (director rulings 297, 307-310). Settles why "revoked on the wall" (specs/reconnect.spec.mjs:4) failed once in CI with
// «انتهت صلاحية الربط…» (the auth_failed path) instead of «أُلغي ربط هذا الهاتف»:
//   B: the server's session.closing{revoked} + 4403 close frame reached the page, but Chromium reported 1006 / wasClean=false (frame lost, e.g. RST)
//   A: the phone's socket was already closed (aborted) before the revoke, so no session.closing arrived
// The test body is a copy of the original; around it, every WebSocket frame (sent and received), the close event seen by Playwright, and the
// close event seen by the page itself (code, reason, wasClean, via a WebSocket subclass in an init script) are recorded. The test does NOT stop
// at the first problem: the outcome is written, then the original failure (if any) is rethrown so the run counts as failed and the next run starts.
//
// Output (env DIAG_DIR, default ./test-results-diag next to tests/e2e):
//   revoke-close.jsonl         one summary line per run
//   revoke-close-detail.jsonl  one line per run with every frame / close event and the timings
// DIAG_SUPLOG (optional) = the testhost supervisor's log file; the byte range of that log covered by each run is recorded (suplogStart/suplogEnd)
// so tests/e2e/diag/slice-logs.py can cut out the testhost lines of the failing runs (the testhost log lines carry no timestamps).
import { appendFileSync, mkdirSync, statSync } from 'node:fs';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';
import { test, expect, pairedPage, openDeckViaLibrary } from '../harness/fixtures.mjs';
import { D } from '../harness/data.mjs';

const HERE = dirname(fileURLToPath(import.meta.url));
const OUT_DIR = resolve(process.env.DIAG_DIR || join(HERE, '..', 'test-results-diag'));
const SUMMARY = join(OUT_DIR, 'revoke-close.jsonl');
const DETAIL = join(OUT_DIR, 'revoke-close-detail.jsonl');
const SUPLOG = process.env.DIAG_SUPLOG || '';

const clip = (p) => {
  // tokens of the throwaway testhost are blanked anyway: the files become a CI artifact
  const s = (typeof p === 'string' ? p : Buffer.from(p).toString('latin1')).replace(/"(deviceToken|pairToken)"\s*:\s*"[^"]*"/g, '"$1":"<redacted>"');
  return s.length > 200 ? `${s.slice(0, 200)}...[+${s.length - 200}]` : s;
};
const logSize = () => { try { return SUPLOG ? statSync(SUPLOG).size : -1; } catch { return -1; } };
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

test('diag: revoked on the wall: the phone returns to pairing at once and does not retry', async ({ page, wall }, testInfo) => {
  mkdirSync(OUT_DIR, { recursive: true });
  const index = testInfo.repeatEachIndex;
  const t0 = Date.now();
  const rel = () => Date.now() - t0;
  const events = [];            // every websocket event seen by Playwright
  let wsCount = 0;
  let revokeStart = null;       // ms since t0, immediately before wall.revoke()
  let revokeEnd = null;
  const suplogStart = logSize();

  // The page's own view of each close event. A subclass keeps `instanceof WebSocket`, constants and the page's own handlers intact; our listener only reads.
  await page.addInitScript(() => {
    const Native = window.WebSocket;
    window.__closes = [];
    window.__wsOpened = [];
    window.WebSocket = class extends Native {
      constructor(...args) {
        super(...args);
        const url = String(args[0]);
        const n = window.__wsOpened.length;
        window.__wsOpened.push({ n, url, t: performance.timeOrigin + performance.now() });
        this.addEventListener('close', (e) => window.__closes.push({ n, url, t: performance.timeOrigin + performance.now(), code: e.code, reason: e.reason, wasClean: e.wasClean }));
        this.addEventListener('error', () => window.__closes.push({ n, url, t: performance.timeOrigin + performance.now(), error: true }));
      }
    };
  });

  page.on('websocket', (ws) => {
    const id = wsCount++;
    events.push({ t: rel(), ws: id, ev: 'open', url: ws.url() });
    ws.on('framesent', (f) => events.push({ t: rel(), ws: id, ev: 'sent', data: clip(f.payload) }));
    ws.on('framereceived', (f) => events.push({ t: rel(), ws: id, ev: 'recv', data: clip(f.payload) }));
    ws.on('socketerror', (e) => events.push({ t: rel(), ws: id, ev: 'socketerror', data: String(e) }));
    ws.on('close', () => events.push({ t: rel(), ws: id, ev: 'close' }));
  });

  let failure = null;
  let closes = [];
  let opened = [];
  try {
    // ---- the original test body (specs/reconnect.spec.mjs:4), unchanged apart from the time marks ----
    await pairedPage(page, wall);
    await openDeckViaLibrary(page, D.tawassul);
    revokeStart = rel();
    await wall.revoke();
    revokeEnd = rel();
    await expect(page.locator('#screen-pair')).toBeVisible();
    await expect(page.locator('#pair-status')).toContainText('أُلغي ربط هذا الهاتف');
    expect(await page.evaluate(() => localStorage.getItem('mithnah.deviceToken'))).toBeNull();
    expect(await wall.deviceCount()).toBe(0);
    if (wall.kind === 'mock') {
      const n = wall.mock.frames.length;
      await page.waitForTimeout(3500);
      expect(wall.mock.frames.length).toBe(n);
      expect(wall.mock.authedConnections).toHaveLength(0);
    }
    const { code } = await wall.openPairing();
    await page.fill('#pair-code', code);
    await page.click('#pair-submit');
    await expect(page.locator('#screen-app')).toBeVisible();
    // ---- end of the original body ----
  } catch (e) {
    failure = e;
  }

  // Let late frames and close events arrive, then read the page's view.
  await sleep(300);
  try {
    closes = await page.evaluate(() => window.__closes || []);
    opened = await page.evaluate(() => window.__wsOpened || []);
  } catch (e) {
    closes = [{ error: `page.evaluate failed: ${String(e).slice(0, 120)}` }];
  }
  const originMs = Date.now() - rel();                       // t0 as epoch ms, to put the page's absolute times on the same axis
  const pageCloses = closes.map((c) => ({ ...c, t: typeof c.t === 'number' ? Math.round(c.t - originMs) : c.t }));
  const pageOpens = opened.map((o) => ({ ...o, t: Math.round(o.t - originMs) }));
  const afterRevoke = (t) => revokeStart !== null && t >= revokeStart;

  const closingRevoked = events.some((e) => e.ev === 'recv' && /session\.closing/.test(e.data) && /"reason"\s*:\s*"revoked"/.test(e.data));
  const resumeAfter = events.some((e) => e.ev === 'sent' && afterRevoke(e.t) && /auth\.resume/.test(e.data));
  const realCloses = pageCloses.filter((c) => !c.error && typeof c.code === 'number');
  const firstAfter = realCloses.find((c) => afterRevoke(c.t));
  const primary = firstAfter || realCloses[realCloses.length - 1] || null;
  const closedBeforeRevoke = revokeStart === null ? null : realCloses.filter((c) => c.t < revokeStart).map((c) => ({ ws: c.n, t: c.t, code: c.code, wasClean: c.wasClean }));

  await sleep(200);
  const suplogEnd = logSize();
  const summary = {
    index,
    result: failure ? 'fail' : 'pass',
    closingRevoked,
    closeCode: primary ? primary.code : null,
    wasClean: primary ? primary.wasClean : null,
    closeReason: primary ? clip(primary.reason || '') : null,
    closeAfterRevoke: !!firstAfter,
    closedBeforeRevoke,
    resumeAfter,
    revokeStartMs: revokeStart,
    revokeEndMs: revokeEnd,
    suplogStart,
    suplogEnd,
    startedAt: new Date(originMs).toISOString(),
    error: failure ? String(failure.message || failure).split('\n').slice(0, 6).join(' | ').slice(0, 600) : null,
  };
  appendFileSync(SUMMARY, `${JSON.stringify(summary)}\n`);
  appendFileSync(DETAIL, `${JSON.stringify({ index, result: summary.result, events, pageCloses, pageOpens })}\n`);

  if (failure) throw failure;
});
