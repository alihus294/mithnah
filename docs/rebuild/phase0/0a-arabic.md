# Work order 0a report: Arabic (full tashkeel) with Qt 5.15.2, Linux and official Windows build

## Status

| Check | Result |
|---|---|
| `python3 spikes/arabic/compare.py out/arabic/linux out/arabic/windows` | **PASS, exit 0**. It gates path B only (see Problems). Local Linux (docker) against the Windows artifact of CI run 48820365588. |
| CI run | **green**: https://github.com/alihus294/mithnah/actions/runs/48823374002 (head 0e09608, jobs linux, windows, compare all success) |
| G0 integrity (TTF hashes, loaded tables equal TTF, no fallback font, no .notdef) | PASS, all 18 configs |
| G1 glyph IDs + clusters vs HarfBuzz reference, **path B** (HarfBuzz 15.0.0 in the app, QGlyphRun) | PASS, 3/3 fonts, all 6 configs, 447 items each, advances/offsets diff 0.000 px |
| G1 **path A** (Qt shapes with QTextLayout) vs HarfBuzz 15.0.0 | **FAIL**, all 3 fonts (reported, not gating): Amiri 31 of 447 items, Noto Naskh 31, Scheherazade New 11 |
| G1L path A vs HarfBuzz 1.7.4 (the version Qt 5.15.2 bundles) | PASS, 0 differences in 447 items x 3 fonts. This shows the Qt dump and the reference recipe match, so the G1 failure in path A is HarfBuzz version drift and not a test artefact. |
| G2 clipping with the line box the app would get by default (native) | **FAIL**. Ink leaves the QTextLine box on 62/81 lines for Amiri, 21/81 for Noto Naskh and 18/81 for Scheherazade New. Needed extra room: Amiri +36 px above and +17 below (0.64 / 0.30 em at 56 px); Noto +21 above (0.38 em), 0 below; Scheherazade +32 above, +11 below (0.57 / 0.20 em). |
| G2 with `line-box-policy.json` (extra room above, below and 0.05 em at each side) | PASS, 3/3 fonts, every config on both platforms and both paths |
| G3 Linux FreeType vs Windows FreeType pixels (threshold: same size, bbox edges within 1 px, at most 0.5% of ink pixels differ by more than 64/255) | PASS. Path A: 0.0000% material pixels, max mean abs diff 0.046. Path B: max 0.0232% material pixels (Noto), max bbox delta 1 px. |
| G4 engine proof | PASS (table below) |
| G5 shaping identical across all configs of a path | PASS |
| `compare.py --selftest` | ok |

## Evidence

**G4, real `QFontEngine::type()` read from the official Windows build:**
- `-platform windows` with default hinting: `Win(GDI)`.
- `-platform windows` with `PreferNoHinting`: `DirectWrite`.
- `-platform windows:fontengine=freetype`: `Freetype`.
- Linux: `Freetype`.
- The "default" engine on Windows depends on the hinting preference, so I ran both hinting settings. Path B shows the same three engines through QRawFont.
- `compare.py` also checks that the recorded command line contains `fontengine=freetype` exactly for the Freetype runs.

**Tail of the CI compare step:**
```
== RESULT: PASS   (G0 ok, G1L ok, G3 ok, G4 ok, G5 ok; path B PASS with 3/3 fonts passing G1+G2; path A (Qt-native) FAIL with 0/3 fonts, reported only (use --require-native to gate))
```

**CI also did the following, and all steps passed:**
- Regenerated both references with the pinned uharfbuzz 0.57.0 and the freshly built HarfBuzz 1.7.4, and `cmp`'d them to the committed `reference-modern.json` and `reference-hb174.json`.
- Ran `compare.py --selftest`.

**CI artifacts of run 48823374002:**
- `arabic-linux`.
- `arabic-windows`: 12 configs, about 118 MB.
- `arabic-evidence`: everything plus `report/compare-report.{txt,json}`.
- I could not list their sizes in the last call (API timeout).

