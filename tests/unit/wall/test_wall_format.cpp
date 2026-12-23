// Pure rules of the wall: clock text, countdown wording and its change times, honorific, dates, marquee, drift, and the
// default-location provenance rule.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include "text/arabic_digits.h"
#include "common/clock.h"
#include "shell/corner_clock.h"
#include "wall/wall_format.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;

class TestWallFormat : public QObject {
    Q_OBJECT
private slots:
    void clock12And24() {
        QCOMPARE(clockText(0, 5, true).time, QStringLiteral("١٢:٠٥"));
        QCOMPARE(clockText(0, 5, true).suffix, QStringLiteral("ص"));
        QCOMPARE(clockText(11, 59, true).suffix, QStringLiteral("ص"));
        QCOMPARE(clockText(12, 0, true).time, QStringLiteral("١٢:٠٠"));
        QCOMPARE(clockText(12, 0, true).suffix, QStringLiteral("م"));
        QCOMPARE(clockText(13, 7, true).time, QStringLiteral("١:٠٧"));   // no leading zero in 12 h; 24 h keeps it
        QCOMPARE(clockText(4, 7, false).time, QStringLiteral("٠٤:٠٧"));
        QCOMPARE(clockText(0, 0, true).time, QStringLiteral("١٢:٠٠"));
        QCOMPARE(clockText(0, 0, true).suffix, QStringLiteral("ص"));
        QCOMPARE(clockText(12, 0, true).suffix, QStringLiteral("م"));
        QCOMPARE(clockText(23, 30, true).time, QStringLiteral("١١:٣٠"));
        QCOMPARE(clockText(13, 7, false).time, QStringLiteral("١٣:٠٧"));
        QVERIFY(clockText(13, 7, false).suffix.isEmpty());
        QCOMPARE(timeOfDayText(4, 30, true), QStringLiteral("٤:٣٠ ص"));
        QCOMPARE(timeOfDayText(16, 30, false), QStringLiteral("١٦:٣٠"));
        // no Latin digit survives in anything shown
        for (int h = 0; h < 24; ++h)
            for (int m : {0, 9, 10, 59})
                for (bool tw : {true, false}) {
                    const QString s = timeOfDayText(h, m, tw);
                    for (const QChar c : s) QVERIFY2(!(c.unicode() >= '0' && c.unicode() <= '9'), qPrintable(s));
                }
    }

    void countdownWording() {
        // ruling 865 U3: 1, 2, 3 to 10 and 11 and over, for hours, minutes and seconds; a zero part is not said
        QCOMPARE(countdownText(3 * 3600000LL + 25 * 60000LL + 59000LL), QStringLiteral("٣ ساعات و ٢٥ دقيقة"));   // seconds are not shown with hours
        QCOMPARE(countdownText(3600000LL), QStringLiteral("ساعة"));
        QCOMPARE(countdownText(3600000LL + 60000LL), QStringLiteral("ساعة ودقيقة"));
        QCOMPARE(countdownText(2 * 3600000LL + 2 * 60000LL), QStringLiteral("ساعتين ودقيقتين"));
        QCOMPARE(countdownText(3 * 3600000LL + 15 * 60000LL), QStringLiteral("٣ ساعات و ١٥ دقيقة"));
        QCOMPARE(countdownText(10 * 3600000LL + 10 * 60000LL), QStringLiteral("١٠ ساعات و ١٠ دقائق"));
        QCOMPARE(countdownText(11 * 3600000LL + 11 * 60000LL), QStringLiteral("١١ ساعة و ١١ دقيقة"));
        QCOMPARE(countdownText(59 * 60000LL + 1000), QStringLiteral("٥٩ دقيقة وثانية"));
        QCOMPARE(countdownText(3 * 60000LL + 2000), QStringLiteral("٣ دقائق وثانيتين"));
        QCOMPARE(countdownText(60000LL), QStringLiteral("دقيقة"));
        QCOMPARE(countdownText(59999), QStringLiteral("٥٩ ثانية"));
        QCOMPARE(countdownText(10999), QStringLiteral("١٠ ثوانٍ"));
        QCOMPARE(countdownText(1999), QStringLiteral("ثانية"));
        QCOMPARE(countdownText(999), QStringLiteral("٠ ثانية"));
        QCOMPARE(countdownText(-5000), QStringLiteral("٠ ثانية"));   // already passed
    }

