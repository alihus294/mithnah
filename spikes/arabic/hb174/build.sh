#!/usr/bin/env bash
# Build "hb174-shape": upstream HarfBuzz 1.7.4 (the version bundled in Qt 5.15.2: qtbase v5.15.2 src/3rdparty/harfbuzz-ng/src/hb-version.h)
# plus a small driver, as the LEGACY reference for compare.py. Runs inside the mithnah-qt image (g++ present):
#   docker run --rm -v "$PWD":/src -w /src -u "$(id -u):$(id -g)" -e HOME=/tmp mithnah-qt bash spikes/arabic/hb174/build.sh
# Output: out/arabic/hb174-shape
set -euo pipefail
cd "$(dirname "$0")/../../.."
W=out/arabic/hb174-build; mkdir -p "$W" out/arabic
URL=https://github.com/harfbuzz/harfbuzz/releases/download/1.7.4/harfbuzz-1.7.4.tar.bz2
SHA=b5d6ac8415f97f3540d73f3f91c41c5c10f8a4d76350f11a7184062aae88ac0b   # sha256 of that tarball, recorded on first download (no upstream checksum file exists for 1.7.4)
[ -f "$W/hb.tar.bz2" ] || curl -sSL -o "$W/hb.tar.bz2" "$URL"
echo "$SHA  $W/hb.tar.bz2" | sha256sum -c -
tar -xjf "$W/hb.tar.bz2" -C "$W"
cd "$W/harfbuzz-1.7.4/src"
SRCS=$(ls hb-*.cc | grep -vE "hb-(glib|icu|ft|coretext|uniscribe|directwrite|graphite2|gobject)|-test|test-|main|hb-view")
g++ -O2 -std=gnu++11 -w -DHAVE_OT -DHAVE_FALLBACK -DHAVE_UCDN -DHB_NO_MT -I. -Ihb-ucdn $SRCS hb-ucdn/ucdn.c -x c++ ../../../../../spikes/arabic/hb174/hb174-shape.cc -o ../../../hb174-shape
echo "built out/arabic/hb174-shape"
