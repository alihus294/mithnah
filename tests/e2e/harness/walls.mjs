// The wall backends the specs run against.
//   E2E_WALL=mock      (default) harness/mock-wall.mjs, a strict in-process stand-in
//   E2E_WALL=testhost  the real remote-testhost binary (work order 5A), see harness/testhost.mjs
// Specs use only the common interface below, so the same files run on both:
//   wall.url, wall.openPairing() -> {token, code}, wall.closePairing(), wall.pairing() -> {open, token, code} (what the wall shows now), wall.revoke(name?), wall.restart(), wall.stop(),
//   wall.deviceCount(), wall.advanceClock(ms), wall.setClockWarning(v), wall.wallDo(what, args) (what: next, goto, close, open, locationDecide {outcome: confirmed|declined|expired|failed}), wall.state() -> {slideshow, tracker, announcement, location, hijri} (for assertions)
// Anything else (wall.mock.*) is available on the mock only; specs that need it call requireMock().
import { MockWall } from './mock-wall.mjs';

export const WALL_KIND = process.env.E2E_WALL || 'mock';

export async function createWall() {
  if (WALL_KIND === 'mock') {
    const m = await new MockWall().start();
    return {
      kind: 'mock', mock: m,
      get url() { return m.url; },
      openPairing: async () => m.openPairing(),
      closePairing: async () => { m.closePairing(); },
      revoke: async (name) => m.revoke(name),
      restart: async () => m.restart(),
      stop: async () => { await m.stop(); },
      deviceCount: async () => m.devices.size,
      advanceClock: async (ms) => { m.setWallClockOffset((m.wallClockOffset || 0) + ms); m.advancePairing(ms); },
      pairing: async () => (m.pairing ? { open: true, token: m.pairing.token, code: m.pairing.code } : { open: false }),
      setClockWarning: async (v) => { m.setDashboard({ clockWarning: v }); },
      // the person at the wall: keys (next, prev, first, last, goto, blank, close) or open {kind,id}
      wallDo: async (what, a = {}) => {
        const s = m.slideshow;
        if (what === 'open') return m.wallOpen(a.kind, a.id);
        if (what === 'next') return m.wallSlideshow((x) => { x.page = Math.min(x.page + 1, x.pageCount - 1); x.blanked = false; });
        if (what === 'goto') return m.wallSlideshow((x) => { x.page = Math.max(0, Math.min(a.page, x.pageCount - 1)); x.blanked = false; });
        if (what === 'locationDecide') return m.decideLocation(a.outcome || 'confirmed');   // the person at the wall answers the coordinates prompt
        if (what === 'close') return m.wallSlideshow((x) => { x.active = false; x.deck = null; x.page = 0; x.pageCount = 0; x.blanked = false; });
        throw new Error(`wallDo ${what} not modelled`);
      },
      state: async () => ({ slideshow: m.slideshow, tracker: m.tracker, announcement: m.announcement, location: m.location, hijri: m.hijri }),
    };
  }
  if (WALL_KIND === 'testhost') {
    const { startTesthost } = await import('./testhost.mjs');
    return startTesthost();
  }
  throw new Error(`unknown E2E_WALL=${WALL_KIND}`);
}
