# Monocypher 4.0.3 (vendored)

- **What:** Monocypher, a small audited crypto library in portable C99. We use only the optional standard Ed25519 (RFC 8032, SHA-512)
  signature check `crypto_ed25519_check` and `crypto_sha512` (core/update). Monocypher's default `crypto_eddsa_*` uses BLAKE2b and is
  not Ed25519; it is not used.
- **Source:** official release https://github.com/LoupVaillant/Monocypher/releases/download/4.0.3/monocypher-4.0.3.tar.gz
  (byte-identical to https://monocypher.org/download/monocypher-4.0.3.tar.gz), fetched 2026-12-12. Release date 2026-06-15;
  4.0.3 fixes a timing leak in EdDSA/Ed25519 signing (signing never happens on the device; we only verify).
- **Archive SHA-256:** `8cc9bc341a66249016db9bd70e9142d8d0aef9945973744b1ac05dbc55d8ee66`
  **Archive SHA-512** (equals the upstream `monocypher-4.0.3.tar.gz.sha512`):
  `40904ada5c7ee4f7741733e38b69a30a4b0561cbffba5ffe7c2dce16136d540251ec0d9056ff606510d3b5b708fb8a40db7e0870d4a0b2dc17ba2bfb880f8965`
- **Licence:** dual, CC0-1.0 or BSD-2-Clause (choose either); `LICENCE.md` is the upstream file, unmodified.
- **Unmodified:** the files below are byte-identical to the archive (`src/` and `src/optional/` flattened into this directory; the
  optional file includes `"monocypher.h"` by plain name, so no edit is needed). Our additions: `CMakeLists.txt`, this file.
- **Build flags:** `mithnah_third_party_defaults` only (architecture and fp flags, upstream warning level, no `-Werror`).

## SHA-256 of the vendored files
```
57eb914fc88136119bd41655cccb8c250048bf54d470540625186f8ab16f64be  monocypher.c          (src/monocypher.c)
c494da712122da7ff679fdcf318a5317e84972b6c950fe9d896212947797facd  monocypher.h          (src/monocypher.h)
60fce3578fb00b00da96490653d993c4cb427b1e1be38183285c66e04d22cc18  monocypher-ed25519.c  (src/optional/monocypher-ed25519.c)
abc4fad381879f5c29176ebe014b9189956b3dfe0a3e36459b6990bc57212380  monocypher-ed25519.h  (src/optional/monocypher-ed25519.h)
5f8360e4c06ddcc584bdb4b210c6af824c4bb301e6a9a521869b6d90795ca4b3  LICENCE.md
```
