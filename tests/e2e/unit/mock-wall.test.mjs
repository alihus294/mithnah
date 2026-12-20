// The mock wall follows decision 6 of phase 7 (protocol 3.2): at most eight paired phones, no time-based expiry, a ninth pairing evicts the
// least recently used one. Driven through real sockets with the same frames the phone page sends.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import WebSocket from 'ws';
import { MockWall, MAX_DEVICES } from '../harness/mock-wall.mjs';

/** Open a socket, send one auth frame, wait for the answer. Resolves {type, payload, ws, closeCode}. */
function auth(wall, payload, type) {
  return new Promise((resolve, reject) => {
    const ws = new WebSocket(`ws://127.0.0.1:${wall.port}/ws`, { headers: { Origin: `http://127.0.0.1:${wall.port}` } });
    const out = { ws, closeCode: null, frames: [] };
    ws.on('open', () => ws.send(JSON.stringify({ v: 1, type, id: `t${Math.random().toString(36).slice(2, 8)}`, payload })));
    ws.on('message', (d) => {
      const m = JSON.parse(d.toString('utf8'));
      out.frames.push(m);
      if (m.type === 'auth.paired' || m.type === 'auth.ok' || m.type === 'error') { out.type = m.type; out.payload = m.payload; resolve(out); }
    });
    ws.on('close', (code) => { out.closeCode = code; });
    ws.on('error', reject);
  });
}
const pair = async (wall, name) => {
  const { code } = wall.openPairing();
  const r = await auth(wall, { method: 'code', code, deviceName: name }, 'auth.pair');
  assert.equal(r.type, 'auth.paired', JSON.stringify(r.payload));
  return r;
};
const settle = () => new Promise((r) => setTimeout(r, 60));

test('eight phones fit; the ninth evicts the least recently used, not the oldest', async () => {
  const wall = await new MockWall().start();
  try {
    assert.equal(MAX_DEVICES, 8);
    const phones = [];
    for (let i = 1; i <= 8; i++) {
      const r = await pair(wall, `هاتف ${i}`);
      r.ws.close();
      phones.push({ name: `هاتف ${i}`, token: r.payload.deviceToken });
    }
    assert.equal(wall.devices.size, 8);
    assert.deepEqual(wall.evicted, []);
    // phone 1 is used again: it is no longer the least recently used; phone 2 is
    const again = await auth(wall, { deviceToken: phones[0].token }, 'auth.resume');
    assert.equal(again.type, 'auth.ok');
    again.ws.close();
    await settle();
    const ninth = await pair(wall, 'هاتف 9');
    ninth.ws.close();
    assert.equal(wall.devices.size, 8);
    assert.deepEqual(wall.evicted, ['هاتف 2']);
    // the evicted phone's token no longer works; everybody else's does
    const gone = await auth(wall, { deviceToken: phones[1].token }, 'auth.resume');
    assert.equal(gone.type, 'error');
    assert.equal(gone.payload.code, 'auth_failed');
    for (const i of [0, 2, 7]) {
      const ok = await auth(wall, { deviceToken: phones[i].token }, 'auth.resume');
      assert.equal(ok.type, 'auth.ok', phones[i].name);
      ok.ws.close();
    }
    assert.deepEqual(wall.violations, []);
  } finally { await wall.stop(); }
});

test('there is no "busy" refusal for the device count, and a connected phone is evicted only when all eight are connected', async () => {
  const wall = await new MockWall().start();
  try {
    const open = [];
    for (let i = 1; i <= 8; i++) open.push(await pair(wall, `هاتف ${i}`));   // all eight stay connected
    // close the connection of phone 5 only: it is the only idle one, so it goes first although it is the newest but three
    open[4].ws.close();
    await settle();
    const ninth = await pair(wall, 'هاتف 9');
    assert.deepEqual(wall.evicted, ['هاتف 5']);
    // now all eight are connected again: the least recently used of all goes, and its socket is told and closed with 4403
    const tenth = await pair(wall, 'هاتف 10');
    assert.deepEqual(wall.evicted, ['هاتف 5', 'هاتف 1']);
    await settle();
    assert.equal(open[0].closeCode, 4403);
    assert.ok(open[0].frames.some((f) => f.type === 'session.closing' && f.payload.reason === 'revoked'));
    assert.equal(wall.devices.size, 8);
    for (const p of [...open, ninth, tenth]) p.ws.close();
  } finally { await wall.stop(); }
});

