cmake_minimum_required(VERSION 3.16)
project(arabic-render LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Qt5::GuiPrivate: QTextEngine / QFontEngine are needed to read HarfBuzz clusters and the font engine type
# (no public API exposes either). The official Qt 5.15.2 binaries ship these private headers.
find_package(Qt5 5.15 REQUIRED COMPONENTS Gui)

add_executable(arabic-render main.cpp)
target_link_libraries(arabic-render PRIVATE Qt5::Gui Qt5::GuiPrivate)
target_compile_options(arabic-render PRIVATE -Wall -Wextra)

# Path B ("app-owned shaper"): HarfBuzz is compiled into the executable from the upstream release tarball's single-file
# amalgamation (src/harfbuzz.cc; no FreeType/ICU/GLib backends). Pass -DHARFBUZZ_SRC=<extracted harfbuzz-X.Y.Z dir>
# (spikes/arabic/hb15/fetch.py downloads and hash-checks it).
if(HARFBUZZ_SRC)
  add_library(hb15 STATIC ${HARFBUZZ_SRC}/src/harfbuzz.cc)
  target_include_directories(hb15 PUBLIC ${HARFBUZZ_SRC}/src)
  target_compile_definitions(hb15 PRIVATE HB_NO_MT)
  target_compile_options(hb15 PRIVATE -w -fno-exceptions -fno-rtti)
  set_target_properties(hb15 PROPERTIES POSITION_INDEPENDENT_CODE ON)
  target_link_libraries(arabic-render PRIVATE hb15)
  target_compile_definitions(arabic-render PRIVATE USE_APP_HARFBUZZ)
endif()

if(WIN32)
  target_compile_definitions(arabic-render PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 UNICODE _UNICODE)
  target_compile_options(arabic-render PRIVATE -march=i686 -msse2)
  if(HARFBUZZ_SRC)
    target_compile_options(hb15 PRIVATE -march=i686 -msse2)
    target_compile_definitions(hb15 PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601)
  endif()
endif()
