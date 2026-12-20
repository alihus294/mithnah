"""The exit codes between the app and its launcher live in ONE header (rulings 423, 446, 448; launcher/README.md section 4).

launcher/client/exit_codes.h holds 0 quit, 75 apply the update, 76 restart, and the app-only 70 and 2. This test pins what the released launchers
act on, keeps tools/ci/rehearsal.py in step with the header, and fails if a second definition or a hard-coded log text appears again.

    python3 -m unittest discover -s tools/ci/test -p 'test_*.py'
"""
import os
import re
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
CI = os.path.dirname(HERE)
REPO = os.path.abspath(os.path.join(CI, "..", ".."))
sys.path.insert(0, CI)
import rehearsal as rh  # noqa: E402

HEADER = os.path.join(REPO, "launcher", "client", "exit_codes.h")
CONTROLLER = os.path.join(REPO, "app", "integration", "update_controller.cpp")
SOURCE_SUFFIXES = (".cpp", ".h", ".hpp", ".inc")


def header_codes():
    """{name: value} of every `inline constexpr int kExit... = N;` of the header."""
    with open(HEADER, encoding="utf-8") as f:
        text = f.read()
    return {m.group(1): int(m.group(2)) for m in re.finditer(r"constexpr\s+int\s+(kExit\w+)\s*=\s*(\d+)\s*;", text)}


def sources(*roots):
    for root in roots:
        for d, _dirs, files in os.walk(os.path.join(REPO, root)):
            for f in sorted(files):
                if f.endswith(SOURCE_SUFFIXES):
                    yield os.path.join(d, f)


def read(path):
    with open(path, encoding="utf-8", errors="replace") as f:
        return f.read()


class Header(unittest.TestCase):
    def test_the_values_released_launchers_act_on(self):
        # A launcher in the field next to a newer app (or the other way round) reads these numbers: they never change.
        self.assertEqual(header_codes(), {"kExitQuit": 0, "kExitApplyUpdate": 75, "kExitRestart": 76, "kExitFatal": 70, "kExitBadCommandLine": 2})

    def test_the_header_is_plain(self):
        text = read(HEADER)
        self.assertEqual(re.findall(r"^\s*#\s*include\b.*$", text, re.M), [], "exit_codes.h must include nothing: the app and the launcher both take it")
        code = re.sub(r"//.*", "", text)
        for bad in (r"windows\.h", r"\bQ[A-Z]\w*", r"std::", r"\bWINAPI\b"):
            self.assertIsNone(re.search(bad, code), bad)

    def test_header_matches_rehearsal(self):
        self.assertEqual(header_codes()["kExitApplyUpdate"], rh.EXIT_APPLY_UPDATE)
        self.assertEqual(rh.ARMED_LINE.search("update armed 1.0.1 (window): exit %d" % header_codes()["kExitApplyUpdate"]).groups(), ("1.0.1", "window"))
        self.assertIsNone(rh.ARMED_LINE.search("update armed 1.0.1 (window): exit %d" % header_codes()["kExitRestart"]))


class OneDefinition(unittest.TestCase):
    def test_single_definition(self):
        header = os.path.normcase(HEADER)
        hits = []
        for path in sources("app", "launcher", "core", "remote", "tests"):
            if os.path.normcase(path) == header:
                continue
            for no, line in enumerate(read(path).splitlines(), 1):
                if re.search(r"\bint\s+kExit\w*\s*=", line):
                    hits.append("%s:%d: %s" % (os.path.relpath(path, REPO), no, line.strip()))
        self.assertEqual(hits, [], "the exit codes are defined in launcher/client/exit_codes.h only")

    def test_no_exit_code_number_in_the_code_that_exits(self):
        # `exit(75)`, `return 76;` and the like, in the app and the launcher (their tests may pin the numbers on purpose).
        rx = re.compile(r"\b(?:exit|_exit|return)\b\s*\(?\s*(?:0|2|7[056])\s*\)?\s*;|\.exit\(\s*(?:0|2|7[056])\s*\)")
        hits = []
        for path in sources("app", "launcher", os.path.join("tests", "integration")):
            for no, line in enumerate(read(path).splitlines(), 1):
                code = re.sub(r"//.*", "", line)
                if rx.search(code) and "return 0;" not in code and "return 2;" not in code:
                    hits.append("%s:%d: %s" % (os.path.relpath(path, REPO), no, line.strip()))
        self.assertEqual(hits, [], "name the exit code: mithnah::launcher::kExit*")

    def test_no_literal_exit_code_in_logs(self):
        text = read(CONTROLLER)
        for lit in ("exit 75", "exit 76"):
            self.assertNotIn(lit, text, "the log text of update_controller.cpp is built from launcher::kExit*, not typed")

    def test_the_armed_line_is_built_from_the_constant(self):
        text = read(CONTROLLER)
        m = re.search(r'QStringLiteral\("armed %1 \(%2\): exit %3"\)\.arg\([^;]*kExitApplyUpdate', text)
        self.assertIsNotNone(m, "the line tools/ci/rehearsal.py parses must be 'armed %1 (%2): exit %3' with launcher::kExitApplyUpdate")
        self.assertRegex(text, r'QStringLiteral\("weekly restart: exit %1"\)\.arg\(launcher::kExitRestart\)')


if __name__ == "__main__":
    unittest.main()
