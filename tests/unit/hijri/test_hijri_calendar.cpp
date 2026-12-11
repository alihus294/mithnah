// Unit tests of core/hijri: ids and their legacy mapping, month names, published and old-app reference dates, operator correction
// and shipped month-start data (precedence, cascade, expiry, rejection), input validation, maghrib pivot.
#include <QtTest>

#include "common/civil_date.h"
#include "hijri/calendar_id.h"
#include "hijri/hijri_calendar.h"
#include "hijri/maghrib_pivot.h"

using namespace mithnah;
using common::CivilDate;
using hijri::CalendarId;
using hijri::HijriCalendar;
using hijri::HijriDate;
using hijri::MonthCorrection;
using hijri::MonthStart;

namespace {
HijriCalendar make(CalendarId id, const std::vector<MonthStart>& shipped = {}, std::optional<MonthCorrection> c = std::nullopt) {
    auto r = HijriCalendar::create(id, shipped, c);
    if (!r) qFatal("create failed: %s", r.error().code.c_str());
    return r.value();
}
std::string errorOf(const common::Result<HijriCalendar>& r) { return r ? std::string("ok") : r.error().code; }
}  // namespace

class TestHijriCalendar : public QObject {
    Q_OBJECT
private slots:
    void ids() {
        QCOMPARE(QString(hijri::calendarIdToString(CalendarId::Jafari)), QStringLiteral("jafari"));
        QCOMPARE(QString(hijri::calendarIdToString(CalendarId::UmmAlQura)), QStringLiteral("umm-al-qura"));
        QCOMPARE(QString(hijri::calendarIdToString(CalendarId::IslamicCivil)), QStringLiteral("islamic-civil"));
        for (CalendarId id : {CalendarId::Jafari, CalendarId::UmmAlQura, CalendarId::IslamicCivil}) {
            const auto p = hijri::parseCalendarId(hijri::calendarIdToString(id));
            QVERIFY(p && p->id == id && !p->legacy);
        }
        struct Legacy { const char* text; CalendarId id; };
        for (const Legacy& l : {Legacy{"intl-islamic", CalendarId::Jafari}, Legacy{"islamic", CalendarId::Jafari},
                                Legacy{"astronomical", CalendarId::Jafari}, Legacy{"islamic-tbla", CalendarId::IslamicCivil}}) {
            const auto p = hijri::parseCalendarId(l.text);
            QVERIFY2(p && p->id == l.id && p->legacy, l.text);
        }
        for (const char* bad : {"", "Jafari", " jafari", "umm_al_qura", "islamic-umalqura", "gregorian"}) QVERIFY2(!hijri::parseCalendarId(bad), bad);
    }

    void monthNames() {
        QCOMPARE(hijri::monthNameAr(1), QStringLiteral("محرم"));
        QCOMPARE(hijri::monthNameAr(3), QStringLiteral("ربيع الأول"));
        QCOMPARE(hijri::monthNameAr(9), QStringLiteral("رمضان"));
        QCOMPARE(hijri::monthNameAr(12), QStringLiteral("ذو الحجة"));
        QVERIFY(hijri::monthNameAr(0).isEmpty());
        QVERIFY(hijri::monthNameAr(13).isEmpty());
        for (int m = 1; m <= 12; ++m) QVERIFY(!hijri::monthNameAr(m).isEmpty());
    }

