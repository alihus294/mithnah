# Unit tests of core/prayer (2A). The golden fixtures are compared in tests/golden/prayer_test.cpp.
mithnah_add_unit_test(test_prayer_units TIMEOUT 300)
mithnah_add_unit_test(test_prayer_names)   # row 74: the one table of names (reads remote/protocol/vectors.json, section prayerNames)

# Phase 3 ruling 4: no platform libm function in core/prayer or fdlibm (nm on the two archives; see check_no_libm.cmake).
if(NOT CMAKE_NM)
  message(FATAL_ERROR "prayer_no_platform_libm needs nm (CMAKE_NM is empty)")
endif()
add_test(NAME prayer_no_platform_libm
  COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DPRAYER=$<TARGET_FILE:mithnah_prayer> -DFDLIBM=$<TARGET_FILE:fdlibm>
          -P ${CMAKE_CURRENT_SOURCE_DIR}/check_no_libm.cmake)
set_tests_properties(prayer_no_platform_libm PROPERTIES TIMEOUT 60)