test('a failed pairing evicts nothing', async () => {
  const wall = await new MockWall().start();
  try {
    for (let i = 1; i <= 8; i++) (await pair(wall, `هاتف ${i}`)).ws.close();
    wall.openPairing();
    const bad = await auth(wall, { method: 'code', code: wall.pairing.code === '000000' ? '111111' : '000000', deviceName: 'غريب' }, 'auth.pair');
    assert.equal(bad.type, 'error');
    assert.equal(wall.devices.size, 8);
    assert.deepEqual(wall.evicted, []);
  } finally { await wall.stop(); }
});

// remote/protocol/vectors.json: the mock answers the shared vectors as the real server does (ruling 404; the C++ side runs the same file).
const VECTORS = JSON.parse(readFileSync(join(dirname(fileURLToPath(import.meta.url)), '..', '..', '..', 'remote', 'protocol', 'vectors.json'), 'utf8'));
const expand = (parts) => parts.map(([s, n]) => s.repeat(n)).join('');
/** One command on an authenticated socket; resolves with the direct reply. */
function ask(r, type, payload) {
  return new Promise((resolve) => {
    const id = `q${Math.random().toString(36).slice(2, 10)}`;
    const on = (d) => { const m = JSON.parse(d.toString('utf8')); if (m.re === id) { r.ws.off('message', on); resolve(m); } };
    r.ws.on('message', on);
    r.ws.send(JSON.stringify({ v: 1, type, id, payload }));
  });
}
const codeOf = (m) => (m.type === 'error' ? m.payload.code : m.type);

test('announcement.set: the mock refuses what the wall refuses, by the shared vectors (X1)', async () => {
  const wall = await new MockWall().start();
  try {
    const phone = await pair(wall, 'هاتف 1');
    let schemaRefused = 0;
    for (const v of VECTORS.announcement.vectors) {
      const m = await ask(phone, 'announcement.set', { text: expand(v.parts), enabled: true });
      assert.equal(codeOf(m), v.reply === 'ack' ? 'ack' : 'invalid_payload', v.name);
      if (v.reply !== 'ack') assert.equal(m.payload.field, 'text', v.name);
      if (!v.schemaAccepts) schemaRefused++;
    }
    // only the texts that the schema itself refuses are protocol violations of the page; the others are the wall's own refusal
    assert.equal(wall.violations.length, schemaRefused);
    phone.ws.close();
  } finally { await wall.stop(); }
});

test('location.setCoords: the point (0, 0) is refused with the field, every other point is asked at the wall, by the shared vectors (X2)', async () => {
  const wall = await new MockWall().start();
  try {
    const phone = await pair(wall, 'هاتف 1');
    let schemaRefused = 0;
    for (const v of VECTORS.coordinates.vectors) {
      const m = await ask(phone, 'location.setCoords', { lat: v.lat, lng: v.lng, source: 'manual', confirmFar: true });
      assert.equal(codeOf(m), v.reply, v.name);
      if (v.reply === 'ack') assert.equal(m.payload.outcome, 'wall_confirm', v.name);
      else assert.equal(m.payload.field, v.field, v.name);
      if (!v.schemaAccepts) schemaRefused++;
    }
    assert.equal(wall.violations.length, schemaRefused);
    phone.ws.close();
  } finally { await wall.stop(); }
});

