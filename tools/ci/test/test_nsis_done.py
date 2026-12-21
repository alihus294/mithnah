"""The "installation done" box (UX-A10, rulings 858 point 3 and 863).

After an interactive install the installer says it is done (TXT_DONE, S1's sentence) and starts the app only after that box's OK, so «يبدأ التطبيق الآن»
is true when it is read and the full-screen app cannot cover the box. A silent install shows no box and starts nothing, as before (its caller starts
the app). The interactive branch cannot run in ci (a MessageBox is skipped under /S, and installer_lifecycle.ps1 is silent only), so this test pins
the source; the real check is on the owner's device list.
"""
import os
import re
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
NSI = os.path.join(ROOT, "packaging", "nsis", "mithnah.nsi")


def code(text):
    return "\n".join(l for l in text.splitlines() if not l.strip().startswith(";"))


class NsisDone(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(NSI, encoding="utf-8") as f:
            cls.text = f.read()
        cls.install = code(cls.text.split('Section "Install"')[1].split("SectionEnd")[0])

    def test_the_text_is_s1s_define(self):
        self.assertRegex(self.text, r'(?m)^!define TXT_DONE "[^"]+"$')

    def test_an_interactive_install_says_it_is_done_then_starts_the_app(self):
        self.assertRegex(self.install, r'\$\{IfNot\} \$\{Silent\}\s+MessageBox MB_OK\|MB_ICONINFORMATION\|MB_RIGHT\|MB_RTLREADING "\$\{TXT_DONE\}"\s+'
                                       r'Exec \'"\$INSTDIR\\launcher\.exe"\'\s+\$\{EndIf\}\s*$',
                         "the last block of the install section: inside ${IfNot} ${Silent}, the box, then the launcher")
        self.assertEqual(self.install.count('"${TXT_DONE}"'), 1, "one box")
        self.assertEqual(self.install.count("Exec '\"$INSTDIR\\launcher.exe\"'"), 1, "the app is started once, after the box")

    def test_a_silent_install_shows_no_box_and_starts_nothing(self):
        # the box and the launch are the whole ${IfNot} ${Silent} block: nothing of them sits outside it
        m = re.search(r'\$\{IfNot\} \$\{Silent\}((?:(?!\$\{EndIf\}).)*"\$\{TXT_DONE\}"(?:(?!\$\{EndIf\}).)*)\$\{EndIf\}', self.install, re.S)
        self.assertIsNotNone(m, "the box is inside an ${IfNot} ${Silent} block")
        self.assertIn("launcher.exe", m.group(1))
        self.assertNotIn("/SD", m.group(1), "no silent default: under /S the box is not reached at all")


if __name__ == "__main__":
    unittest.main()
