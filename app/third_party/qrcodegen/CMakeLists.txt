# Project Nayuki QR Code generator, C version 1.8.0, vendored unmodified (provenance in README.md). Built from app/pairing/CMakeLists.txt
# through add_subdirectory (app/third_party has no CMakeLists of its own: app/CMakeLists.txt would demand a mithnah_app_third_party target).
add_library(qrcodegen STATIC qrcodegen.c)
target_include_directories(qrcodegen PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
mithnah_third_party_defaults(qrcodegen)
# Plain C: no moc. Without this AUTOMOC adds a generated file outside any third_party folder, which the W2 flag check then refuses.
set_target_properties(qrcodegen PROPERTIES AUTOMOC OFF)
