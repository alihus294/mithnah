import { defineConfig, devices } from '@playwright/test';

// Two mobile profiles: Chromium (Android) and WebKit (the iOS engine). Specs start their own wall.
export default defineConfig({
  testDir: './specs',
  timeout: 45_000,
  expect: { timeout: 7_000 },
  fullyParallel: false,
  workers: 1,
  retries: 0,
  reporter: [['list']],
  use: { trace: 'off', screenshot: 'off', locale: 'ar', timezoneId: 'Asia/Riyadh' },
  projects: [
    { name: 'chromium-mobile', use: { ...devices['Pixel 7'] } },
    { name: 'webkit-mobile', use: { ...devices['iPhone 13'] } },
  ],
});
