// Unit tests of core/events: events.json parsing (positive and negative), today's events with the day-30 rule, the upcoming list
// with whole-day arithmetic (old fractional cases of spec-content-slideshow-remote.md item 13), occasion theming, auto-content.
#include <QtTest>

#include "common/civil_date.h"
#include "events/events.h"
#include "events/occasion.h"
#include "hijri/hijri_calendar.h"

using namespace mithnah;
using common::CivilDate;
using events::EventTable;
using hijri::CalendarId;
using hijri::HijriCalendar;
using hijri::HijriDate;

namespace {

EventTable realEvents() {
    const auto r = events::loadEvents(QStringLiteral(MITHNAH_CONTENT_DIR "/data/events.json"));
    if (!r) qFatal("events.json: %s %s", r.error().code.c_str(), r.error().message.c_str());
    return r.value();
}

HijriCalendar jafari() { return HijriCalendar::create(CalendarId::Jafari).value(); }

const events::UpcomingEvent* findUpcoming(const std::vector<events::UpcomingEvent>& list, const std::string& id) {
    for (const auto& u : list)
        if (u.event.id == id) return &u;
    return nullptr;
}

events::Event ev(const std::string& id, const std::string& kind, events::EventKind k) {
    events::Event e;
    e.id = id;
    e.kindText = kind;
    e.kind = k;
    e.titleAr = QStringLiteral("x");
    return e;
}

}  // namespace

class TestEvents : public QObject {
    Q_OBJECT
private slots:
    void parseRealFile() {
        const EventTable t = realEvents();
        QCOMPARE(int(t.events.size()), 37);
        QCOMPARE(t.events.front().id, std::string("new-year"));
        QCOMPARE(t.events[1].kind, events::EventKind::Shahadah);
        QVERIFY(!t.events[1].titleAr.isEmpty());
    }

