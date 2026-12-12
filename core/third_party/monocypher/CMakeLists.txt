# Monocypher 4.0.3, vendored unmodified; provenance and SHA-256 in README.md. Target name `monocypher` is required by core/CMakeLists.txt.
# monocypher.c: core primitives; monocypher-ed25519.c: the standard RFC 8032 Ed25519 (SHA-512) that core/update verifies with.
# (Monocypher's own crypto_eddsa_* hashes with BLAKE2b and is NOT standard Ed25519; core/update never calls it.)
add_library(monocypher STATIC monocypher.c monocypher-ed25519.c)
target_include_directories(monocypher PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
mithnah_third_party_defaults(monocypher)
