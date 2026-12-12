# qrcodegen (Project Nayuki "QR Code generator library", C version)

Vendored unmodified; used only by `app/pairing` to draw the pairing QR code.

| | |
|---|---|
| Upstream | https://github.com/nayuki/QR-Code-generator (site: https://www.nayuki.io/page/qr-code-generator-library) |
| Version | v1.8.0, tag object resolves to commit `720f62bddb7226106071d4728c292cb1df519ceb` |
| Files | `c/qrcodegen.c`, `c/qrcodegen.h`, `Readme.markdown` (kept here as `UPSTREAM-README.markdown`), fetched from `https://raw.githubusercontent.com/nayuki/QR-Code-generator/v1.8.0/<path>` on 2026-12-12 |
| Licence | MIT, "Copyright (c) Project Nayuki". The full MIT text is in the header of `qrcodegen.c` / `qrcodegen.h` and in the Licence section of the upstream readme. (The tag has no separate LICENSE file: `raw.githubusercontent.com/.../v1.8.0/LICENSE` returns 404.) |
| Why the C version | It reports "data too long" by returning false; the C++ version throws, and our code does not throw (CONVENTIONS section 3). |

SHA-256:
```
300eff07ee25baaa7578f20284411638154716379437391e7e689c0e6ce81403  qrcodegen.c
e82df4bff37d18b5863b9e7486fe6bda1b6cda8c3b9ecebfec473907265cb589  qrcodegen.h
0f8441b248157c13e43c8963ffe1af9eabb3287e24871303c8b16395b6cb7a01  UPSTREAM-README.markdown
```
