// The mock wall follows decision 6 of phase 7 (protocol 3.2): at most eight paired phones, no time-based expiry, a ninth pairing evicts the
// least recently used one. Driven through real sockets with the same frames the phone page sends.
import { test } from 'node:test';
import assert from 'node:assert/strict';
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
