import contextlib
import io
import os
import re
import shutil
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


def mode(a):
    """The tests run the script in report-only mode unless they pass --strict, so flipping FAIL_ON_HITS (the one change that makes ci fail) breaks none of them;
    the default mode itself is tested in FailSwitch, which patches the constant."""
    a = list(a)
    return a if "--strict" in a or "--report-only" in a else ["--report-only"] + a


def run(*a, **kw):
    env = dict(os.environ)
    env.pop("GITHUB_STEP_SUMMARY", None)
    env.update(kw.get("env", {}))
    r = subprocess.run([sys.executable, TOOL] + mode(a), capture_output=True, cwd=REPO, env=env)
    return r.returncode, r.stdout.decode("utf-8")


def run_full(*a):
    env = dict(os.environ)
    env.pop("GITHUB_STEP_SUMMARY", None)
    r = subprocess.run([sys.executable, TOOL] + mode(a), capture_output=True, cwd=REPO, env=env)
    return r.returncode, r.stdout.decode("utf-8"), r.stderr.decode("utf-8")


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
    def test_the_block_parses_every_rule_of_5_columns_and_every_regex_compiles(self):
        md = read_glossary()
        start = md.index(g.HEADER)
        raw = [l for l in md[start:].split("```")[0].split("\n")[1:] if l.strip() and not l.startswith("#")]
        self.assertGreaterEqual(len(raw), 1)
        for l in raw:
            cols = l.split("\t")
            self.assertEqual(len(cols), 5, l[:60])
            for c in cols[2:]:
                if c != "-":
                    re.compile(c)
        rules = g.parse_block(md)
        self.assertEqual(len(rules), len(raw))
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


    def test_every_row_of_section_1_with_a_retired_form_has_a_rule(self):
        md = read_glossary()
        section1 = md[md.index("\n## 1. "):md.index("\n## 2. ")]
        ids = {r[0] for r in g.parse_block(md)}
        retired = {}
        for l in section1.split("\n"):
            m = re.match(r"^\| (G\d+)(?: \([^)]*\))? \| [^|]*\| (?:[^|]|\\\|)*\| (?:[^|]|\\\|)*\| ((?:[^|]|\\\|)*)\|", l)
            if m:
                retired[m.group(1)] = m.group(2).strip()
        self.assertGreater(len(retired), 40)
        missing = sorted(i for i, r in retired.items() if not r.startswith("none") and i not in ids)
        self.assertEqual(missing, [], "rows with a retired form and no rule in section 6")


class FailSwitch(unittest.TestCase):
    """One constant makes the lint fail (FAIL_ON_HITS); ci runs the script with no flag, so it stays report-only while the constant is False."""

    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.root, True)
        write(self.root, "core/a.cpp", 'const char* a = "\u0647\u0627\u062a\u0641";\n')
        self.saved = g.FAIL_ON_HITS
        self.addCleanup(setattr, g, "FAIL_ON_HITS", self.saved)

    def main(self, *a):
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf), contextlib.redirect_stderr(io.StringIO()):
            code = g.main(["glossary_lint.py", "--root", self.root, "--glossary", GLOSSARY] + list(a))
        return code, buf.getvalue()

    def test_a_run_with_no_flag_follows_the_constant(self):
        # ci runs the script with no flag: report-only while the constant is False (exit 0 with hits), failing when it is True
        g.FAIL_ON_HITS = False
        code, out = self.main()
        self.assertEqual(code, 0)
        self.assertTrue(out.rstrip("\n").endswith("(report-only)"))

    def test_flipping_the_constant_fails_the_run_and_report_only_overrides_it(self):
        g.FAIL_ON_HITS = True
        code, out = self.main()
        self.assertEqual(code, 1)
        self.assertTrue(out.rstrip("\n").endswith("(strict)"))
        self.assertEqual(self.main("--report-only")[0], 0)

    def test_a_clean_tree_passes_even_when_failing(self):
        g.FAIL_ON_HITS = True
        write(self.root, "core/a.cpp", 'const char* a = "\u0627\u0644\u062c\u0648\u0627\u0644";\n')
        self.assertEqual(self.main()[0], 0)


class RealTree(unittest.TestCase):
    """Against the repo as it is: no count is pinned, so the 1.0.4 rewording of strings never breaks these."""

    def test_the_lint_runs_exits_0_and_has_no_parse_error(self):
        code, out = run()
        self.assertEqual(code, 0)
        lines = out.rstrip("\n").split("\n")
        self.assertNotIn("cannot read the rules", out)
        self.assertRegex(lines[-1], r"^glossary-lint: \d+ hits in \d+ of \d+ rules, \d+ exempt, \d+ files with Arabic text \(report-only\)$")
        hit = re.compile(r"^[^ :]+:\d+: (G\d+|R-[A-Z]+): retired \u00ab.+\u00bb")
        self.assertTrue(all(hit.match(l) for l in lines[:-1]))
        self.assertEqual(lines[-1].split()[1], str(len(lines) - 1))


