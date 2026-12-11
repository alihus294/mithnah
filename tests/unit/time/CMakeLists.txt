# Unit tests of core/time (work order 2B). The 76-zone golden comparison lives in tests/golden/tz_test.cpp.
mithnah_add_unit_test(test_time_posix_tz)
mithnah_add_unit_test(test_time_tzif TIMEOUT 300)
mithnah_add_unit_test(test_time_zone)
mithnah_add_unit_test(test_time_source)
# Ruling 6: core ProposalOutcome -> time.synced outcome / error code (remote/protocol/time_sync_reply.h, header-only until Phase 5).
mithnah_add_unit_test(test_time_sync_reply)
target_include_directories(test_time_sync_reply PRIVATE "${PROJECT_SOURCE_DIR}/remote")
