import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "glossary_lint.py")
REPO = os.path.normpath(os.path.join(HERE, "..", "..", ".."))
GLOSSARY = os.path.join(REPO, "docs", "rebuild", "GLOSSARY.md")
sys.path.insert(0, os.path.join(HERE, ".."))
import glossary_lint as g  # noqa: E402

MINI = "# Mini glossary\n\n```text\n# id\tscope\tpath filter\tregex\texempt\n%s\n```\n"


def read_glossary():
    with open(GLOSSARY, encoding="utf-8") as f:
        return f.read()


def run(*a, **kw):
    env = dict(os.environ)
    env.pop("GITHUB_STEP_SUMMARY", None)
    env.update(kw.get("env", {}))
    r = subprocess.run([sys.executable, TOOL] + list(a), capture_output=True, cwd=REPO, env=env)
    return r.returncode, r.stdout.decode("utf-8")


def write(root, rel, text):
    p = os.path.join(root, *rel.split("/"))
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with open(p, "w", encoding="utf-8") as f:
        f.write(text)


def counts(results, rid, needle=None):
    """(hits, exempt) of the rule with this id (and, when several, whose regex holds needle)."""
    found = [(len(h), len(x)) for r, h, x in results if r[0] == rid and (needle is None or needle in r[5])]
    assert len(found) == 1, (rid, needle, found)
    return found[0]


class Block(unittest.TestCase):
    def test_the_block_parses_78_rules_of_5_columns_and_every_regex_compiles(self):
        md = read_glossary()
        start = md.index(g.HEADER)
        raw = [l for l in md[start:].split("```")[0].split("\n")[1:] if l.strip() and not l.startswith("#")]
        self.assertEqual(len(raw), 78)
        for l in raw:
            cols = l.split("\t")
            self.assertEqual(len(cols), 5, l[:60])
            for c in cols[2:]:
                if c != "-":
                    re.compile(c)
        rules = g.parse_block(md)
        self.assertEqual(len(rules), 78)
        self.assertEqual([r[0] for r in rules], [l.split("\t")[0] for l in raw])

    def test_a_row_with_the_wrong_column_count_is_refused(self):
        with self.assertRaises(ValueError):
            g.parse_block(MINI % "G01\tS\t-\tx")

    def test_a_bad_regex_is_refused(self):
        with self.assertRaises(ValueError):
            g.parse_block(MINI % "G01\tS\t-\t(\t-")

    def test_no_block_is_refused(self):
        with self.assertRaises(ValueError):
            g.parse_block("# nothing here\n")

    def test_the_chosen_term_of_a_row_is_read_from_section_1(self):
        terms = g.chosen_terms(read_glossary())
        self.assertIn("الجوال", terms["G01"])
        self.assertNotIn("R-TAN", terms)


class RealTree(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.results = g.scan(g.parse_block(read_glossary()), g.collect_units(REPO))

    def test_G01_phone_counts_match_the_reference_checker(self):
        self.assertEqual(counts(self.results, "G01", "هاتف|"), (37, 1))

    def test_G31_bare_stop_counts_match_the_reference_checker(self):
        # the rule whose regex starts with the lookbehind on Arabic letters (the bare "stop" word, not the three full phrases)
        self.assertEqual(counts(self.results, "G31", "(?<![\u0621-\u064a])"), (5, 2))

    def test_G48_day_count_fragments_are_two_lines(self):
        self.assertEqual(counts(self.results, "G48")[0], 2)

    def test_the_cli_prints_one_line_per_hit_and_a_summary_and_exits_0(self):
        code, out = run()
        self.assertEqual(code, 0)
        lines = out.rstrip("\n").split("\n")
        self.assertRegex(lines[-1], r"^glossary-lint: \d+ hits in \d+ of 78 rules, \d+ exempt, \d+ files with Arabic text \(report-only\)$")
        hit = re.compile(r"^[^ :]+:\d+: (G\d+|R-[A-Z]+): retired «.+»")
        self.assertTrue(all(hit.match(l) for l in lines[:-1]))
        self.assertEqual(len(lines) - 1, sum(len(h) for _, h, _ in self.results))


class Synthetic(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.rules = g.parse_block(read_glossary())

    def scan(self):
        return g.scan(self.rules, g.collect_units(self.root))

    def test_a_kept_term_gives_no_hit(self):
        write(self.root, "app/x/strings_ar.cpp", 'static const char* a = "الجوال المقترن";\nQString b = QStringLiteral("منتصف الليل");\n')
        self.assertEqual([(r[0], h) for r, h, _ in self.scan() if h], [])

    def test_a_retired_term_in_a_string_is_a_hit_but_not_in_a_comment(self):
        write(self.root, "app/x/strings_ar.cpp", '// "هاتف" in a comment\nconst char* a = "هاتف";\n')
        hits = [(r[0], h) for r, h, _ in self.scan() if h]
        self.assertEqual(hits, [("G01", [("app/x/strings_ar.cpp", 2, "هاتف")])])

    def test_an_exempt_line_is_counted_and_not_reported(self):
        gl = os.path.join(self.root, "GL.md")
        write(self.root, "GL.md", MINI % "T01\tSD\t-\tهاتف\t^core/keep\\.cpp:2:")
        write(self.root, "core/keep.cpp", 'const char* a = "الجوال";\nconst char* b = "هاتف";\nconst char* c = "هاتف";\n')
        code, out = run("--root", self.root, "--glossary", gl)
        self.assertEqual(code, 0)
        self.assertNotIn("core/keep.cpp:2:", out)
        self.assertIn("core/keep.cpp:3: T01: retired", out)
        self.assertIn("1 hits in 1 of 1 rules, 1 exempt", out)

    def test_strict_is_nonzero_when_there_are_hits_and_zero_when_there_are_none(self):
        gl = os.path.join(self.root, "GL.md")
        write(self.root, "GL.md", MINI % "T01\tSD\t-\tهاتف\t-")
        write(self.root, "core/a.cpp", 'const char* a = "هاتف";\n')
        self.assertEqual(run("--root", self.root, "--glossary", gl)[0], 0)
        self.assertEqual(run("--strict", "--root", self.root, "--glossary", gl)[0], 1)
        write(self.root, "core/a.cpp", 'const char* a = "الجوال";\n')
        code, out = run("--strict", "--root", self.root, "--glossary", gl)
        self.assertEqual(code, 0)
        self.assertIn("0 hits", out)

    def test_a_broken_glossary_exits_2(self):
        write(self.root, "GL.md", "no block\n")
        self.assertEqual(run("--root", self.root, "--glossary", os.path.join(self.root, "GL.md"))[0], 2)

    def test_the_step_summary_is_appended_when_github_sets_it(self):
        gl = os.path.join(self.root, "GL.md")
        out_md = os.path.join(self.root, "summary.md")
        write(self.root, "GL.md", MINI % "T01\tSD\t-\tهاتف\t-")
        write(self.root, "core/a.cpp", 'const char* a = "هاتف";\n')
        run("--root", self.root, "--glossary", gl, env={"GITHUB_STEP_SUMMARY": out_md})
        with open(out_md, encoding="utf-8") as f:
            md = f.read()
        self.assertIn("## Glossary lint", md)
        self.assertIn("| T01 | 1 | 0 |", md)
        self.assertIn("core/a.cpp:1: T01: retired", md)


if __name__ == "__main__":
    unittest.main()
