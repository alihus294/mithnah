**CR-2 continued, core/config and core/geo, ccd4d15: ACCEPTED, no blockers.** I read the code only, as asked (no docker). On an archive of ccd4d15 I ran two read-only scripts: `hygiene.sh` reports OK, and the generator produces the ahsa header.

- **Parser on hostile input** (`core/geo/coordinate_text.cpp`):
  - Every result goes through `checked()` (`:41-45`), which rejects NaN, infinity and out-of-range values; an overflowing digit string becomes infinity and is refused.
  - Arabic-Indic and Persian digits, «٫», «،» and bidi marks are normalised (`:22-38`).
  - The expensive `shape` regex runs only when exactly two numbers were found (`:178`).
  - A 10,000-character input is tested (`test_geo_coordinate_text.cpp:76`).
  - I recomputed the plus-code decode for `7HQF9H7Q+V3` by hand and got the vector's value.
- **Nearest place** (`nearest_place.cpp:8-15`): the great-circle formula is correct, with the `min(1,a)` clamp; invalid points give nothing; at equal distance the profile's place wins.
- **Gate** (`test_config_profiles.cpp:196-340`): it covers every check in rulings 182, 187/189, 191, 197 and 198 (city row and point or a reason, zone loads, the 15 concrete methods, region detection or a methodReason, pinned checks, places with an Arabic name, own places within the radius, 500 m unless both marked distinct, defaults pass schema validation). Each check has a test row that breaks it.
- **Config fallback** (`schema.cpp:225-232`): a broken method beside a valid point takes the detected method, which `regions.cpp:62,92` guarantees is concrete. Without a valid point it keeps the build region's method (ruling 188). The NaN default `Location` (`schema.h:76-79`) is always filled: every Config is built from `defaultConfig()`, a parsed file or an assigned value.
- **Core rules**: core/geo uses QtCore only (QRegularExpression, QUrl), reads no clock, and opens no files.

**Not blocking:**
- `-40.7 N` is taken as south: a minus sign is not refused when a hemisphere letter contradicts it.
- DMS accepts minutes and seconds of 60 or more (`:153`).
- The parser has no input length cap; PCRE2's default match limit bounds the cost.
- 20 places in `ahsa.json` are still marked `proposed` and need the owner's confirmation.

Not checked: nothing was built or run under the parser (no docker), and the phone page's JS parser was not reviewed.
