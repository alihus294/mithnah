# Unit tests of core/log (work order 3D).
mithnah_add_unit_test(test_log_redact)
mithnah_add_unit_test(test_log_logger TIMEOUT 300)  # includes the 5 x 1 MB rotation run
