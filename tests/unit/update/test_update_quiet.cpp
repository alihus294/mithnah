// Quiet-time policy (core/update/quiet_time.h): slideshow/tracker, 10 min before / 30 min after a prayer, 02:00-03:30 preferred,
// startup and operator triggers, 48 h grace, unknown prayer times, and the prayer-service adapter across midnight.
#include <QFile>
#include <QtTest>

#include "common/civil_date.h"
#include "prayer/prayer_service.h"
#include "update/quiet_time.h"

using namespace mithnah;
using namespace mithnah::update;

namespace {

struct FakeActivity final : ActivityView {
    bool slideshow = false;
    bool tracker = false;
    bool slideshowOpen() const override { return slideshow; }
    bool trackerOpen() const override { return tracker; }
};

constexpr std::int64_t kMin = 60 * 1000;

// Baghdad is UTC+3 all year: local = utc + 3 h. Day 2026-12-12.
common::UtcMs utcAtLocal(int h, int m) {
    const std::int64_t day = common::daysFromCivil(common::CivilDate{2026, 12, 12});
    return common::UtcMs{(day * 24 * 60 + (h - 3) * 60 + m) * kMin};
}

QuietInputs at(int h, int m, std::vector<common::UtcMs> prayers = {}) {
    QuietInputs in;
    in.now = utcAtLocal(h, m);
    in.localNow.date = common::CivilDate{2026, 12, 12};
    in.localNow.hour = h;
    in.localNow.minute = m;
    in.prayers = std::move(prayers);
    return in;
}

}  // namespace

class TestUpdateQuiet : public QObject {
    Q_OBJECT

private slots:
    void preferredWindow_data() {
        QTest::addColumn<int>("h");
        QTest::addColumn<int>("m");
        QTest::addColumn<bool>("apply");
        QTest::newRow("01:59") << 1 << 59 << false;
        QTest::newRow("02:00") << 2 << 0 << true;
        QTest::newRow("03:29") << 3 << 29 << true;
        QTest::newRow("03:30") << 3 << 30 << false;
        QTest::newRow("14:00") << 14 << 0 << false;
    }
    void preferredWindow() {
        QFETCH(int, h);
        QFETCH(int, m);
        QFETCH(bool, apply);
        FakeActivity a;
        const QuietDecision d = decideQuiet(at(h, m), a);
        QCOMPARE(d.verdict == QuietVerdict::ApplyNow, apply);
        QCOMPARE(QString::fromStdString(d.reason), apply ? QStringLiteral("window") : QStringLiteral("outside_window"));
    }

    void activityBlocksEveryTrigger() {
        for (ApplyTrigger t : {ApplyTrigger::Scheduled, ApplyTrigger::OperatorRequest}) {
            FakeActivity a;
            a.slideshow = true;
            QuietInputs in = at(2, 30);
            in.trigger = t;
            QCOMPARE(decideQuiet(in, a).reason, std::string("slideshow_open"));
            a.slideshow = false;
            a.tracker = true;
            QCOMPARE(decideQuiet(in, a).reason, std::string("tracker_open"));
        }
    }

    void prayerMargins_data() {
        QTest::addColumn<int>("offsetMin");  // now - prayer
        QTest::addColumn<bool>("blocked");
        QTest::newRow("11 min before") << -11 << false;
        QTest::newRow("10 min before") << -10 << true;
        QTest::newRow("at prayer") << 0 << true;
        QTest::newRow("30 min after") << 30 << true;
        QTest::newRow("31 min after") << 31 << false;
    }
    void prayerMargins() {
        QFETCH(int, offsetMin);
        QFETCH(bool, blocked);
        FakeActivity a;
        // A fajr at 02:40 local; now = fajr + offset, inside the 02:00-03:30 window when not blocked.
        const common::UtcMs fajr = utcAtLocal(2, 40);
        QuietInputs in = at(2, 40 + offsetMin, {fajr});
        in.localNow.hour = 2 + (40 + offsetMin) / 60;
        in.localNow.minute = (40 + offsetMin) % 60;
        const QuietDecision d = decideQuiet(in, a);
        QCOMPARE(d.reason == "near_prayer", blocked);
        if (!blocked) QCOMPARE(d.verdict, QuietVerdict::ApplyNow);
        // The operator's trigger obeys the prayer margins too.
        in.trigger = ApplyTrigger::OperatorRequest;
        QCOMPARE(decideQuiet(in, a).verdict == QuietVerdict::Wait, blocked);
    }

