# The rules of an update package: paths and sizes

One rule set for the three programs that judge a package (rulings 423, 446, 447):

- the **app** (the "device"), before it stages a package: `core/update`;
- the **launcher**, before it builds `app.new\` from what was staged: `launcher/core/formats.cpp`;
- the **builder**: `tools/update/mup.py`, used by `mkupdate.py`, by `sign.py` (it signs nothing that breaks a rule, ruling 826, and `--verify` is the
  owner's gate before publishing) and by `tools/ci/mup_tool.py check` (`release.yml` runs it on every package it builds). `mup_tool.py unpack` applies
  only the app's path rules, to the whole package before it writes a file (ruling 827).

**The verdicts are equal.** On every path and tree the launcher says what the app says, in both directions, but for the recorded deviation D2 below. A
looser launcher would be a gap in the defence; a stricter one would throw away a package that the app then stages again. The builder says what the app
says, and has two rules of its own (B1, B2): being stricter is safe only there.

**The vectors** are `tests/data/update_package_rules.json`: rows of `paths` and `trees` with the app's verdict (`device`) and, where it differs, the
`builder`'s and the `launcher`'s; the table of digits of P10; the `limits`; and every path of the published packages (`released`), which must stay accepted.
They run in `tests/unit/update/test_update_rules.cpp` (app), `tests/unit/launcher/test_launcher_rules.cpp` (launcher) and
`tests/unit/update/test_update_tools.py` (builder). A rule changes only here, in the vectors and in all three programs together.

**Before changing a rule, think of the walls in the field.** `launcher.exe` is replaced only by the installer, never by an update package (ruling 451), and
each wall verifies the next package with the app it runs now. So the builder must refuse whatever any released app or launcher refuses, and no rule may
refuse a path that was published.

## Paths

A refused path is `update.bad_path` in the app (a file name in the zip or a path in the manifest), `staging.malformed` in the launcher, and
`unsafe path ...` with exit code 2 (`mkupdate.py`) or `INVALID` with exit code 1 (`sign.py`, `mup_tool.py check` and `unpack`) in the builder.

In the app all of them are in `validatePackagePath` of `core/update/path_rules.cpp`, in the launcher in `isSafeRelativePath` of `launcher/core/formats.cpp`, in the
builder in `check_path` of `tools/update/mup.py`; the table names only what is elsewhere.

| Id | Rule | Elsewhere |
|---|---|---|
| P1 | 1 to 200 bytes of UTF-8 | |
| P2 | valid UTF-8: no overlong form, no surrogate (U+D800-DFFF), nothing above U+10FFFF | app: `validatePackagePathUtf8` for the bytes of a zip name, the unpaired-surrogate check for a manifest path; launcher: `nextCodePoint` |
| P3 | no control character (below 0x20, and 0x7F) | |
| P4 | none of `\ : < > " \| ? *` | |
| P5 | does not start with `/` | |
| P6 | the whole path is not `.mithnah-tree`, in any ASCII case (the launcher's own file) | |
| P7 | at most 16 segments | |
| P8 | no segment is empty, `.` or `..` | |
| P9 | no segment ends in `.` or a space (Windows drops them) | |
| P10 | no `~` followed by a decimal digit of the BMP (8.3 aliases, `PROGRA~1`) | the 37 runs of ten digits are `bmp_decimal_zeros` in the vectors; launcher: `kDecimalZeros`; builder: `_BMP_DECIMAL_ZEROS`; app: `QChar::isDigit()` |
| P11 | no segment is a DOS device name. What counts is the segment up to its first `.`, without the spaces at its end, in any case: `CON PRN AUX NUL CONIN$ CONOUT$ CLOCK$`, `COM` and `LPT` with one of `0`-`9` `¹` `²` `³` | app: `isDeviceName`; launcher: `isReservedDeviceName` (its data-folder rule uses it too); builder: `_DEVICES` |
| B1 | builder only: at most 110 UTF-16 units, so that the path fits the 260-character limit of Windows in a user's folder | `build_path_violation`, `MAX_BUILD_PATH_UNITS` |
| B2 | builder only: ASCII | `build_path_violation` |

- **P10 stops at U+FFFF on purpose** (decision D3). The app looks at one UTF-16 unit at a time and never sees a digit above it, and so do the walls in the field.
- **P11 and U+0131.** The app upper-cases the name with `QString::toUpper()`, which turns U+0131 (dotless i) into `I`: `conın$` is `CONIN$` there. The launcher
  therefore reads U+0131 as `i` in a device name. It is the only character outside ASCII that becomes a letter of these names.

## Trees

Windows compares names without case, so these hold for the paths of one package together. Errors as above.

| Id | Rule | App | Launcher | Builder |
|---|---|---|---|---|
| S1 | no two paths are equal when case is ignored | `parseManifest` in `core/update/manifest.cpp` | `parseManifest` in `launcher/core/formats.cpp` | `tree_conflict` in `tools/update/mup.py` |
| S2 | no path is a file and also a directory of another path | same | same | same |
| S3 | a directory is spelled one way in every path | same | same | same |

**Deviation D2 (accepted, ruling 447).** The app folds case by Unicode (`QString::toCaseFolded()`), the launcher in ASCII only. Two paths that differ only in the
case of a letter outside ASCII are refused by the app and accepted by the launcher; their rows carry `"launcher":"accept"`. No package reaches the difference: the
app judges it first, and B2 keeps such a name out of everything the builder accepts.

## The manifest header and its keys

Before the paths, the app refuses a manifest whose header is wrong (`parseManifest`, `core/update/manifest.cpp`). The builder's signing gate (`manifest_violation` in
`tools/update/mup.py`, used by `sign.py` before it signs and with `--verify`, by `mkupdate.py` and by `mup_tool.py check` and `rules`) refuses the same, so that nothing is signed or
published that every wall refuses. The launcher has no part in it (it reads the tree the app staged).

