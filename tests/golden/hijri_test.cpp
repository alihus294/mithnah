// Golden test of core/hijri against the ICU fixtures from tools/golden/gen-hijri.mjs (every day of Hijri years 1356..1500):
// zero differences for umm-al-qura / jafari (base) and islamic-civil, and the round trip fromHijri(toHijri(d)) == d for every day,
// also with an operator correction and shipped month starts applied.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cstdint>
#include <vector>

#include "common/civil_date.h"
#include "hijri/hijri_calendar.h"

using namespace mithnah;
using hijri::CalendarId;
using hijri::HijriCalendar;
using hijri::HijriDate;

namespace {

struct Fixture {
    std::int64_t firstDay = 0;
    std::vector<int> codes;  // y*10000 + m*100 + d
    QString icu;
};

Fixture loadFixture(const char* name) {
    Fixture f;
    QFile file(QString::fromUtf8(MITHNAH_GOLDEN_DIR "/") + QString::fromLatin1(name));
    if (!file.open(QIODevice::ReadOnly)) return f;
    const QJsonObject o = QJsonDocument::fromJson(file.readAll()).object();
    f.firstDay = static_cast<std::int64_t>(o.value(QStringLiteral("firstDayNumber")).toDouble());
    f.icu = o.value(QStringLiteral("icu")).toString();
    const QJsonArray days = o.value(QStringLiteral("days")).toArray();
    f.codes.reserve(static_cast<std::size_t>(days.size()));
    for (const QJsonValue& v : days) f.codes.push_back(v.toInt());
    if (static_cast<std::int64_t>(f.codes.size()) != static_cast<std::int64_t>(o.value(QStringLiteral("dayCount")).toDouble())) f.codes.clear();
    return f;
}

int code(const HijriDate& h) { return h.y * 10000 + h.m * 100 + h.d; }

// First and last day of the data years 1356..1500 (the fixtures' range; the calendar itself extends past them, ruling 8).
std::int64_t dataFirstDay(const HijriCalendar& cal) {
    return common::daysFromCivil(cal.fromHijri(HijriDate{hijri::kFirstSupportedYear, 1, 1}).value());
}
std::int64_t dataLastDay(const HijriCalendar& cal) {
    return common::daysFromCivil(cal.fromHijri(HijriDate{hijri::kLastSupportedYear + 1, 1, 1}).value()) - 1;
}

// Returns the number of days whose toHijri differs from the fixture or whose round trip fails; prints the first few.
int compareAll(const HijriCalendar& cal, const Fixture& f) {
    int bad = 0;
    for (std::size_t i = 0; i < f.codes.size(); ++i) {
        const common::CivilDate day = common::civilFromDays(f.firstDay + static_cast<std::int64_t>(i));
        const auto h = cal.toHijri(day);
        const int got = h ? code(h.value()) : -1;
        bool ok = got == f.codes[i];
        if (h) {
            const auto back = cal.fromHijri(h.value());
            ok = ok && back && back.value() == day;
        }
        if (!ok && ++bad <= 5)
            qWarning("mismatch %04d-%02d-%02d: fixture %d, got %d", day.y, day.m, day.d, f.codes[i], got);
    }
    return bad;
}

// Round trip on every supported day (no fixture comparison) and toHijri(fromHijri(h)) == h for every existing Hijri date.
int roundTripAll(const HijriCalendar& cal) {
    int bad = 0;
    const std::int64_t a = common::daysFromCivil(cal.firstDay());
    const std::int64_t b = common::daysFromCivil(cal.lastDay());
    for (std::int64_t n = a; n <= b; ++n) {
        const common::CivilDate day = common::civilFromDays(n);
        const auto h = cal.toHijri(day);
        if (!h) { ++bad; continue; }
        const auto back = cal.fromHijri(h.value());
        if (!back || back.value() != day) ++bad;
    }
    for (int y = hijri::kFirstCalendarYear; y <= hijri::kLastCalendarYear; ++y)
        for (int m = 1; m <= 12; ++m) {
            const int len = cal.monthLength(y, m).valueOr(0);
            if (len != 29 && len != 30) ++bad;
            for (int d = 1; d <= 30; ++d) {
                const auto c = cal.fromHijri(HijriDate{y, m, d});
                if (d > len) {
                    if (c || c.error().code != "hijri.no_such_day") ++bad;
                    continue;
                }
                if (!c) { ++bad; continue; }
                const auto h = cal.toHijri(c.value());
                if (!h || h.value() != HijriDate{y, m, d}) ++bad;
            }
        }
    return bad;
}

}  // namespace

class TestHijriGolden : public QObject {
    Q_OBJECT
private slots:
    void fixturesPresent() {
        const Fixture uq = loadFixture("hijri-umalqura.json");
        const Fixture civil = loadFixture("hijri-civil.json");
        QCOMPARE(int(uq.codes.size()), 51383);
        QVERIFY(civil.codes.size() > 51000);
        QCOMPARE(uq.icu, QStringLiteral("78.3"));
    }

    void ummAlQuraZeroDiff() {
        const Fixture f = loadFixture("hijri-umalqura.json");
        QVERIFY(!f.codes.empty());
        const auto cal = HijriCalendar::create(CalendarId::UmmAlQura);
        QVERIFY(cal.ok());
        QCOMPARE(dataFirstDay(cal.value()), f.firstDay);
        QCOMPARE(dataLastDay(cal.value()), f.firstDay + std::int64_t(f.codes.size()) - 1);
        QCOMPARE(compareAll(cal.value(), f), 0);
    }

