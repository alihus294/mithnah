#!/bin/sh
# Golden-image suites in the repo's docker image, from a checkout (CI's linux job and a developer's machine).
#   docker build -t mithnah-qt-dev tools/env      (once; the image holds the pinned Linux Qt 5.15.2 the goldens were produced in)
#   tools/ci/goldens.sh [out-dir] [--update]
#   --update  regenerate instead of compare (ruling 384: the goldens come from CI as an artifact, never from a local docker run). The suites run
#             with MITHNAH_UPDATE_GOLDENS=1 in a writable COPY of the checkout (the source mount stays read-only); every golden PNG that
#             changed or is new is copied to <out-dir>/goldens-regenerated/<path relative to the repo root>, ready to unzip over a checkout.
# Why a container: the comparison is exact, so it only means something where the pixels are reproducible (ruling "Goldens run in CI inside the
# repo's docker image"). On the bare runner the suites skip silently; here a skip fails (tools/ci/goldens_check_logs.sh).
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
out="${1:-$repo/out-goldens}"
update_env=""
if [ "${2:-}" = "--update" ]; then update_env="-e MITHNAH_UPDATE_GOLDENS=1"; fi
mkdir -p "$out"
# shellcheck disable=SC2086  # $update_env is empty or two words, on purpose
exec docker run --rm -e MITHNAH_GOLDENS=1 $update_env -e QT_QPA_PLATFORM=offscreen -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -v "$repo":/src:ro -v "$(cd "$out" && pwd)":/out mithnah-qt-dev \
  sh /src/tools/ci/goldens_inner.sh /src /tmp/goldens-build /out
