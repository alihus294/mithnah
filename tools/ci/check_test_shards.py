#!/usr/bin/env python3
"""The ASan suite runs in three selections: each zone leg is two shards in two jobs (shard 2 = the names of ASAN_SHARD2, ctest -R; shard 1 = every
test that is neither there nor heavy, ctest -E, so a new test can only land in shard 1), and linux-asan-heavy runs the heavy ones (ctest -R).
This proves on the built tree that the three together are exactly the full `ctest -N` list, with no test twice, and that every listed name is a test
(a renamed test must not leave a job empty while the old name sits in the list).   check_test_shards.py <build-dir> 'heavy_a|heavy_b' 'name_a|name_b'"""
import collections
import re
import subprocess
import sys

LINE = re.compile(r"^\s*Test\s+#\d+:\s+(\S+)", re.M)


def listed(build, *selector):
    out = subprocess.run(["ctest", "--test-dir", build, "-N", *selector], check=True, capture_output=True, text=True).stdout
    return LINE.findall(out)


def selectors(heavy, second):
    """ctest's selection for shard 1, shard 2 and the heavy job, in that order; ci.yml's run lines carry the same three."""
    return ["-E", "^(%s|%s)$" % (heavy, second)], ["-R", "^(%s)$" % second], ["-R", "^(%s)$" % heavy]


def problems(full, first, second, heavy, second_names, heavy_names):
    found = []
    if not full or not first or not second or not heavy:
        found.append("the full list or a selection is empty")
    want, got = collections.Counter(full), collections.Counter(first + second + heavy)
    if want != got:
        found.append("not run by any selection: %s; run twice or unknown: %s" % (sorted(want - got), sorted(got - want)))
    for what, ran, names in (("shard 2", second, second_names), ("the heavy job", heavy, heavy_names)):
        if sorted(ran) != sorted(names):
            found.append("%s runs %s, its list names %s" % (what, sorted(ran), sorted(names)))
    return found


def main(argv):
    build, heavy_list, second_list = argv
    full = listed(build)
    first, second, heavy = (listed(build, *s) for s in selectors(heavy_list, second_list))
    found = problems(full, first, second, heavy, second_list.split("|"), heavy_list.split("|"))
    for p in found:
        print("::error title=test shards::%s" % p)
    print("test shards: %d tests = %d in shard 1 + %d in shard 2 + %d heavy%s" % (len(full), len(first), len(second), len(heavy), "" if not found else " - WRONG"))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
