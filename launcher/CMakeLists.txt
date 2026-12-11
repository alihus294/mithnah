# launcher: Win32 only, no Qt, no Qt headers. Phase 1 stub: starts app\mithnah.exe and forwards its exit code.
# On Linux the launcher is not built (the Phase 6 logic will be a portable state machine tested on Linux; the Win32 shell is Windows-only).
if(WIN32)
  add_executable(mithnah-launcher WIN32 main.cpp)
  set_target_properties(mithnah-launcher PROPERTIES OUTPUT_NAME launcher AUTOMOC OFF)
  target_compile_options(mithnah-launcher PRIVATE -municode)
  # Fully static: the launcher sits next to app\ (not inside it), so it cannot share the MinGW runtime DLLs that live in app\.
  # It is a separate process, so a second copy of the runtime is harmless. Imports then are system DLLs only (checked by PE audit).
  target_link_options(mithnah-launcher PRIVATE -municode -static -static-libgcc -static-libstdc++)
  mithnah_target_defaults(mithnah-launcher)
else()
  message(STATUS "launcher: Windows-only target, skipped on ${CMAKE_SYSTEM_NAME}")
endif()
