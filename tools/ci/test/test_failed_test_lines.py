"""tools/ci/failed_test_lines.py: the compact failure summary of the per-test QtTest logs (1.0.4 row 65).

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import os
import subprocess
import sys
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
sys.path.insert(0, CI)
import failed_test_lines as ftl  # noqa: E402

PASSING = """********* Start testing of TestOk *********
Config: Using QtTest library 5.15.2, Qt 5.15.2 (x86_64-little_endian-lp64 shared (dynamic) release build; by GCC 11.4.0), ubuntu 22.04
PASS   : TestOk::initTestCase()
PASS   : TestOk::a()
Totals: 2 passed, 0 failed, 0 skipped, 0 blacklisted, 3ms
********* Finished testing of TestOk *********
"""

FAILING = """********* Start testing of TestBad *********
PASS   : TestBad::initTestCase()
QDEBUG : TestBad::a() some noise
FAIL!  : TestBad::a() Compared values are not the same
   Actual   (x): 1
   Expected (y): 2
   Loc: [../tests/unit/test_bad.cpp(42)]
PASS   : TestBad::b()
XPASS  : TestBad::c() 'x' returned TRUE unexpectedly. ()
   Loc: [../tests/unit/test_bad.cpp(50)]
Totals: 2 passed, 2 failed, 0 skipped, 0 blacklisted, 5ms
********* Finished testing of TestBad *********
"""

FATAL = """********* Start testing of TestDead *********
PASS   : TestDead::initTestCase()
QFATAL : TestDead::boom() ASSERT: "p" in file x.cpp, line 7
   Loc: [x.cpp(7)]
