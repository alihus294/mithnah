"""Self-test of tools/ci/check_test_shards.py:  python3 -m unittest discover -s tools/ci/test"""
import contextlib
import io
import os
import re
import sys
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import check_test_shards as C  # noqa: E402

FULL = ["test_a", "test_b", "test_slow", "test_int_remote"]


def check(first, second, heavy, full=FULL, second_names=("test_slow",), heavy_names=("test_int_remote",)):
    return " ".join(C.problems(full, list(first), list(second), list(heavy), list(second_names), list(heavy_names)))


class Shards(unittest.TestCase):
    def test_the_three_selections_that_make_up_the_list_pass(self):
        self.assertEqual(check(["test_a", "test_b"], ["test_slow"], ["test_int_remote"]), "")

    def test_a_test_in_no_selection_is_named(self):
        self.assertIn("not run by any selection: ['test_b']", check(["test_a"], ["test_slow"], ["test_int_remote"]))

    def test_a_test_in_both_shards_is_refused(self):
        self.assertIn("run twice or unknown: ['test_slow']", check(["test_a", "test_b", "test_slow"], ["test_slow"], ["test_int_remote"]))

    def test_a_test_in_shard_2_and_the_heavy_job_is_refused(self):
        why = check(["test_a", "test_b"], ["test_slow", "test_int_remote"], ["test_int_remote"], second_names=("test_slow", "test_int_remote"))
        self.assertIn("run twice or unknown: ['test_int_remote']", why)

    def test_a_renamed_test_in_either_list_is_refused(self):
        full = ["test_a", "test_slow2", "test_int_remote"]
        self.assertIn("shard 2 runs", check(["test_a", "test_slow2"], [], ["test_int_remote"], full=full))
        full = ["test_a", "test_slow", "test_int_remote2"]
        self.assertIn("the heavy job runs", check(["test_a", "test_int_remote2"], ["test_slow"], [], full=full))

    def test_empty_lists_are_refused(self):
        self.assertTrue(C.problems([], [], [], [], [], []))

    def test_a_new_test_falls_into_shard_1(self):
        first, second, heavy = C.selectors("test_int_remote", "test_slow")
        self.assertEqual((first[0], second[0], heavy[0]), ("-E", "-R", "-R"))
        names = FULL + ["test_new", "test_slow_new"]
        self.assertEqual([n for n in names if not re.search(first[1], n)], ["test_a", "test_b", "test_new", "test_slow_new"])
        self.assertEqual([n for n in names if re.search(second[1], n)], ["test_slow"])
        self.assertEqual([n for n in names if re.search(heavy[1], n)], ["test_int_remote"])

    def run_main(self, drop=None, double=None):
        def listed(build, *selector):
            if not selector:
                return list(FULL)
            flag, rx = selector
            names = [n for n in FULL if bool(re.search(rx, n)) == (flag == "-R")]
            if flag == "-E":
                names = [n for n in names if n != drop] + ([double] if double else [])
            return names

        out = io.StringIO()
        with mock.patch.object(C, "listed", listed), contextlib.redirect_stdout(out):
            rc = C.main(["build", "test_int_remote", "test_slow"])
        return rc, out.getvalue()

    def test_the_run_is_green_and_red_with_a_missing_or_a_doubled_test(self):
        self.assertEqual(self.run_main(), (0, "test shards: 4 tests = 2 in shard 1 + 1 in shard 2 + 1 heavy\n"))
        for kw in ({"drop": "test_b"}, {"double": "test_slow"}):
            rc, out = self.run_main(**kw)
            self.assertEqual(rc, 1, kw)
            self.assertIn("::error title=test shards::", out)

    def test_the_names_are_read_from_ctest_output(self):
        text = "Test project /x\n  Test   #1: test_a\n  Test  #12: test_b\n\nTotal Tests: 2\n"
        self.assertEqual(C.LINE.findall(text), ["test_a", "test_b"])


if __name__ == "__main__":
    unittest.main()
