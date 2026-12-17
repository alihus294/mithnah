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
        for (const char16_t* s : {u"C:\\NUL", u"C:\\x\\con", u"C:\\x\\Aux.txt", u"C:\\prn\\x", u"C:\\x\\COM1", u"C:\\lpt9\\y"}) REFUSED(s);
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

    void defaultFallsBackOnlyWhenAppDataUnusable() {
        const std::u16string root = u"C:\\Program Files\\Mithnah";
        for (const std::u16string& bad : {std::u16string(), std::u16string(u"Roaming"), std::u16string(u"C:Roaming"), std::u16string(u"\\Roaming"),
                                          std::u16string(u"\\\\server\\share\\Roaming"), std::u16string(u"\\\\?\\C:\\Roaming"),
                                          std::u16string(u"C:\\a\\..\\Roaming"), std::u16string(u"\\"), std::u16string(u"\\\\"),
                                          u"C:\\" + std::u16string(kMaxDataDirUnits, u'a')}) {
            const DataDirChoice c = defaultDataDir(bad, root);
            QVERIFY2(c.dir == root + u"\\data", show(bad).constData());
            QVERIFY2(std::string(c.source) == "fallback", show(bad).constData());
        }
        // the whole folder counts against the limit, "\Mithnah" included
        const std::u16string head = u"C:\\";
        const std::u16string longest = head + std::u16string(kMaxDataDirUnits - head.size() - 8, u'a');
        QCOMPARE(std::string(defaultDataDir(longest, root).source), std::string("appdata"));
        QCOMPARE(std::string(defaultDataDir(longest + u"a", root).source), std::string("fallback"));
    }
};

QTEST_GUILESS_MAIN(TestLauncherDataDir)
#include "test_launcher_data_dir.moc"
