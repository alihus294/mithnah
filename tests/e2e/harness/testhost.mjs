// Adapter for the real remote-testhost (work order 5A). The testhost needs Qt, so it runs in the Qt image under
// harness/testhost-supervisor.py (started by run-testhost.sh); this file only speaks to it through the shared state
// folder (E2E_TESTHOST_STATE, default /th) and the testhost's own control port (remote/server/testhost/control.h).
import { existsSync, readFileSync, writeFileSync, rmSync } from 'node:fs';
import { join } from 'node:path';

const STATE = process.env.E2E_TESTHOST_STATE || '/th';
const READY = join(STATE, 'ready.json');
const FRESH = join(STATE, 'fresh');

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function readReady() {
  try { return JSON.parse(readFileSync(READY, 'utf8')); } catch { return null; }
}

async function waitReady(notControl, timeoutMs = 20000) {
  const t0 = Date.now();
  while (Date.now() - t0 < timeoutMs) {
    const r = readReady();
    if (r && r.control !== notControl) {
      try { const s = await fetch(r.control, { method: 'POST', body: '{"cmd":"status"}' }); if (s.ok) return r; } catch { /* not listening yet */ }
    }
    await sleep(100);
  }
  throw new Error('remote-testhost did not become ready (is the supervisor running? see run-testhost.sh)');
}

async function post(control, body) {
  const res = await fetch(control, { method: 'POST', body: JSON.stringify(body) });
  return res.json();
}

async function quit(info) {
  if (!info) return;
  rmSync(READY, { force: true });
  try { await post(info.control, { cmd: 'quit' }); } catch { /* already gone */ }
}

export async function startTesthost() {
  const old = readReady();
  writeFileSync(FRESH, '');
  if (old) await quit(old);
  let info = await waitReady(old && old.control);

  const ctl = (body) => post(info.control, body);
  const wall = {
    kind: 'testhost',
    get url() { return info.url; },
    ctl,
    status: () => ctl({ cmd: 'status' }),
    async closePairing() { await ctl({ cmd: 'pairing.close' }); },
    async openPairing() { const s = await ctl({ cmd: 'pairing.open' }); return { token: s.pairing.token, code: s.pairing.code }; },
    async pairing() { return (await ctl({ cmd: 'status' })).pairing; },
    async revoke(name) {
      const s = await ctl({ cmd: 'status' });
      for (const d of s.devices) if (name === undefined || d.name === name || d.id === name) await ctl({ cmd: 'device.revoke', id: d.id });
    },
    async restart() {
      const before = info;
      await quit(before);
      info = await waitReady(before.control);
      if (info.port !== before.port) throw new Error(`testhost restarted on another port (${before.port} -> ${info.port})`);
    },
    async stop() { /* the supervisor keeps the process; the next test starts a fresh one */ },
    async advanceClock(ms) { await ctl({ cmd: 'clock.advance', ms }); },
    async setClockWarning(value) { await ctl({ cmd: 'clockWarning', value }); },
    async wallDo(what, a = {}) { await ctl({ cmd: 'wall', do: what, ...a }); },
    async deviceCount() { return (await ctl({ cmd: 'status' })).devices.length; },
    async state() {
      const s = await ctl({ cmd: 'status' });
      const d = s.dashboard;
      return { slideshow: s.slideshow, tracker: s.tracker, announcement: d.announcement, location: d.location, hijri: d.hijri };
    },
  };
  return wall;
}
