# Phase 0a: Arabic text (full tashkeel) with Qt 5.15.2

Question: does Qt 5.15.2 (official binaries, Linux gcc_64 and Windows win32_mingw81) draw dua/Quran text correctly, and with which font and engine?

| File | Role |
|---|---|
| `select_strings.py` -> `strings.json` | 73 strings from `src/main/shia-content/data/*.json` (densest tashkeel, mark stacks, honorifics, U+FDF2, U+FDFA, Persian letters, Arabic-Indic digits, long lines, rare marks, ayah-end U+06DD, ornate brackets) plus 4 UI-style synthetic strings (the data has no line mixing Arabic-Indic and Latin digits). Deterministic. |
| `fonts/` | Amiri 1.003, Noto Naskh Arabic 2.021, Scheherazade New 4.500 (OFL, SHA-256 and sources in `fonts/README.md`, `SHA256SUMS`) |
| `render/` | `arabic-render` (Qt GuiPrivate). Path A `--shaper qt`: QTextLayout, Qt's bundled HarfBuzz 1.7.4. Path B `--shaper hb`: HarfBuzz 15.0.0 compiled into the app from the upstream tarball (`hb15/fetch.py`), Qt only itemizes, QGlyphRun draws. Writes `glyphs.json`, `png/`, `sheets/`. |
| `reference.py`, `requirements-reference.txt` | HarfBuzz references: `reference-modern.json` (uharfbuzz 0.57.0 = HarfBuzz 15.0.0, hash-pinned) and `reference-hb174.json` (upstream HarfBuzz 1.7.4 built by `hb174/build.sh` = the version inside Qt 5.15.2) |
| `compare.py` | the gate (G0..G5, thresholds in its docstring). stdlib only. `--selftest` |
| `line-box-policy.json` | extra room above/below/beside the font's own line box that the app must reserve |
| `run-linux.sh` | local Linux run in the `mithnah-qt` docker image |
| `../../.github/workflows/spike-arabic.yml` | CI: linux, windows (windows-2022, official Qt win32_mingw81 + MinGW 8.1), compare |

Local: `docker build -t mithnah-qt spikes/env && spikes/arabic/run-linux.sh`, download the CI artifact `arabic-windows` into `out/arabic/windows`, then
`python3 spikes/arabic/compare.py out/arabic/linux out/arabic/windows`.

## 0a-2: path A + Scheherazade New + pack-time transform (decided pipeline)

Phase 0 decided path A (Qt-native QTextLayout) with Scheherazade New for dua/Quranic text. 0a-2 confirms it on transformed text and on a held-out set.

| File | Role |
|---|---|
| `transform.py` | the pack-time digit+marks transform (canonical spec, normative test cases, `--selftest`). `tools/content/pack.py` must implement exactly that spec |
| `select_heldout.py` -> `heldout_strings.json` | 40 strings that are not in `strings.json` (long dua lines and joined paragraphs, densest tashkeel, mark stacks, digit+marks, ayah signs, ligatures, UI lines). Deterministic |
| `reference-{modern,hb174}[-heldout]-transformed.json` | HarfBuzz references of the transformed main and held-out strings (CI regenerates them and `cmp`s) |
| `render/main.cpp` | new: `--line-box native\|policy\|extents\|measured`, `--set`, `--sheet-per`; meta records `strings_sha256`. `extents` = ascent/descent/lineGap/side from hhea, OS/2 and head; `measured` = extents united with the real glyph bounds of each wrapped line |
| `compare.py` | new: `--font KEY`, `--transform`, `--require-native` (see its docstring) |

Held-out render: wall size 102 px (`clamp(64px, min(5.8vw, 9.5vh), 140px)` at 1920x1080, `src/renderer/styles.css:776`), wrapped at 1920 px.

```bash
spikes/arabic/run-linux.sh      # also renders the transformed main + held-out sets (native / extents / measured line boxes)
python3 spikes/arabic/compare.py --require-native --font ScheherazadeNew --transform out/arabic/linux out/arabic/windows
```
