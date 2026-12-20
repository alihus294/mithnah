// The launcher's data-folder rule (launcher/core/data_dir.h; PHASE7-RULINGS-2 rulings 229, 230, 411): only a plain drive-absolute folder
// is accepted, a forwarded app --data-dir is recognised in every spelling, and the default falls back to <root>\data only when APPDATA
// is unusable. One slot per refused form, so a regression names the form it lets through.
#include <QtTest>

#include <string>

#include "launcher/core/data_dir.h"

using namespace mithnah::launcher;

namespace {
QByteArray show(const std::u16string& s) { return QString::fromStdU16String(s).toUtf8(); }
}  // namespace

// Macros, not helpers: a failing check must end the slot (QVERIFY returns from the function it is written in).
#define ACCEPTED(s) QVERIFY2(isAcceptableDataDir(s), ("should be accepted: " + show(s)).constData())
#define REFUSED(s) QVERIFY2(!isAcceptableDataDir(s), ("should be refused: " + show(s)).constData())

class TestLauncherDataDir : public QObject {
    Q_OBJECT

private slots:
    void acceptsDriveAbsolute() {
        for (const char16_t* s : {u"C:\\x", u"c:/x", u"D:\\a b\\c", u"Z:\\tmp\\it\\s1\\data", u"C:\\Users\\u\\AppData\\Roaming\\Mithnah",
                                  u"C:/a\\b/c", u"C:\\x.y\\.hidden\\a..b", u"C:\\Users\\علي\\AppData\\Roaming\\Mithnah", u"C:\\CONSOLE\\null.d"})
            ACCEPTED(s);
    }

    void rejectsEmpty() { REFUSED(u""); }

    void rejectsRelative() {
        for (const char16_t* s : {u"x", u"data", u".\\x", u"./x", u"x\\y", u"x/y", u"..\\x", u".", u"..", u"~\\x"}) REFUSED(s);
    }

    void rejectsDriveRelative() {
        for (const char16_t* s : {u"C:x", u"C:", u"c:data\\x", u"C:.\\x", u"C:..\\x"}) REFUSED(s);
    }

    void rejectsRootRelative() {
        for (const char16_t* s : {u"\\x", u"/x", u"\\", u"/", u"\\x\\y"}) REFUSED(s);
    }

    void rejectsUnc() {
        for (const char16_t* s : {u"\\\\s\\sh", u"\\\\server\\share\\Mithnah", u"//server/share/x", u"\\/server\\share", u"/\\server\\share"})
            REFUSED(s);
    }

    void rejectsDevicePaths() {
        for (const char16_t* s : {u"\\\\?\\C:\\x", u"\\\\.\\x", u"\\\\.\\C:\\x", u"//?/C:/x", u"//./x", u"\\??\\C:\\x", u"\\\\?\\UNC\\s\\sh"})
            REFUSED(s);
        // a reserved device name anywhere in the path is a device too
        for (const char16_t* s : {u"C:\\NUL", u"C:\\x\\con", u"C:\\x\\Aux.txt", u"C:\\prn\\x", u"C:\\x\\COM1", u"C:\\lpt9\\y", u"C:\\x\\CON .txt",
                                  u"C:\\x\\nul  .d", u"C:\\COM0", u"C:\\lpt0.x", u"C:\\x\\COM\u00b9", u"C:\\x\\lpt\u00b2", u"C:\\com\u00b3.log",
                                  u"C:\\CONIN$", u"C:\\x\\conout$.txt", u"C:\\Clock$"})
            REFUSED(s);
        for (const char16_t* s : {u"C:\\COM10", u"C:\\lpt", u"C:\\x\\CONx", u"C:\\COM\u00b9x", u"C:\\COM\u2074", u"C:\\x\\clock"}) ACCEPTED(s);
    }

