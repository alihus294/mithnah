# Licence notices of the shipped tree

`manifest.json` lists every licence text that ships in `app\licenses\` (the installed folder `...\Mithnah\app\licenses\`), together with the
SHA-256 of its text (LF line endings). `tools/ci/stage.ps1` builds the folder with `tools/ci/licences.py stage`; the launcher's tree manifest and
the update packages cover it because it sits under `app\`. `tools/ci/check_stage.py` (ci.yml, release.yml, build_installer.ps1) fails when a text is
missing or differs from the manifest; the Linux CI job runs `licences.py verify`.

| Origin kind | Meaning |
|---|---|
| `committed` | `texts/<file>`: a copy of the official upstream file (the entry records `url` and `retrieved`) or a notice written for this project (`authored`) |
| `repo` | a licence file already in the source tree (vendored library, fonts, `LICENSE`), copied at stage time so it cannot drift |
| `header-comment` | the notice in the header comment of a vendored source file (fdlibm, qrcodegen), extracted at stage time |

When a library or data source enters the shipped tree: add its text (or a `repo` / `header-comment` entry), run
`python tools/ci/licences.py hashes --repo .` and put the hash in the manifest. `tests` in `tools/ci/test/test_check_stage.py` fail when a
directory under `core/third_party` or `app/third_party` has no entry.

Qt 5.15.2 (LGPL-3.0): dynamically linked, unmodified official binaries. `texts/Source-offer.txt` gives the source (download.qt.io URL and the published
SHA-256 of the source archive), the way to replace the DLLs, and the written offer. `texts/Qt-bundled-*.txt` are the notices of the third-party
code Qt itself contains (qtbase tag v5.15.2, `src/3rdparty`).