**Negative tests I ran locally** by corrupting copies of the data. Flipping one glyph id gave G1 `FAIL(1 items)`. Damaging a PNG gave G3 FAIL. The native line box fails G2 while the policy box passes, so the detector can fail.

**What Qt 5.15.2 gets wrong on path A (31/31/11 items):**
- U+06DD ayah-end sign followed by digits: 21 items for Amiri and Noto, 1 for Scheherazade. Amiri and Noto draw an empty ring with the digits beside it, while Scheherazade New draws the digits inside the ring.
- A digit followed by waqf/small marks (for example `١ۚ`): 10 items in every font. Qt puts the mark glyph before the digit glyph, so the mark lands in the wrong place.
- HarfBuzz 1.7.4, built from upstream, reproduces Qt's output exactly, so the cause is the old bundled HarfBuzz.

**Windows GDI** (default engine, default hinting) rounds advances to whole pixels and gives different line metrics: all 73 images per font differ in size from the FreeType render. **DirectWrite** differs from FreeType by up to 6% (Amiri), 16% (Noto) and 8% (Scheherazade, path B) of ink pixels. Only FreeType is pixel-identical across Linux and Windows.

**Run details:**
- Windows runner: `windows-2022`, official Qt 5.15.2 `win32_mingw81`, MinGW 8.1.0 (the same toolchain as 0b).
- Linux Qt: official gcc_64. `ldd libQt5Gui.so.5` shows no shared FreeType or HarfBuzz, so both platforms use Qt's bundled copies.

**Recommendation:**
1. **Pipeline:** path B. The app links HarfBuzz >= 15 (a single `harfbuzz.cc`; it compiled and passed on MinGW 8.1 with `-march=i686`), uses Qt only for itemizing and drawing, and draws with QGlyphRun. This keeps Qt's DLLs unmodified (W1 holds).
2. **Font:** Scheherazade New 4.500 as the body font. It is the only one that is nearly right even with Qt-native shaping, and it renders ayah numbers inside their rings. Noto Naskh Arabic is the compact alternative, needing the least headroom (0.45 em top). Amiri needs the most (0.70 em top, 0.35 em bottom) and is the one that breaks worst on path A. All three pass on path B.
3. **Engine:** FreeType with hinting off: `-platform windows:fontengine=freetype` plus `QFont::PreferNoHinting`. It is the only engine whose output matches Linux.
4. **Layout rule:** reserve the per-font room from `spikes/arabic/line-box-policy.json` (top/bottom/side in em) around every line. The default Qt line box clips tashkeel.

**PNG paths for the vision review.**
- **Where:** the sheets are 1648 px wide, 6 strings each, 13 per font per config, with the string id, category and engine in the label. Use `out/arabic/windows/` (and `out/arabic/linux/`) `<config>/sheets/<FontKey>-NN.png`, NN = 01..13. FontKey is `Amiri-Regular`, `NotoNaskhArabic-Regular` or `ScheherazadeNew-Regular`.
- **Priority 1, path B on FreeType** (the recommended config): `windows/hb-freetype-hintnone/sheets/*.png`, 39 files.
- **Priority 2, path A on Windows FreeType**: `windows/freetype-hintnone/sheets/*.png`, to see the Qt-native defects.
- **Priority 3:** `windows/hb-default-hintnone/sheets/*.png` (DirectWrite) and `windows/hb-default-hintdefault/sheets/*.png` (GDI).
- **Also:** `linux/hb-freetype-hintnone/sheets/*.png` and `linux/freetype-hintnone/sheets/*.png`.
- **Per-string PNGs:** `<config>/png/<FontKey>/<id>.png`. Lines on padded bands: `<id>.bands.png`.
- **Not exhaustive:** I only looked at a handful of Windows path B sheets (Scheherazade New 01, Noto Naskh 08) and some Linux ones. They looked correct, with ﷺ and ﷲ ligatures, ayah numbers in rings, and mixed Latin/Arabic-Indic digits ordered correctly. This is not the critical-reviewer's vision review.

## Files written

