# app/fonts: the two bundled fonts (work order 4-1)

Only these two fonts are ever used to draw text (Phase 0 decisions 1 and 3); the app never falls back to a system font
(`text/text_style.cpp` sets `QFont::NoFontMerging`). Both are static Regular TTFs under the SIL Open Font License 1.1, unmodified,
embedded as Qt resources (`fonts.qrc`) and registered with `QFontDatabase::addApplicationFontFromData` (`font_set.cpp`).
Never synthesise bold (no `setBold`): synthetic bold changes the ink bounds the line-box policy was measured with.

| File | Role | Version | Upstream release asset | Asset SHA-256 | TTF SHA-256 | Licence file |
|---|---|---|---|---|---|---|
| `data/ScheherazadeNew-Regular.ttf` | dua, ziyarah, taqib, Quranic text | 4.500 | https://github.com/silnrsi/font-scheherazade/releases/download/v4.500/ScheherazadeNew-4.500.zip | `49c789c21305bed13d90d7500877b50d62db1e8e4d6f7715178e556319ddbda9` (its SHA-512 equals the upstream `SHA512SUMS.txt` of that release) | `794bac8dc9e83d1d620bc471ea694f5f31d0965ce8006490a79dfc51a2d283b3` | `data/OFL-ScheherazadeNew.txt` |
| `data/NotoNaskhArabic-Regular.ttf` | all UI text (masthead, menus, dialogs, toasts) | 2.021 (`full/ttf/`) | https://github.com/notofonts/arabic/releases/download/NotoNaskhArabic-v2.021/NotoNaskhArabic-v2.021.zip | `6c050ab9bd087d69b733c505a7576e60c528c2f33cd7b91005a5bd7da4514032` | `c9a039ce48a477243c1eb7d561b13de115cfd651d8a83fa42e2f4d63c2e11b00` | `data/OFL-NotoNaskhArabic.txt` |

Provenance: copied byte for byte from `spikes/arabic/fonts/` (Phase 0a) after `sha256sum -c SHA256SUMS`. The upstream archives were downloaded
there on 2026-12-11; upstream publishes no checksum for the Noto zip (trust on first use over HTTPS). They were NOT downloaded again for 4-1.
`tests/unit/app_shell/test_fonts.cpp` recomputes the TTF SHA-256 of the embedded resources and compares it with the table above.

Loading order (phase 4-6 ruling 2): Noto Naskh Arabic before the first paint (everything on the first frame is UI text); Scheherazade New
after the first frame, or on demand when a slideshow needs it earlier (`fonts::ensureLoaded`).
Licence texts are embedded too (`fonts::licenceText`), for the help/about screen and the installer notice.
