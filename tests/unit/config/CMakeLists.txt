# Unit tests of core/config (work order 3A).
mithnah_add_unit_test(test_config_schema TIMEOUT 300)      # rules + seeded property tests
mithnah_add_unit_test(test_config_store)
mithnah_add_unit_test(test_config_undo)
mithnah_add_unit_test(test_config_day)
mithnah_add_unit_test(test_config_power_cut TIMEOUT 600)   # every cut point x every post-cut disk state, via 3-0 MemoryFileOps
mithnah_add_unit_test(test_config_stale_mark_power_cut TIMEOUT 600)   # the same for the stale mark of last-good (ruling 75)
# QtTest ends a program after 300 s whatever ctest allows; the sanitizer build comes close to that.
set_property(TEST test_config_power_cut test_config_stale_mark_power_cut APPEND PROPERTY ENVIRONMENT "QTEST_FUNCTION_TIMEOUT=600000")
# The region profile gate (phase 7 ruling 182): every content/profiles/*.json against the bundled data; the build's profile is the one named.
mithnah_add_unit_test(test_config_profiles)
target_compile_definitions(test_config_profiles PRIVATE "MITHNAH_REGION_PROFILE_NAME=\"${MITHNAH_REGION_PROFILE}\"")
mithnah_add_unit_test(test_config_region_keep)   # ruling 173: imports and existing configs keep their place; only a first run takes the region
