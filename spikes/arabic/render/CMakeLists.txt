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
if(WIN32)
  target_compile_definitions(arabic-render PRIVATE _WIN32_WINNT=0x0601 WINVER=0x0601 UNICODE _UNICODE)
  target_compile_options(arabic-render PRIVATE -march=i686 -msse2)
endif()