    // Published dates (independent of ICU):
    //  - range of the Umm al-Qura tables, R.H. van Gent, https://webspace.science.uu.nl/~gent0113/islam/ummalqura_converter.htm:
    //    "valid from 1356 AH (14 March 1937 CE) to 1500 AH (16 November 2077 CE)".
    //  - Saudi Supreme Court (sighting decisions that coincide with the table): 1 Ramadan 1445 = Monday 11 March 2024
    //    (Saudi Gazette, https://saudigazette.com.sa/article/641095); 1 Dhu al-Hijja 1445 = Friday 7 June 2024, Arafah Saturday
    //    15 June, Eid al-Adha Sunday 16 June (https://saudigazette.com.sa/article/643395).
    void publishedDates_data() {
        QTest::addColumn<int>("hy");
        QTest::addColumn<int>("hm");
        QTest::addColumn<int>("hd");
        QTest::addColumn<int>("gy");
        QTest::addColumn<int>("gm");
        QTest::addColumn<int>("gd");
        QTest::newRow("table-start") << 1356 << 1 << 1 << 1937 << 3 << 14;
        QTest::newRow("table-end") << 1500 << 12 << 30 << 2077 << 11 << 16;
        QTest::newRow("ramadan-1445") << 1445 << 9 << 1 << 2024 << 3 << 11;
        QTest::newRow("dhulhijja-1445") << 1445 << 12 << 1 << 2024 << 6 << 7;
        QTest::newRow("arafah-1445") << 1445 << 12 << 9 << 2024 << 6 << 15;
        QTest::newRow("adha-1445") << 1445 << 12 << 10 << 2024 << 6 << 16;
    }
    void publishedDates() {
        QFETCH(int, hy); QFETCH(int, hm); QFETCH(int, hd); QFETCH(int, gy); QFETCH(int, gm); QFETCH(int, gd);
        for (CalendarId id : {CalendarId::UmmAlQura, CalendarId::Jafari}) {
            const HijriCalendar cal = make(id);
            QCOMPARE(cal.fromHijri(HijriDate{hy, hm, hd}).value(), (CivilDate{gy, gm, gd}));
            QCOMPARE(cal.toHijri(CivilDate{gy, gm, gd}).value(), (HijriDate{hy, hm, hd}));
        }
    }

    // Values the old spec recorded from node 24 (docs/rebuild/spec/spec-domain.md, Hijri section).
    void oldSpecValues() {
        const HijriCalendar uq = make(CalendarId::UmmAlQura);
        const HijriCalendar civil = make(CalendarId::IslamicCivil);
        QCOMPARE(uq.toHijri(CivilDate{2026, 4, 19}).value(), (HijriDate{1447, 11, 2}));
        QCOMPARE(civil.toHijri(CivilDate{2026, 4, 19}).value(), (HijriDate{1447, 11, 2}));
        QCOMPARE(uq.toHijri(CivilDate{2026, 6, 16}).value(), (HijriDate{1448, 1, 1}));
        QCOMPARE(civil.toHijri(CivilDate{2026, 6, 16}).value(), (HijriDate{1447, 12, 30}));
        QCOMPARE(uq.fromHijri(HijriDate{1447, 1, 30}).value(), (CivilDate{2025, 7, 25}));
        const auto none = uq.fromHijri(HijriDate{1447, 2, 30});
        QVERIFY(!none.ok());
        QCOMPARE(none.error().code, std::string("hijri.no_such_day"));
    }

    void invalidInputs() {
        const HijriCalendar cal = make(CalendarId::Jafari);
        QCOMPARE(cal.toHijri(CivilDate{2026, 2, 30}).error().code, std::string("hijri.invalid_date"));
        QCOMPARE(cal.toHijri(CivilDate{2026, 13, 1}).error().code, std::string("hijri.invalid_date"));
        // Ruling 8: the calendar years 1300..1700 AH (civil arithmetic outside the data years 1356..1500) bound the range.
        QCOMPARE(cal.toHijri(CivilDate{1882, 11, 11}).error().code, std::string("hijri.out_of_range"));
        QCOMPARE(cal.toHijri(CivilDate{1882, 11, 12}).value(), (HijriDate{1300, 1, 1}));
        QCOMPARE(cal.toHijri(CivilDate{2271, 12, 3}).value(), (HijriDate{1700, 12, 29}));
        QCOMPARE(cal.toHijri(CivilDate{2271, 12, 4}).error().code, std::string("hijri.out_of_range"));
        QCOMPARE(cal.firstDay(), (CivilDate{1882, 11, 12}));
        QCOMPARE(cal.lastDay(), (CivilDate{2271, 12, 3}));
        QCOMPARE(cal.fromHijri(HijriDate{1447, 0, 1}).error().code, std::string("hijri.invalid_date"));
        QCOMPARE(cal.fromHijri(HijriDate{1447, 13, 1}).error().code, std::string("hijri.invalid_date"));
        QCOMPARE(cal.fromHijri(HijriDate{1447, 1, 0}).error().code, std::string("hijri.invalid_date"));
        QCOMPARE(cal.fromHijri(HijriDate{1447, 1, 31}).error().code, std::string("hijri.invalid_date"));
        QCOMPARE(cal.fromHijri(HijriDate{1299, 12, 1}).error().code, std::string("hijri.out_of_range"));
        QCOMPARE(cal.fromHijri(HijriDate{1701, 1, 1}).error().code, std::string("hijri.out_of_range"));
        QCOMPARE(cal.fromHijri(HijriDate{-2147483647 - 1, 1, 1}).error().code, std::string("hijri.out_of_range"));
        QCOMPARE(cal.monthLength(2147483647, 1).error().code, std::string("hijri.out_of_range"));
    }