FIXTURE = os.path.join(HERE, "fixtures", "glossary")


class Fixture(unittest.TestCase):
    """A small pinned tree (fixtures/glossary/root) and a pinned copy of the rules G01, bare G31 and G48 (fixtures/glossary/GLOSSARY.md):
    the hits and exempts are exactly what the files say, whatever happens to the real strings or the real glossary."""

    @classmethod
    def setUpClass(cls):
        with open(os.path.join(FIXTURE, "GLOSSARY.md"), encoding="utf-8") as f:
            cls.rules = g.parse_block(f.read())
        cls.results = g.scan(cls.rules, g.collect_units(os.path.join(FIXTURE, "root")))

    def test_G01_phone(self):
        # settings string, help string after a block comment, phone page js string, html attribute, html text on its own line, guide line,
        # the printable card html (ruling 488) and the two named "ar" values of content/data/methods.json (ruling 493: not "note", "en" or
        # "description"); the schema description on line 81 is the exempt one; comments and the kept word are not hits
        self.assertEqual(counts(self.results, "G01"), (9, 1))

    def test_G31_bare_stop(self):
        # app/settings line 4; app/shell line 23 is the exempt confirm button; the full phrase \u00ab\u0625\u064a\u0642\u0627\u0641 \u0627\u0644\u062a\u0637\u0628\u064a\u0642\u00bb is kept
        self.assertEqual(counts(self.results, "G31"), (1, 1))

    def test_G48_day_count_fragments(self):
        self.assertEqual(counts(self.results, "G48"), (2, 0))

    def test_the_cli_prints_exactly_the_fixture_hits_in_path_and_line_order(self):
        code, out = run("--root", os.path.join(FIXTURE, "root"), "--glossary", os.path.join(FIXTURE, "GLOSSARY.md"))
        self.assertEqual(code, 0)
        lines = out.rstrip("\n").split("\n")
        self.assertEqual([l.split(": retired")[0] for l in lines[:-1]], [
            "app/help/strings_ar.cpp:4: G01", "app/settings/strings_ar.cpp:2: G01", "app/settings/strings_ar.cpp:4: G31",
            "app/wall/wall_strings.cpp:1: G48", "content/data/methods.json:7: G01", "content/data/methods.json:18: G01", "docs/FOR-MOSQUE-OPERATORS.md:2: G01",
            "docs/card/card-ar.html:11: G01", "remote/web/app.js:1: G01", "remote/web/app.js:2: G48",
            "remote/web/index.html:2: G01", "remote/web/index.html:5: G01"])
        self.assertEqual(lines[-1], "glossary-lint: 12 hits in 3 of 3 rules, 2 exempt, 11 files with Arabic text (report-only)")

    def test_strict_fails_on_the_fixture(self):
        self.assertEqual(run("--strict", "--root", os.path.join(FIXTURE, "root"), "--glossary", os.path.join(FIXTURE, "GLOSSARY.md"))[0], 1)


class Scope(unittest.TestCase):
    """What the lint reads is written in two places that must agree: the code (DOCS, NAMED_KEYS) and the scope paragraph of GLOSSARY section 6."""

    def test_the_card_html_is_a_doc_and_methods_json_reads_named_keys_only(self):
        self.assertIn("docs/card/card-ar.html", g.DOCS)
        self.assertEqual(g.NAMED_KEYS, {"content/data/methods.json": ("ar",)})

    def test_the_glossary_scope_paragraph_names_them(self):
        md = read_glossary()
        for needle in g.DOCS + tuple(g.NAMED_KEYS):
            self.assertIn(needle, md.split("```text")[0].split("## 6.")[1], needle)

    def test_a_missing_named_key_file_is_a_warning(self):
        root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, root, True)
        write(root, "core/a.cpp", 'const char* a = "\u0647\u0627\u062a\u0641";\n')
        code, out, err = run_full("--root", root, "--glossary", GLOSSARY)
        self.assertEqual(code, 0)
        self.assertIn("warning: content/data/methods.json not found", err)
        self.assertIn("warning: docs/card/card-ar.html not found", err)

    def test_a_header_is_read_as_a_source_file_and_the_short_night_is_exempt_only_in_the_names_table(self):
        # the prayer names live in core/prayer/prayer_names.h (row 74): a header's strings are shipped strings, its comments are not
        root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, root, True)
        write(root, "core/a.h", '// "\u0647\u0627\u062a\u0641"\nconst char* a = "\u0647\u0627\u062a\u0641";\n')
        write(root, "app/wall/a.cpp", 'const char* a = "\u0627\u0644\u0644\u064a\u0644";\n')   # the wall spelling the short night itself again
        with open(os.path.join(REPO, "core", "prayer", "prayer_names.h"), encoding="utf-8") as f:
            write(root, "core/prayer/prayer_names.h", f.read())
        with contextlib.redirect_stderr(io.StringIO()):
            results = g.scan(g.parse_block(read_glossary()), g.collect_units(root))
        hits = [(r[0], p, ln) for r, hs, _ in results for p, ln, _ in hs]
        self.assertEqual(sorted(hits), [("G01", "core/a.h", 2), ("G11", "app/wall/a.cpp", 1)])
        self.assertEqual([(r[0], p) for r, _, ex in results for p, _, _ in ex], [("G11", "core/prayer/prayer_names.h")])

    def test_a_named_key_with_a_json_escape_is_decoded(self):
        self.assertEqual(g.named_key_units('{\n "ar": "\\u0647\\u0627\\u062a\\u0641", "en": "x"\n}', ("ar",)), [(2, "\u0647\u0627\u062a\u0641")])


