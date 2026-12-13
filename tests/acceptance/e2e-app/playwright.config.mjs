import { defineConfig, devices } from '@playwright/test';

// The phone page against the REAL app binary (wave 4, ruling 115). The runner (run_e2e_app.py) starts the app and passes its address and pairing code.
export default defineConfig({
  testDir: './specs',
  timeout: 60_000,
  expect: { timeout: 10_000 },
  fullyParallel: false,
  workers: 1,
  retries: 0,
  reporter: [['list']],
  use: { trace: 'off', screenshot: 'off', locale: 'ar', timezoneId: 'Asia/Riyadh' },
  projects: [{ name: 'chromium-mobile', use: { ...devices['Pixel 7'] } }],
});