    // Ruling 825: U+0131 (dotless i) counts as an I only where the whole name is then a reserved one. A Turkish user name is an ordinary folder.
    void dotlessIRefusesOnlyAReservedName() {
        for (const char16_t* s : {u"C:\\Users\\Y\u0131lmaz\\AppData\\Roaming\\Mithnah", u"C:\\Users\\I\u015f\u0131k\\data", u"C:\\\u0131", u"C:\\x\\con\u0131n",
                                  u"C:\\x\\con\u0131n$x", u"C:\\x\\con\u0131n$ y\\z", u"C:\\x\\\u0131con", u"C:\\x\\pr\u0131n"})
            ACCEPTED(s);
        for (const char16_t* s : {u"C:\\x\\con\u0131n$", u"C:\\CON\u0131N$.txt", u"C:\\Users\\Y\u0131lmaz\\Con\u0131n$ .d\\x"}) REFUSED(s);
    }

    void rejectsDotSegments() {
        for (const char16_t* s : {u"C:\\a\\..\\b", u"C:\\.\\b", u"C:\\a\\.", u"C:\\a\\..", u"C:/a/../b", u"C:\\..\\x", u"C:\\a\\...\\b"})
            REFUSED(s);
    }

    void rejectsSegmentsWin32WouldRename() {
        for (const char16_t* s : {u"C:\\a.\\b", u"C:\\a \\b", u"C:\\x\\data.", u"C:\\x\\data "}) REFUSED(s);
    }

    void rejectsEmptySegmentsAndDriveRoot() {
        for (const char16_t* s : {u"C:\\", u"C:/", u"C:\\\\", u"C:\\x\\", u"C:\\x/", u"C:\\a\\\\b", u"C://a"}) REFUSED(s);
    }

    void rejectsControlAndReservedCharacters() {
        for (const char16_t* s : {u"C:\\a*", u"C:\\a?", u"C:\\a\"b", u"C:\\a<b", u"C:\\a>b", u"C:\\a|b", u"C:\\a\tb", u"C:\\a\nb", u"C:\\a\x7f"})
            REFUSED(s);
        REFUSED(std::u16string(u"C:\\a\0b", 6));  // an embedded NUL would cut the path short at the Win32 boundary
        // ':' after the drive is an alternate data stream or nothing at all
        for (const char16_t* s : {u"C:\\a:b", u"C:\\a\\b:", u"C:\\a::$DATA", u"1:\\x", u"\u0661:\\x"}) REFUSED(s);
    }

    void rejectsUnpairedSurrogates() {
        REFUSED(std::u16string(u"C:\\a") + char16_t(0xD800));
        REFUSED(std::u16string(u"C:\\a") + char16_t(0xDC00) + u"b");
        REFUSED(std::u16string(u"C:\\a") + char16_t(0xD800) + u"b");
        ACCEPTED(std::u16string(u"C:\\a") + char16_t(0xD83D) + char16_t(0xDE00));  // a well-formed pair is a normal character
    }

    void rejectsTooLong() {
        const std::u16string head = u"C:\\";
        std::u16string at = head + std::u16string(kMaxDataDirUnits - head.size(), u'a');
        QCOMPARE(at.size(), kMaxDataDirUnits);
        ACCEPTED(at);
        REFUSED(at + u"a");
        // the limit counts UTF-16 units, the unit of MAX_PATH: Arabic letters count one each, a surrogate pair two
        std::u16string arabic = head + std::u16string(kMaxDataDirUnits - head.size(), u'\u0639');
        ACCEPTED(arabic);
        REFUSED(arabic + u"\u0639");
        std::u16string pairs = head;
        while (pairs.size() + 2 <= kMaxDataDirUnits) pairs += u"\U0001F600";
        ACCEPTED(pairs);
        REFUSED(pairs + u"\U0001F600");
        REFUSED(head + std::u16string(5000, u'a'));
    }

