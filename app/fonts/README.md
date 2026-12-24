# app/fonts: the bundled fonts (work order 4-1; the bold: ruling 887)

Only these two families are ever used to draw text (Phase 0 decisions 1 and 3); the app never falls back to a system font
(`text/text_style.cpp` sets `QFont::NoFontMerging`). They are static TTFs under the SIL Open Font License 1.1, unmodified,
embedded as Qt resources (`fonts.qrc`) and registered with `QFontDatabase::addApplicationFontFromData` (`font_set.cpp`).
Never synthesise bold: a synthetic bold changes the ink bounds the line-box policy was measured with. Bold is the UI family's own file, asked for with
`text::TextStyle::weight`; its ascent and descent (1069 / 634 of 1000) equal the Regular's.

| File | Role | Version | Upstream release asset | Asset SHA-256 | TTF SHA-256 | Licence file |
|---|---|---|---|---|---|---|
| `data/ScheherazadeNew-Regular.ttf` | dua, ziyarah, taqib, Quranic text | 4.500 | https://github.com/silnrsi/font-scheherazade/releases/download/v4.500/ScheherazadeNew-4.500.zip | `49c789c21305bed13d90d7500877b50d62db1e8e4d6f7715178e556319ddbda9` (its SHA-512 equals the upstream `SHA512SUMS.txt` of that release) | `794bac8dc9e83d1d620bc471ea694f5f31d0965ce8006490a79dfc51a2d283b3` | `data/OFL-ScheherazadeNew.txt` |
| `data/NotoNaskhArabic-Regular.ttf` | all UI text (masthead, menus, dialogs, toasts) | 2.021 (`full/ttf/`) | https://github.com/notofonts/arabic/releases/download/NotoNaskhArabic-v2.021/NotoNaskhArabic-v2.021.zip | `6c050ab9bd087d69b733c505a7576e60c528c2f33cd7b91005a5bd7da4514032` | `c9a039ce48a477243c1eb7d561b13de115cfd651d8a83fa42e2f4d63c2e11b00` | `data/OFL-NotoNaskhArabic.txt` |
| `data/NotoNaskhArabic-Bold.ttf` | the wall's strong text (clock, times, mosque, date) | 2.004 (hinted) | not a release asset: the file of the Ubuntu package `fonts-noto-core` (`/usr/share/fonts/truetype/noto/`) | not recorded | `b5cbcb561b4b540ff11d7b6934577dbbbbb9e1d152d47f6f31f19176d58ff39c` | `data/OFL-NotoNaskhArabic.txt` |

The bold is version 2.004 while the Regular is 2.021: it is the file the approved pictures were drawn with. The bold of the 2.021 release has not
been compared with it.

Provenance of the two Regular files: copied byte for byte from `spikes/arabic/fonts/` (Phase 0a, now only in the git history) after `sha256sum -c SHA256SUMS`. The upstream archives were downloaded
there on 2026-12-11; upstream publishes no checksum for the Noto zip (trust on first use over HTTPS). They were NOT downloaded again for 4-1.
`tests/unit/app_shell/test_fonts.cpp` recomputes the TTF SHA-256 of the embedded resources and compares it with the table above.

Loading order (phase 4-6 ruling 2): Noto Naskh Arabic (Regular and Bold) before the first paint (everything on the first frame is UI text); Scheherazade New
after the first frame, or on demand when a slideshow needs it earlier (`fonts::ensureLoaded`).
Licence texts are embedded too (`fonts::licenceText`), for the help/about screen and the installer notice.