    /// The one prayer-window rule (decideQuiet's rule 3): both bounds included, to the millisecond, and agreeing with decideQuiet on each side.
    void nearPrayerEdgesToTheMillisecond() {
        FakeActivity a;
        const common::UtcMs fajr = utcAtLocal(2, 40);
        const std::vector<common::UtcMs> prayers = {fajr};
        for (const std::int64_t delta : {-kBeforePrayerMs - 1, -kBeforePrayerMs, std::int64_t(0), kAfterPrayerMs, kAfterPrayerMs + 1}) {
            const bool inWindow = delta >= -kBeforePrayerMs && delta <= kAfterPrayerMs;
            QCOMPARE(nearPrayer(common::UtcMs{fajr.ms + delta}, prayers), inWindow);
            QuietInputs in = at(2, 40, prayers);
            in.now = common::UtcMs{fajr.ms + delta};
            QCOMPARE(decideQuiet(in, a).reason == "near_prayer", inWindow);
        }
        QVERIFY(!nearPrayer(fajr, {}));
    }
    /// Ruling 895: the hour of the question about a stick, both bounds included, to the millisecond. It holds back no update.
    void theQuestionHourEdges() {
        constexpr std::int64_t hour = 60 * kMin;
        const common::UtcMs dhuhr = utcAtLocal(12, 0);
        const std::vector<common::UtcMs> prayers = {utcAtLocal(5, 0), dhuhr};
        for (const std::int64_t delta : {-hour - 1, -hour, std::int64_t(0), hour, hour + 1})
            QCOMPARE(withinQuestionHour(common::UtcMs{dhuhr.ms + delta}, prayers), delta >= -hour && delta <= hour);
        QVERIFY(!withinQuestionHour(dhuhr, {}));
        FakeActivity a;
        QuietInputs in = at(12, 45, prayers);
        in.trigger = ApplyTrigger::OperatorRequest;
        QVERIFY(withinQuestionHour(in.now, prayers));
        QCOMPARE(decideQuiet(in, a).verdict, QuietVerdict::ApplyNow);
    }

    void operatorIgnoresWindow() {
        FakeActivity a;
        QuietInputs in = at(14, 0);
        in.trigger = ApplyTrigger::OperatorRequest;
        QCOMPARE(decideQuiet(in, a).reason, std::string("operator"));
    }

    void graceAfter48Hours() {
        FakeActivity a;
        QuietInputs in = at(14, 0);
        in.stagedAt = common::UtcMs{in.now.ms - kPreferredWindowGraceMs + 1};
        QCOMPARE(decideQuiet(in, a).verdict, QuietVerdict::Wait);
        in.stagedAt = common::UtcMs{in.now.ms - kPreferredWindowGraceMs};
        QCOMPARE(decideQuiet(in, a).reason, std::string("grace"));
        in.prayers = {common::UtcMs{in.now.ms + 5 * kMin}};
        QCOMPARE(decideQuiet(in, a).reason, std::string("near_prayer"));  // grace never overrides the prayer margin
    }

    void unknownPrayerTimesDoNotBlockForever() {
        FakeActivity a;
        QCOMPARE(decideQuiet(at(2, 15, {}), a).verdict, QuietVerdict::ApplyNow);
    }

