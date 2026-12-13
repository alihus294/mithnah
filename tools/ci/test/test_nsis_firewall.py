"""Static check of the installer's firewall commands (PHASE7-RULINGS-1 ruling 8, PHASE7-RULINGS-2 ruling 130).

The real firewall is only reachable on the Windows runner (tools/ci/installer_lifecycle.ps1) and not at all under Wine, so this test reads
the ONE source of the rule (packaging/nsis/firewall.json), what is generated from it (firewall.nsh for the installer, firewall_rule.h for the app)
and packaging/nsis/mithnah.nsi, and pins the contract on every platform: the elevated step adds one LocalSubnet rule per program, for
app\\mithnah.exe AND app.old\\mithnah.exe (a rolled-back update starts the old version in place from app.old\\), deletes both before adding
(an upgrade never duplicates), the uninstaller deletes both, and the installer and the app can not drift apart.
"""
import os
import re
import sys
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
NSIS_DIR = os.path.join(ROOT, "packaging", "nsis")
NSI = os.path.join(NSIS_DIR, "mithnah.nsi")
sys.path.insert(0, NSIS_DIR)
import gen_firewall as gen  # noqa: E402

PROGRAMS = ("{INSTDIR}\\app\\mithnah.exe", "{INSTDIR}\\app.old\\mithnah.exe")
NSIS_MAX_STRLEN = 1024   # stock NSIS: every string is cut at this length at run time, silently (the 1024 includes the terminating NUL)
SYSDIR = "C:\\Windows\\System32"


def function_body(text, name):
    m = re.search(r"^Function %s\s*$(.*?)^FunctionEnd" % re.escape(name), text, re.M | re.S)
    assert m, "Function %s not found in mithnah.nsi" % name
    return m.group(1)


def loop_commands(line):
    """-> (programs of the `for %p in (...)` loop, [netsh verbs in order]) of one template line."""
    m = re.search(r"for %p in \((.*?)\) do ", line)
    assert m, "a netsh firewall command outside a `for %p in (...) do` loop: " + line
    verbs = re.findall(r"advfirewall firewall (delete|add) rule", line)
    assert line.count("program=%p") == len(verbs), "every command takes program=%p"
    return re.findall(r'"([^"]+)"', m.group(1)), verbs


def header_constants(text):
    """name -> value of the `inline constexpr char kX[] = R"FW(...)FW";` lines of firewall_rule.h."""
    return dict(re.findall(r'inline constexpr char (\w+)\[\] = R"FW\((.*?)\)FW";', text))


def nsh_defines(text):
    return dict(re.findall(r"^!define (FW_\w+) ['\"](.*)['\"]$", text, re.M))


