# tz_watch (ruling 600): a running Qt process that prints what the app's own clock class sees (UTC, monotonic, OS offset) while the CI step
# "Time zone change on the runner" changes Windows' zone with tzutil. A test tool: built next to the tests, never installed, never staged (the
# stage and the installer take named files, tools/ci/stage.ps1), run by .github/workflows/ci.yml and judged by tools/ci/check_tz_change.py.
# Added from tests/unit/common/CMakeLists.txt (tests/CMakeLists.txt only discovers tests/unit/*). It has no ctest entry: it only measures. It builds
# on every platform (the Linux jobs compile it with -Werror), only the Windows runner can say anything with it.
add_executable(tz_watch tz_watch.cpp)
set_target_properties(tz_watch PROPERTIES AUTOMOC OFF)
target_link_libraries(tz_watch PRIVATE mithnah_common Qt5::Core)
mithnah_target_defaults(tz_watch)

# clock_watch and time_jump_probe (M-J plan, Phase 0): the same kind of tool for a set clock. clock_watch prints what each clock a jump detector could
# compare sees (monotonic, GetTickCount64, the unbiased interrupt time, UTC) and the power and time-change messages of a hidden window;
# time_jump_probe runs the real TimeSource, plain and tied, over a memory store. Run by the ci job `clock-set` (never in the rehearsal, ruling 259),
# judged by tools/ci/check_clock_set.py. No ctest entry, never installed or staged.
add_executable(clock_watch clock_watch.cpp)
set_target_properties(clock_watch PROPERTIES AUTOMOC OFF)
target_link_libraries(clock_watch PRIVATE mithnah_common Qt5::Core)
mithnah_target_defaults(clock_watch)

add_executable(time_jump_probe time_jump_probe.cpp)
set_target_properties(time_jump_probe PROPERTIES AUTOMOC OFF)
target_link_libraries(time_jump_probe PRIVATE mithnah_time mithnah_common Qt5::Core)
mithnah_target_defaults(time_jump_probe)
