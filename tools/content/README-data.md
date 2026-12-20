# Data files (work order 1C)

`content/data/*.json`, `content/tz/` and `content/review/cities-ar-review.tsv` are generated; do not edit by hand. `content/review/events-review.tsv` is hand-maintained.

| Output | Generator | Inputs |
|---|---|---|
| `content/data/{events,marjas,methods,regions,tasbih,auto-content,aliases,display-order}.json`, `tools/content/legacy-places.json` | `node tools/content/extract-legacy.mjs` (`--check` compares without writing) | old modules in the frozen copy `tests/fixtures/legacy-src/main/` (see its README.md; never edited, and the Electron-era `src/` is not read), adhan 4.4.3 from `tools/golden/node_modules` |
| `content/data/cities.json`, `content/review/cities-ar-review.tsv` | `python3 tools/content/build-cities.py --dir <geonames cache> [--download]` | GeoNames dumps pinned by SHA-256 in `geonames-sources.json`; `legacy-places.json`; `legacy-geoname-map.json` (hand-reviewed) |
| `content/data/countries-ar.json` | `python3 tools/content/build-countries.py --dir <cldr cache> [--download] [--check]` | Unicode CLDR 46.0 `territories.json` (ar), URL and SHA-256 pinned in `cldr-sources.json`; licence text `tools/content/cldr/LICENSE` (Unicode License V3; `packaging/licenses/manifest.json` must list it) |
| `content/tz/**`, `content/tz/manifest.json` | `python3 tools/content/build-tz.py [--check]` (needs docker + image `mithnah-qt`; downloads tzdata/tzcode from data.iana.org, hashes pinned in the script) | zone list = zones of `cities.json` + `tests/golden/tz-offsets.json` + old timezone table + UTC |
| `content/review/events-review.tsv` | hand-maintained (no generator); `tests/data/legacy-compare.test.mjs` keeps its ids and month/day equal to `events.json` | `content/data/events.json`, spec notes |

Order: extract-legacy, build-cities, build-tz. Checks: `tests/data/run.sh`.

GeoNames data is CC BY 4.0: credit "GeoNames (https://www.geonames.org)" wherever the city list is shown or documented.
GeoNames dumps change daily and old snapshots are not kept; the pinned hashes identify the snapshot used (retrieved 2026-12-11).

City names (ruling 9): the UI shows `ar` when it is not null, else the GeoNames ascii `name`; a search matches both (and the Arabic label of a shortcut that points at the city); rules and reference code in `cityname.py`, vectors in `tests/data/city_search_vectors.json`. `ar` = old app spelling (cities.js, timezone-table.js, SettingsOverlay presets) else a GeoNames Arabic name that passes the Arabic-script filter of `build-cities.py`. `python3 tools/content/cities_size.py` reports the packed size (limit 1,000,000 bytes; trim only above it).

Country names (ruling 152): Unicode CLDR 46, Unicode License V3, credit "Unicode CLDR (https://cldr.unicode.org)" next to the GeoNames credit. The app prints a country only from this table; a code that is not in it has no line.
