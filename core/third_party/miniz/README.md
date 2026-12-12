# miniz 3.1.2 (vendored)

- **What:** miniz, single-file deflate/inflate and zip reader/writer (amalgamated release files `miniz.c` + `miniz.h`). core/update reads
  `.mup` packages (zip) with it; tests also use its heap writer to build hostile packages.
- **Source:** official release asset https://github.com/richgel999/miniz/releases/download/3.1.2/miniz-3.1.2.zip, fetched 2026-12-12
  (release 2026-07-01, `MZ_VERSION` "11.3.2" inside).
- **Archive SHA-256:** `f0446d863f9c19926ad9483c523fdc42e42b8d4a6a431d27e09d49c79a140d9a`
- **Licence:** MIT (`LICENSE`, upstream file unmodified; Copyright 2013-2014 RAD Game Tools and Valve Software, 2010-2014 Rich Geldreich
  and Tenacious Software LLC).
- **Unmodified:** `miniz.c`, `miniz.h`, `LICENSE` are byte-identical to the archive. Our additions: `CMakeLists.txt`, this file.
- **Configuration** (PUBLIC compile definitions in `CMakeLists.txt`, not edits): `MINIZ_NO_STDIO` (reads go through a QFile callback,
  so Unicode Windows paths work), `MINIZ_NO_TIME` (core never reads the OS clock), `MINIZ_NO_ZLIB_COMPATIBLE_NAMES`.
- **Build flags:** `mithnah_third_party_defaults` only (no `-Werror`).

## SHA-256 of the vendored files
```
e2c1aeb66eef9191d8c3feb164db2def2335a61d039bf04ed849f6b042433b30  miniz.c
b53b62ed122e559b8f679e3cb787a0b0035fe87a58f909da0e44931678f4e85f  miniz.h
0115478d567121238cf6cc1c0c361926cf07a49d9e4c9e66da97fac6a01646b3  LICENSE
```
