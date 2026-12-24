#!/usr/bin/env python3
"""The ASan suite runs in two selections: the zone legs run every test but the heavy ones (ctest -E), linux-asan-heavy runs the heavy ones (ctest -R).
This proves on the built tree that the two together are exactly the full `ctest -N` list, with no test twice, and that every heavy name is a test
(a renamed test must not leave the heavy job empty while the name sits in the list).   check_test_shards.py <build-dir> 'name_a|name_b'"""
import re
import subprocess
import sys

LINE = re.compile(r"^\s*Test\s+#\d+:\s+(\S+)", re.M)


def listed(build, *selector):
    out = subprocess.run(["ctest", "--test-dir", build, "-N", *selector], check=True, capture_output=True, text=True).stdout
    return LINE.findall(out)


def problems(full, rest, heavy, names):
    found = []
    if not full or not rest:
        found.append("the full list or the zones' list is empty")
    if sorted(rest + heavy) != sorted(full):
        found.append("not run by either shard: %s; run by both or unknown: %s" % (sorted(set(full) - set(rest) - set(heavy)),
                     sorted((set(rest) & set(heavy)) | (set(rest + heavy) - set(full)))))
    if sorted(heavy) != sorted(names):
        found.append("the heavy shard runs %s, the list names %s" % (sorted(heavy), sorted(names)))
    return found


def main(argv):
    build, pattern = argv
    rx = "^(%s)$" % pattern
    full, rest, heavy = listed(build), listed(build, "-E", rx), listed(build, "-R", rx)
    found = problems(full, rest, heavy, pattern.split("|"))
    for p in found:
        print("::error title=test shards::%s" % p)
    print("test shards: %d tests = %d in the zones + %d heavy%s" % (len(full), len(rest), len(heavy), "" if not found else " - WRONG"))
    return 1 if found else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
