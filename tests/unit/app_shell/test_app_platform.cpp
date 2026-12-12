// The one line a crash leaves in the log folder: its layout (the same as the log's own lines) and that it carries numbers only.
#include <QTest>

#include <algorithm>

#include "shell/platform.h"

using namespace mithnah::shell::platform;

class TestAppPlatform : public QObject {
    Q_OBJECT
private slots:
    void theCrashLineHasTheLogLayoutAndNumbersOnly() {
        CrashInfo i;
        i.year = 2026, i.month = 12, i.day = 12, i.hour = 10, i.minute = 11, i.second = 12, i.millisecond = 345;
        i.code = 0xc0000005UL;
        i.address = 0x4015a0;
        QCOMPARE(QString::fromStdString(formatCrashLine(i)),
                 QStringLiteral("2026-12-12T10:11:12.345Z CRIT  mithnah.crash event=crash code=0xc0000005 address=0x004015a0\n"));
    }

    void oneLineEndsInOneNewlineAndFitsTheLongestValues() {
        CrashInfo i;
        i.year = 9999, i.month = 12, i.day = 31, i.hour = 23, i.minute = 59, i.second = 59, i.millisecond = 999;
        i.code = 0xffffffffUL;
        i.address = 0xffffffffffffffffULL;
        const std::string line = formatCrashLine(i);
        QVERIFY(!line.empty());
        QCOMPARE(line.back(), '\n');
        QCOMPARE(std::count(line.begin(), line.end(), '\n'), std::ptrdiff_t(1));
        QVERIFY(line.size() < 160);
    }

    void settingTheCrashFileOnAnotherPlatformIsHarmless() { setCrashLogFile("/nonexistent/x.log"); }
};

QTEST_APPLESS_MAIN(TestAppPlatform)
#include "test_app_platform.moc"