    /// countdownNextChangeMs is exact: the text is the same for every instant before it and different at it.
    void countdownChangeTimesAreExact() {
        const qint64 samples[] = {1, 500, 999, 1000, 1001, 59999, 60000, 60001, 61500, 3599999, 3600000, 3600001, 3659999, 3660000,
                                  3661234, 7200000, 7259999, 10 * 3600000LL + 12345};
        for (qint64 r : samples) {
            const qint64 d = countdownNextChangeMs(r);
            QVERIFY2(d >= 1, qPrintable(QString::number(r)));
            const QString now = countdownText(r);
            QCOMPARE(countdownText(r - (d - 1)), now);
            if (r - d > 0) QVERIFY2(countdownText(r - d) != now, qPrintable(QStringLiteral("r=%1 d=%2").arg(r).arg(d)));
            // and nothing changes before it: spot check the whole range for small values
            if (r < 5000) for (qint64 k = 0; k < d; ++k) QCOMPARE(countdownText(r - k), now);
        }
        QCOMPARE(countdownNextChangeMs(0), qint64(1));
        QCOMPARE(countdownNextChangeMs(-20), qint64(1));
    }

    void honorificRule() {
        QVERIFY(isHonorific(QStringLiteral("استشهاد الإمام علي")));
        QVERIFY(isHonorific(QStringLiteral("ولادة السيدة فاطمة الزهراء")));
        QVERIFY(isHonorific(QStringLiteral("مبعث النبي الأكرم")));
        QVERIFY(!isHonorific(QStringLiteral("رأس السنة الهجرية")));
        QVERIFY(!isHonorific(QStringLiteral("عيد الفطر المبارك")));
    }

    /// The corner clock of the dua and rakah screens (shell/corner_clock.h): the wall's form of the time, nothing while the clock is not set.
    void theCornerClockSaysTheWallsTime() {
        const auto at = [](int h, int m) { return common::FakeClock(common::UtcMs{(h * 60LL + m) * 60000LL}, 0); };
        const common::FakeClock midnight = at(0, 0), dawn = at(4, 35), noon = at(12, 0), evening = at(23, 9);
        const auto text = [](const common::Clock& c, bool twelve, bool unset) {
            return shell::cornerClockText({&c, [twelve] { return twelve; }, [unset] { return unset; }});
        };
        QCOMPARE(text(midnight, true, false), timeOfDayText(0, 0, true));
        QCOMPARE(text(dawn, true, false), timeOfDayText(4, 35, true));
        QCOMPARE(text(noon, true, false), timeOfDayText(12, 0, true));
        QCOMPARE(text(evening, true, false), timeOfDayText(23, 9, true));
        QCOMPARE(text(dawn, false, false), timeOfDayText(4, 35, false));
        QVERIFY(text(dawn, true, true).isEmpty());
        QVERIFY(shell::cornerClockText({}).isEmpty());
    }

