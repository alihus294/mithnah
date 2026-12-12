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


def function_body(text, name):
    m = re.search(r"^Function %s\s*$(.*?)^FunctionEnd" % re.escape(name), text, re.M | re.S)
    assert m, "Function %s not found in mithnah.nsi" % name
    return m.group(1)


def rule_commands(body, verb):
    """The program paths of every `netsh ... firewall <verb> rule` command in the function body, in order."""
    out = []
    for line in body.splitlines():
        if "advfirewall firewall %s rule" % verb in line:
            m = re.search(r'program="([^"]+)"', line)
            out.append((m.group(1) if m else None, line))
    return out


class NsisFirewall(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(NSI, encoding="utf-8") as f:
            cls.text = f.read()

    def test_add_function_deletes_then_adds_both_programs(self):
        body = function_body(self.text, "AddFirewallRule")
        deletes = rule_commands(body, "delete")
        adds = rule_commands(body, "add")
        self.assertEqual([p for p, _ in deletes], list(PROGRAMS))
        self.assertEqual([p for p, _ in adds], list(PROGRAMS))
        self.assertLess(body.index("firewall delete rule"), body.index("firewall add rule"), "deletes come first")
        for _, line in adds:
            for need in ("dir=in", "action=allow", "remoteip=LocalSubnet", "protocol=TCP", "profile=any", 'name="${FW_RULE}"'):
                self.assertIn(need, line)

    def test_uninstall_deletes_both_programs(self):
        body = function_body(self.text, "un.RemoveFirewallRule")
        self.assertEqual([p for p, _ in rule_commands(body, "delete")], list(PROGRAMS))
        self.assertEqual(rule_commands(body, "add"), [])

    def test_both_rules_are_confirmed_before_the_outcome_is_ok(self):
        body = function_body(self.text, "AddFirewallRule")
        self.assertIn("find.exe", body)
        self.assertRegex(body, r"\$2 >= 2")

    def test_no_other_firewall_command_in_the_script(self):
        # every netsh firewall command lives in the two functions above (a third place would escape this contract)
        lines = [l for l in self.text.splitlines() if "advfirewall firewall" in l and not l.lstrip().startswith(";")]
        in_functions = (rule_commands(function_body(self.text, "AddFirewallRule"), "delete") + rule_commands(function_body(self.text, "AddFirewallRule"), "add") +
                        rule_commands(function_body(self.text, "un.RemoveFirewallRule"), "delete"))
        shows = [l for l in lines if "firewall show rule" in l]
        self.assertEqual(len(lines) - len(shows), len(in_functions))


if __name__ == "__main__":
    unittest.main()
