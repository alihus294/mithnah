# tz_watch (ruling 600): a running Qt process that prints what the app's own clock class sees (UTC, monotonic, OS offset) while the CI step
# "Time zone change on the runner" changes Windows' zone with tzutil. A test tool: built next to the tests, never installed, never staged (the
# stage and the installer take named files, tools/ci/stage.ps1), run by .github/workflows/ci.yml and judged by tools/ci/check_tz_change.py.
# Added from tests/unit/common/CMakeLists.txt (tests/CMakeLists.txt only discovers tests/unit/*). It has no ctest entry: it only measures. It builds
# on every platform (the Linux jobs compile it with -Werror), only the Windows runner can say anything with it.
add_executable(tz_watch tz_watch.cpp)
set_target_properties(tz_watch PROPERTIES AUTOMOC OFF)
target_link_libraries(tz_watch PRIVATE mithnah_common Qt5::Core)
mithnah_target_defaults(tz_watch)
