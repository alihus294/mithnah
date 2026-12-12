#!/usr/bin/env bash
# Runs the phone-page contract tests against the real remote-testhost (work order 5A).
#   tests/e2e/run-testhost.sh [path/to/spec] [--project=webkit-mobile]
# Needs the testhost binary built in the Qt image:
#   docker run --rm -v "$REPO":/src -v "$BUILD":/b mithnah-qt-dev bash -c "cmake -S /src -B /b -G Ninja && cmake --build /b --target remote-testhost"
# BUILD defaults to /tmp/e2e-build (E2E_BUILD_DIR). The testhost runs in the Qt image (supervisor), Playwright in its own image;
# both use --network host and share a state folder.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
build="${E2E_BUILD_DIR:-/tmp/e2e-build}"
state="$(mktemp -d /tmp/e2e-th.XXXXXX)"
chmod 777 "$state"
bin="$(find "$build" -name remote-testhost -type f -perm -u+x | head -1)"
[ -n "$bin" ] || { echo "remote-testhost not found under $build" >&2; exit 2; }
sup="e2e-testhost-$$"
cleanup() { touch "$state/stop"; docker rm -f "$sup" >/dev/null 2>&1 || true; rm -rf "$state"; }
trap cleanup EXIT
docker run -d --name "$sup" --network host -u "$(id -u):$(id -g)" -v "$repo":/src:ro -v "$build":/b:ro -v "$state":/th \
  -v /usr/share/zoneinfo:/usr/share/zoneinfo:ro mithnah-qt-dev \
  python3 /src/tests/e2e/harness/testhost-supervisor.py "/b/${bin#"$build"/}" /th >/dev/null
image="${E2E_IMAGE:-mcr.microsoft.com/playwright:v1.66.0-jammy}"
docker run --rm --network host --ipc=host -u "$(id -u):$(id -g)" -e HOME=/tmp/e2e-home -e E2E_WALL=testhost -e E2E_TESTHOST_STATE=/th \
  -v "$repo":/src -v "$state":/th -w /src/tests/e2e "$image" \
  bash -c '[ -d node_modules/@playwright ] || npm ci --no-audit --no-fund; npx playwright test "$@"' _ "$@"
