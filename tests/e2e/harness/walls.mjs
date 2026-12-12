// The wall backends the specs run against.
//   E2E_WALL=mock      (default) harness/mock-wall.mjs, a strict in-process stand-in
//   E2E_WALL=testhost  the real remote-testhost binary (work order 5A), see harness/testhost.mjs
// Specs use only the common interface below, so the same files run on both:
//   wall.url, wall.openPairing() -> {token, code}, wall.revoke(name?), wall.restart(), wall.stop(),
//   wall.deviceCount(), wall.state() -> {slideshow, tracker, announcement, location, hijri} (for assertions)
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
      revoke: async (name) => m.revoke(name),
      restart: async () => m.restart(),
      stop: async () => { await m.stop(); },
      deviceCount: async () => m.devices.size,
      state: async () => ({ slideshow: m.slideshow, tracker: m.tracker, announcement: m.announcement, location: m.location, hijri: m.hijri }),
    };
  }
  if (WALL_KIND === 'testhost') {
    const { startTesthost } = await import('./testhost.mjs');
    return startTesthost();
  }
  throw new Error(`unknown E2E_WALL=${WALL_KIND}`);
}
