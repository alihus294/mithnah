# The real exe as a process (7-INT): a poisoned environment, two starts on one data folder, exit codes. Pulled in by
# tests/unit/integration/CMakeLists.txt.
if(TARGET mithnah)
  mithnah_add_unit_test(test_app_process TIMEOUT 240 LIBRARIES Qt5::Gui)
  add_dependencies(test_app_process mithnah mithnah_int_pack)
  # the offscreen platform plugin of this Qt, staged next to a copy of the exe the way tools/ci/stage.ps1 lays plugins out
  get_target_property(_int_offscreen Qt5::QOffscreenIntegrationPlugin LOCATION)
  target_compile_definitions(test_app_process PRIVATE "MITHNAH_INT_PACK=\"${MITHNAH_INT_PACK}\"" "MITHNAH_EXE=\"$<TARGET_FILE:mithnah>\""
    "MITHNAH_OFFSCREEN_PLUGIN=\"${_int_offscreen}\"")
  # the child is the whole app: see app_smoke for why LeakSanitizer is off (Qt's offscreen plugin and fontconfig)
  set_property(TEST test_app_process APPEND PROPERTY ENVIRONMENT "ASAN_OPTIONS=detect_leaks=0:abort_on_error=0")
endif()