    // Ruling 8: outside the data years 1356..1500 every calendar is the tabular civil calendar, with no seam: the day before
    // 1 Muharram 1356 is 1355/12/30 and the day after 1500/12/30 (2077-11-16) is 1 Muharram 1501. Nothing in 1900..2200 fails.
    void outsideDataYearsFallsBackToCivil() {
        const HijriCalendar civil = make(CalendarId::IslamicCivil);
        for (CalendarId id : {CalendarId::Jafari, CalendarId::UmmAlQura}) {
            const HijriCalendar cal = make(id);
            QCOMPARE(cal.toHijri(CivilDate{1937, 3, 13}).value(), (HijriDate{1355, 12, 30}));
            QCOMPARE(cal.toHijri(CivilDate{1937, 3, 14}).value(), (HijriDate{1356, 1, 1}));
            QCOMPARE(cal.toHijri(CivilDate{2077, 11, 16}).value(), (HijriDate{1500, 12, 30}));
            QCOMPARE(cal.toHijri(CivilDate{2077, 11, 17}).value(), (HijriDate{1501, 1, 1}));
            QCOMPARE(cal.fromHijri(HijriDate{1501, 1, 1}).value(), (CivilDate{2077, 11, 17}));
            QCOMPARE(cal.fromHijri(HijriDate{1355, 12, 30}).value(), (CivilDate{1937, 3, 13}));
            int checked = 0;
            for (std::int64_t n = common::daysFromCivil({1900, 1, 1}); n <= common::daysFromCivil({2200, 12, 31}); ++n) {
                const CivilDate day = common::civilFromDays(n);
                const auto h = cal.toHijri(day);
                QVERIFY(h.ok());
                QCOMPARE(cal.fromHijri(h.value()).value(), day);
                if (h.value().y < hijri::kFirstSupportedYear || h.value().y > hijri::kLastSupportedYear) {
                    QCOMPARE(h.value(), civil.toHijri(day).value());
                    ++checked;
                }
            }
            QVERIFY(checked > 40000);
        }
    }

    // Ruling 9 (Phase 2 review N4): a +1 correction on the last data months cascades into 1501; correctionSettlesOn() must be a day
    // that both calendars can convert and from which they agree, and the day before must still differ.
    void correctionSettlesOnLastDataMonths() {
        const HijriCalendar base = make(CalendarId::Jafari);
        for (const MonthCorrection c : {MonthCorrection{1500, 11, +1}, MonthCorrection{1500, 12, +1}, MonthCorrection{1500, 12, -1},
                                        MonthCorrection{1356, 1, +1}, MonthCorrection{1356, 1, -1}}) {
            const HijriCalendar cal = make(CalendarId::Jafari, {}, c);
            const auto settles = cal.correctionSettlesOn();
            QVERIFY(settles.has_value());
            // brute force: last day on which the two calendars differ, + 1
            std::int64_t lastDiff = 0;
            for (std::int64_t n = common::daysFromCivil(base.firstDay()); n <= common::daysFromCivil(base.lastDay()); ++n) {
                const CivilDate d = common::civilFromDays(n);
                if (cal.toHijri(d).value() != base.toHijri(d).value()) lastDiff = n;
            }
            QVERIFY(lastDiff != 0);
            QCOMPARE(common::daysFromCivil(*settles), lastDiff + 1);
            QVERIFY(cal.toHijri(*settles).ok());
            QVERIFY(base.toHijri(*settles).ok());
            QCOMPARE(cal.firstDay(), base.firstDay());
            QCOMPARE(cal.lastDay(), base.lastDay());
        }
    }

