# legacy-src: the old Electron app's data, frozen

A byte-for-byte copy of the files of the old Electron app that the rebuild's content pipeline, golden generators
and tests still need. The rebuild reads THIS directory and never the Electron-era `src/` tree (ruling 422), so
removing `src/` changes nothing here.

Copied from `src/` at the tag `legacy-electron` (commit 1cb9ce9; 561 files besides this README and the manifest), where `src/main/<x>` became `main/<x>` and
`src/renderer/<x>` became `renderer/<x>`:

| Here | Used by |
|---|---|
| `main/shia-content/` (`data/*.json` 542 decks, `ziyarat.js`, `taqibat.js`, `tasbih.js`, `hijri-events.js`, `duas.js`, `index.js`, `chunker.js`) | `tools/content/migrate.py` (`--check`, `tests/content`), `tools/content/extract-legacy.mjs`, `tests/data/legacy-compare.test.mjs` |
| `main/prayer-times/`, `main/hijri/calendars.js`, `main/location/{cities,timezone-table}.js`, `main/marja/index.js`, `main/auto-content.js` | `tools/content/extract-legacy.mjs`, `tools/golden/gen-*.mjs` (via `gen-prayer.mjs`), `tests/data/legacy-compare.test.mjs`, `tests/fixtures/legacy/oracle.js`, `tests/unit/config/test_config_undo.cpp` (the old Arabic labels in `main/prayer-times/index.js`) |
| `renderer/components/SettingsOverlay.jsx` | `tools/content/extract-legacy.mjs` (the 16 city presets) |

The `ipc.js` files, `hijri/index.js`, `location/index.js` and everything that needs Electron are NOT copied (nothing reads them).

Rules:

* The files are frozen. `MANIFEST.sha256` lists the SHA-256 of every file; `tools/ci/test/test_legacy_fixture.py`
  (run by ci.yml, "Tool sanity") fails on any difference, any missing or extra file.
* A tool or test that needs this data FAILS when it is missing (`deckio.require_legacy_fixture()`, a thrown `require`,
  `QVERIFY2` in `test_config_undo.cpp`). Nothing skips.
* The strings `src/main/...` that remain in `content/` (the `source` field of the decks, `content/data/*.json`
  `sources`) and in `tools/content/legacy-places.json` are provenance names of the original files; they are data, not paths.