| Rule | The app refuses | Line of `manifest.cpp` |
|---|---|---|
| H1 | a manifest that is not a JSON object, or has a key other than `format product version kind baseVersion files` | 64, 66 |
| H2 | `format` that is not the number 1 | 67 |
| H3 | `product` that is not the string `mithnah` | 70 |
| H4 | `version` that is not `N.N.N` (digits only, at most 9 each: `01.0`, `1.0`, `1.0.0.0`, a number are refused) | 74, `core/src/version.cpp:31` |
| H5 | `kind` that is not `full` or `delta`; a full package with `baseVersion`; a delta without a valid `baseVersion`, or one that is not older than `version` | 79-89 |
| H6 | `files` that is not an array, or is empty | 93, 95 |
| H7 | a file entry that is not an object, has a key other than `path size sha512 source`, or a `path` that is not a string | 101-104 |
| H8 | a `size` that is not a whole number from 0 to 256 MiB (the builder takes integers only); a `sha512` that is not 128 lowercase hex digits | 112, 117 |
| H9 | a `source` other than `package` or `base`; `base` in a full package | 121-127 |

`tests/unit/update/test_update_tools.py` (`test_manifest_header`) holds one vector for each refusal and one for each valid variant that the app takes, and checks that the
line it names says the same. The builder also refuses `NaN`, `Infinity` and a key that occurs twice in the manifest, which Python would read and Qt would not.

## Limits

| Id | Limit | App | Launcher | Builder (`tools/update/mup.py`) |
|---|---|---|---|---|
| L1 | 1 to 5000 files | `kMaxFiles`, `core/update/manifest.h` | `kMaxFiles` | `MAX_FILES` |
| L2 | one file at most 268435456 bytes (256 MiB) | `kMaxFileBytes`, `manifest.h` | `kMaxFileBytes` | `MAX_FILE_BYTES` |
| L3 | all files at most 1073741824 bytes (1 GiB) | `kMaxTreeBytes`, `manifest.h` | `kMaxTreeBytes` | `MAX_TREE_BYTES` |
| L4 | the manifest at most 4194304 bytes | `kMaxManifestBytes`, `manifest.h` | - | `MAX_MANIFEST_BYTES` |
| L5 | the `.mup` file 1 to 1073741824 bytes, at most 6000 zip entries | `kMaxPackageBytes`, `manifest.h`; `kMaxZipBytes`, `kMaxZipEntries`, `zip_reader.h` | - | `MAX_PACKAGE_BYTES`, `MAX_ZIP_ENTRIES` |
| L6 | the feed at most 65536 bytes | `kMaxFeedBytes`, `feed.h` | - | `MAX_FEED_BYTES` |
| L7 | 1 to 16 packages in the feed | `kMaxFeedPackages`, `feed.h` | - | `MAX_FEED_PACKAGES` |

In the app a limit that is passed is `update.too_large` (L2: `update.bad_manifest`; L7 and the sizes named in a feed: `update.bad_feed`), in the launcher
`staging.malformed`, in the builder `limit <name>: ...`.