    // +1: the month began one day earlier. Base month 1447/2 (Safar) has 29 days, so the shift is absorbed by Safar itself.
    void correctionPlusOneAbsorbed() {
        const HijriCalendar base = make(CalendarId::Jafari);
        QCOMPARE(base.monthLength(1447, 2).value(), 29);
        const HijriCalendar cal = make(CalendarId::Jafari, {}, MonthCorrection{1447, 2, +1});
        const CivilDate s = base.fromHijri(HijriDate{1447, 2, 1}).value();
        QCOMPARE(cal.toHijri(s).value(), (HijriDate{1447, 2, 2}));
        QCOMPARE(cal.toHijri(common::addDays(s, -1)).value(), (HijriDate{1447, 2, 1}));
        QCOMPARE(cal.monthLength(1447, 2).value(), 30);
        // Muharram before it lost a day (30 -> 29); Rabi al-Awwal after it is untouched: the correction expired at month end.
        QCOMPARE(base.monthLength(1447, 1).value(), 30);
        QCOMPARE(cal.monthLength(1447, 1).value(), 29);
        QCOMPARE(cal.fromHijri(HijriDate{1447, 3, 1}).value(), base.fromHijri(HijriDate{1447, 3, 1}).value());
        QCOMPARE(cal.fromHijri(HijriDate{1447, 1, 1}).value(), base.fromHijri(HijriDate{1447, 1, 1}).value());
        // Absorbed inside Safar: the correction settles on 1 Rabi al-Awwal.
        QCOMPARE(cal.correctionSettlesOn().value(), base.fromHijri(HijriDate{1447, 3, 1}).value());
        QVERIFY(!base.correctionSettlesOn().has_value());
    }

    // +1 on a 30-day month: the month would get 31 days, so the next start moves one day earlier too, until a 29-day month absorbs it.
    void correctionPlusOneCascades() {
        const HijriCalendar base = make(CalendarId::Jafari);
        int y = 0, m = 0;
        for (int yy = 1446; yy <= 1450 && !y; ++yy)
            for (int mm = 1; mm <= 11 && !y; ++mm)
                if (base.monthLength(yy, mm).value() == 30 && base.monthLength(yy, mm + 1).value() == 29) { y = yy; m = mm; }
        QVERIFY(y != 0);
        const HijriCalendar cal = make(CalendarId::Jafari, {}, MonthCorrection{y, m, +1});
        QCOMPARE(cal.monthLength(y, m).value(), 30);
        QCOMPARE(cal.fromHijri(HijriDate{y, m, 1}).value(), common::addDays(base.fromHijri(HijriDate{y, m, 1}).value(), -1));
        QCOMPARE(cal.fromHijri(HijriDate{y, m + 1, 1}).value(), common::addDays(base.fromHijri(HijriDate{y, m + 1, 1}).value(), -1));
        QCOMPARE(cal.monthLength(y, m + 1).value(), 30);
        // The month after the absorbing one starts as in the base table.
        const int ny = m + 2 > 12 ? y + 1 : y;
        const int nm = m + 2 > 12 ? m + 2 - 12 : m + 2;
        QCOMPARE(cal.fromHijri(HijriDate{ny, nm, 1}).value(), base.fromHijri(HijriDate{ny, nm, 1}).value());
        // The effect outlasts the corrected month: it settles only at the start of month m+2, not at the end of month m.
        QCOMPARE(cal.correctionSettlesOn().value(), base.fromHijri(HijriDate{ny, nm, 1}).value());
        const CivilDate nextStart = cal.fromHijri(HijriDate{y, m + 1, 1}).value();
        QVERIFY(cal.toHijri(nextStart).value() != base.toHijri(nextStart).value());
    }

    void correctionMinusOne() {
        const HijriCalendar base = make(CalendarId::Jafari);
        const HijriCalendar cal = make(CalendarId::Jafari, {}, MonthCorrection{1447, 9, -1});
        const CivilDate s = base.fromHijri(HijriDate{1447, 9, 1}).value();
        QCOMPARE(cal.fromHijri(HijriDate{1447, 9, 1}).value(), common::addDays(s, 1));
        QCOMPARE(cal.toHijri(s).value().m, 8);
        for (int m = 1; m <= 12; ++m) {
            const int len = cal.monthLength(1447, m).value();
            QVERIFY(len == 29 || len == 30);
        }
    }

    void correctionZeroIsNoCorrection() {
        const HijriCalendar base = make(CalendarId::Jafari);
        const HijriCalendar cal = make(CalendarId::Jafari, {}, MonthCorrection{1447, 9, 0});
        QCOMPARE(cal.fromHijri(HijriDate{1447, 9, 1}).value(), base.fromHijri(HijriDate{1447, 9, 1}).value());
    }