    void prayerServiceAdapterCoversMidnight() {
        QFile f(QStringLiteral(MITHNAH_CONTENT_DIR "/data/regions.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const auto regions = prayer::RegionTable::fromJson(f.readAll());
        QVERIFY(regions.ok());
        prayer::DayRequest req;
        req.latitude = 33.3152;  // Baghdad
        req.longitude = 44.3661;
        req.date = common::CivilDate{2026, 12, 12};
        const std::vector<common::UtcMs> times = prayerInstantsAround(req, regions.value());
        QCOMPARE(times.size(), size_t(15));  // 5 prayers x 3 days
        for (size_t i = 1; i < times.size(); ++i) QVERIFY(times[i].ms > times[i - 1].ms);
        // Yesterday's isha and tomorrow's fajr are included, so the windows that cross midnight are seen.
        const auto today = prayer::calculateDay(req, regions.value());
        QVERIFY(today.ok());
        QCOMPARE(times[5].ms, today.value().fajr.ms);
        QVERIFY(times[4].ms < today.value().fajr.ms);
        QVERIFY(times[10].ms > today.value().isha.ms);
        // Polar guard: every day refused -> unknown (empty), never an error.
        prayer::DayRequest polar = req;
        polar.latitude = 70;
        polar.method = "MuslimWorldLeague";
        QVERIFY(prayerInstantsAround(polar, regions.value()).empty());
        // A real Baghdad dhuhr blocks a scheduled apply 5 minutes before it.
        FakeActivity a;
        QuietInputs in;
        in.now = common::UtcMs{today.value().dhuhr.ms - 5 * kMin};
        in.localNow.hour = 2;
        in.localNow.minute = 30;
        in.prayers = times;
        QCOMPARE(decideQuiet(in, a).reason, std::string("near_prayer"));
    }

    /// R9 (rulings 567, 641): while the clock is held nothing goes by itself, neither in the window nor after 48 hours; a person's request goes by
    /// its own rules. The slideshow and the tracker are named first, as for every wait.
    void aHeldClockStopsOnlyWhatGoesByItself_data() {
        QTest::addColumn<int>("clock");
        QTest::addColumn<QString>("reason");
        QTest::newRow("unset") << int(ClockHold::Unset) << QStringLiteral("clock_unset");
        QTest::newRow("lost at a restart") << int(ClockHold::LostAtRestart) << QStringLiteral("clock_lost_at_restart");
        QTest::newRow("not held") << int(ClockHold::None) << QString();   // a guard
    }
    void aHeldClockStopsOnlyWhatGoesByItself() {
        QFETCH(int, clock);
        QFETCH(QString, reason);
        const auto expected = [&](const char* free) { return reason.isEmpty() ? std::string(free) : reason.toStdString(); };
        FakeActivity a;
        QuietInputs window = at(2, 30);
        QuietInputs grace = at(14, 0);
        grace.stagedAt = common::UtcMs{grace.now.ms - kPreferredWindowGraceMs};
        QuietInputs prayer = at(2, 40, {utcAtLocal(2, 40)});
        QuietInputs day = at(14, 0);
        for (QuietInputs* in : {&window, &grace, &prayer, &day}) in->clock = ClockHold(clock);
        QCOMPARE(decideQuiet(window, a).reason, expected("window"));
        QCOMPARE(decideQuiet(grace, a).reason, expected("grace"));
        QCOMPARE(decideQuiet(prayer, a).reason, expected("near_prayer"));
        QCOMPARE(decideQuiet(day, a).reason, expected("outside_window"));
        for (const QuietInputs* in : {&window, &grace}) QCOMPARE(decideQuiet(*in, a).verdict == QuietVerdict::ApplyNow, reason.isEmpty());
        for (QuietInputs* in : {&window, &grace, &prayer, &day}) in->trigger = ApplyTrigger::OperatorRequest;
        QCOMPARE(decideQuiet(window, a).reason, std::string("operator"));
        QCOMPARE(decideQuiet(grace, a).reason, std::string("operator"));
        QCOMPARE(decideQuiet(prayer, a).reason, std::string("near_prayer"));
        QCOMPARE(decideQuiet(day, a).reason, std::string("operator"));
        window.trigger = ApplyTrigger::Scheduled;
        a.tracker = true;
        QCOMPARE(decideQuiet(window, a).reason, std::string("tracker_open"));
        a.slideshow = true;
        QCOMPARE(decideQuiet(window, a).reason, std::string("slideshow_open"));
    }
};

QTEST_APPLESS_MAIN(TestUpdateQuiet)
#include "test_update_quiet.moc"
