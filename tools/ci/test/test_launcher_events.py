"""Rulings 442, 448 (M3): the launcher's event names live in one table, owned by the launcher, and the fixtures its consumers are tested against are the
launcher's own output.

  * launcher/client/events.h (MITHNAH_LAUNCHER_EVENTS) is the only place of launcher/ that spells `event=`;
  * its rows are well formed, and a released name is never taken out (RELEASED below: add to it, never remove from it);
  * tests/fixtures/launcher holds what tests/unit/launcher/test_launcher_events.cpp makes the real launcher code write: CR LF, one stamp per line, only
    names of the table, every name of the table at least once, and nothing in the directory that the index does not list;
  * the files are never converted by a checkout (.gitattributes).
The C++ test itself (every name is written by the real supervisor and update applier; the files equal what they write now) runs in ctest.

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import os
import re
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import launcher_events as lev  # noqa: E402

# Every name an installed launcher.exe can write, as of the first release of this table. An old launcher stays in the field next to a newer app and
# rehearsal: a name here is never removed or renamed.
RELEASED = {
    "launcher.start", "launcher.data_dir", "launcher.exit", "launcher.refused", "app.started", "app.quit", "app.failed", "app.start_failed",
    "app.apply_update", "app.restart", "backoff", "stop", "oversleep", "journal", "trial.confirmed", "update.staged", "update.postponed", "update.space",
    "update.rejected", "update.confirmed", "update.rollback", "prepare.failed", "prepare.gave_up", "build.failed", "swap.obsolete", "swap.app_new_invalid",
    "swap.rename_failed", "swap.undone", "restore.failed", "rollback.failed", "confirm.failed", "confirm.unfinished", "tree.unreadable", "cleanup.failed",
    "bad_versions.unreadable", "bad_versions.failed", "discards.failed", "journal.unreadable", "journal.foreign", "journal.lost", "last_result.failed",
    "old_tree.checked",
}
STAMP = re.compile(r"^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3} event=([a-z][a-z0-9_.]*)(?: .*)?$")


def sources(*roots, exts=(".cpp", ".h")):
    for root in roots:
        for dp, _dn, fns in os.walk(os.path.join(REPO, root)):
            for fn in sorted(fns):
                if fn.endswith(exts):
                    yield os.path.relpath(os.path.join(dp, fn), REPO).replace(os.sep, "/")


class Table(unittest.TestCase):
    def test_every_row_is_well_formed_and_the_names_are_unique(self):
        with open(lev.HEADER, encoding="utf-8") as f:
            text = f.read()
        body = text[text.index("#define MITHNAH_LAUNCHER_EVENTS(X)"):]
        body = body[:body.index("\n\nnamespace")]
        rows = [l for l in body.splitlines()[1:] if l.strip() and not l.strip().startswith(("//", "/*"))]
        parsed = re.findall(r'^\s*X\(\s*(\w+)\s*,\s*"([a-z0-9_.]+)"\s*,\s*(Normal|Fault)\s*\)', "\n".join(rows), re.M)
        self.assertEqual(len(parsed), len(rows), "a row of MITHNAH_LAUNCHER_EVENTS that this reader cannot parse: %s" % rows)
        self.assertEqual(len({n for _i, n, _k in parsed}), len(parsed), "a name occurs twice")
        self.assertEqual(len({i for i, _n, _k in parsed}), len(parsed), "an identifier occurs twice")
        self.assertEqual(lev.table(), {n: k for _i, n, k in parsed})

    def test_no_released_name_has_gone(self):
        self.assertEqual(sorted(RELEASED - set(lev.table())), [], "a name an installed launcher writes was taken out of the table: it stays (legacy)")

    def test_a_new_name_is_added_to_released_with_it(self):
        self.assertEqual(sorted(set(lev.table()) - RELEASED), [], "a new event: add it to RELEASED in this test, and give it a story in launcher_scenarios.cpp")


class OnlyTheTableSpellsEvent(unittest.TestCase):
    def test_no_launcher_source_spells_event_equals_but_the_table(self):
        found = []
        for rel in sources("launcher"):
            if rel == "launcher/client/events.h":
                continue
            with open(os.path.join(REPO, rel), encoding="utf-8") as f:
                for n, line in enumerate(f, 1):
                    if re.search(r"\bevent=", line):
                        found.append("%s:%d: %s" % (rel, n, line.strip()))
        self.assertEqual(found, [], "launcher lines are written through launcher/client/events.h (eventLine, startLine ...)")

    def test_the_launcher_sources_name_events_by_their_constants(self):
        # event::Xyz must exist for every use: a typo is a compile error; here: every constant that is used is in the table
        ids = set(lev.identifiers())
        for rel in sources("launcher", "tests/unit/launcher"):
            with open(os.path.join(REPO, rel), encoding="utf-8") as f:
                for used in re.findall(r"\bevent::([A-Z]\w*)", re.sub(r"//[^\n]*", "", f.read())):
                    self.assertIn(used, ids, "%s uses event::%s, which is not in the table" % (rel, used))


class Fixtures(unittest.TestCase):
    def test_the_index_lists_the_files_and_nothing_else(self):
        names = lev.fixture_names()
        self.assertEqual(len(set(names)), len(names))
        on_disk = sorted(f[:-4] for f in os.listdir(lev.FIXTURES) if f.endswith(".log"))
        self.assertEqual(sorted(names), on_disk)
        self.assertEqual(sorted(os.listdir(lev.FIXTURES)), sorted([n + ".log" for n in names] + ["index.txt"]))
        with open(os.path.join(lev.FIXTURES, "index.txt"), encoding="utf-8", newline="") as f:
            for line in f.read().split("\n")[:-1]:
                self.assertEqual(len(line.split("\t")), 2, line)

    def test_a_checkout_has_every_file_of_the_index(self):
        """.gitignore holds `*.log`: a fixture that is not in the repository is not in a fresh clone, and the C++ test would fail there while it passes
        here. So in a git checkout the index and `git ls-files` must agree, and nothing may be ignored."""
        r = subprocess.run(["git", "ls-files", "--", "tests/fixtures/launcher"], cwd=REPO, capture_output=True, text=True)
        if r.returncode != 0:
            self.skipTest("not a git checkout")
        tracked = sorted(l.rsplit("/", 1)[-1] for l in r.stdout.splitlines())
        want = sorted([n + ".log" for n in lev.fixture_names()] + ["index.txt"])
        self.assertEqual(tracked, want, "tests/fixtures/launcher: `git add` the files that test_launcher_events --write made (and remove the ones no story makes)")

    def test_every_line_is_a_stamped_event_of_the_table_with_crlf(self):
        table = lev.table()
        for name in lev.fixture_names():
            raw = lev.fixture(name)
            self.assertTrue(raw.endswith("\r\n") and "\n" not in raw.replace("\r\n", ""), "%s: CR LF line ends only" % name)
            for line in raw.split("\r\n")[:-1]:
                m = STAMP.match(line)
                self.assertTrue(m, "%s: not a launcher.log line: %r" % (name, line))
                self.assertIn(m.group(1), table, "%s: %r" % (name, line))

    def test_the_stories_together_write_every_name_of_the_table(self):
        written = {n for name in lev.fixture_names() for n in lev.names_in(lev.fixture(name))}
        self.assertEqual(sorted(set(lev.table()) - written), [], "a name with no story: add one to tests/unit/launcher/launcher_scenarios.cpp and regenerate")
        self.assertEqual(sorted(written - set(lev.table())), [])

    def test_a_story_time_never_runs_backwards(self):
        for name in lev.fixture_names():
            stamps = [l[:23] for l in lev.fixture(name).split("\r\n")[:-1]]
            self.assertEqual(stamps, sorted(stamps), name)

    def test_the_files_are_never_converted_by_a_checkout(self):
        if subprocess.run(["git", "--version"], capture_output=True).returncode != 0:
            self.skipTest("no git")
        r = subprocess.run(["git", "check-attr", "text", "eol", "--", "tests/fixtures/launcher/steady-run.log"], cwd=REPO, capture_output=True, text=True)
        if r.returncode != 0:
            self.skipTest("not a git checkout")
        self.assertIn("text: unset", r.stdout, "tests/fixtures/launcher must be -text in .gitattributes (CR LF is part of the file)")


if __name__ == "__main__":
    unittest.main()
