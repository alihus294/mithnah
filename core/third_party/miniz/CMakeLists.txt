# miniz 3.1.2 (amalgamated release), vendored unmodified; provenance and SHA-256 in README.md. Target name `miniz` is required by
# core/CMakeLists.txt.
# PUBLIC definitions (every user must see the same configuration as the library):
#   MINIZ_NO_STDIO   no fopen: zip files are read through our own callback over QFile, which handles Unicode (Arabic) Windows paths;
#                    miniz's narrow fopen would not.
#   MINIZ_NO_TIME    no time()/localtime(): core never reads the OS clock (CONVENTIONS section 2); entry timestamps are not used.
#   MINIZ_NO_ZLIB_COMPATIBLE_NAMES  no global `inflate`, `crc32`, ... names that could collide with another zlib in the process.
add_library(miniz STATIC miniz.c)
target_include_directories(miniz PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(miniz PUBLIC MINIZ_NO_STDIO MINIZ_NO_TIME MINIZ_NO_ZLIB_COMPATIBLE_NAMES)
mithnah_third_party_defaults(miniz)
