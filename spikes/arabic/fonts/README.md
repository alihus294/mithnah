# Candidate Arabic fonts (all SIL Open Font License 1.1, static Regular TTFs, unmodified)

| File | Version | Upstream release asset | Asset SHA-256 | Licence |
|---|---|---|---|---|
| `Amiri-Regular.ttf` | 1.003 | https://github.com/aliftype/amiri/releases/download/1.003/Amiri-1.003.zip | `81af0aff7d2086d8af24cea7202f7546130997982534691373485cd96744d05e` | `OFL-Amiri.txt` (as shipped in the zip) |
| `NotoNaskhArabic-Regular.ttf` | 2.021 (`full/ttf/`) | https://github.com/notofonts/arabic/releases/download/NotoNaskhArabic-v2.021/NotoNaskhArabic-v2.021.zip | `6c050ab9bd087d69b733c505a7576e60c528c2f33cd7b91005a5bd7da4514032` | `OFL-NotoNaskhArabic.txt` |
| `ScheherazadeNew-Regular.ttf` | 4.500 | https://github.com/silnrsi/font-scheherazade/releases/download/v4.500/ScheherazadeNew-4.500.zip | `49c789c21305bed13d90d7500877b50d62db1e8e4d6f7715178e556319ddbda9` (SHA-512 `4ff5d859...` equals the upstream `SHA512SUMS.txt` of that release) | `OFL-ScheherazadeNew.txt` |

`SHA256SUMS` lists the SHA-256 of the three TTFs as committed; `compare.py` refuses to run if the font Qt loaded differs (it hashes cmap+GSUB+GPOS of the TTF and of the font engine's tables).
Upstream publishes no checksum for the Amiri and Noto zips; their hashes above are those of the files downloaded on 2026-12-11 (trust on first use over HTTPS from the upstream GitHub releases).
Fonts are static, not variable: Qt 5.15 + the bundled FreeType does not instantiate variable fonts reliably.
