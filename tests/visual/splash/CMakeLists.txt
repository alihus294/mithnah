# The words on the launcher's splash (rulings 828-832). Included from tests/unit/launcher/CMakeLists.txt (CONVENTIONS 2b).
# golden/splash-strip-*.png are more than goldens: launcher/splash/make_splash.py turns them into launcher/win/splash_words.inc, which is what ships.
# Compared exactly only where the pixels are reproducible (the dev image, or MITHNAH_GOLDENS=1); MITHNAH_UPDATE_GOLDENS=1 rewrites them.
mithnah_add_unit_test(test_splash_golden TIMEOUT 180 LIBRARIES mithnah_launcher_core mithnah_app_fonts mithnah_app_theme Qt5::Gui)
target_include_directories(test_splash_golden PRIVATE "${PROJECT_SOURCE_DIR}" "${PROJECT_SOURCE_DIR}/tests/visual/settings")
target_compile_definitions(test_splash_golden PRIVATE "MITHNAH_VISUAL_GOLDEN_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/golden\"")
set_property(TEST test_splash_golden APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${PROJECT_SOURCE_DIR}/tests/unit/app_shell/lsan.supp:print_suppressions=0:fast_unwind_on_malloc=0")