class NsisFirewall(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(NSI, encoding="utf-8") as f:
            cls.text = f.read()
        cls.src = gen.load()
        cls.t = gen.templates(cls.src, cls.src["nsis_countfile"])
        with open(os.path.join(NSIS_DIR, "firewall.nsh"), encoding="utf-8", newline="") as f:
            cls.nsh = f.read()
        with open(os.path.join(NSIS_DIR, "firewall_rule.h"), encoding="utf-8", newline="") as f:
            cls.header = f.read()

    @staticmethod
    def code_lines(text):
        return [l for l in text.splitlines() if not l.strip().startswith(";")]

    # ---- one source, two readers ------------------------------------------------------------------------------------------------------
    def test_generated_files_are_what_the_source_produces(self):
        self.assertEqual(gen.stale(), [], "run: python3 packaging/nsis/gen_firewall.py   (firewall.json is the one source)")

    def test_installer_and_app_carry_the_same_commands(self):
        # independent of the generator: the NSIS defines and the C++ constants, with the same sample folders put in, must be the same text
        h = header_constants(self.header)
        n = nsh_defines(self.nsh)
        inst, sysd = "C:\\Users\\x\\AppData\\Local\\Programs\\Mithnah", "C:\\Windows\\SysWOW64"
        as_nsis = lambda v: v.replace("$INSTDIR", inst).replace("$SYSDIR", sysd)
        as_app = lambda v: v.replace("{INSTDIR}", inst).replace("{SYSDIR}", sysd)
        self.assertEqual(as_nsis(n["FW_ADD_LINE"]), as_app(h["kAddLine"]))
        self.assertEqual(as_nsis(n["FW_CONFIRM_ARGS"]), as_app(h["kConfirmArgs"]))
        self.assertEqual(n["FW_RULE"], h["kRuleName"])
        # what the elevated cmd.exe gets is /c "<line>" in both
        self.assertEqual(as_app(h["kElevatedArgsPrefix"] + h["kAddLine"] + h["kElevatedArgsSuffix"]), '/c "' + as_nsis(n["FW_ADD_LINE"]) + '"')
        # the only things the app has to fill in
        for k in ("kAddLine", "kConfirmArgs"):
            self.assertEqual(set(re.findall(r"\{[A-Z]+\}", h[k])) - {"{SYSDIR}", "{INSTDIR}"}, set(), k)
        self.assertEqual(re.findall(r"\{(?:SYSDIR|INSTDIR|RULE|DESC|PROGRAMS|COUNTFILE)\}", self.nsh), [], "no placeholder is left in the .nsh")

    def test_the_installer_spells_no_firewall_command_itself(self):
        code = "\n".join(self.code_lines(self.text))
        self.assertIn('!include "firewall.nsh"', code)
        for word in ("advfirewall", "netsh.exe", "find.exe", "findstr.exe", "!define FW_RULE"):
            self.assertNotIn(word, code, "%s belongs to packaging/nsis/firewall.json only" % word)
        for define in ("FW_ADD_LINE", "FW_DELETE_LINE", "FW_CONFIRM_ARGS", "FW_COUNT_ARGS"):
            self.assertIn("${%s}" % define, code, define + " is used")

    # ---- what the commands do --------------------------------------------------------------------------------------------------------
    def test_add_line_deletes_then_adds_both_programs(self):
        programs, verbs = loop_commands(self.t["add_line"])
        self.assertEqual(programs, list(PROGRAMS), "one loop over exactly app\\ and app.old\\")
        self.assertEqual(verbs, ["delete", "add"], "per program: delete first (no duplicates on upgrade), then add")
        for need in ("dir=in", "action=allow", "enable=yes", "remoteip=LocalSubnet", "protocol=TCP", "profile=any", 'name="%s"' % self.src["rule_name"]):
            self.assertIn(need, self.t["add_line"])
        self.assertIn("${FW_ADD_LINE}", function_body(self.text, "AddFirewallRule"))

    def test_uninstall_deletes_both_programs(self):
        programs, verbs = loop_commands(self.t["delete_line"])
        self.assertEqual(programs, list(PROGRAMS))
        self.assertEqual(verbs, ["delete"])
        self.assertIn("${FW_DELETE_LINE}", function_body(self.text, "un.RemoveFirewallRule"))

    def test_both_rules_are_confirmed_by_an_exit_code_not_by_text(self):
        # CI run 49031354625: nsExec::ExecToStack lost the very short output "2" + CRLF (IsTextUnicode), the count came back 0. No child output is parsed:
        # find /c | findstr decides with its exit code, and the installer takes only nsExec's return value.
        c = self.t["confirm_args"]
        self.assertIn("find.exe", c)
        self.assertIn('/c "%s"' % self.src["rule_name"], c)
        code = self.code_lines(function_body(self.text, "ConfirmFirewallRules"))
        decide = [l for l in code if "${FW_CONFIRM_ARGS}" in l]
        self.assertEqual(len(decide), 1, "exactly one deciding command line")
        nxt = code[code.index(decide[0]) + 1:]
        self.assertTrue(nxt[0].strip().startswith("nsExec::Exec "), "the deciding line runs through nsExec::Exec (no captured output)")
        self.assertEqual(nxt[1].strip(), "Pop $1")
        self.assertEqual(nxt[2].strip(), "StrCpy $FwShowExit $1")
        # AddFirewallRule confirms after adding and decides on that exit code alone
        add = "\n".join(self.code_lines(function_body(self.text, "AddFirewallRule")))
        self.assertRegex(add, r'Call ConfirmFirewallRules\s+\$\{If\} \$FwShowExit == 0\s+StrCpy \$Tmp "ok"\s+\$\{Else\}\s+StrCpy \$Tmp "unconfirmed"')
        # the findstr patterns accept 2 or more rules (2..9, 10 and up) and nothing else
        pats = re.search(r'findstr\.exe" /r "([^"]+)"', c).group(1).split(" ")
        for n, want in ((0, False), (1, False), (2, True), (3, True), (9, True), (10, True), (12, True), (100, True)):
            self.assertEqual(any(re.match(p, str(n)) for p in pats), want, "count %d" % n)

    def test_a_run_that_added_nothing_looks_at_the_rules_and_never_copies_the_ini(self):
        # A plain /S (or a declined prompt) over an install must report what is true NOW: the rules are looked at again; the earlier "ok" of install-info.ini
        # is not the source (the rules could be gone). Only the uninstaller reads that value, to decide whether to offer removing the rules.
        install_part = self.text.split('Section "Uninstall"')[0]
        self.assertNotEqual(install_part, self.text, "the uninstall section was found")
        code = "\n".join(self.code_lines(install_part))
        self.assertIsNone(re.search(r'ReadINIStr[^\n]*"firewall"', code), "the installer must not read firewall= from install-info.ini")
        self.assertRegex(code, r'\$\{If\} \$Tmp == "skipped"\s+\$\{OrIf\} \$Tmp == "declined"\s+Call ConfirmFirewallRules\s+\$\{If\} \$FwShowExit == 0\s+StrCpy \$Tmp "ok"')

    def test_no_installer_logic_parses_captured_command_output(self):
        # the same trap for EVERY nsExec in the installer: ExecToStack/ExecToLog output must not be read (only taskkill's exit code is ignored)
        for l in self.code_lines(self.text):
            self.assertNotIn("ExecToStack", l)
            self.assertNotIn("ExecToLog", l)

    # ---- the 1024-character limit ----------------------------------------------------------------------------------------------------
    def test_elevated_command_lines_fit_nsis_max_strlen(self):
        # NSIS truncates a longer string silently; the four-commands-spelled-out form was ~1030 characters even with the default folder.
        # The app has no such limit, but it passes the very same text, so the installer's limit is the one that counts.
        limit = NSIS_MAX_STRLEN - 24
        default = "C:\\Users\\runneradmin\\AppData\\Local\\Programs\\Mithnah"
        long_one = "C:\\" + "x" * 232 + "\\Mithnah"   # about the longest folder that still holds app.old\\mithnah.exe within MAX_PATH
        for instdir in (default, long_one):
            add = gen.expand(self.t["add_line"], SYSDIR, instdir)
            self.assertLess(len('/c "') + len(add) + len('"'), limit, "elevated /c parameter with an install folder of %d" % len(instdir))
            self.assertLess(len(gen.expand(self.t["delete_line"], SYSDIR, instdir)) + 2 + len("/c "), limit)
            self.assertLess(len('"%s\\cmd.exe" ' % SYSDIR) + len(gen.expand(self.t["confirm_args"], SYSDIR, instdir)), limit)
            self.assertLess(len('"%s\\cmd.exe" ' % SYSDIR) + len(gen.expand(self.t["count_args"], SYSDIR, instdir)), limit)
        # and the check itself must be able to fail: the old spelled-out form really is over the limit
        spelled = " & ".join('"%s\\netsh.exe" advfirewall firewall %s rule name="%s" program="%s%s"%s' % (SYSDIR, verb, self.src["rule_name"], default, prog,
                              "" if verb == "delete" else " dir=in action=allow enable=yes profile=any protocol=TCP remoteip=LocalSubnet description=\"Mithnah phone remote on the local network only\"")
                             for verb in ("delete", "add") for prog in ("\\app\\mithnah.exe", "\\app.old\\mithnah.exe"))
        self.assertGreater(len(spelled) + 5, limit)


if __name__ == "__main__":
    unittest.main()