All committed and pushed to `rebuild`.
- `/home/ali/work/mithnah/.github/workflows/spike-arabic.yml`
- `/home/ali/work/mithnah/spikes/arabic/`
  - `select_strings.py`, `strings.json` (73 strings, deterministic)
  - `fonts/`: 3 TTFs, 3 `OFL-*.txt`, `SHA256SUMS`, `README.md` (upstream URLs and hashes)
  - `render/CMakeLists.txt`, `render/main.cpp`
  - `reference.py`, `reference-modern.json`, `reference-hb174.json`, `requirements-reference.txt` (hash-pinned)
  - `hb174/build.sh`, `hb174/hb174-shape.cc`
  - `hb15/fetch.py` (HarfBuzz 15.0.0 tarball, SHA-256 `968536e9…44df`)
  - `compare.py`, `common.py`, `line-box-policy.json`, `run-linux.sh`, `README.md`
- Local outputs are in `/home/ali/work/mithnah/out/arabic/` (gitignored). `out/arabic/windows` is from run 48820365588.

## Facts verified (source) vs assumed

**Verified:**
- Qt 5.15.2 bundles HarfBuzz 1.7.4: https://raw.githubusercontent.com/qt/qtbase/v5.15.2/src/3rdparty/harfbuzz-ng/src/hb-version.h
- The Qt shaping recipe (kern only, no context, output reversed for RTL, cluster loop) comes from https://raw.githubusercontent.com/qt/qtbase/v5.15.2/src/gui/text/qtextengine.cpp. My Python port of the cluster loop matches Qt's output exactly.
- Fonts come from the upstream releases linked in `fonts/README.md`. The Scheherazade zip's SHA-512 equals the upstream `SHA512SUMS.txt`.
- Official aqt Qt on both OSes ships the private headers, and `GuiPrivate` linked fine with MinGW.
- uharfbuzz 0.57.0 bundles HarfBuzz 15.0.0, taken from `uharfbuzz.version_string()`.

**Assumed or not verified:**
- The Amiri and Noto zip hashes are trust-on-first-use; upstream publishes no checksums. The same applies to the HarfBuzz 1.7.4 and 15.0.0 tarballs.
- FreeType version was not read from the binaries. Both sides are Qt's bundled copy (`ldd` plus the bit-identical path A renders).
- No human or religious text review was done.
- The local `compare.py` run used the Windows artifact from run 48820365588. I did not re-download the artifact from the green run 48823374002. The renderer code was identical between them; only `compare.py` and the README changed.
- The Windows runner OS build string was printed in CI but I did not record it here.
- I did not measure memory, CPU or render time.

## Problems and recommendations

1. **Gate interpretation, for the director.** Path A (plain Qt 5.15.2 text) does fail the literal "glyph IDs and clusters equal the HarfBuzz reference" check against a current HarfBuzz, and its Quranic ayah-number and digit+waqf-mark output is visibly wrong in Amiri and Noto. `compare.py` therefore gates path B and only reports path A. `--require-native` makes it gate path A too, and it then exits non-zero. If the project insists on Qt-native shaping, Scheherazade New is the only workable font, with those 11 items remaining. Fonts with the ayah-ring GSUB tricks need path B.
2. **Line box.** The native Qt line box clips marks for every font. Ink also leaves the right edge by 1-2 px for glyphs that overhang. The 0.05 em side room in the policy covers that, and the policy numbers came from the Linux native run plus margin. Real layouts must reserve this room.
3. **String count is 73, not about 60.** It includes forced rare cases and 4 synthetic UI strings (the data has no line mixing Arabic-Indic and Latin digits).
4. **GDI and DirectWrite.** Do not leave the Windows engine on default. It silently depends on the hinting preference (GDI with hinting on, DirectWrite with it off) and shifts glyph positions. Use the explicit FreeType option.
5. **Open design point for path B.** The spike draws single lines (no wrapping). Production needs its own line breaking and justification on top of HarfBuzz output (the wrapped QTextLayout path is path A only). That was not built or measured.
6. **Three-string pixel gate at 56 px only.** Other sizes and bold weights were not tested. The thresholds were fixed in `compare.py` before the Windows data existed.