"""

CRASH = """********* Start testing of TestCrash *********
PASS   : TestCrash::initTestCase()
QDEBUG : TestCrash::a() about to die
"""


class Logs:
    def __init__(self, **files):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        for name, text in files.items():
            self.write(name, text)

    def write(self, name, text):
        with open(os.path.join(self.dir, name + ".txt"), "w", encoding="utf-8") as f:
            f.write(text)

    def close(self):
        self.tmp.cleanup()


class SummarizeTests(unittest.TestCase):
    def test_passing_log_is_silent(self):
        self.assertIsNone(ftl.summarize(PASSING.splitlines(), 12))

    def test_windows_writes_the_place_in_its_own_way(self):
        lines = ["FAIL!  : T::a() Compared values are not the same", "   Actual   (x): 1", "   Expected (y): 2", "D:\\a\\test.cpp(12) : failure location", "PASS   : T::b()",
                 "Totals: 1 passed, 1 failed, 0 skipped, 0 blacklisted, 1ms"]
        self.assertEqual(ftl.summarize(lines, 12), lines[:4])

    def test_fail_and_xpass_keep_their_values_and_loc_and_nothing_else(self):
        out = ftl.summarize(FAILING.splitlines(), 12)
        self.assertEqual(out, [
            "FAIL!  : TestBad::a() Compared values are not the same",
            "   Actual   (x): 1",
            "   Expected (y): 2",
            "   Loc: [../tests/unit/test_bad.cpp(42)]",
            "XPASS  : TestBad::c() 'x' returned TRUE unexpectedly. ()",
            "   Loc: [../tests/unit/test_bad.cpp(50)]",
        ])

    def test_qfatal_without_totals(self):
        out = ftl.summarize(FATAL.splitlines(), 12)
        self.assertTrue(out[0].startswith("NO-TOTALS"))
        self.assertIn("QFATAL : TestDead::boom()", " ".join(out))
        self.assertIn("   Loc: [x.cpp(7)]", out)

    def test_crash_prints_no_totals_and_the_last_line(self):
        out = ftl.summarize(CRASH.splitlines(), 12)
        self.assertEqual(len(out), 1)
        self.assertIn("NO-TOTALS", out[0])
        self.assertIn("about to die", out[0])

    def test_empty_log_is_a_failure(self):
        out = ftl.summarize([], 12)
        self.assertIn("NO-TOTALS", out[0])
        self.assertIn("(empty log)", out[0])

    def test_loc_is_not_taken_from_the_next_result(self):
        text = "FAIL!  : T::a() x\nPASS   : T::b()\n   Loc: [other(1)]\nTotals: 1 passed, 1 failed, 0 skipped, 0 blacklisted, 1ms\n"
        self.assertEqual(ftl.summarize(text.splitlines(), 12), ["FAIL!  : T::a() x"])

    def test_cap_per_test(self):
        lines = []
        for i in range(20):
            lines += ["FAIL!  : T::row%d() bad" % i, "   Loc: [f.cpp(%d)]" % i]
        lines.append("Totals: 0 passed, 20 failed, 0 skipped, 0 blacklisted, 1ms")
        out = ftl.summarize(lines, 6)
        self.assertEqual(len(out), 7)
        self.assertEqual(out[0], "FAIL!  : T::row0() bad")
        self.assertIn("34 more", out[-1])

    def test_long_line_is_cut(self):
        out = ftl.summarize(["FAIL!  : " + "x" * 1000, "Totals: 0 passed, 1 failed, 0 skipped, 0 blacklisted, 1ms"], 12)
        self.assertEqual(len(out[0]), ftl.CUT)
        self.assertTrue(out[0].endswith("..."))

    def test_failed_count_without_a_failure_line_is_still_reported(self):
        out = ftl.summarize(["Totals: 3 passed, 1 failed, 0 skipped, 0 blacklisted, 1ms"], 12)
        self.assertIn("1 failed", out[0])


class ReportTests(unittest.TestCase):
    def test_only_failed_tests_get_a_header(self):
        logs = Logs(test_ok=PASSING, test_bad=FAILING, test_dead=FATAL, test_crash=CRASH)
        self.addCleanup(logs.close)
        out = ftl.report(logs.dir)
        headers = [x for x in out if x.startswith("===== FAILED ")]
        self.assertEqual(headers, [
            "===== FAILED test_bad (test_bad.txt)",
            "===== FAILED test_crash (test_crash.txt)",
            "===== FAILED test_dead (test_dead.txt)",
        ])
        self.assertNotIn("test_ok", "\n".join(out))
        self.assertNotIn("some noise", "\n".join(out))
        self.assertNotIn("\nPASS", "\n".join(out))

    def test_nothing_failed(self):
        logs = Logs(test_ok=PASSING)
        self.addCleanup(logs.close)
        out = ftl.report(logs.dir)
        self.assertEqual(len(out), 1)
        self.assertIn("no failing test log", out[0])

    def test_missing_directory(self):
        out = ftl.report(os.path.join(tempfile.gettempdir(), "no-such-test-logs-dir-xyz"))
        self.assertEqual(len(out), 1)
        self.assertIn("no test log directory", out[0])

    def test_newer_than_leaves_out_a_stale_log(self):
        logs = Logs(test_old=FAILING)
        self.addCleanup(logs.close)
        marker = os.path.join(logs.dir, "marker")
        with open(marker, "w") as f:
            f.write("")
        old = time.time() - 100
        os.utime(os.path.join(logs.dir, "test_old.txt"), (old, old))
        logs.write("test_new", FAILING)
        out = ftl.report(logs.dir, newer_than=marker)
        self.assertEqual([x for x in out if x.startswith("=====")], ["===== FAILED test_new (test_new.txt)"])


class CommandLineTests(unittest.TestCase):
    def run_cli(self, *args):
        return subprocess.run([sys.executable, "-I", os.path.join(CI, "failed_test_lines.py"), *args], capture_output=True, text=True)

    def test_exit_code_is_zero_and_the_output_is_greppable(self):
        logs = Logs(test_bad=FAILING)
        self.addCleanup(logs.close)
        r = self.run_cli(logs.dir)
        self.assertEqual(r.returncode, 0)
        self.assertEqual(r.stdout.count("FAIL!"), 1)
        self.assertEqual(r.stdout.count("Loc:"), 2)
        self.assertEqual(r.stdout.count("XPASS"), 1)

    def test_exit_code_is_zero_for_a_missing_directory(self):
        self.assertEqual(self.run_cli("/no/such/dir/for/test-logs").returncode, 0)

    def test_max_lines_argument(self):
        logs = Logs(test_bad=FAILING)
        self.addCleanup(logs.close)
        r = self.run_cli(logs.dir, "--max-lines", "2")
        self.assertIn("4 more", r.stdout)


if __name__ == "__main__":
    unittest.main()
