# Unit tests of core/time (work order 2B). The 76-zone golden comparison lives in tests/golden/tz_test.cpp.
mithnah_add_unit_test(test_time_posix_tz)
mithnah_add_unit_test(test_time_tzif TIMEOUT 300)
mithnah_add_unit_test(test_time_zone)
mithnah_add_unit_test(test_time_source)
