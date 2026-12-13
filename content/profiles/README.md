# Region profiles (phase 7 rulings 180-186)

One file per region. The build picks one with the CMake option `MITHNAH_REGION_PROFILE` (default `ahsa`);
`tools/content/gen_region_profile.py` turns it into `<build>/core/config/generated/region_profile_data.h`, and
`core/config` takes its fresh-install defaults from that header (`config::buildRegion()`, `config/region_profile.h`).
No file is read at run time. A new region is a new file here plus the build option; no code changes.

`test_config_profiles` (ctest) checks every file in this folder (the gate of ruling 182).

## Format `mithnah-region-profile/1`

| key | type | rule |
|---|---|---|
| `schema` | string | `"mithnah-region-profile/1"` |
| `id` | string | `[a-z][a-z0-9_]*`, equal to the file name without `.json` |
| `place.cityId` | integer | an id in `content/data/cities.json` |
| `place.nameAr` | string | the Arabic display name: the city's `ar`, or the `ar` of a shortcut in `cities.json` that points at `cityId`. Shown in «هل المسجد في {الاسم}؟» |
| `place.lat`, `place.lng` | numbers | equal to the city row's coordinates, unless `place.coordinatesReason` says why not |
| `place.coordinatesReason` | string, optional | why the coordinates differ from the city row |
| `zone` | string | an IANA zone present in `content/tz/` |
| `method` | string | one of the 15 method ids (explicit; not `Auto`) |
| `methodReason` | string, optional | required when region detection (`content/data/regions.json`) gives another method for `place` |
| `calendar` | string | `jafari`, `umm-al-qura` or `islamic-civil` |
| `pinnedChecks` | array, optional | `{ "date": "YYYY-MM-DD", "prayer": "fajr"\|"sunrise"\|"dhuhr"\|"asr"\|"maghrib"\|"isha", "expected": "HH:MM", "source": "..." }`: computed with the profile's place, method and zone and compared to the minute. Evidence, not a target (ruling 175) |
| `events`, `marjas` | reserved | a per-region set, unused in this release (ruling 185); a file that sets them is refused for now |

Unknown keys are refused.
