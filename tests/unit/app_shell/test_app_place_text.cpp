// Ruling 152: places are written in Arabic for the operator: the zone as an offset from Greenwich (never its id), the coordinates with
// Arabic-Indic digits and the Arabic comma. The zone rules are the bundled ones.
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QSet>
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
        QCOMPARE(plain(place::zoneLine(QStringLiteral("Asia/Baghdad"), dir, january())), QStringLiteral("المنطقة الزمنية: غرينتش +٣"));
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

    /// Ruling 152: the country is named from content/data/countries-ar.json (Unicode CLDR); a code it does not know has no name, never the code.
    void countriesAreNamedInArabicFromTheGeneratedTable() {
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));
        QCOMPARE(place::countryNameAr(QStringLiteral("IQ")), QStringLiteral("العراق"));
        QCOMPARE(place::countryNameAr(QStringLiteral("sa")), QStringLiteral("المملكة العربية السعودية"));   // any case
        QVERIFY(place::countryNameAr(QString()).isEmpty());
        QVERIFY(place::countryNameAr(QStringLiteral("I")).isEmpty());
        QVERIFY(place::countryNameAr(QStringLiteral("IRQ")).isEmpty());
        QVERIFY(place::countryNameAr(QStringLiteral("ZZ")).isEmpty());   // CLDR's "unknown region" is not a country
        QVERIFY(place::countryNameAr(QStringLiteral("EU")).isEmpty());
        // every country of the bundled city list has a name, and no name has a Latin letter or digit
        QFile cities(QStringLiteral(MITHNAH_CONTENT_DIR "/data/cities.json"));
        QVERIFY(cities.open(QIODevice::ReadOnly));
        const QJsonObject doc = QJsonDocument::fromJson(cities.readAll()).object();
        int col = -1;
        const QJsonArray columns = doc.value(QStringLiteral("columns")).toArray();
        for (int i = 0; i < columns.size(); ++i)
            if (columns.at(i).toString() == QLatin1String("cc")) col = i;
        QVERIFY(col >= 0);
        QSet<QString> codes;
        for (const QJsonValue& row : doc.value(QStringLiteral("cities")).toArray()) codes.insert(row.toArray().at(col).toString());
        QVERIFY(codes.size() > 100);
        for (const QString& code : codes) {
            const QString name = place::countryNameAr(code);
            QVERIFY2(!name.isEmpty(), qPrintable(code));
            QVERIFY2(!QRegularExpression(QStringLiteral("[A-Za-z0-9]")).match(name).hasMatch(), qPrintable(code + QLatin1Char(' ') + name));
        }
    }

    void withoutTheTableThereIsNoCountryLine() {
        QTemporaryDir empty;
        QVERIFY(empty.isValid());
        qputenv("MITHNAH_CONTENT_DIR", empty.path().toUtf8());
        QVERIFY(place::countryNameAr(QStringLiteral("IQ")).isEmpty());   // unreadable table: nothing, not the code
        qputenv("MITHNAH_CONTENT_DIR", QByteArrayLiteral(MITHNAH_CONTENT_DIR));
        QCOMPARE(place::countryNameAr(QStringLiteral("IQ")), QStringLiteral("العراق"));   // and it reads again when the folder is right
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
