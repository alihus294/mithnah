# Work order 1C report

## Status
| Check | Result |
|---|---|
| Node deep-compare of the data files against the old modules | **PASS**, 10/10 tests. |
| Python TZif reader reproduces `tests/golden/tz-offsets.json` | **PASS**, 0 differences on 76 zones. |
| `cities.json` schema, provenance and sanity tests | **PASS**, 11 Python tests. |
| Re-run on final HEAD `7f656fa` | **PASS** (output below). |
| CI | **NOT WIRED.** No workflow runs `tests/data`; workflow files are 1A's. There is no CI run URL. |

Tests were run locally only. Everything is pushed to `origin/rebuild`. The main commit is `afdd74a`. 1A's push carried it to origin, so I did not push it myself. `7f656fa` is my follow-up fix, which I pushed.

## Evidence
`tests/data/run.sh` on HEAD `7f656fa`:
```
ℹ tests 10
ℹ pass 10
ℹ fail 0
Ran 16 tests in 5.031s
OK
```
- **Other checks:** `build-tz.py --check` exited 0, and `extract-legacy.mjs --check` printed `ok` for all 9 files.
- **Mutation checks:** I changed one event day and, separately, swapped two entries in the region priority list. The tests failed each time. I restored both files.
- **The 10 node tests:**
  - events, marjas, methods, regions, tasbih
  - auto-content, aliases and display order, places
  - events-review consistency
  - the extractor `--check`
- **Counts:**
  - 37 events and 13 marjas, as expected.
  - 16 methods = the `Auto` sentinel plus 15 concrete methods. The method parameters equal the factory output and the params block of each `tests/golden/prayer-<id>.json.gz`.
  - 51 `LEGACY_ORDER` ids, all of which exist as decks.
  - 10 aliases, each resolved through the old `getDua()`.
- **Region priority:** replayed against all points in `tests/golden/legacy-auto-region.json`, over 1000.
- **Auto-content:** a data-driven re-implementation of `pickAutoDeck` matched the old function on more than 800 combinations of events, weekday and Hijri month.
- **Old count mismatches:**
  - The old city list has 126 entries, not 110.
  - The old timezone table has 55 zones, not 58.
- **TZif checks:**
  - The reader compares every sample (offset, `+HH:MM` and local wall time).
  - It compares the transition list, rebuilt both with the generator's scan-and-bisect and straight from the TZif table.
  - A second pass forces every instant from 2026-03-10 onward onto the POSIX footer. Only `Africa/Casablanca` differs, as expected, because its Ramadan table cannot be written as a footer. That is why I chose `-b fat`.
  - The reader raises an error instead of falling back to the last ttinfo.

## Files written
My own files, all committed:
- **Extractor and generators**
  - `tools/content/extract-legacy.mjs`
  - `tools/content/build-cities.py`
  - `tools/content/build-tz.py`
- **Data**
  - `content/data/{events,marjas,methods,regions,tasbih,auto-content,aliases,display-order,cities}.json`
  - `content/tz/` holds 359 TZif files plus `manifest.json`.
- **Review list:** `content/review/events-review.tsv`
- **Tests:** `tests/data/{legacy-compare.test.mjs, tzif.py, test_tz_golden.py, test_cities_schema.py, run.sh}`

Files outside the named list, and why each exists:
- `tools/content/legacy-places.json`: the raw old city list, the 16 settings presets and the timezone table. It is the input of `build-cities.py`.
- `tools/content/legacy-geoname-map.json`: a hand-reviewed map from each old place name to a GeoNames id, matched by name and never by old coordinates.
- `tools/content/geonames-sources.json`: the pinned URL, SHA-256, size and last-modified date of each GeoNames file used.
- `tools/content/README-data.md`: how to regenerate everything.
- `content/review/cities-ar-review.tsv`: 34 places where the old Arabic spelling differs from GeoNames, or GeoNames has none.

The commit trailer says "Claude Sonnet 5.5", which is the real model. The task text said Opus 5.5.

## Sizes
| File | Bytes |
|---|---|
| `cities.json` | 2,222,217 raw, 997,263 gzip |
| `content/tz` | 439,325 total (393,329 for the 359 zones, plus manifest) |
| `content/data` | 2,263,887 total |

For comparison, a `cities5000` build would be 4,483,287 raw and 1,990,459 gzip, with 70,215 cities. I did not choose it.

## Facts verified
- **GeoNames licence.** CC BY 4.0, from line 6-7 of https://download.geonames.org/export/dump/readme.txt (SHA-256 `b1957379…ef2c5`). The terms page https://www.geonames.org/export/ confirms it, asks for credit and allows commercial use.
- **City files.** All downloaded 2026-12-11 from https://download.geonames.org/export/dump/:

  | File | Size (bytes) | SHA-256 |
  |---|---|---|
  | `cities15000.zip` | 3,371,002 | `fea1f632a5e1ed396be293c35cbd3a775181ccc766210b396b0f95f324033ab1` |
  | `cities5000.zip` | 5,736,724 | `7967c03e…bedb17` |
  | `cities1000.zip` | 11,117,484 | `a3d82a9f9d26bda5f3f7b7e91b541fe046c8f25e51d7a3104b8c12e6be818ac3` |
  | `alternateNamesV2.zip` | 205,223,079 | `666e8ba3…8bbf8` |

  Short hashes are shortened for the report. The full SHA-256 values for `cities15000`, `cities5000`, `alternateNamesV2` and the three country files are in `tools/content/geonames-sources.json`, which `build-cities.py` enforces.
