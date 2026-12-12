#!/usr/bin/env bash
# Runs the phone-page contract tests in the official Playwright image (Chromium + WebKit mobile profiles).
#   tests/e2e/run.sh                 all specs, mock wall
#   tests/e2e/run.sh specs/pairing.spec.mjs --project=webkit-mobile
#   E2E_WALL=testhost tests/e2e/run.sh      against the real remote-testhost (see harness/testhost.mjs)
# --network host: the wall (mock or testhost) listens on 127.0.0.1 and the browser must reach it.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
image="${E2E_IMAGE:-mcr.microsoft.com/playwright:v1.66.0-jammy}"
exec docker run --rm --network host --ipc=host -u "$(id -u):$(id -g)" -e HOME=/tmp/e2e-home \
  -e E2E_WALL="${E2E_WALL:-mock}" -e E2E_TESTHOST_CTL="${E2E_TESTHOST_CTL:-}" -e E2E_TESTHOST_BIN="${E2E_TESTHOST_BIN:-}" \
  -v "$repo":/src -w /src/tests/e2e "$image" \
  bash -c '[ -d node_modules/@playwright ] || npm ci --no-audit --no-fund; node --test unit/*.test.mjs && node size-report.mjs && npx playwright test "$@"' _ "$@"
