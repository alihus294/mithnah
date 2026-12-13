// Ruling 152: places are written in Arabic for the operator: the zone as an offset from Greenwich (never its id), the coordinates with
// Arabic-Indic digits and the Arabic comma. The zone rules are the bundled ones.
#include <QDir>
#include <QRegularExpression>
#include <QTest>

#include "shell/place_text.h"
#include "text/arabic_digits.h"

using namespace mithnah;
using namespace mithnah::shell;

namespace {
QString plain(QString s) { return s.remove(QChar(0x2066)).remove(QChar(0x2069)); }
common::UtcMs january() {   // 2027-01-15 12:00 UTC: winter in the north
    common::CivilDateTime t;
    t.date = common::CivilDate{2027, 1, 15};
    t.hour = 12;
    return common::utcMsFromUtcFields(t);
}
common::UtcMs july() {
    common::CivilDateTime t;
    t.date = common::CivilDate{2027, 7, 15};
    t.hour = 12;
    return common::utcMsFromUtcFields(t);
}
}  // namespace

class TestPlaceText : public QObject {
    Q_OBJECT
private slots:
    void offsetsAreOneFormWithArabicIndicDigits() {
        QCOMPARE(plain(place::zoneOffsetText(3 * 3600)), QStringLiteral("غرينتش +٣"));
        QCOMPARE(plain(place::zoneOffsetText(-5 * 3600)), QStringLiteral("غرينتش -٥"));
        QCOMPARE(plain(place::zoneOffsetText(0)), QStringLiteral("غرينتش +٠"));
        QCOMPARE(plain(place::zoneOffsetText(5 * 3600 + 1800)), QStringLiteral("غرينتش +٥:٣٠"));    // India
        QCOMPARE(plain(place::zoneOffsetText(-(3 * 3600 + 1800))), QStringLiteral("غرينتش -٣:٣٠"));  // Newfoundland in winter
        QCOMPARE(plain(place::zoneOffsetText(5 * 3600 + 2700)), QStringLiteral("غرينتش +٥:٤٥"));    // Nepal
        QCOMPARE(plain(place::zoneOffsetText(14 * 3600)), QStringLiteral("غرينتش +١٤"));
        QVERIFY2(!QRegularExpression(QStringLiteral("[0-9]")).match(place::zoneOffsetText(5 * 3600 + 1800)).hasMatch(), "no Latin digit");
    }

    void aZoneIsWrittenFromItsRulesAtTheGivenInstantAndNeverByItsId() {
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));
        const QString dir = place::defaultTzDir();
        QVERIFY2(QDir(dir).exists(), qPrintable(dir));
        QCOMPARE(plain(place::zoneLine(QStringLiteral("Asia/Baghdad"), dir, january())), QStringLiteral("التوقيت: غرينتش +٣"));
        QCOMPARE(plain(place::zoneValue(QStringLiteral("Asia/Kolkata"), dir, january())), QStringLiteral("غرينتش +٥:٣٠"));
        QCOMPARE(plain(place::zoneValue(QStringLiteral("America/St_Johns"), dir, january())), QStringLiteral("غرينتش -٣:٣٠"));
        QCOMPARE(plain(place::zoneValue(QStringLiteral("America/St_Johns"), dir, july())), QStringLiteral("غرينتش -٢:٣٠"));   // summer time
        QCOMPARE(plain(place::zoneValue(QStringLiteral("America/New_York"), dir, january())), QStringLiteral("غرينتش -٥"));
        QCOMPARE(plain(place::zoneValue(QStringLiteral("America/New_York"), dir, july())), QStringLiteral("غرينتش -٤"));
        QCOMPARE(plain(place::zoneValue(QStringLiteral("Asia/Kathmandu"), dir, january())), QStringLiteral("غرينتش +٥:٤٥"));
        for (const QString& id : {QStringLiteral("Asia/Baghdad"), QStringLiteral("Europe/London")})
            QVERIFY2(!place::zoneLine(id, dir, january()).contains(QStringLiteral("/")), "the id never shows");
        // unreadable: nothing, never the id
        QVERIFY(place::zoneLine(QStringLiteral("Mars/Olympus"), dir, january()).isEmpty());
        QVERIFY(place::zoneValue(QString(), dir, january()).isEmpty());
        QVERIFY(place::zoneValue(QStringLiteral("Asia/Baghdad"), QString(), january()).isEmpty());
    }

    void coordinatesUseArabicDigitsAndTheArabicComma() {
        const QString s = place::coordinatesText(32.0256, 44.3269);
        QCOMPARE(s, QStringLiteral("العرض ٣٢٫٠٢٥٦، الطول ٤٤٫٣٢٦٩"));
        QVERIFY(!s.contains(QLatin1Char(',')));   // the comma between the two numbers is the Arabic one
        QCOMPARE(place::coordinatesText(-33.8688, -70.5), QStringLiteral("العرض -٣٣٫٨٦٨٨، الطول -٧٠٫٥٠٠٠"));
    }
};

QTEST_APPLESS_MAIN(TestPlaceText)   // no GUI needed: a QApplication here leaks the offscreen screen at exit, which LeakSanitizer reports
#include "test_app_place_text.moc"
