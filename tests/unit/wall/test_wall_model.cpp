// WallModel: content at an instant, the maghrib/midnight rule, occasions, warnings, the unavailable states, and the "next change" time
// that the controller's single timer uses.
#include <QtTest>

#include <cstdlib>

#include "text/arabic_digits.h"
#include "time/time_source.h"
#include "wall/wall_format.h"
#include "wall/wall_model.h"
#include "wall_test_support.h"

using namespace mithnah;
using namespace mithnah::wall;
using namespace walltest;

class TestWallModel : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY2(data().problems.isEmpty(), qPrintable(data().problems.join(QLatin1Char(','))));
        QVERIFY(data().regions.has_value());
        QVERIFY(data().events.has_value());
    }

    /// Developer tool, not a test: MITHNAH_WALL_FIND=1 prints the days of 2027-2028 with an occasion, to pin the golden dates.
    void findDates() {
        if (qEnvironmentVariableIsEmpty("MITHNAH_WALL_FIND")) QSKIP("developer tool");
        const WallContext ctx = contextFor(najafConfig());
        for (int i = 0; i < 700; ++i) {
            const common::CivilDate d = common::addDays(common::CivilDate{2027, 1, 1}, i);
            const WallComputation c = computeWall(ctx, momentAt(baghdadUtc(d.y, d.m, d.d, 10, 0)));
            if (c.state.hasEvent && c.state.event.today)
                qInfo("%04d-%02d-%02d occ=%s kind=%s title=%s hij=%s", d.y, d.m, d.d, theme::occasionName(c.state.occasion), qPrintable(c.state.event.kind),
                      qPrintable(c.state.event.title), qPrintable(c.state.hijri));
        }
    }

    void anOrdinaryMorning() {
        const WallContext ctx = contextFor(najafConfig());
        const WallComputation c = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0, 7, 250)));
        const WallState& s = c.state;
        QCOMPARE(s.clockTime, QStringLiteral("١٠:٠٠"));
        QCOMPARE(s.clockSuffix, QStringLiteral("ص"));
        QCOMPARE(s.gregorian, QStringLiteral("الاثنين، ١٥ مارس ٢٠٢٧"));
        QVERIFY(s.hijri.endsWith(QStringLiteral("هـ")));
        QCOMPARE(s.mosqueName, QStringLiteral("مسجد الإمام علي"));
        QVERIFY(!s.defaultLocation);
        QCOMPARE(s.timeWarning, TimeWarning::None);
        QVERIFY(s.prayers == PrayerAvailability::Available);
        QStringList keys;
        for (const PrayerCell& cell : s.cells) keys << cell.key;
        QCOMPARE(keys, (QStringList{"fajr", "sunrise", "dhuhr", "maghrib", "midnight"}));
        QCOMPARE(s.cells[0].name, QStringLiteral("الفجر"));
        QCOMPARE(s.cells[4].name, QStringLiteral("الليل"));
        for (const PrayerCell& cell : s.cells) {
            QVERIFY2(cell.time.endsWith(QStringLiteral("ص")) || cell.time.endsWith(QStringLiteral("م")), qPrintable(cell.time));
            QVERIFY(cell.time != QStringLiteral("--:--"));
        }
        QVERIFY(s.hasNext);
        QCOMPARE(s.nextName, QStringLiteral("الظهر"));
        QVERIFY(s.countdown.startsWith(QStringLiteral("بعد ")));
        int highlighted = 0;
        for (const PrayerCell& cell : s.cells)
            if (cell.next) {
                ++highlighted;
                QCOMPARE(cell.key, QStringLiteral("dhuhr"));
                QCOMPARE(cell.time, s.nextTime);
            }
        QCOMPARE(highlighted, 1);
        QVERIFY(c.schedule.fajr && c.schedule.dhuhr && c.schedule.asr && c.schedule.maghrib && c.schedule.isha && c.schedule.yesterdayIsha);
        QVERIFY(!c.schedule.todayIsFriday);   // a Monday
        QVERIFY(c.maghribToday.has_value());
        QVERIFY(s.hasEvent);   // today's or an upcoming one
    }

    void twentyFourHourClock() {
        config::Config cfg = najafConfig();
        cfg.clockFormat = QStringLiteral("24");
        const WallComputation c = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 3, 15, 17, 5)));
        QCOMPARE(c.state.clockTime, QStringLiteral("١٧:٠٥"));
        QVERIFY(c.state.clockSuffix.isEmpty());
        for (const PrayerCell& cell : c.state.cells) QVERIFY2(!cell.time.contains(QStringLiteral("م")) && !cell.time.contains(QStringLiteral("ص")), qPrintable(cell.time));
    }

    void fridayIsFlaggedForTheTracker() {
        const WallComputation c = computeWall(contextFor(najafConfig()), momentAt(baghdadUtc(2027, 3, 19, 9, 0)));   // a Friday
        QVERIFY(c.schedule.todayIsFriday);
    }

    void nextPrayerAfterTheLastOneIsTomorrowsFajr() {
        const WallContext ctx = contextFor(najafConfig());
        const WallComputation noon = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 12, 30)));
        QVERIFY(noon.maghribToday.has_value());
        const WallComputation late = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 23, 59, 59)));
        QVERIFY(late.state.hasNext);
        QCOMPARE(late.state.nextName, QStringLiteral("الفجر"));
        for (const PrayerCell& cell : late.state.cells)
            if (cell.next) QCOMPARE(cell.key, QStringLiteral("fajr"));
        const WallComputation after = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 0, 0, 1)));
        QCOMPARE(after.state.nextName, QStringLiteral("الفجر"));
        QVERIFY(after.state.nextAtMs > late.state.utcMs);
        QVERIFY(after.state.nextAtMs - after.state.utcMs < 6 * 3600 * 1000LL);   // tomorrow's fajr is a few hours away
    }

    /// The Hijri day, today's events and the occasion turn at maghrib, once; the Gregorian date turns at midnight; the Hijri date does not
    /// turn a second time at midnight. From maghrib until fajr the new day is shown as "ليلة ..." (decision 4), then as the plain date.
    void hijriTurnsAtMaghribNotAtMidnight() {
        const WallContext ctx = contextFor(najafConfig());
        const common::CivilDate day{2027, 3, 15};
        const WallComputation noon = computeWall(ctx, momentAt(baghdadUtc(day.y, day.m, day.d, 12, 0)));
        const common::UtcMs maghrib = *noon.maghribToday;
        auto hijriOf = [&](const common::CivilDate& d, bool night = false) { return hijriText(jafari().toHijri(d).value(), night); };
        const QString h0 = hijriOf(day), h1 = hijriOf(common::addDays(day, 1)), h2 = hijriOf(common::addDays(day, 2));
        const QString n1 = hijriOf(common::addDays(day, 1), true), n2 = hijriOf(common::addDays(day, 2), true);
        QVERIFY(h0 != h1 && h1 != h2);
        QVERIFY(n1.startsWith(QStringLiteral("ليلة ")) && n1.endsWith(h1));

        QCOMPARE(computeWall(ctx, momentAt(common::plusMs(maghrib, -1))).state.hijri, h0);
        QCOMPARE(computeWall(ctx, momentAt(maghrib)).state.hijri, n1);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(day.y, day.m, day.d, 23, 59, 59, 999))).state.hijri, n1);
        const WallComputation past = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 0, 0, 0)));
        QCOMPARE(past.state.hijri, n1);   // midnight: still the night that began at maghrib, and the text does not change
        QCOMPARE(past.state.gregorian, gregorianText(common::addDays(day, 1)));
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 3, 0))).state.hijri, n1);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 12, 0))).state.hijri, h1);   // after fajr the day has its plain name
        const common::UtcMs maghrib2 = *computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 12, 0))).maghribToday;
        QCOMPARE(computeWall(ctx, momentAt(common::plusMs(maghrib2, -1))).state.hijri, h1);
        QCOMPARE(computeWall(ctx, momentAt(maghrib2)).state.hijri, n2);

        // the gregorian date never changes at maghrib
        QCOMPARE(computeWall(ctx, momentAt(common::plusMs(maghrib, -1))).state.gregorian, computeWall(ctx, momentAt(maghrib)).state.gregorian);

        // with the pivot switched off the Hijri date turns at civil midnight like the Gregorian one, and never says "ليلة"
        config::Config off = najafConfig();
        off.features.maghribPivot = false;
        const WallContext offCtx = contextFor(off);
        QCOMPARE(computeWall(offCtx, momentAt(maghrib)).state.hijri, h0);
        QCOMPARE(computeWall(offCtx, momentAt(baghdadUtc(2027, 3, 16, 0, 0, 0))).state.hijri, h1);
    }

    /// The word changes at fajr exactly: the minute before it still says "ليلة", the fajr minute does not.
    void theNightWordEndsAtFajr() {
        const WallContext ctx = contextFor(najafConfig());
        const common::CivilDate next{2027, 3, 16};
        const WallComputation morning = computeWall(ctx, momentAt(baghdadUtc(next.y, next.m, next.d, 12, 0)));
        QVERIFY(morning.schedule.fajr);
        const common::UtcMs fajr = *morning.schedule.fajr;
        const QString before = computeWall(ctx, momentAt(common::plusMs(fajr, -1))).state.hijri;
        const QString at = computeWall(ctx, momentAt(fajr)).state.hijri;
        QVERIFY2(before.startsWith(QStringLiteral("ليلة ")), qPrintable(before));
        QVERIFY2(!at.startsWith(QStringLiteral("ليلة")), qPrintable(at));
        QCOMPARE(before.mid(5), at);
    }

    void defaultLocationAndWarningsAreFlagsOfTheState() {
        config::Config fresh = config::defaultConfig();
        WallComputation c = computeWall(contextFor(fresh), momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        QVERIFY(c.state.defaultLocation);
        fresh.locationSource = QStringLiteral("city");
        c = computeWall(contextFor(fresh), momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        QVERIFY(!c.state.defaultLocation);
        const WallContext ctx = contextFor(najafConfig());
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningOsOffsetDisagrees)).state.timeWarning, TimeWarning::ZoneOffset);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeBuild)).state.timeWarning, TimeWarning::ClockDate);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeLastSeen)).state.timeWarning, TimeWarning::ClockDate);
        // both at once: the clock question wins (ruling 104)
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningOsOffsetDisagrees | time::kTimeWarningBeforeBuild)).state.timeWarning,
                 TimeWarning::ClockDate);
    }

    /// Ruling 104: THE order of the time warnings (wall::timeWarningFor, which the phone page's clockWarning calls too). The correction that
    /// was lost (raised together with BeforeLastSeen), the date older than a shown one and the date older than the build all come before
    /// the zone mismatch, in every combination.
    void theClockQuestionComesBeforeTheZoneWarning() {
        namespace T = mithnah::time;
        QCOMPARE(timeWarningFor(T::kTimeWarningNone), TimeWarning::None);
        QCOMPARE(timeWarningFor(T::kTimeWarningOsOffsetDisagrees), TimeWarning::ZoneOffset);
        const unsigned clockBits[] = {T::kTimeWarningBeforeBuild, T::kTimeWarningBeforeLastSeen, T::kTimeWarningCorrectionUnconfirmed,
                                      T::kTimeWarningBeforeLastSeen | T::kTimeWarningCorrectionUnconfirmed, T::kTimeWarningBeforeBuild | T::kTimeWarningBeforeLastSeen};
        for (const unsigned bits : clockBits) {
            QCOMPARE(timeWarningFor(bits), TimeWarning::ClockDate);
            QCOMPARE(timeWarningFor(bits | T::kTimeWarningOsOffsetDisagrees), TimeWarning::ClockDate);   // the zone warning never hides it
        }
        // and the wall shows what the function says
        const WallContext ctx = contextFor(najafConfig());
        const unsigned both = T::kTimeWarningOsOffsetDisagrees | T::kTimeWarningBeforeLastSeen | T::kTimeWarningCorrectionUnconfirmed;
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), both)).state.timeWarning, TimeWarning::ClockDate);
    }

    /// Ruling 105: no time source is a state of its own, whatever the time bits say.
    void noTimeSourceIsItsOwnWarning() {
        const WallContext ctx = contextFor(najafConfig());
        Moment m = momentAt(baghdadUtc(2027, 3, 15, 10, 0));
        QCOMPARE(computeWall(ctx, m).state.timeWarning, TimeWarning::None);
        m.noTimeSource = true;
        QCOMPARE(computeWall(ctx, m).state.timeWarning, TimeWarning::NoTimeSource);
    }

    void polarLatitudeShowsTheFriendlyStateNotAFault() {
        config::Config cfg = najafConfig();
        cfg.location.lat = 78.2;   // Svalbard: prayer times refused with the Jafari method
        cfg.location.lng = 15.6;
        const WallComputation c = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 6, 21, 12, 0)));
        QVERIFY(c.state.prayers == PrayerAvailability::UnavailableHere);
        QVERIFY(c.state.cells.isEmpty());
        QVERIFY(!c.state.hasNext);
        QVERIFY(!c.maghribToday.has_value());
        QVERIFY(!c.schedule.fajr.has_value());
        QVERIFY(!c.state.clockTime.isEmpty());   // the clock and the dates are still there
        QVERIFY(!c.state.hijri.isEmpty());
        QVERIFY(c.nextChangeMs >= 1 && c.nextChangeMs <= 60000);
    }

    void missingRegionDataIsNoDataForAutoOnly() {
        WallData broken;
        broken.events = data().events;
        broken.tzDir = data().tzDir;
        WallContext ctx = contextFor(najafConfig());
        ctx.data = &broken;
        ctx.config.method = QStringLiteral("Auto");
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state.prayers == PrayerAvailability::NoData);
        ctx.config.method = QStringLiteral("Jafari");   // a concrete method needs no region table
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state.prayers == PrayerAvailability::Available);
        // no events at all: no strip, a normal occasion, everything else works
        broken.events.reset();
        const WallComputation c = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        QVERIFY(!c.state.hasEvent);
        QVERIFY(c.state.occasion == theme::Occasion::Normal);
    }

    void withoutAZoneThePrayerTimesUseTheReadingsOffset() {
        WallContext ctx = contextFor(najafConfig());
        const common::UtcMs t = baghdadUtc(2027, 3, 15, 10, 0);
        const WallComputation withZone = computeWall(ctx, momentAt(t));
        ctx.zone = nullptr;
        const WallComputation without = computeWall(ctx, momentAt(t));   // momentAt carries the +3 h offset
        QCOMPARE(without.state.nextTime, withZone.state.nextTime);
        QCOMPARE(without.state.cells, withZone.state.cells);
    }

    void announcementComesFromTheConfig() {
        config::Config cfg = najafConfig();
        cfg.features.announcementBanner = true;
        cfg.announcementText = QStringLiteral("اجتماع بعد الصلاة");
        cfg.announcementAutoHideSeconds = 30;
        const WallState s = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        QVERIFY(s.bannerEnabled);
        QCOMPARE(s.announcement, QStringLiteral("اجتماع بعد الصلاة"));
        QCOMPARE(s.announcementHideSeconds, 30);
    }

    /// Ruling 629: the typed texts of the wall (the mosque name, the place name, the banner) keep the typed order of a telephone number, and a text
    /// without one reaches the state byte for byte. Deleting any of the three calls in wall_model.cpp turns this red.
    void typedTextsKeepTheOrderOfATelephoneNumber() {
        const QString typed = QStringLiteral("للتواصل 055 123 4567");
        const QString kept = QStringLiteral("للتواصل \u202d055 123 4567\u202c");
        config::Config cfg = najafConfig();
        cfg.features.announcementBanner = true;
        cfg.mosqueName = typed;
        cfg.location.name = typed;
        cfg.announcementText = typed;
        const WallState s = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        QCOMPARE(s.mosqueName, kept);
        QCOMPARE(s.locationName, kept);
        QCOMPARE(s.announcement, kept);
        // a list and a date are not numbers to keep: unchanged
        cfg.mosqueName = QStringLiteral("الأيام 10 20 30");
        cfg.location.name = QStringLiteral("2026-12-20");
        cfg.announcementText = QStringLiteral("من 5 - 6");
        const WallState t = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        QCOMPARE(t.mosqueName, cfg.mosqueName);
        QCOMPARE(t.locationName, cfg.location.name);
        QCOMPARE(t.announcement, cfg.announcementText);
    }

    /// The timer's promise: nothing shown differs at any instant before nextChangeMs, and something does at it.
    void nextChangeIsExact() {
        const WallContext ctx = contextFor(najafConfig());
        int checked = 0, boundaries = 0;
        // every 7 minutes + odd offsets over a day, plus the minutes around each prayer and maghrib
        QVector<common::UtcMs> instants;
        for (int i = 0; i < 24 * 60 / 7; ++i) instants.push_back(common::plusMs(baghdadUtc(2027, 3, 15, 0, 0, 0, 0), i * 7 * 60000LL + (i % 5) * 1237));
        const WallComputation day = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 12, 0)));
        for (const common::UtcMs t : {day.schedule.fajr.value(), day.schedule.dhuhr.value(), day.schedule.asr.value(), day.schedule.maghrib.value(), day.schedule.isha.value()})
            for (int d : {-3700000, -61000, -3000, -1001, -1, 0, 1, 999, 1001, 61000}) instants.push_back(common::plusMs(t, d));
        for (const common::UtcMs t : instants) {
            const WallComputation a = computeWall(ctx, momentAt(t));
            const qint64 d = a.nextChangeMs;
            QVERIFY2(d >= 1 && d <= 60000, qPrintable(QString::number(d)));
            const WallComputation before = computeWall(ctx, momentAt(common::plusMs(t, d - 1)));
            QVERIFY2(changedGroups(a.state, before.state) == kGroupNone, qPrintable(QStringLiteral("t=%1 d=%2 groups=%3").arg(t.ms).arg(d).arg(changedGroups(a.state, before.state))));
            const WallComputation at = computeWall(ctx, momentAt(common::plusMs(t, d)));
            QVERIFY2(changedGroups(a.state, at.state) != kGroupNone, qPrintable(QStringLiteral("t=%1 d=%2: nothing changed at the boundary").arg(t.ms).arg(d)));
            ++checked;
            if (d < 60000) ++boundaries;
        }
        QVERIFY(checked > 200);
        QVERIFY(boundaries > 20);   // plenty of non-minute boundaries (countdown seconds, prayer instants, maghrib)
    }

    void anIdleDayWakesOncePerMinuteWhenNothingCountsDown() {
        // between two prayers more than an hour apart the only change is the clock: the next wake-up is the next minute
        const WallContext ctx = contextFor(najafConfig());
        const WallComputation c = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 8, 0, 10, 0)));
        QCOMPARE(c.nextChangeMs, qint64(50000));
    }
};

QTEST_GUILESS_MAIN(TestWallModel)
#include "test_wall_model.moc"
