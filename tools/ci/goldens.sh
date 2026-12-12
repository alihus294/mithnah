#!/bin/sh
# Golden-image suites in the repo's docker image, from a checkout (CI's linux job and a developer's machine).
#   docker build -t mithnah-qt-dev tools/env      (once; the image holds the pinned Linux Qt 5.15.2 the goldens were produced in)
#   tools/ci/goldens.sh [out-dir]
# Why a container: the comparison is exact, so it only means something where the pixels are reproducible (ruling "Goldens run in CI inside the
# repo's docker image"). On the bare runner the suites skip silently; here a skip fails (tools/ci/goldens_check_logs.sh).
set -eu
here="$(cd "$(dirname "$0")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
out="${1:-$repo/out-goldens}"
mkdir -p "$out"
exec docker run --rm -e MITHNAH_GOLDENS=1 -e QT_QPA_PLATFORM=offscreen -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" -v "$repo":/src:ro -v "$(cd "$out" && pwd)":/out mithnah-qt-dev \
  sh /src/tools/ci/goldens_inner.sh /src /tmp/goldens-build /out
