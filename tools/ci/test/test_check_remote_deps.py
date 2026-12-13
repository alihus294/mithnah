import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import check_remote_deps as c  # noqa: E402

TARGETS = """remote/server/libmithnah_remote_server.a: CXX_STATIC_LIBRARY_LINKER__mithnah_remote_server_Release
remote/server/CMakeFiles/mithnah_remote_server.dir/server.cpp.o: CXX_COMPILER__mithnah_remote_server_Release
tests/x/test_a: CXX_EXECUTABLE_LINKER__test_a_Release
"""
QUERY = """remote/server/libmithnah_remote_server.a:
  input: CXX_STATIC_LIBRARY_LINKER__mithnah_remote_server_Release
    remote/server/CMakeFiles/mithnah_remote_server.dir/server.cpp.o
    remote/server/CMakeFiles/mithnah_remote_server.dir/pairing.cpp.o
  outputs:
    tests/x/test_a
"""
DEPS = """remote/server/CMakeFiles/mithnah_remote_server.dir/server.cpp.o: #deps 3, deps mtime 1 (VALID)
    /src/remote/server/server.cpp
    /src/core/security/device_tokens.h
    /usr/include/stdio.h

remote/server/CMakeFiles/mithnah_remote_server.dir/pairing.cpp.o: #deps 2, deps mtime 1 (VALID)
    /src/remote/server/pairing.cpp
    /src/core/security/random_source.h
"""


class Parse(unittest.TestCase):
    def test_library_and_objects(self):
        self.assertEqual(c.library_file(TARGETS, "mithnah_remote_server"), "remote/server/libmithnah_remote_server.a")
        self.assertIsNone(c.library_file(TARGETS, "nothing"))
        self.assertEqual(len(c.objects_of(QUERY)), 2)      # the test program under `outputs:` is not an object

    def test_clean_deps_pass(self):
        problems, n = c.check(c.parse_deps(DEPS))
        self.assertEqual((problems, n), ([], 2))

    def test_each_forbidden_header_is_caught_even_when_transitive(self):
        for h in ("/src/core/security/secrets_store.h", "/src/core/security/pin_worker.h", "/src/core/security/usb_pin_reset.h", "/src/core/security/pin.h",
                  "C:\\src\\core\\security\\pin.h"):
            planted = DEPS.replace("/usr/include/stdio.h", h)
            problems, _ = c.check(c.parse_deps(planted))
            self.assertEqual(len(problems), 1, h)
            self.assertIn("server.cpp.o depends on", problems[0])

    def test_other_headers_with_similar_names_do_not_trip_it(self):
        planted = DEPS.replace("/usr/include/stdio.h", "/src/core/security/device_pin.h")
        self.assertEqual(c.check(c.parse_deps(planted))[0], [])
        planted = DEPS.replace("/usr/include/stdio.h", "/src/core/prayer/pin.h")
        self.assertEqual(c.check(c.parse_deps(planted))[0], [])

    def test_nothing_read_is_a_failure_not_a_pass(self):
        self.assertTrue(c.check({})[0])
        self.assertTrue(c.check(c.parse_deps("a.o: deps not found\n"))[0])
        self.assertTrue(c.check(c.parse_deps("a.o: #deps 0, deps mtime 1 (VALID)\n"))[0])


if __name__ == "__main__":
    unittest.main()