    void recognisesForwardedAppDataDir() {
        for (const char16_t* s : {u"--data-dir", u"--data-dir=C:\\x", u"--data-dir=", u"--data-dir=data", u"-data-dir", u"-data-dir=x"})
            QVERIFY2(isAppDataDirArgument(s), show(s).constData());
        for (const char16_t* s : {u"", u"--size", u"800x600", u"--tick-log", u"C:\\a b\\log.csv", u"--data-dirx", u"--data-directory=x",
                                  u"--test-usb-dir=x", u"--launcher-data-dir=C:\\x", u"data-dir", u"---data-dir", u"--Data-Dir"})
            QVERIFY2(!isAppDataDirArgument(s), show(s).constData());
    }

    void defaultUsesAppData() {
        const DataDirChoice c = defaultDataDir(u"C:\\Users\\u\\AppData\\Roaming", u"C:\\Program Files\\Mithnah");
        QVERIFY(c.dir == u"C:\\Users\\u\\AppData\\Roaming\\Mithnah");
        QCOMPARE(std::string(c.source), std::string("appdata"));
        // trailing separators of APPDATA are dropped, not doubled
        const DataDirChoice t = defaultDataDir(u"C:\\Users\\u\\AppData\\Roaming\\\\", u"C:\\R");
        QVERIFY(t.dir == u"C:\\Users\\u\\AppData\\Roaming\\Mithnah");
        QCOMPARE(std::string(t.source), std::string("appdata"));
        // a drive root as APPDATA still names one plain folder, as it did before the rule
        QVERIFY(defaultDataDir(u"C:\\", u"C:\\R").dir == u"C:\\Mithnah");
    }

    void defaultFallsBackOnlyWhenAppDataEmptyOrRelative() {
        const std::u16string root = u"C:\\Program Files\\Mithnah";
        for (const std::u16string& bad : {std::u16string(), std::u16string(u"Roaming"), std::u16string(u".\\Roaming"), std::u16string(u"C:Roaming"),
                                          std::u16string(u"C:"), std::u16string(u"\\Roaming"), std::u16string(u"/Roaming"), std::u16string(u"\\"),
                                          std::u16string(u"\\\\")}) {
            const DataDirChoice c = defaultDataDir(bad, root);
            QVERIFY2(c.dir == root + u"\\data", show(bad).constData());
            QVERIFY2(std::string(c.source) == "fallback", show(bad).constData());
        }
    }

    // Ruling 436: the strict rule is the flag's only. A real APPDATA that is absolute keeps its folder, as before 1.0.2.
    void defaultKeepsUncAppData() {
        const std::u16string root = u"C:\\Program Files\\Mithnah";
        for (const char16_t* unc : {u"\\\\server\\users\\u\\AppData\\Roaming", u"//server/users/u/Roaming", u"\\\\?\\C:\\Users\\u\\Roaming"}) {
            const DataDirChoice c = defaultDataDir(unc, root);
            QVERIFY2(c.dir == std::u16string(unc) + u"\\Mithnah", show(unc).constData());
            QVERIFY2(std::string(c.source) == "appdata", show(unc).constData());
        }
    }

    void defaultKeepsLongAppData() {
        const std::u16string root = u"C:\\Program Files\\Mithnah";
        const std::u16string longAppData = u"C:\\" + std::u16string(kMaxDataDirUnits + 40, u'a');
        QVERIFY(!isAcceptableDataDir(longAppData));  // the flag would refuse it
        const DataDirChoice c = defaultDataDir(longAppData, root);
        QVERIFY(c.dir == longAppData + u"\\Mithnah");
        QCOMPARE(std::string(c.source), std::string("appdata"));
        // other forms the flag refuses are used too: APPDATA is the user's own folder, not a test switch
        QVERIFY(defaultDataDir(u"C:\\a\\..\\Roaming", root).dir == u"C:\\a\\..\\Roaming\\Mithnah");
    }
};

QTEST_GUILESS_MAIN(TestLauncherDataDir)
#include "test_launcher_data_dir.moc"