    void daysLabels() {
        QCOMPARE(daysLabel(0), QStringLiteral("اليوم"));
        QCOMPARE(daysLabel(1), QStringLiteral("غداً"));
        QCOMPARE(daysLabel(2), QStringLiteral("بعد يومين"));
        QCOMPARE(daysLabel(3), QStringLiteral("بعد ٣ أيام"));
        QCOMPARE(daysLabel(40), QStringLiteral("بعد ٤٠ يوماً"));
        QCOMPARE(daysLabel(100), QStringLiteral("بعد ١٠٠ يوم"));
        QCOMPARE(daysLabel(-1), QStringLiteral("اليوم"));
        // G48: the wall shows what the shared rows say (the phone page's twin reads the same rows)
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/vectors.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray rows = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("dayCount")).toObject().value(QStringLiteral("vectors")).toArray();
        QVERIFY(rows.size() >= 18);
        for (const QJsonValue& v : rows) QCOMPARE(daysLabel(v.toObject().value(QStringLiteral("n")).toInt()), v.toObject().value(QStringLiteral("text")).toString());
    }

    void datesText() {
        QCOMPARE(gregorianText(common::CivilDate{2026, 12, 12}), QStringLiteral("السبت، ١٢ ديسمبر ٢٠٢٦"));
        QCOMPARE(gregorianText(common::CivilDate{2027, 1, 1}), QStringLiteral("الجمعة، ١ يناير ٢٠٢٧"));
        QCOMPARE(hijriText(hijri::HijriDate{1448, 7, 3}), QStringLiteral("٣ رجب ١٤٤٨ هـ"));
        QCOMPARE(hijriText(hijri::HijriDate{1448, 7, 3}, true), QStringLiteral("ليلة ٣ رجب ١٤٤٨ هـ"));
        QCOMPARE(hijriDayMonth(hijri::HijriDate{1448, 9, 21}), QStringLiteral("٢١ رمضان"));
    }

    void marquee() {
        QVERIFY(marqueeDirection(QStringLiteral("اجتماع بعد الصلاة")) == MarqueeDirection::Leftwards);
        QVERIFY(marqueeDirection(QStringLiteral("Meeting after prayer")) == MarqueeDirection::Rightwards);
        QVERIFY(marqueeDirection(QStringLiteral("12345")) == MarqueeDirection::Leftwards);   // no letters: the app's own direction
        QCOMPARE(marqueeSeconds(0), 14);
        QCOMPARE(marqueeSeconds(42), 14);
        QCOMPARE(marqueeSeconds(60), 20);
        QCOMPARE(marqueeSeconds(240), 60);   // 240 / 3 = 80, clamped at 60
        QCOMPARE(marqueeSeconds(1000), 60);
    }

    void driftStaysInRangeAndMoves() {
        QSet<QPair<int, int>> seen;
        for (int minute = 0; minute < 2100; ++minute) {   // 5 x 7 periods
            const QPoint d = burnInDrift(common::UtcMs{minute * 60000LL + 17000});
            QVERIFY(std::abs(d.x()) <= kDriftAmplitude);
            QVERIFY(std::abs(d.y()) <= kDriftAmplitude);
            seen.insert({d.x(), d.y()});
            // pure in the instant, constant within a minute
            QCOMPARE(burnInDrift(common::UtcMs{minute * 60000LL + 59999}), d);
        }
        QVERIFY2(seen.size() >= 9, "the clock should visit several positions");
        QVERIFY(burnInDrift(common::UtcMs{-60000}).x() >= -kDriftAmplitude);   // before 1970 is fine
    }

    /// Provenance, not a name: the old test compared the location name with 'النجف' and warned every real Najaf mosque forever.
    void defaultLocationUsesProvenance() {
        config::Config fresh = config::defaultConfig();   // a fresh install: Najaf, name النجف, no source
        QVERIFY(isDefaultLocation(fresh));

        config::Config skipped = fresh;                    // onboarding skipped: completed, still no source
        skipped.onboardingCompleted = true;
        QVERIFY(isDefaultLocation(skipped));

        config::Config najafMosque = fresh;                // a real Najaf mosque that picked the city
        najafMosque.onboardingCompleted = true;
        najafMosque.locationSource = QStringLiteral("city");
        QVERIFY2(!isDefaultLocation(najafMosque), "same name, same coordinates, but the operator chose it");

        config::Config imported = fresh;                   // legacy import that kept the old app's source
        imported.locationSource = QStringLiteral("import");
        QVERIFY(!isDefaultLocation(imported));

        config::Config legacyOwnPlace = fresh;             // legacy config without a source but with its own place
        legacyOwnPlace.location.lat = 33.3152;
        legacyOwnPlace.location.lng = 44.3661;
        legacyOwnPlace.location.name = QStringLiteral("بغداد");
        QVERIFY(!isDefaultLocation(legacyOwnPlace));

        config::Config noName = fresh;                     // a wrong name is cleared by the schema; the point is still the factory one
        noName.location.name.clear();
        QVERIFY(isDefaultLocation(noName));

        config::Config manual = fresh;
        manual.locationSource = QStringLiteral("manual");
        manual.location.lat = 31.0;
        QVERIFY(!isDefaultLocation(manual));
    }
};

QTEST_GUILESS_MAIN(TestWallFormat)
#include "test_wall_format.moc"
