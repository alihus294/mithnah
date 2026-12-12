# Unit tests of the launcher core (work order 6A). The core is Qt-free; the tests use QtTest like every other unit test.
mithnah_add_unit_test(test_launcher_formats LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_supervisor LIBRARIES mithnah_launcher_core)
mithnah_add_unit_test(test_launcher_fault_injection LIBRARIES mithnah_launcher_core TIMEOUT 600)