    void correctionRejected() {
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {}, MonthCorrection{1447, 9, 2})), std::string("hijri.correction_invalid"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {}, MonthCorrection{1447, 9, -2})), std::string("hijri.correction_invalid"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {}, MonthCorrection{1501, 1, 1})), std::string("hijri.correction_out_of_range"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {}, MonthCorrection{1447, 13, 1})), std::string("hijri.correction_out_of_range"));
    }

    // Precedence: operator correction > shipped month-start data > base table.
    void precedence() {
        const HijriCalendar base = make(CalendarId::Jafari);
        const CivilDate s = base.fromHijri(HijriDate{1447, 9, 1}).value();
        const HijriCalendar shipped = make(CalendarId::Jafari, {MonthStart{1447, 9, common::addDays(s, 1)}});
        QCOMPARE(shipped.fromHijri(HijriDate{1447, 9, 1}).value(), common::addDays(s, 1));
        // The operator's +1 applies on top of the shipped start: back to the base day.
        const HijriCalendar both = make(CalendarId::Jafari, {MonthStart{1447, 9, common::addDays(s, 1)}}, MonthCorrection{1447, 9, +1});
        QCOMPARE(both.fromHijri(HijriDate{1447, 9, 1}).value(), s);
        // A shipped start in another month leaves the corrected month to the correction.
        const HijriCalendar other = make(CalendarId::Jafari, {MonthStart{1447, 9, common::addDays(s, 1)}}, MonthCorrection{1447, 7, -1});
        QCOMPARE(other.fromHijri(HijriDate{1447, 9, 1}).value(), common::addDays(s, 1));
        QCOMPARE(other.fromHijri(HijriDate{1447, 7, 1}).value(), common::addDays(base.fromHijri(HijriDate{1447, 7, 1}).value(), 1));
    }

    void shippedRejected() {
        const HijriCalendar base = make(CalendarId::Jafari);
        const CivilDate s = base.fromHijri(HijriDate{1447, 9, 1}).value();
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {MonthStart{1447, 9, common::addDays(s, 2)}})), std::string("hijri.shipped_implausible"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {MonthStart{1447, 9, s}, MonthStart{1447, 9, s}})), std::string("hijri.shipped_duplicate"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {MonthStart{1501, 1, s}})), std::string("hijri.shipped_out_of_range"));
        QCOMPARE(errorOf(HijriCalendar::create(CalendarId::Jafari, {MonthStart{1447, 9, CivilDate{2026, 2, 30}}})), std::string("hijri.shipped_out_of_range"));
        // Two pinned starts that cannot both hold without a 28- or 31-day month: Ramadan one day later, Shawwal one day earlier.
        const CivilDate sh = base.fromHijri(HijriDate{1447, 10, 1}).value();
        const auto r = HijriCalendar::create(CalendarId::Jafari, {MonthStart{1447, 9, common::addDays(s, 1)}, MonthStart{1447, 10, common::addDays(sh, -1)}});
        QVERIFY(!r.ok());
        QVERIFY(r.error().code == "hijri.shipped_conflict" || r.error().code == "hijri.shipped_implausible");
        // Shipped data equal to the base is accepted and changes nothing.
        const HijriCalendar same = make(CalendarId::Jafari, {MonthStart{1447, 9, s}});
        QCOMPARE(same.fromHijri(HijriDate{1447, 9, 1}).value(), s);
    }

    void pivot() {
        const CivilDate d{2026, 3, 20};
        const common::UtcMs maghrib{1774020000000};
        auto p = hijri::pivotedDay(d, common::UtcMs{maghrib.ms - 1}, maghrib, true);
        QCOMPARE(p.civil, d);
        QVERIFY(!p.eve);
        p = hijri::pivotedDay(d, maghrib, maghrib, true);
        QCOMPARE(p.civil, (CivilDate{2026, 3, 21}));
        QVERIFY(p.eve);
        p = hijri::pivotedDay(d, common::UtcMs{maghrib.ms + 3600000}, maghrib, false);
        QCOMPARE(p.civil, d);
        QVERIFY(!p.eve);
        p = hijri::pivotedDay(d, common::UtcMs{maghrib.ms + 3600000}, std::nullopt, true);
        QCOMPARE(p.civil, d);
        // Month and year ends roll over by civil arithmetic (no +24 h on an instant).
        QCOMPARE(hijri::pivotedDay(CivilDate{2026, 12, 31}, maghrib, maghrib, true).civil, (CivilDate{2027, 1, 1}));
        QCOMPARE(hijri::pivotedDay(CivilDate{2028, 2, 28}, maghrib, maghrib, true).civil, (CivilDate{2028, 2, 29}));
    }
};

QTEST_APPLESS_MAIN(TestHijriCalendar)
#include "test_hijri_calendar.moc"
