# Tests of the phone remote server (work order 5A). Added by remote/server/CMakeLists.txt when MITHNAH_BUILD_TESTS is on.
mithnah_add_unit_test(test_remote_protocol LIBRARIES mithnah_remote_server)
mithnah_add_unit_test(test_remote_units LIBRARIES mithnah_remote_server)
mithnah_add_unit_test(test_remote_connection LIBRARIES mithnah_remote_server)
mithnah_add_unit_test(test_remote_server LIBRARIES mithnah_remote_testkit TIMEOUT 240)

# Raw sockets against the testhost executable: broken HTTP, broken frames, slow clients, floods (README S15). Python, standard library only.
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
  add_test(NAME test_remote_raw COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/raw_suite.py" $<TARGET_FILE:remote-testhost>)
  # The gate (README S15): 20 consecutive runs in a sanitizer build. Elsewhere two runs keep the suite quick.
  set(_remote_flood_runs 2)
  if(MITHNAH_SANITIZE)
    set(_remote_flood_runs 20)
  endif()
  add_test(NAME test_remote_flood COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/flood_suite.py" $<TARGET_FILE:remote-testhost> --runs ${_remote_flood_runs})
  # A PC that only connects, faster than accept() can follow (CR-1 B1): the event loop must keep its turns. About 20 seconds.
  add_test(NAME test_remote_accept_storm COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/accept_storm.py" $<TARGET_FILE:remote-testhost>)
  set_tests_properties(test_remote_raw test_remote_flood test_remote_accept_storm PROPERTIES TIMEOUT 900 RUN_SERIAL ON
    ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;ASAN_OPTIONS=detect_leaks=1:abort_on_error=0;UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1")
else()
  message(WARNING "No Python 3: the raw-socket and flood tests of the remote server are not registered")
endif()
