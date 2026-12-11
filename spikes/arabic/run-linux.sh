#!/usr/bin/env bash
# Build arabic-render with the official Qt 5.15.2 gcc_64 (docker image mithnah-qt, see spikes/env) and render on Linux.
# Usage: spikes/arabic/run-linux.sh            (from the repo root; needs: docker build -t mithnah-qt spikes/env)
# Output: out/arabic/linux/<config>/{glyphs.json,png/<font>/<id>.png,sheets/*.png}   (out/ is gitignored)
set -euo pipefail
cd "$(dirname "$0")/../.."
docker run --rm -v "$PWD":/src -w /src -u "$(id -u):$(id -g)" -e HOME=/tmp -e XDG_RUNTIME_DIR=/tmp mithnah-qt bash -c '
  set -euo pipefail
  cmake -S spikes/arabic/render -B out/build-arabic-linux -G Ninja -DCMAKE_BUILD_TYPE=Release >/dev/null
  cmake --build out/build-arabic-linux
  R="out/build-arabic-linux/arabic-render --strings spikes/arabic/strings.json --fonts spikes/arabic/fonts --hinting none"
  # Linux Qt always uses FreeType (fontconfig is only the font lookup); hinting off, same as the Windows FreeType run it is compared with.
  rm -rf out/arabic/linux
  $R --out out/arabic/linux/freetype-hintnone --label linux-freetype-hintnone
  $R --out out/arabic/linux/freetype-hintnone-policy --label linux-freetype-hintnone-policy --policy spikes/arabic/line-box-policy.json
  ldd /opt/Qt/5.15.2/gcc_64/lib/libQt5Gui.so.5 | grep -ciE "freetype|harfbuzz" || echo "libQt5Gui has no shared freetype/harfbuzz dependency: bundled copies are used"
'
