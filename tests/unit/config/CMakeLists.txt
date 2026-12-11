# Unit tests of core/config (work order 3A).
mithnah_add_unit_test(test_config_schema TIMEOUT 300)      # rules + seeded property tests
mithnah_add_unit_test(test_config_store)
mithnah_add_unit_test(test_config_undo)
mithnah_add_unit_test(test_config_power_cut TIMEOUT 600)   # every cut point x every post-cut disk state, via 3-0 MemoryFileOps