class Synthetic(unittest.TestCase):
    def setUp(self):
        self.root = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.root, True)
        self.rules = g.parse_block(read_glossary())

    def scan(self):
        with contextlib.redirect_stderr(io.StringIO()):   # the missing-docs warnings of a small tree
            units = g.collect_units(self.root)
        return g.scan(self.rules, units)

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

    def hits(self, rid, needle=None):
        """[[(path, line), ...]] one list per rule row of this id that has hits (needle: the row's regex must hold it)."""
        return [[(p, ln) for p, ln, _ in h] for r, h, _ in self.scan() if r[0] == rid and h and (needle is None or needle in r[5])]

    def test_G45_flags_the_plural_imperative_in_a_shipped_string_and_not_the_singular(self):
        write(self.root, "app/x/strings_ar.cpp", 'const char* a = "اضغط الزر";\nconst char* b = "اضغطوا الزر";\nconst char* c = "ثم افتحوا الإعدادات وانقروا «حفظ»";\nconst char* d = "فاختاروا";\n')
        write(self.root, "remote/web/app.js", "const m = 'انتظر قليلاً';\nconst n = 'لا تغلقوا الصفحة';\nconst o = 'أغلقوا الصفحة';\n")
        flat = [x for hs in self.hits("G45") for x in hs]
        self.assertEqual(sorted(flat), [("app/x/strings_ar.cpp", 2), ("app/x/strings_ar.cpp", 3), ("app/x/strings_ar.cpp", 4),
                                       ("remote/web/app.js", 2), ("remote/web/app.js", 3)])   # line 2 of the page: the plural negative, the second G45 row

    def test_G45_flags_the_plural_imperative_with_a_pronoun_even_when_it_is_the_only_one(self):
        write(self.root, "app/x/strings_ar.cpp", 'const char* a = "افتحوها";\nconst char* b = "أعيدوه ثم اتبعوهم";\nconst char* c = "افتحها";\n')
        flat = [x for hs in self.hits("G45") for x in hs]
        self.assertEqual(sorted(flat), [("app/x/strings_ar.cpp", 1), ("app/x/strings_ar.cpp", 2)])

    def test_G45_plural_address_with_marks_and_the_suffix_kum(self):
        write(self.root, "app/x/strings_ar.cpp",
              'const char* a = "قريتكم";\nconst char* b = "إن تغيّروا الموقع";\nconst char* c = "ثم تُطفئون الشاشة";\nconst char* d = "التحكم من الجوال وحكم الشرع";\nconst char* e = "قريتك";\n')
        flat = [x for hs in self.hits("G45") for x in hs]
        self.assertEqual(sorted(flat), [("app/x/strings_ar.cpp", 1), ("app/x/strings_ar.cpp", 2), ("app/x/strings_ar.cpp", 3)])

    def test_G45_other_plural_address_is_flagged(self):
        write(self.root, "app/x/strings_ar.cpp", 'const char* a = "يمكنكم تغييره";\nconst char* b = "حتى تختاروا الموقع";\nconst char* c = "يمكنك تغييره";\n')
        flat = [x for hs in self.hits("G45") for x in hs]
        self.assertEqual(sorted(flat), [("app/x/strings_ar.cpp", 1), ("app/x/strings_ar.cpp", 2)])

    def test_G45_never_reads_the_guide_or_the_card(self):
        # the guide keeps the plural (ruling 487); the card is singular (ruling 486) and is not read for G45 either
        write(self.root, "docs/FOR-MOSQUE-OPERATORS.md", "اضغطوا **F3** ثم اختاروا «الوقت»\n")
        write(self.root, "docs/CARD-AR.md", "اضغطوا الزر\n")
        self.assertEqual(self.hits("G45"), [])

    def test_ruling_525_a_mosque_zone_without_the_long_term_is_a_hit(self):
        write(self.root, "app/x/strings_ar.cpp",
              'const char* a = "المنطقة الزمنية في ويندوز تختلف عن منطقة المسجد";\n'
              'const char* b = "فرق التوقيت عن منطقة المسجد";\n'
              'const char* c = "منطقة المسجد";\n')
        write(self.root, "docs/FOR-MOSQUE-OPERATORS.md", "غيّر المنطقة الزمنية إلى منطقة المسجد\nراجع منطقة المسجد\n")
        flat = [x for hs in self.hits("G14", "(?P<hit>") for x in hs]
        self.assertEqual(sorted(flat), [("app/x/strings_ar.cpp", 2), ("app/x/strings_ar.cpp", 3), ("docs/FOR-MOSQUE-OPERATORS.md", 2)])

    def test_a_hit_group_names_the_text_a_hit_shows(self):
        rule = [r for r in self.rules if r[0] == "G14" and "hit" in r[3].groupindex][0]
        self.assertEqual(g.matched_text(rule, "فرق التوقيت عن منطقة المسجد"), "منطقة المسجد")

    def test_the_words_on_the_splash_are_read(self):
        write(self.root, "launcher/splash/words.json", '{"wait": ["هاتف"]}\n')
        hits = [h for r, h, _ in self.scan() if h]
        self.assertEqual(hits, [[("launcher/splash/words.json", 1, "هاتف")]])
        self.assertIn("launcher/splash/words.json", g.scope_files(os.path.join(HERE, "..", "..", "..")))

    def test_a_hit_after_a_spliced_literal_is_on_the_right_line(self):
        # the backslash-newline continues the literal on the next line; the hit below it is on line 4
        write(self.root, "app/x/strings_ar.cpp",
              'const char* a = "\u0627\u0644\u062c\u0648\u0627\u0644 \\\n\u0627\u0644\u0645\u0642\u062a\u0631\u0646";\n\nconst char* b = "\u0647\u0627\u062a\u0641";\n')
        hits = [h for r, h, _ in self.scan() if h]
        self.assertEqual(hits, [[("app/x/strings_ar.cpp", 4, "\u0647\u0627\u062a\u0641")]])

    def test_a_file_that_is_not_utf8_is_named_and_exits_2_without_a_traceback(self):
        os.makedirs(os.path.join(self.root, "core"))
        with open(os.path.join(self.root, "core", "bad.cpp"), "wb") as f:
            f.write(b'const char* a = "\xff\xfe\xd9";\n')
        code, out, err = run_full("--root", self.root, "--glossary", GLOSSARY)
        self.assertEqual(code, 2)
        self.assertIn("glossary-lint: cannot decode core/bad.cpp", out)
        self.assertNotIn("Traceback", err)

    def test_a_root_with_nothing_to_scan_exits_2(self):
        code, out, err = run_full("--root", self.root, "--glossary", GLOSSARY)
        self.assertEqual(code, 2)
        self.assertIn("no file to scan", out)
        self.assertNotIn("Traceback", err)

    def test_a_missing_doc_is_a_warning_and_the_run_goes_on(self):
        write(self.root, "core/a.cpp", 'const char* a = "\u0647\u0627\u062a\u0641";\n')
        code, out, err = run_full("--root", self.root, "--glossary", GLOSSARY)
        self.assertEqual(code, 0)
        self.assertIn("warning: docs/CARD-AR.md not found", err)
        self.assertIn("core/a.cpp:1: G01", out)

    def test_an_unwritable_step_summary_is_a_warning_and_changes_no_exit_code(self):
        write(self.root, "core/a.cpp", 'const char* a = "\u0647\u0627\u062a\u0641";\n')
        env = dict(os.environ, GITHUB_STEP_SUMMARY=self.root)   # a directory: opening it for append fails
        r = subprocess.run([sys.executable, TOOL, "--report-only", "--root", self.root, "--glossary", GLOSSARY], capture_output=True, cwd=REPO, env=env)
        self.assertEqual(r.returncode, 0)
        self.assertIn("cannot write the job summary", r.stderr.decode("utf-8"))
        self.assertNotIn("Traceback", r.stderr.decode("utf-8"))

    def test_crlf_in_the_rule_block_does_not_leak_into_the_exempt_column(self):
        rules = g.parse_block(MINI.replace("\n", "\r\n") % "T01\tS\t-\tx\t^a:1:")
        self.assertEqual(rules[0][4].pattern, "^a:1:")


if __name__ == "__main__":
    unittest.main()