test('the dashboard carries supportContact in the snapshot and in every push, and the mock follows the schema (UX-C11)', async () => {
  const wall = await new MockWall().start();
  try {
    const a = await pair(wall, 'هاتف 1');
    const snap = a.frames.find((f) => f.type === 'state.snapshot');
    assert.ok(snap, 'a snapshot follows the pairing');
    assert.equal(snap.payload.dashboard.supportContact, '');   // none registered
    wall.setDashboard({ supportContact: 'أبو أحمد 0555123456' });
    await settle();
    const push = a.frames.filter((f) => f.type === 'state.dashboard').pop();
    assert.equal(push.payload.dashboard.supportContact, 'أبو أحمد 0555123456');
    a.ws.close();
    assert.deepEqual(wall.violations, []);   // the schema requires the field, so a missing one would be a violation
  } finally { await wall.stop(); }
});

test('time.sync: under 2 minutes is ignored unless the wall\'s time is in doubt; then it asks, or is suppressed in the quiet window (ruling 544)', async () => {
  const wall = await new MockWall().start();
  try {
    const phone = await pair(wall, 'هاتف 1');
    const sync = async (deltaMs) => (await ask(phone, 'time.sync', { phoneUtcMs: Date.now() + deltaMs })).payload.outcome;
    assert.equal(await sync(30000), 'ignored');
    assert.equal(await sync(600000), 'wall_confirm');
    wall.timeDoubt = true;
    wall.suppressTime = false;
    assert.equal(await sync(30000), 'wall_confirm');
    wall.suppressTime = true;
    assert.equal(await sync(30000), 'suppressed');
    phone.ws.close();
    assert.deepEqual(wall.violations, []);   // the relaxed schema accepts both answers at a small offset
  } finally { await wall.stop(); }
});

// Ruling 726: the mock rotates the pairing secrets with time as the real wall does (remote/server/pairing.cpp; its C++ tests hold the same limits), so that a page spec cannot pass on a wall
// that never rotates.
test('the QR token replaced by time is accepted for one more period, and ended by every limit of README 3.2', async () => {
  const wall = await new MockWall().start();
  const qr = async (token) => { const r = await auth(wall, { method: 'qr', pairToken: token, deviceName: 'هاتف' }, 'auth.pair'); r.ws.close(); wall.ipFailures.clear(); return r.payload.code || r.type; };
  const scanThenRotate = () => { const { token } = wall.openPairing(); wall.advancePairing(120000); assert.notEqual(wall.pairing.token, token); return token; };
  try {
    let t = scanThenRotate();
    const shown = wall.pairing.token;
    assert.equal(await qr(t), 'auth.paired');
    assert.equal(await qr(t), 'pair_expired', 'used');
    assert.equal(await qr(shown), 'pair_expired', 'the current one was spent with it');

    t = scanThenRotate();
    assert.equal(await qr(wall.pairing.token), 'auth.paired');
    assert.equal(await qr(t), 'pair_expired', 'a pairing with the current token');

    t = scanThenRotate();
    const byCode = await auth(wall, { method: 'code', code: wall.pairing.code, deviceName: 'هاتف' }, 'auth.pair');
    assert.equal(byCode.type, 'auth.paired');
    byCode.ws.close();
    assert.equal(await qr(t), 'pair_expired', 'a pairing with the digits');

    t = scanThenRotate();
    wall.advancePairing(120000);
    assert.equal(await qr(t), 'pair_expired', 'a second timed rotation');

    t = wall.openPairing().token;
    wall.advancePairing(240000);
    assert.equal(await qr(t), 'pair_expired', 'a late timer keeps nothing past the four minutes');

    t = scanThenRotate();
    wall.closePairing();
    wall.openPairing();
    assert.equal(await qr(t), 'pair_expired', 'the screen was closed');

    const { code } = wall.openPairing();
    wall.advancePairing(120000);
    if (wall.pairing.code !== code) assert.notEqual((await auth(wall, { method: 'code', code, deviceName: 'هاتف' }, 'auth.pair')).type, 'auth.paired', 'the digits get no second period');
    assert.deepEqual(wall.violations, []);
  } finally { await wall.stop(); }
});
