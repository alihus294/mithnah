#include <QtTest>

#include <string>

#include "mithnah/version.h"

using mithnah::Version;

class TestVersion : public QObject {
    Q_OBJECT
private slots:
    void currentMatchesString() {
        Version parsed;
        QVERIFY(mithnah::parseVersion(mithnah::versionString(), &parsed));
        QCOMPARE(parsed, mithnah::currentVersion());
        QCOMPARE(QString::fromStdString(mithnah::versionToString(mithnah::currentVersion())), QString::fromLatin1(mithnah::versionString()));
    }

    void gitRevisionIsNeverEmpty() { QVERIFY(std::string(mithnah::gitRevision()).size() > 0); }

    void parseAccepts_data() {
        QTest::addColumn<QString>("text");
        QTest::addColumn<int>("major");
        QTest::addColumn<int>("minor");
        QTest::addColumn<int>("patch");
        QTest::newRow("plain") << "1.2.3" << 1 << 2 << 3;
        QTest::newRow("zeros") << "0.0.0" << 0 << 0 << 0;
        QTest::newRow("multi-digit") << "10.200.3000" << 10 << 200 << 3000;
        QTest::newRow("nine digits, the longest part") << "999999999.999999999.999999999" << 999999999 << 999999999 << 999999999;
        QTest::newRow("leading-zero-allowed") << "01.02.03" << 1 << 2 << 3;
    }
    void parseAccepts() {
        QFETCH(QString, text);
        QFETCH(int, major);
        QFETCH(int, minor);
        QFETCH(int, patch);
        Version v{-1, -1, -1};
        QVERIFY(mithnah::parseVersion(text.toStdString(), &v));
        QCOMPARE(v, (Version{major, minor, patch}));
    }

    // The ten-digit rows are a guard: the answer was "no" before as well, but only after the tenth digit had been added, which overflows
    // Windows' 32-bit `long`. Nothing but a sanitizer build with a 32-bit `long` sees that.
    void parseRejects_data() {
        QTest::addColumn<QString>("text");
        for (const char* bad : {"", "1", "1.2", "1.2.", "1..3", ".1.2", "1.2.3.4", "1.2.3 ", " 1.2.3", "a.b.c", "1.2.x", "-1.2.3", "+1.2.3",
                                "1.2.3-beta", "1,2,3", "1.2.3\n", "1234567890.0.0", "9999999999.0.0", "0.9999999999.0", "0.0.9999999999",
                                "99999999999999999999999999.0.0"})
            QTest::newRow(bad[0] ? bad : "empty") << QString::fromLatin1(bad);
    }
    void parseRejects() {
        QFETCH(QString, text);
        Version v{7, 8, 9};
        QVERIFY(!mithnah::parseVersion(text.toStdString(), &v));
        QCOMPARE(v, (Version{7, 8, 9}));  // untouched on failure
        QVERIFY(!mithnah::parseVersion(text.toStdString(), nullptr));
    }

    void compareOrders() {
        const Version a{1, 2, 3};
        QCOMPARE(mithnah::compareVersions(a, a), 0);
        QVERIFY(mithnah::compareVersions(a, Version{1, 2, 4}) < 0);
        QVERIFY(mithnah::compareVersions(Version{1, 3, 0}, a) > 0);
        QVERIFY(mithnah::compareVersions(Version{2, 0, 0}, Version{1, 99, 99}) > 0);
        QVERIFY(mithnah::compareVersions(Version{1, 10, 0}, Version{1, 9, 0}) > 0);  // numeric, not lexical
    }
};

QTEST_APPLESS_MAIN(TestVersion)
#include "test_version.moc"