    void jafariBaseIsUmmAlQura() {
        const Fixture f = loadFixture("hijri-umalqura.json");
        QVERIFY(!f.codes.empty());
        const auto cal = HijriCalendar::create(CalendarId::Jafari);
        QVERIFY(cal.ok());
        QCOMPARE(compareAll(cal.value(), f), 0);
    }

    void islamicCivilZeroDiff() {
        const Fixture f = loadFixture("hijri-civil.json");
        QVERIFY(!f.codes.empty());
        const auto cal = HijriCalendar::create(CalendarId::IslamicCivil);
        QVERIFY(cal.ok());
        QCOMPARE(dataFirstDay(cal.value()), f.firstDay);
        QCOMPARE(dataLastDay(cal.value()), f.firstDay + std::int64_t(f.codes.size()) - 1);
        QCOMPARE(compareAll(cal.value(), f), 0);
    }

    // Ruling 8: outside the data years the Umm al-Qura calendars are the civil calendar (the civil fixture covers the same data
    // years, so it is compared to the IslamicCivil calendar there); the calendar's own outer edge is still a defined error.
    void outsideRangeIsAnError() {
        const auto civil = HijriCalendar::create(CalendarId::IslamicCivil).value();
        for (CalendarId id : {CalendarId::Jafari, CalendarId::UmmAlQura}) {
            const auto cal = HijriCalendar::create(id).value();
            for (std::int64_t n = common::daysFromCivil(cal.firstDay()); n < dataFirstDay(cal); ++n)
                QVERIFY(cal.toHijri(common::civilFromDays(n)).value() == civil.toHijri(common::civilFromDays(n)).value());
            for (std::int64_t n = dataLastDay(cal) + 1; n <= common::daysFromCivil(cal.lastDay()); ++n)
                QVERIFY(cal.toHijri(common::civilFromDays(n)).value() == civil.toHijri(common::civilFromDays(n)).value());
        }
        for (CalendarId id : {CalendarId::UmmAlQura, CalendarId::IslamicCivil}) {
            const auto cal = HijriCalendar::create(id);
            QVERIFY(cal.ok());
            const auto before = cal.value().toHijri(common::addDays(cal.value().firstDay(), -1));
            const auto after = cal.value().toHijri(common::addDays(cal.value().lastDay(), 1));
            QVERIFY(!before.ok());
            QCOMPARE(before.error().code, std::string("hijri.out_of_range"));
            QVERIFY(!after.ok());
            QCOMPARE(after.error().code, std::string("hijri.out_of_range"));
        }
    }

    // Round trip with overrides: a +1 correction on a 30-day month (forces a cascade), a -1 correction, and shipped starts.
    void roundTripWithOverrides() {
        for (CalendarId id : {CalendarId::Jafari, CalendarId::UmmAlQura, CalendarId::IslamicCivil}) {
            QCOMPARE(roundTripAll(HijriCalendar::create(id).value()), 0);
        }
        const auto base = HijriCalendar::create(CalendarId::Jafari).value();
        int checked = 0;
        // Every data month near today, and the first and last data months (cascades into the civil margin, review N4).
        std::vector<int> years;
        for (int y = 1440; y <= 1450; ++y) years.push_back(y);
        years.push_back(hijri::kFirstSupportedYear);
        years.push_back(hijri::kLastSupportedYear);
        for (int y : years)
            for (int m = 1; m <= 12; ++m)
                for (int delta : {-1, 1}) {
                    const auto cal = HijriCalendar::create(CalendarId::Jafari, {}, hijri::MonthCorrection{y, m, delta});
                    QVERIFY2(cal.ok(), cal ? "" : cal.error().code.c_str());
                    QCOMPARE(roundTripAll(cal.value()), 0);
                    // Settling: from correctionSettlesOn() on, the corrected calendar equals the base on every day; the day
                    // before it still differs (so deleting the record earlier would make the date jump).
                    const auto settles = cal.value().correctionSettlesOn();
                    QVERIFY(settles.has_value());
                    QVERIFY(cal.value().toHijri(common::addDays(*settles, -1)).value() != base.toHijri(common::addDays(*settles, -1)).value());
                    int differ = 0;
                    for (common::CivilDate d = *settles; d <= base.lastDay(); d = common::addDays(d, 1))
                        if (cal.value().toHijri(d).value() != base.toHijri(d).value()) ++differ;
                    QCOMPARE(differ, 0);
                    ++checked;
                }
        QCOMPARE(checked, 13 * 24);
        const common::CivilDate ramadan = base.fromHijri(HijriDate{1446, 9, 1}).value();
        const auto shipped = HijriCalendar::create(CalendarId::Jafari, {hijri::MonthStart{1446, 9, common::addDays(ramadan, 1)}},
                                                   hijri::MonthCorrection{1446, 10, 1});
        QVERIFY(shipped.ok());
        QCOMPARE(roundTripAll(shipped.value()), 0);
    }
};

QTEST_APPLESS_MAIN(TestHijriGolden)
#include "hijri_test.moc"