- **Country files.** `IQ.zip`, `SY.zip` and `BH.zip` came from the same server. I used them for three places the city dumps lack.
- **Not pinned.**
  - `cities1000.zip` and `iso-languagecodes.txt` were fetched but are not in the pin file. I used `cities1000` only to check coverage.
  - GeoNames keeps no old snapshots, so the hashes identify the snapshot but cannot restore it.
- **Why 15000.** All 133 old places and 16 presets are in `cities15000` except Kadhimiya, Sayyidah Zaynab and Diraz. Those three are also missing from `cities5000` and `cities1000`. I took them from the Iraq, Syria and Bahrain country files, so `cities.json` has 34,274 + 3 = 34,277 cities and 356 zones.
- **Wrong old coordinates.**
  - GeoNames differs from the old file by 509 km for Hail, 180 km for Kerman, 109 km for Ahvaz, 80 km for Mosul, 67 km for Ganja, 54 km for Diwaniyah, 39 km for Karaj, 38 km for Hillah and 29 km for Tyre. That is nine places, not five.
  - Diraz's longitude was also wrong in the old file (50.60 against 50.47).
  - The test pins the five named places to five distinct GeoNames ids.
- **tzdata.** Pinned release 2026e, the version the golden fixtures were made with.
  - tzdata and tzcode tarballs from https://data.iana.org/time-zones/releases/.
  - tzdata 2026e SHA-256 `b26882805f26aac59d5b222978e6580484b834ccdc98be89df2f05a6dc53a652`.
  - tzcode 2026e SHA-256 `cc3d27ca2a0d8399504551b920970d80af83bfb9c216e8082a15491921935d54`.
  - zic was built from the tzcode source inside the `mithnah-qt` docker image and run with `-b fat -L /dev/null`.
  - Both hashes are in the script and in `content/tz/manifest.json`, along with a SHA-256 per file.
  - I did not verify the `.asc` GPG signatures.
- **Zone set.** The zone files cover the cities' zones, the 76 golden zones, the old timezone table and UTC.

## Assumed or not verified
- **Arabic names.** Source priority is the old curated spelling, then the GeoNames `ar` alternate name, then null. 8,913 of 34,277 places (26%) have an Arabic name. That is 133 from the old list and 8,780 from GeoNames. 25,364 (74%) have none.
- **Name clean-up.** GeoNames names have vowel marks removed. I could not drop the Persian letters 29 names contain, because no alternative existed for them.
- **Event dates and wording.** I did not check any Arabic wording or religious dates.
- **My own knowledge.** Candidate dates for the missing events in `events-review.tsv` come from my own knowledge and are labelled UNVERIFIED. The file has 44 rows: 29 OK, 4 FLAG, 4 NOTE and 7 MISSING.

## Open items for the director
1. **tzdata version.**
   - I pinned 2026e to match the golden fixtures, but 2026e is already wrong for `America/Havana` from 2026-11-01. Cuba stays on -04, which only 2026f has.
   - 2026f also passes the golden check with zero differences, because none of the 76 golden zones is affected.
   - Compared with 2026e, 2026f changes 16 zone files: Havana plus 15 Brazilian zones, with 1965/66 data changes.
   - Switching is one flag, `build-tz.py --version 2026f`, plus regenerating `content/tz`. Decide which to ship.
2. **Event dates (religious review).** Unchanged, as ordered. Four are flagged with the spec's alternatives:
   - `imam-hadi-shahadah`, currently 12/3, versus 7/3 or 6/25.
   - `masumah-shahadah`, currently 11/10, versus 4/10 or 4/12.
   - `prophet-hijra`, currently 3/8, versus 3/1.
   - `imam-sajjad-birth`, currently 8/5, versus 5/15.
   - Missing events: the shahadah of Imam al-Askari, which the spec names, plus six more Imam birth and shahadah dates I found by gap-checking. Candidate dates for all of them are unverified.
3. **Doubts in the extracted data.** Copied verbatim and not corrected:
   - The `UmmAlQura` description says "120 min in Ramadan", which the app never applied.
   - `QatifShia` says "after maghrib", but `adhan` counts from sunset.
   - `Imam Rida shahadah` is on day 30 of Safar.
   - Two zahra rows sit under wrong month comments in the old source.
   - `EVENT_TO_DECK` maps only 9 events.
4. **Jerusalem.** GeoNames labels the old "Al-Quds" entry as `IL`; the old file said `PS`. I kept GeoNames' value and the Arabic name القدس. Decide how to label the country.
5. **Ahsa preset.** It is a region, so I mapped it to Al Hufuf (109571).
6. **5000 vs 15000.** `cities15000` omits small villages, so those operators fall back to manual coordinates. The `cities5000` option costs about 2.3 MB more raw (1.0 MB more gzip). Choose.
7. **Country names and admin regions.** I left them out of `cities.json`, so same-named places in one country look identical in a list. Add them if wanted.
8. **CI.** 1A, or whoever owns the workflows, needs a step that runs `tests/data/run.sh`. It needs `npm ci` in `tools/golden` first. The `build-tz` regeneration needs docker.
9. **Review list for cities.** `content/review/cities-ar-review.tsv` lists the 34 places where the old Arabic spelling differs from GeoNames or GeoNames has none.
