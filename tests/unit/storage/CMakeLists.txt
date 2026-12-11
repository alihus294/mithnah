# Unit tests of core/storage (work order 3-0).
mithnah_add_unit_test(test_storage_power_cut TIMEOUT 300)  # every cut point x every post-cut disk state
mithnah_add_unit_test(test_storage_durable)
mithnah_add_unit_test(test_storage_platform)
