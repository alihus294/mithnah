"""The printable card inside the installer (UX-A1's 1.0.4 part, ruling 863).

The installer puts docs/card/card-ar.html (the file every release also publishes, ruling 367) in $INSTDIR\\docs, with one Start-menu shortcut to it
beside the app's, named by the one define TXT_CARD_SHORTCUT («بطاقة مئذنة للطباعة»); the raw guide (.md) is not installed. The uninstaller removes
both. The full guide inside the installer is 1.0.5. The run on Windows is tools/ci/installer_lifecycle.ps1 (the card there after an install, gone after
the uninstall); this test pins the source on every platform.
"""
import os
import re
import unittest

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..")
NSI = os.path.join(ROOT, "packaging", "nsis", "mithnah.nsi")
CARD = os.path.join(ROOT, "docs", "card", "card-ar.html")
NAME = "بطاقة مئذنة للطباعة"


def code(text):
    return "\n".join(l for l in text.splitlines() if not l.strip().startswith(";"))


class NsisCard(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(NSI, encoding="utf-8") as f:
            cls.text = f.read()
        cls.install = code(cls.text.split('Section "Install"')[1].split("SectionEnd")[0])
        cls.uninstall = code(cls.text.split('Section "Uninstall"')[1].split("SectionEnd")[0])

    def test_the_shortcut_name_is_one_define_at_the_end_of_the_text_block(self):
        defines = re.findall(r'^!define (TXT_\w+) "(.*)"$', self.text, re.M)
        self.assertTrue(defines, "the TXT_* block was found")
        self.assertEqual(defines[-1], ("TXT_CARD_SHORTCUT", NAME), "added last, so that it cannot collide with lane S1's edits of the block")

    def test_the_card_is_installed_from_the_published_file(self):
        self.assertTrue(os.path.getsize(CARD) > 0)
        m = re.search(r'File "/oname=\$INSTDIR\\docs\\card-ar\.html" "([^"]+)"', self.install)
        self.assertIsNotNone(m, "one File line puts the card in $INSTDIR\\docs")
        self.assertTrue(m.group(1).replace("\\", "/").endswith("docs/card/card-ar.html"), m.group(1))
        self.assertRegex(self.install, r'CreateDirectory "\$INSTDIR\\docs"\s+File "/oname=\$INSTDIR\\docs\\card-ar\.html"')
        self.assertIsNone(re.search(r'File[^\n]*\.md"', self.install), "the raw guide is not installed: an operator cannot read it")

    def test_one_shortcut_beside_the_apps(self):
        self.assertRegex(self.install, r'CreateShortCut "\$SMPROGRAMS\\Mithnah\.lnk"[^\n]*\n\s*CreateShortCut "\$SMPROGRAMS\\\$\{TXT_CARD_SHORTCUT\}\.lnk" '
                                       r'"\$INSTDIR\\docs\\card-ar\.html"')
        self.assertEqual(self.install.count("CreateShortCut"), 2)

    def test_the_uninstaller_removes_both(self):
        self.assertRegex(self.uninstall, r'Delete "\$SMPROGRAMS\\Mithnah\.lnk"\s+Delete "\$SMPROGRAMS\\\$\{TXT_CARD_SHORTCUT\}\.lnk"')
        self.assertRegex(self.uninstall, r'Delete "\$INSTDIR\\docs\\card-ar\.html"\s+RMDir "\$INSTDIR\\docs"[\s\S]*RMDir "\$INSTDIR"\s')


if __name__ == "__main__":
    unittest.main()
