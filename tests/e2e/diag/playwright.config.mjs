// DIAGNOSTIC ONLY (director ruling 297/307): not part of the regular e2e run. The regular config (../playwright.config.mjs) has
// testDir './specs', so nothing in this folder is ever collected by `npx playwright test` in tests/e2e. This config is used only by
// .github/workflows/diag-revoke.yml (`npx playwright test -c diag/playwright.config.mjs ...`). It reuses the regular settings
// (timeout, workers 1, locale, the Pixel 7 profile) and changes only the test folder and the project list.
import { defineConfig } from '@playwright/test';
import base from '../playwright.config.mjs';

export default defineConfig({
  ...base,
  testDir: '.',
  testMatch: '*.spec.mjs',
  outputDir: './test-results',
  projects: base.projects.filter((p) => p.name === 'chromium-mobile'),
});
