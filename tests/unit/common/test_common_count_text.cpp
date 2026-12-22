// The counted nouns of the wall and the phone page (G48, rulings 458 and 466): the day-count line is read from the rows of remote/protocol/vectors.json
// (section dayCount), which the phone page's twin and tools/ci/test/test_protocol_vectors.py read too, so no side can change the rule alone. The minutes
// of a wait (row 6.8) share the helper and are listed here.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include "common/count_text.h"

using namespace mithnah;

class TestCommonCountText : public QObject {
    Q_OBJECT
private slots:
    void theDayCountFollowsTheSharedRows() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject section = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("dayCount")).toObject();
        QVERIFY(!section.value(QStringLiteral("rule")).toString().isEmpty());
        const QJsonArray rows = section.value(QStringLiteral("vectors")).toArray();
        QVERIFY(rows.size() >= 18);
        for (const QJsonValue& v : rows) {
            const QJsonObject row = v.toObject();
            const int n = row.value(QStringLiteral("n")).toInt();
            QCOMPARE(common::dayCountText(n), row.value(QStringLiteral("text")).toString());
        }
    }

    /// The GLOSSARY's own list, written out once more here so that a rewrite of the vectors file cannot silently drop an edge.
    void theGlossaryRowsHold() {
        QCOMPARE(common::dayCountText(0), QStringLiteral("اليوم"));
        QCOMPARE(common::dayCountText(-3), QStringLiteral("اليوم"));
        QCOMPARE(common::dayCountText(1), QStringLiteral("غداً"));
        QCOMPARE(common::dayCountText(2), QStringLiteral("بعد يومين"));
        QCOMPARE(common::dayCountText(3), QStringLiteral("بعد ٣ أيام"));
        QCOMPARE(common::dayCountText(10), QStringLiteral("بعد ١٠ أيام"));
        QCOMPARE(common::dayCountText(11), QStringLiteral("بعد ١١ يوماً"));
        QCOMPARE(common::dayCountText(40), QStringLiteral("بعد ٤٠ يوماً"));
        QCOMPARE(common::dayCountText(99), QStringLiteral("بعد ٩٩ يوماً"));
        QCOMPARE(common::dayCountText(100), QStringLiteral("بعد ١٠٠ يوم"));
        QCOMPARE(common::dayCountText(102), QStringLiteral("بعد ١٠٢ يوم"));
        QCOMPARE(common::dayCountText(103), QStringLiteral("بعد ١٠٣ أيام"));
        QCOMPARE(common::dayCountText(111), QStringLiteral("بعد ١١١ يوماً"));
        QCOMPARE(common::dayCountText(202), QStringLiteral("بعد ٢٠٢ يوم"));
        QCOMPARE(common::dayCountText(354), QStringLiteral("بعد ٣٥٤ يوماً"));
        // no Latin digit survives, and the tanween is on the alef (R-TAN)
        for (int n = -2; n <= 400; ++n) {
            const QString s = common::dayCountText(n);
            for (const QChar c : s) QVERIFY2(!(c.unicode() >= '0' && c.unicode() <= '9'), qPrintable(s));
            QVERIFY2(!s.contains(QStringLiteral("يومًا")) && !s.contains(QStringLiteral("غدًا")), qPrintable(s));
        }
    }

    /// Ruling 865 U3: hours, minutes and seconds, from the rows the phone page's twin reads too.
    void aCountedUnitAgreesWithItsNumber() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray rows = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("countedUnit")).toObject().value(QStringLiteral("vectors")).toArray();
        QVERIFY(rows.size() >= 15);
        for (const QJsonValue& v : rows) {
            const QJsonObject row = v.toObject();
            const QString unit = row.value(QStringLiteral("unit")).toString();
            const common::Unit u = unit == QLatin1String("hour") ? common::Unit::Hour : unit == QLatin1String("minute") ? common::Unit::Minute : common::Unit::Second;
            QCOMPARE(common::countedUnit(u, row.value(QStringLiteral("n")).toInt()), row.value(QStringLiteral("text")).toString());
        }
    }

    /// Row 6.8: the minutes of the PIN lock agree with their number (the lock is 1 to 15 minutes).
    void theMinutesAgreeWithTheirNumber() {
        QCOMPARE(common::minutesText(1), QStringLiteral("دقيقة واحدة"));
        QCOMPARE(common::minutesText(2), QStringLiteral("دقيقتين"));
        QCOMPARE(common::minutesText(3), QStringLiteral("٣ دقائق"));
        QCOMPARE(common::minutesText(5), QStringLiteral("٥ دقائق"));
        QCOMPARE(common::minutesText(10), QStringLiteral("١٠ دقائق"));
        QCOMPARE(common::minutesText(11), QStringLiteral("١١ دقيقة"));
        QCOMPARE(common::minutesText(15), QStringLiteral("١٥ دقيقة"));
        QCOMPARE(common::minutesText(0), QStringLiteral("دقيقة واحدة"));   // never below one: the lock is rounded up
        QCOMPARE(common::minutesText(100), QStringLiteral("١٠٠ دقيقة"));
        QCOMPARE(common::minutesText(103), QStringLiteral("١٠٣ دقائق"));
    }
};

QTEST_APPLESS_MAIN(TestCommonCountText)
#include "test_common_count_text.moc"
