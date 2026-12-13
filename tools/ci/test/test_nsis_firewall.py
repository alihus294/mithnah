"""Static check of the installer's firewall commands (PHASE7-RULINGS-1 ruling 8).

The real firewall is only reachable on the Windows runner (tools/ci/installer_lifecycle.ps1) and not at all under Wine, so this test reads
packaging/nsis/mithnah.nsi and pins the contract on every platform: the elevated step adds one LocalSubnet rule per program, for
app\\mithnah.exe AND app.old\\mithnah.exe (a rolled-back update starts the old version in place from app.old\\), deletes both before adding
(an upgrade never duplicates), and the uninstaller deletes both.
"""
import os
import re
import unittest

NSI = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "packaging", "nsis", "mithnah.nsi")
PROGRAMS = ("$INSTDIR\\app\\mithnah.exe", "$INSTDIR\\app.old\\mithnah.exe")
NSIS_MAX_STRLEN = 1024   # stock NSIS: every string is cut at this length at run time, silently (the 1024 includes the terminating NUL)
SYSDIR = "C:\\Windows\\System32"


def function_body(text, name):
    m = re.search(r"^Function %s\s*$(.*?)^FunctionEnd" % re.escape(name), text, re.M | re.S)
    assert m, "Function %s not found in mithnah.nsi" % name
    return m.group(1)


def fw_rule_name(text):
    m = re.search(r'^!define FW_RULE "([^"]+)"', text, re.M)
    assert m, "!define FW_RULE not found"
    return m.group(1)


def loop_commands(body):
    """-> (programs of the `for %p in (...)` loops, [netsh verbs in order]) of the StrCpy lines of a function body."""
    programs, verbs = [], []
    for line in body.splitlines():
        if not re.search(r"advfirewall firewall (delete|add) rule", line) or line.lstrip().startswith(";"):
            continue
        m = re.search(r"for %p in \((.*?)\) do ", line)
        assert m, "a netsh firewall command outside a `for %p in (...) do` loop: " + line
        programs.append(re.findall(r'"([^"]+)"', m.group(1)))
        verbs.extend(re.findall(r"advfirewall firewall (delete|add) rule", line))
        assert line.count("program=%p") == len(re.findall(r"advfirewall firewall (?:delete|add) rule", line)), "every command takes program=%p"
    return programs, verbs


def expanded_lengths(text, body, instdir):
    """Run the `StrCpy $0 '...'` lines of a function the way NSIS does (each one expands $0, $SYSDIR, $INSTDIR, ${FW_RULE}) and return the
    length of every value $0 takes, plus the length of the longest /c parameter RunElevatedCmd builds from one of them ('/c $0')."""
    v0, lengths = "", []
    for line in body.splitlines():
        m = re.match(r"\s*StrCpy \$0 '(.*)'\s*$", line)
        if not m:
            continue
        v0 = m.group(1).replace("$0", v0).replace("$SYSDIR", SYSDIR).replace("$INSTDIR", instdir).replace("${FW_RULE}", fw_rule_name(text))
        lengths.append(len(v0))
    return lengths, max(lengths) + len("/c ")


class NsisFirewall(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(NSI, encoding="utf-8") as f:
            cls.text = f.read()

    def test_add_function_deletes_then_adds_both_programs(self):
        body = function_body(self.text, "AddFirewallRule")
        programs, verbs = loop_commands(body)
        self.assertEqual(programs, [list(PROGRAMS)], "one loop over exactly app\\ and app.old\\")
        self.assertEqual(verbs, ["delete", "add"], "per program: delete first (no duplicates on upgrade), then add")
        line = [l for l in body.splitlines() if "firewall add rule" in l][0]
        for need in ("dir=in", "action=allow", "remoteip=LocalSubnet", "protocol=TCP", "profile=any", 'name="${FW_RULE}"'):
            self.assertIn(need, line)

    def test_uninstall_deletes_both_programs(self):
        programs, verbs = loop_commands(function_body(self.text, "un.RemoveFirewallRule"))
        self.assertEqual(programs, [list(PROGRAMS)])
        self.assertEqual(verbs, ["delete"])

    @staticmethod
    def code_lines(text):
        return [l for l in text.splitlines() if not l.strip().startswith(";")]

    def test_both_rules_are_confirmed_by_an_exit_code_not_by_text(self):
        # CI run 49031354625: nsExec::ExecToStack lost the very short output "2" + CRLF (IsTextUnicode), the count came back 0. No child output is parsed:
        # find /c | findstr decides with its exit code, and the installer takes only nsExec's return value.
        body = function_body(self.text, "ConfirmFirewallRules")
        code = self.code_lines(body)
        decide = [l for l in code if "findstr.exe" in l]
        self.assertEqual(len(decide), 1, "exactly one deciding command line")
        line = decide[0]
        self.assertIn("find.exe", line)
        self.assertIn('/c "${FW_RULE}"', line)
        nxt = code[code.index(line) + 1:]
        self.assertTrue(nxt[0].strip().startswith("nsExec::Exec "), "the deciding line runs through nsExec::Exec (no captured output)")
        self.assertEqual(nxt[1].strip(), "Pop $1")
        self.assertEqual(nxt[2].strip(), "StrCpy $FwShowExit $1")
        # AddFirewallRule confirms after adding and decides on that exit code alone
        add = "\n".join(self.code_lines(function_body(self.text, "AddFirewallRule")))
        self.assertRegex(add, r'Call ConfirmFirewallRules\s+\$\{If\} \$FwShowExit == 0\s+StrCpy \$Tmp "ok"\s+\$\{Else\}\s+StrCpy \$Tmp "unconfirmed"')
        # the findstr patterns accept 2 or more rules (2..9, 10 and up) and nothing else
        pats = re.search(r'findstr\.exe" /r "([^"]+)"', line).group(1).split(" ")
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

    def test_elevated_command_lines_fit_nsis_max_strlen(self):
        # NSIS truncates a longer string silently; the four-commands-spelled-out form was ~1030 characters even with the default folder.
        default = "C:\\Users\\runneradmin\\AppData\\Local\\Programs\\Mithnah"
        long_one = "C:\\" + "x" * 232 + "\\Mithnah"   # about the longest folder that still holds app.old\\mithnah.exe within MAX_PATH
        for fn in ("AddFirewallRule", "ConfirmFirewallRules", "un.RemoveFirewallRule"):
            body = function_body(self.text, fn)
            for instdir in (default, long_one):
                lengths, param = expanded_lengths(self.text, body, instdir)
                self.assertTrue(lengths, fn)
                self.assertLess(max(lengths), NSIS_MAX_STRLEN - 24, "%s: a string of %d chars with an install folder of %d" % (fn, max(lengths), len(instdir)))
                self.assertLess(param, NSIS_MAX_STRLEN - 24, "%s: the /c parameter would be %d chars" % (fn, param))
        # and the check itself must be able to fail: the old spelled-out form really is over the limit
        spelled = " & ".join('"%s\\netsh.exe" advfirewall firewall %s rule name="%s" program="%s%s"%s' % (SYSDIR, verb, fw_rule_name(self.text), default, prog,
                              "" if verb == "delete" else " dir=in action=allow enable=yes profile=any protocol=TCP remoteip=LocalSubnet description=\"Mithnah phone remote on the local network only\"")
                             for verb in ("delete", "add") for prog in ("\\app\\mithnah.exe", "\\app.old\\mithnah.exe"))
        self.assertGreater(len(spelled) + 5, NSIS_MAX_STRLEN - 24)


if __name__ == "__main__":
    unittest.main()
