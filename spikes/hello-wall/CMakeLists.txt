cmake_minimum_required(VERSION 3.16)
project(hello-wall LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets WebSockets)

add_executable(hello-wall main.cpp)
target_link_libraries(hello-wall PRIVATE Qt5::Widgets Qt5::WebSockets)

# W2: own code builds with warnings as errors on every platform.
target_compile_options(hello-wall PRIVATE -Wall -Wextra -Werror)

if(WIN32)
  # W2: Windows 7 SP1 API floor (headers expose nothing newer than 0x0601), 32-bit i686 + SSE2 baseline.
  target_compile_definitions(hello-wall PRIVATE
    _WIN32_WINNT=0x0601 WINVER=0x0601 NTDDI_VERSION=0x06010000 UNICODE _UNICODE)
  target_compile_options(hello-wall PRIVATE -march=i686 -msse2)
  set_target_properties(hello-wall PROPERTIES WIN32_EXECUTABLE ON)
  # Qt DLLs ship their own libgcc_s_dw2-1 / libstdc++-6 / libwinpthread-1, so our exe links the
  # runtime DYNAMICALLY and shares that single copy (see spikes/README.md for the rationale).
  # Subsystem 6.1 stated explicitly so the PE header never claims a newer minimum than Win7.
  target_link_options(hello-wall PRIVATE -Wl,--major-subsystem-version,6 -Wl,--minor-subsystem-version,1
    -Wl,--major-os-version,6 -Wl,--minor-os-version,1)
endif()