    void parseNegative_data() {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("code");
        const QString inv = QStringLiteral("events.json_invalid");
        const QString fld = QStringLiteral("events.field_invalid");
        QTest::newRow("empty") << QByteArray() << inv;
        QTest::newRow("garbage") << QByteArray("\xff\xfe{[") << inv;
        QTest::newRow("array-root") << QByteArray("[]") << inv;
        QTest::newRow("no-events") << QByteArray("{}") << inv;
        QTest::newRow("events-object") << QByteArray("{\"events\":{}}") << inv;
        QTest::newRow("event-not-object") << QByteArray("{\"events\":[1]}") << fld;
        QTest::newRow("no-id") << QByteArray("{\"events\":[{\"month\":1,\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("empty-id") << QByteArray("{\"events\":[{\"id\":\"\",\"month\":1,\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("month-0") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":0,\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("month-13") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":13,\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("month-frac") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":2.5,\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("month-string") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":\"2\",\"day\":1,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("day-31") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":31,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("day-huge") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1e300,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("kind-number") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1,\"kind\":3,\"title_ar\":\"x\"}]}") << fld;
        QTest::newRow("no-title") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1}]}") << fld;
        QTest::newRow("figure-number") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1,\"title_ar\":\"x\",\"figure\":1}]}") << fld;
        QTest::newRow("dup-id") << QByteArray("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1,\"title_ar\":\"x\"},{\"id\":\"a\",\"month\":2,\"day\":1,\"title_ar\":\"y\"}]}")
                                << QStringLiteral("events.duplicate_id");
    }
    void parseNegative() {
        QFETCH(QByteArray, json);
        QFETCH(QString, code);
        const auto r = events::parseEvents(json);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), code);
    }

    void parseKinds() {
        const auto r = events::parseEvents("{\"events\":[{\"id\":\"a\",\"month\":1,\"day\":1,\"title_ar\":\"x\"},"
                                           "{\"id\":\"b\",\"month\":1,\"day\":2,\"kind\":\"new-kind\",\"title_ar\":\"y\"}]}");
        QVERIFY(r.ok());
        QCOMPARE(r.value().events[0].kindText, std::string("significant"));
        QCOMPARE(r.value().events[0].kind, events::EventKind::Significant);
        QCOMPARE(r.value().events[1].kind, events::EventKind::Other);
        QVERIFY(!events::loadEvents(QStringLiteral(MITHNAH_CONTENT_DIR "/data/no-such-file.json")).ok());
    }

    // Old case (item 13): today = 5 Safar; imam-mahdi-imamate (3/8) came out as daysAway 32.5 and hijriTarget.day 8.5.
    void fractionalCaseMahdiImamate() {
        const HijriCalendar cal = jafari();
        const CivilDate today = cal.fromHijri(HijriDate{1447, 2, 5}).value();
        QCOMPARE(cal.monthLength(1447, 2).value(), 29);
        const auto list = events::upcomingEvents(realEvents(), cal, today, events::kUpcomingDaysAhead, 100);
        QVERIFY(list.ok());
        const auto* u = findUpcoming(list.value(), "imam-mahdi-imamate");
        QVERIFY(u);
        QCOMPARE(u->hijriTarget, (HijriDate{1447, 3, 8}));
        QCOMPARE(u->daysAway, 32);  // 25 days to 1 Rabi al-Awwal (Safar 1447 has 29 days) + 7
        QCOMPARE(u->date, cal.fromHijri(HijriDate{1447, 3, 8}).value());
        QCOMPARE(qint64(u->daysAway), qint64(common::daysBetween(today, u->date)));
        for (const auto& x : list.value()) {
            QCOMPARE(qint64(x.daysAway), qint64(common::daysBetween(today, x.date)));
            QCOMPARE(cal.toHijri(x.date).value(), x.hijriTarget);
        }
    }

    // Old case (item 13): today = 20 Safar, imam-rida-shahadah (2/30) in a 29-day Safar showed "1 ربيع الأول". Day-30 rule: 29th.
    void fractionalCaseRidaShahadah29DaySafar() {
        QCOMPARE(events::kDay30Rule, events::Day30Rule::ShowOnDay29);
        const HijriCalendar cal = jafari();
        QCOMPARE(cal.monthLength(1447, 2).value(), 29);
        const CivilDate today = cal.fromHijri(HijriDate{1447, 2, 20}).value();
        const auto list = events::upcomingEvents(realEvents(), cal, today, events::kUpcomingDaysAhead, 100);
        QVERIFY(list.ok());
        const auto* u = findUpcoming(list.value(), "imam-rida-shahadah");
        QVERIFY(u);
        QCOMPARE(u->hijriTarget, (HijriDate{1447, 2, 29}));
        QCOMPARE(u->daysAway, 9);
        // Shown on the 29th as today's event too.
        const auto on29 = events::eventsOn(realEvents(), cal, cal.fromHijri(HijriDate{1447, 2, 29}).value());
        QVERIFY(on29.ok());
        bool found = false;
        for (const auto& e : on29.value()) found = found || e.id == "imam-rida-shahadah";
        QVERIFY(found);
        // Not on 1 Rabi al-Awwal.
        const auto onR1 = events::eventsOn(realEvents(), cal, cal.fromHijri(HijriDate{1447, 3, 1}).value());
        for (const auto& e : onR1.value()) QVERIFY(e.id != "imam-rida-shahadah");
        // On the 29th itself it is today's event, so it is not in the upcoming list.
        const auto from29 = events::upcomingEvents(realEvents(), cal, cal.fromHijri(HijriDate{1447, 2, 29}).value(), 40, 100);
        QVERIFY(from29.ok());
        QVERIFY(!findUpcoming(from29.value(), "imam-rida-shahadah"));
    }

    void ridaShahadah30DaySafar() {
        const HijriCalendar cal = jafari();
        int year = 0;
        for (int y = 1440; y <= 1470 && !year; ++y)
            if (cal.monthLength(y, 2).value() == 30) year = y;
        QVERIFY(year != 0);
        const CivilDate today = cal.fromHijri(HijriDate{year, 2, 20}).value();
        const auto list = events::upcomingEvents(realEvents(), cal, today, 40, 100);
        const auto* u = findUpcoming(list.value(), "imam-rida-shahadah");
        QVERIFY(u);
        QCOMPARE(u->hijriTarget, (HijriDate{year, 2, 30}));
        QCOMPARE(u->daysAway, 10);
        // In a 30-day Safar, the 29th does not show the day-30 event.
        const auto on29 = events::eventsOn(realEvents(), cal, cal.fromHijri(HijriDate{year, 2, 29}).value());
        for (const auto& e : on29.value()) QVERIFY(e.id != "imam-rida-shahadah");
    }

    void upcomingRules() {
        const HijriCalendar cal = jafari();
        const EventTable t = realEvents();
        // Skip today: on Ashura (1/10) itself, ashura is not upcoming; the next day's event is 1 day away.
        const CivilDate ashura = cal.fromHijri(HijriDate{1447, 1, 10}).value();
        const auto l = events::upcomingEvents(t, cal, ashura, 40, 100);
        QVERIFY(l.ok());
        QVERIFY(!findUpcoming(l.value(), "ashura"));
        QCOMPARE(l.value()[0].event.id, std::string("imam-sajjad-imamate"));
        QCOMPARE(l.value()[0].daysAway, 1);
        // Limit 3 by default, nearest first: from 1 Safar 1447 there are 4 events within 40 days (2/20, 2/28 x2, 2/30->29).
        const CivilDate safar1 = cal.fromHijri(HijriDate{1447, 2, 1}).value();
        QCOMPARE(int(events::upcomingEvents(t, cal, safar1, 40, 100).value().size()) >= 4, true);
        const auto three = events::upcomingEvents(t, cal, safar1);
        QCOMPARE(int(three.value().size()), 3);
        QCOMPARE(three.value()[0].event.id, std::string("arbaeen"));
        QCOMPARE(three.value()[0].daysAway, 19);
        for (std::size_t i = 1; i < three.value().size(); ++i) QVERIFY(three.value()[i - 1].daysAway <= three.value()[i].daysAway);
        // Ties in file order: rasul-shahadah before imam-hasan-shahadah (both 2/28).
        const auto ties = events::upcomingEvents(t, cal, cal.fromHijri(HijriDate{1447, 2, 21}).value(), 40, 100);
        QCOMPARE(ties.value()[0].event.id, std::string("rasul-shahadah"));
        QCOMPARE(ties.value()[1].event.id, std::string("imam-hasan-shahadah"));
        // Year wrap: from 20 Dhu al-Hijja 1446 the new year (1/1/1447) and Ashura are upcoming with Hijri year 1447.
        const CivilDate late = cal.fromHijri(HijriDate{1446, 12, 20}).value();
        const auto wrap = events::upcomingEvents(t, cal, late, 40, 100);
        const auto* ny = findUpcoming(wrap.value(), "new-year");
        QVERIFY(ny);
        QCOMPARE(ny->hijriTarget, (HijriDate{1447, 1, 1}));
        QCOMPARE(qint64(ny->daysAway), qint64(common::daysBetween(late, cal.fromHijri(HijriDate{1447, 1, 1}).value())));
        QVERIFY(findUpcoming(wrap.value(), "ashura"));
        // 40 days inclusive: an event exactly 40 days away is included, 41 is not.
        const CivilDate eidFitr = cal.fromHijri(HijriDate{1447, 10, 1}).value();
        QVERIFY(findUpcoming(events::upcomingEvents(t, cal, common::addDays(eidFitr, -40), 40, 100).value(), "eid-fitr"));
        QVERIFY(!findUpcoming(events::upcomingEvents(t, cal, common::addDays(eidFitr, -41), 40, 100).value(), "eid-fitr"));
        // Degenerate arguments.
        QVERIFY(events::upcomingEvents(t, cal, ashura, 40, 0).value().empty());
        QVERIFY(events::upcomingEvents(t, cal, ashura, 0, 3).value().empty());
        QVERIFY(events::upcomingEvents(t, cal, ashura, -5, 3).value().empty());
        // Ruling 8: a window past the Umm al-Qura data (1500/12/30 = 2077-11-16) works on the civil calendar (review N3).
        const auto beyond = events::upcomingEvents(t, cal, CivilDate{2077, 10, 20}, 40, 100);
        QVERIFY(beyond.ok());
        const auto* ny1501 = findUpcoming(beyond.value(), "new-year");
        QVERIFY(ny1501);
        QCOMPARE(ny1501->hijriTarget, (HijriDate{1501, 1, 1}));
        QCOMPARE(ny1501->date, (CivilDate{2077, 11, 17}));
        QVERIFY(events::upcomingEvents(t, cal, CivilDate{2200, 12, 31}, 40, 100).ok());
        // Window past the calendar years (2271): an error, not a guess.
        const auto past = events::upcomingEvents(t, cal, common::addDays(cal.lastDay(), -10), 40, 100);
        QVERIFY(!past.ok());
        QCOMPARE(past.error().code, std::string("hijri.out_of_range"));
    }

    void eventsOnDay() {
        const HijriCalendar cal = jafari();
        const auto r = events::eventsOn(realEvents(), cal, cal.fromHijri(HijriDate{1447, 3, 17}).value());
        QVERIFY(r.ok());
        QCOMPARE(int(r.value().size()), 2);
        QCOMPARE(r.value()[0].id, std::string("prophet-birth"));
        QCOMPARE(r.value()[1].id, std::string("imam-sadiq-birth"));
        QVERIFY(events::eventsOn(realEvents(), cal, CivilDate{1900, 1, 1}).ok());  // ruling 8: civil fallback
        QVERIFY(!events::eventsOn(realEvents(), cal, CivilDate{1882, 11, 11}).ok());
    }

    void occasion() {
        using events::EventKind;
        using events::Occasion;
        using events::OccasionOverride;
        QCOMPARE(events::parseOccasionOverride("auto"), OccasionOverride::Auto);
        QCOMPARE(events::parseOccasionOverride("eid"), OccasionOverride::Eid);
        QCOMPARE(events::parseOccasionOverride("normal"), OccasionOverride::Normal);
        QCOMPARE(events::parseOccasionOverride("shahadah"), OccasionOverride::Shahadah);
        QCOMPARE(events::parseOccasionOverride("wiladah"), OccasionOverride::Wiladah);
        QCOMPARE(events::parseOccasionOverride("EID"), OccasionOverride::Auto);
        QCOMPARE(events::parseOccasionOverride(""), OccasionOverride::Auto);
        const auto sh = ev("a", "shahadah", EventKind::Shahadah);
        const auto wi = ev("b", "wiladah", EventKind::Wiladah);
        const auto ei = ev("c", "eid", EventKind::Eid);
        const auto si = ev("d", "significant", EventKind::Significant);
        QCOMPARE(events::occasionFor({}, OccasionOverride::Auto), Occasion::Normal);
        QCOMPARE(events::occasionFor({si}, OccasionOverride::Auto), Occasion::Normal);
        QCOMPARE(events::occasionFor({wi, sh}, OccasionOverride::Auto), Occasion::Shahadah);
        QCOMPARE(events::occasionFor({wi, ei}, OccasionOverride::Auto), Occasion::Eid);
        QCOMPARE(events::occasionFor({si, wi}, OccasionOverride::Auto), Occasion::Wiladah);
        QCOMPARE(events::occasionFor({sh}, OccasionOverride::Eid), Occasion::Eid);
        QCOMPARE(events::occasionFor({sh}, OccasionOverride::Normal), Occasion::Normal);
        QCOMPARE(QString(events::occasionToString(Occasion::Shahadah)), QStringLiteral("shahadah"));
        // Real data: Ashura -> shahadah.
        const HijriCalendar cal = jafari();
        const auto today = events::eventsOn(realEvents(), cal, cal.fromHijri(HijriDate{1447, 1, 10}).value()).value();
        QCOMPARE(events::occasionFor(today, OccasionOverride::Auto), Occasion::Shahadah);
    }

    void autoContent() {
        const auto r = events::loadAutoContent(QStringLiteral(MITHNAH_CONTENT_DIR "/data/auto-content.json"));
        QVERIFY2(r.ok(), r ? "" : r.error().message.c_str());
        const auto& rules = r.value();
        QCOMPARE(int(rules.weekdayFallback.size()), 7);
        QCOMPARE(rules.ramadanMonth, 9);
        using events::DeckRef;
        using events::EventKind;
        const HijriCalendar cal = jafari();
        const EventTable t = realEvents();
        // Ashura -> ziyarah ashura.
        auto today = events::eventsOn(t, cal, cal.fromHijri(HijriDate{1447, 1, 10}).value()).value();
        QCOMPARE(events::pickAutoDeck(rules, today, HijriDate{1447, 1, 10}, 0).value(), (DeckRef{"ziyarah", "ashura"}));
        // 21 Ramadan: ali-shahadah (shahadah) beats laylat-al-qadr-21 (significant) -> kumayl, not iftitah.
        today = events::eventsOn(t, cal, cal.fromHijri(HijriDate{1447, 9, 21}).value()).value();
        QCOMPARE(int(today.size()), 2);
        QCOMPARE(events::pickAutoDeck(rules, today, HijriDate{1447, 9, 21}, 3).value(), (DeckRef{"dua", "kumayl"}));
        // Unmapped Ramadan day -> iftitah.
        QCOMPARE(events::pickAutoDeck(rules, {}, HijriDate{1447, 9, 2}, 3).value(), (DeckRef{"dua", "iftitah"}));
        // Weekday fallback (Thursday -> kumayl, Friday -> nudbah), no Hijri date given.
        QCOMPARE(events::pickAutoDeck(rules, {}, std::nullopt, 4).value(), (DeckRef{"dua", "kumayl"}));
        QCOMPARE(events::pickAutoDeck(rules, {}, HijriDate{1447, 1, 2}, 5).value(), (DeckRef{"dua", "nudbah"}));
        QVERIFY(!events::pickAutoDeck(rules, {}, std::nullopt, 7));
        // Unknown kind sorts last; mapped wiladah beats it.
        const auto unk = ev("ashura", "strange", EventKind::Other);
        const auto mb = ev("mahdi-birth", "wiladah", EventKind::Wiladah);
        QCOMPARE(events::pickAutoDeck(rules, {unk, mb}, std::nullopt, 0).value(), (DeckRef{"ziyarah", "al-hujja"}));
    }

    void autoContentNegative() {
        const char* bad[] = {
            "", "[]", "{}",
            "{\"eventToDeck\":[],\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{\"a\":{\"kind\":\"dua\"}},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{\"7\":{\"kind\":\"dua\",\"id\":\"x\"}},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{\"10\":{\"kind\":\"dua\",\"id\":\"x\"}},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[1],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9.5,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9}}}",
            "{\"eventToDeck\":{},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":13,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}",
        };
        for (const char* j : bad) QVERIFY2(!events::parseAutoContent(QByteArray(j)).ok(), j);
        QVERIFY(events::parseAutoContent(QByteArray(
            "{\"eventToDeck\":{},\"weekdayFallback\":{},\"rules\":{\"kindPriority\":[],\"ramadan\":{\"month\":9,\"deck\":{\"kind\":\"dua\",\"id\":\"x\"}}}}")).ok());
    }
};

QTEST_APPLESS_MAIN(TestEvents)
#include "test_events.moc"
