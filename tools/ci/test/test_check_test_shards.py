"""Self-test of tools/ci/check_test_shards.py:  python3 -m unittest discover -s tools/ci/test"""
import os
import sys
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import check_test_shards as C  # noqa: E402

FULL = ["test_a", "test_b", "test_int_remote"]


class Shards(unittest.TestCase):
    def test_the_two_shards_that_make_up_the_list_pass(self):
        self.assertEqual(C.problems(FULL, ["test_a", "test_b"], ["test_int_remote"], ["test_int_remote"]), [])

    def test_a_test_in_neither_shard_is_named(self):
        self.assertIn("test_b", " ".join(C.problems(FULL, ["test_a"], ["test_int_remote"], ["test_int_remote"])))

    def test_a_test_in_both_shards_is_refused(self):
        self.assertTrue(C.problems(FULL, FULL, ["test_int_remote"], ["test_int_remote"]))

    def test_a_renamed_heavy_test_is_refused(self):
        self.assertTrue(C.problems(["test_a", "test_int_remote2"], ["test_a", "test_int_remote2"], [], ["test_int_remote"]))

    def test_empty_lists_are_refused(self):
        self.assertTrue(C.problems([], [], [], []))

    def test_the_names_are_read_from_ctest_output(self):
        text = "Test project /x\n  Test   #1: test_a\n  Test  #12: test_b\n\nTotal Tests: 2\n"
        self.assertEqual(C.LINE.findall(text), ["test_a", "test_b"])


if __name__ == "__main__":
    unittest.main()
