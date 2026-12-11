#!/usr/bin/env bash
# Build arabic-render with the official Qt 5.15.2 gcc_64 (docker image mithnah-qt, see spikes/env) and render on Linux.
# Usage: spikes/arabic/run-linux.sh            (from the repo root; needs: docker build -t mithnah-qt spikes/env)
# Renders path A (Qt shapes: QTextLayout) and path B (HarfBuzz 15.0.0 linked into the app, QGlyphRun), each with the native and the policy line box.
# Phase 0a-2 (path A on transformed text): also renders transform.py(strings.json) and transform.py(heldout_strings.json), each with the native, the
# font-extents (and for the amended mark set the measured) line box, Scheherazade New only; the held-out set at the wall size (102 px = clamp(64px, min(5.8vw, 9.5vh), 140px) at 1920x1080,
# src/renderer/styles.css:776) wrapped at 1920 px.
# Output: out/arabic/linux/<config>/{glyphs.json,png/<font>/<id>.png,sheets/*.png}   (out/ is gitignored)
set -euo pipefail
cd "$(dirname "$0")/../.."
python3 spikes/arabic/transform.py --selftest
mkdir -p out/arabic/strings
for marks in waqf arabic; do
  python3 spikes/arabic/transform.py --marks $marks --strings spikes/arabic/strings.json --out out/arabic/strings/strings.transformed-$marks.json
  python3 spikes/arabic/transform.py --marks $marks --strings spikes/arabic/heldout_strings.json --out out/arabic/strings/heldout.transformed-$marks.json
done
HB=$(python3 spikes/arabic/hb15/fetch.py)     # HarfBuzz 15.0.0 source (hash-checked), linked into the app for path B
docker run --rm -e HB_SRC="/src/${HB#"$PWD"/}" -v "$PWD":/src -w /src -u "$(id -u):$(id -g)" -e HOME=/tmp -e XDG_RUNTIME_DIR=/tmp mithnah-qt bash -c '
  set -euo pipefail
  cmake -S spikes/arabic/render -B out/build-arabic-linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DHARFBUZZ_SRC="$HB_SRC" >/dev/null
  cmake --build out/build-arabic-linux
  R="out/build-arabic-linux/arabic-render --strings spikes/arabic/strings.json --fonts spikes/arabic/fonts --hinting none"
  # Linux Qt always uses FreeType (fontconfig is only the font lookup); hinting off, same as the Windows FreeType run it is compared with.
  rm -rf out/arabic/linux
  $R --out out/arabic/linux/freetype-hintnone --label linux-freetype-hintnone
  $R --out out/arabic/linux/freetype-hintnone-policy --label linux-freetype-hintnone-policy --policy spikes/arabic/line-box-policy.json
  # path B: HarfBuzz 15.0.0 compiled into the app, glyph runs drawn with QGlyphRun
  $R --shaper hb --out out/arabic/linux/hb-freetype-hintnone --label linux-hb-freetype-hintnone
  $R --shaper hb --out out/arabic/linux/hb-freetype-hintnone-policy --label linux-hb-freetype-hintnone-policy --policy spikes/arabic/line-box-policy.json
  # path A on the transformed text (the decided pipeline), Scheherazade New only: same FreeType / hinting none engine.
  # marks waqf = canonical rule (U+06D6..U+06DC), native + font-extents line box; marks arabic = proposed amendment, native + font-extents + measured line box.
  TS=out/arabic/strings
  T="--only-font ScheherazadeNew --line-box"
  for marks in waqf arabic; do
    boxes="native extents"; [ $marks = arabic ] && boxes="native extents measured"
    for box in $boxes; do
      $R --strings $TS/strings.transformed-$marks.json $T $box --set main --out out/arabic/linux/tr-$marks-main-$box --label linux-tr-$marks-main-$box
      $R --strings $TS/heldout.transformed-$marks.json $T $box --set heldout --size 102 --width 1920 --sheet-per 3 --out out/arabic/linux/tr-$marks-held-$box --label linux-tr-$marks-held-$box
    done
  done
  ldd /opt/Qt/5.15.2/gcc_64/lib/libQt5Gui.so.5 | grep -ciE "freetype|harfbuzz" || echo "libQt5Gui has no shared freetype/harfbuzz dependency: bundled copies are used"
'
