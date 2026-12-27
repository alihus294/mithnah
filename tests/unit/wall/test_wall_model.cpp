// WallModel: content at an instant, the maghrib/midnight rule, occasions, warnings, the unavailable states, and the "next change" time
// that the controller's single timer uses.
#include <QtTest>

#include <cstdlib>

#include "text/arabic_digits.h"
#include "time/time_source.h"
#include "wall/wall_format.h"
#include "wall/wall_model.h"
#include "wall/wall_painter.h"
#include "wall/wall_strings.h"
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

    /// M-G2 D3 (Phase 2B): each cell carries its digits and its 12 h suffix apart, so the painter can give the five times one size and draw the suffix at
    /// 0.6 (rule R7). Together they rebuild the time as it was written; with the 24 h clock there is no suffix.
    void theCellsCarryTheirDigitsAndSuffix() {
        const WallComputation c = computeWall(contextFor(najafConfig()), momentAt(baghdadUtc(2027, 3, 15, 10, 0)));
        QCOMPARE(c.state.cells.size(), 5);
        for (const PrayerCell& cell : c.state.cells) {
            QVERIFY2(cell.suffix == strings::amSuffix() || cell.suffix == strings::pmSuffix(), qPrintable(cell.key + QLatin1Char(' ') + cell.suffix));
            QVERIFY2(!cell.digits.isEmpty() && !cell.digits.contains(QLatin1Char(' ')), qPrintable(cell.digits));
            QCOMPARE(cell.digits + QLatin1Char(' ') + cell.suffix, cell.time);
        }
        QCOMPARE(c.state.cells[0].suffix, strings::amSuffix());   // fajr is in the morning
        config::Config cfg = najafConfig();
        cfg.clockFormat = QStringLiteral("24");
        const WallComputation h24 = computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 3, 15, 17, 5)));
        QCOMPARE(h24.state.cells.size(), 5);
        for (const PrayerCell& cell : h24.state.cells) {
            QVERIFY2(cell.suffix.isEmpty(), qPrintable(cell.suffix));
            QCOMPARE(cell.digits, cell.time);
        }
    }

    /// B16's data (Phase 2B): the line above the next block is set wherever the next prayer is, and cleared with it when the clock is unset (ruling 624),
    /// so no stale label can be drawn if the block comes back. Until B16's own words land (1.0.5, with Q4: ruling 871 A) it is the label of
    /// today for every key; B16 then gives sunrise and midnight theirs.
    void theNextLabelIsSetAndClearedWithTheNextName() {
        const WallContext ctx = contextFor(najafConfig());
        for (const common::UtcMs at : {baghdadUtc(2027, 3, 15, 10, 0), baghdadUtc(2027, 3, 15, 23, 59, 59)}) {   // dhuhr next; tomorrow's fajr after the night
            const WallState s = computeWall(ctx, momentAt(at)).state;
            QVERIFY(s.hasNext);
            QCOMPARE(s.nextLabel, strings::nextPrayerLabel());
        }
        const WallState doubt = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeLastSeen)).state;
        QVERIFY(doubt.hasNext);
        QCOMPARE(doubt.nextLabel, strings::nextPrayerLabel());   // in doubt the block still names the next prayer, so the label follows the name
        const WallState unset = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeBuild)).state;
        QVERIFY(!unset.hasNext && unset.nextName.isEmpty());
        QVERIFY2(unset.nextLabel.isEmpty(), qPrintable(unset.nextLabel));
    }

    /// The label is in the next block's repaint group: a label that changes alone repaints the block.
    void theNextLabelRepaintsTheNextBlock() {
        const WallState a = computeWall(contextFor(najafConfig()), momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        WallState b = a;
        b.nextLabel = a.nextLabel + QStringLiteral("x");
        QCOMPARE(changedGroups(a, b), unsigned(kGroupNextBlock));
    }

    /// Ruling 893, through the model: the day an event is 14 days away it stops sharing the line with the salawat, and no notice takes the line or its place.
    void aNearEventHasTheBottomLineWhateverNoticeIsUp() {
        const WallContext ctx = contextFor(najafConfig());
        const auto at = [&](int month, int day) { return computeWall(ctx, momentAt(baghdadUtc(2027, month, day, 10, 0))).state; };
        // 2027-04-17 is 10 Dhu al-Qada, the death of Sayyida Fatima al-Masuma; 15 March is 33 days before it
        WallState farther = at(4, 2), nearer = at(4, 3);
        QCOMPARE(at(3, 15).event.daysAway, 33);
        QCOMPARE(farther.event.daysAway, 15);
        QCOMPARE(nearer.event.daysAway, 14);
        for (const bool notice : {false, true})
            for (const bool second : {false, true}) {
                for (WallState* s : {&farther, &nearer}) {
                    s->restoreWarning = s->defaultLocation = notice;
                    s->timeWarning = notice ? TimeWarning::ClockDoubt : TimeWarning::None;
                    s->secondTurn = second;
                }
                QVERIFY(bottomLineOf(nearer, false) == BottomLine::ComingEvent);
                QVERIFY(bottomLineOf(farther, false) == (second ? BottomLine::Salawat : BottomLine::ComingEvent));
                QVERIFY(bottomLineOf(nearer, true) == (second ? BottomLine::Announcement : BottomLine::ComingEvent));
                const WallLayout L = computeLayout(layoutInputFor(nearer, QSize(1920, 1080), 1.25, false, false));
                QVERIFY(!L.bottomLine.isEmpty());
                QCOMPARE(L.notice.isEmpty(), !notice);
                if (notice) QVERIFY(L.notice.box.bottom() <= L.bottomLine.box.top() + 0.01);
            }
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
    }

    /// Rulings 104, 549 and 624: all sixteen combinations of the bits, against a table written out here, and a bit nobody knows yet.
    void everyCombinationOfTheTimeBitsHasItsWarning() {
        namespace T = mithnah::time;
        constexpr TimeWarning N = TimeWarning::None, Z = TimeWarning::ZoneOffset, D = TimeWarning::ClockDoubt, U = TimeWarning::ClockUnset;
        // the index is the bits: 1 the zone, 2 before the build, 4 before the last time seen, 8 a correction that was lost
        const TimeWarning table[16] = {N, Z, U, U, D, D, U, U, D, D, U, U, D, D, U, U};
        QCOMPARE(unsigned(T::kTimeWarningOsOffsetDisagrees), 1u);
        QCOMPARE(unsigned(T::kTimeWarningBeforeBuild), 2u);
        QCOMPARE(unsigned(T::kTimeWarningBeforeLastSeen), 4u);
        QCOMPARE(unsigned(T::kTimeWarningCorrectionUnconfirmed), 8u);
        const WallContext ctx = contextFor(najafConfig());
        for (unsigned bits = 0; bits < 16; ++bits) {
            QVERIFY2(timeWarningFor(bits) == table[bits], qPrintable(QString::number(bits)));
            QVERIFY2(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), bits)).state.timeWarning == table[bits], qPrintable(QString::number(bits)));
        }
        QVERIFY(timeWarningFor(1u << 4) == D);
        QVERIFY(timeWarningFor((1u << 4) | T::kTimeWarningBeforeBuild) == U);
    }

    /// Phase 2: while the time is not confirmed the wall counts nothing down to it and points at no cell; the times stay.
    void anUnconfirmedTimeHasNoCountdownAndNoNextCell() {
        const WallContext ctx = contextFor(najafConfig());
        const common::UtcMs at = common::plusMs(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).schedule.maghrib.value(), -9500);
        const WallComputation sure = computeWall(ctx, momentAt(at));
        QVERIFY(sure.nextChangeMs <= 1000);   // the last minute is counted in seconds
        for (const unsigned bits : {unsigned(time::kTimeWarningOsOffsetDisagrees), unsigned(time::kTimeWarningBeforeLastSeen),
                                    unsigned(time::kTimeWarningBeforeLastSeen | time::kTimeWarningCorrectionUnconfirmed)}) {
            const WallComputation c = computeWall(ctx, momentAt(at, bits));
            QCOMPARE(c.state.countdown, strings::timeUnconfirmed());
            for (const PrayerCell& cell : c.state.cells) QVERIFY2(!cell.next, qPrintable(cell.key));
            QCOMPARE(c.state.cells.size(), sure.state.cells.size());
            for (int i = 0; i < c.state.cells.size(); ++i) QCOMPARE(c.state.cells[i].time, sure.state.cells[i].time);
            QVERIFY(c.state.prayers == PrayerAvailability::Available);
            QVERIFY(c.state.hasNext);
            QCOMPARE(c.state.nextName, sure.state.nextName);
            QCOMPARE(c.state.nextTime, sure.state.nextTime);
            QCOMPARE(c.state.clockTime, sure.state.clockTime);
            QCOMPARE(c.state.hijri, sure.state.hijri);
            QVERIFY(c.nextChangeMs > 1000);   // and nothing wakes every second for a countdown that is not there
        }
    }

    /// Item 70 (M-J plan 2.8): a phone's time that is kept is nobody's zone's, so a zone warning says nothing against it: the wall counts down to it
    /// and points at the next cell, and no warning is up: the time is right (ruling 896). A plain wall under the same warning does not (above); a Doubt never does.
    void aPhoneTimeUnderAZoneWarningCountsDown() {
        const WallContext ctx = contextFor(najafConfig());
        const common::UtcMs at = common::plusMs(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).schedule.maghrib.value(), -9500);
        const WallComputation sure = computeWall(ctx, momentAt(at));
        Moment m = momentAt(at, time::kTimeWarningOsOffsetDisagrees);
        m.tied = true;
        const WallComputation c = computeWall(ctx, m);
        QCOMPARE(c.state.timeWarning, TimeWarning::None);
        QVERIFY(noticeRowFor(c.state) == NoticeRow::None);
        QCOMPARE(c.state.countdown, sure.state.countdown);
        QVERIFY(c.state.countdown != strings::timeUnconfirmed());
        QVERIFY(c.nextChangeMs <= 1000);
        int pointed = 0;
        for (const PrayerCell& cell : c.state.cells) pointed += cell.next ? 1 : 0;
        QCOMPARE(pointed, 1);
        Moment doubt = momentAt(at, time::kTimeWarningOsOffsetDisagrees | time::kTimeWarningCorrectionUnconfirmed);
        doubt.tied = true;
        QCOMPARE(computeWall(ctx, doubt).state.countdown, strings::timeUnconfirmed());
        QVERIFY(noticeRowFor(computeWall(ctx, doubt).state) == NoticeRow::Time);
    }

    /// Phase 2, ruling 624: a clock before the build is certainly wrong, so nothing that comes from it is on the wall.
    void anUnsetClockShowsNoTimesNoDatesAndNoOccasion() {
        config::Config cfg = najafConfig();
        const common::UtcMs ashura = baghdadUtc(2027, 1, 3, 10, 0);   // a day of mourning (the golden scene "shahadah")
        QVERIFY(computeWall(contextFor(cfg), momentAt(ashura)).state.autoOccasion == theme::Occasion::Shahadah);
        const WallComputation c = computeWall(contextFor(cfg), momentAt(ashura, time::kTimeWarningBeforeBuild));
        const WallState& s = c.state;
        QVERIFY(s.prayers == PrayerAvailability::ClockUnset);
        QCOMPARE(prayersMissingText(s.prayers), strings::clockUnsetSentence());
        QVERIFY(s.cells.isEmpty());
        QVERIFY(!s.hasNext && s.nextName.isEmpty() && s.nextTime.isEmpty() && s.countdown.isEmpty());
        QCOMPARE(s.clockTime, strings::noTime());
        QVERIFY(s.clockSuffix.isEmpty());
        QVERIFY(s.hijri.isEmpty() && s.gregorian.isEmpty());
        QVERIFY(!s.hasEvent && s.event.title.isEmpty());
        QVERIFY(s.autoOccasion == theme::Occasion::Normal);
        QVERIFY(s.occasion == theme::Occasion::Normal);
        QCOMPARE(s.mosqueName, cfg.mosqueName);
        QVERIFY(c.nextChangeMs >= 1 && c.nextChangeMs <= common::kMsPerMinute);   // it still looks every minute, so a clock set right shows at once
        // ruling 682: and the tracker gets no times to choose a prayer from; with a time in doubt it does
        QVERIFY(c.schedule.timeUnset);
        QVERIFY(!c.schedule.yesterdayIsha && !c.schedule.fajr && !c.schedule.dhuhr && !c.schedule.asr && !c.schedule.maghrib && !c.schedule.isha);
        QVERIFY(!c.schedule.todayIsFriday);
        QVERIFY(!c.maghribToday);   // nor is there a maghrib for the dua of the day or the Hijri day to turn at
        const WallComputation doubt = computeWall(contextFor(cfg), momentAt(ashura, time::kTimeWarningBeforeLastSeen));
        QVERIFY(!doubt.schedule.timeUnset && doubt.schedule.dhuhr && doubt.schedule.yesterdayIsha && doubt.maghribToday);
        cfg.occasionOverride = QStringLiteral("eid");   // the operator's own choice is not a guess from the date
        const WallState chosen = computeWall(contextFor(cfg), momentAt(ashura, time::kTimeWarningBeforeBuild)).state;
        QVERIFY(chosen.occasion == theme::Occasion::Eid);
        QVERIFY(chosen.autoOccasion == theme::Occasion::Normal);
    }

    /// Ruling 624: a broken install stays a broken install while the clock is not set; the health guard looks for NoData alone.
    void noDataWinsOverAnUnsetClock() {
        config::Config cfg = najafConfig();
        cfg.method = QStringLiteral("Auto");
        WallData broken = data();
        broken.regions.reset();
        WallContext ctx = contextFor(cfg);
        ctx.data = &broken;
        const WallState s = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0), time::kTimeWarningBeforeBuild)).state;
        QVERIFY(s.prayers == PrayerAvailability::NoData);
        QCOMPARE(s.clockTime, strings::noTime());
        // a place without prayer times is a matter of the date, which nobody knows
        cfg = najafConfig();
        cfg.location.lat = 78.2;
        cfg.location.lng = 15.6;
        QVERIFY(computeWall(contextFor(cfg), momentAt(baghdadUtc(2027, 6, 21, 12, 0), time::kTimeWarningBeforeBuild)).state.prayers == PrayerAvailability::ClockUnset);
    }

    /// Ruling 105: no time source is a state of its own, whatever the time bits say.
    void noTimeSourceIsItsOwnWarning() {
        const WallContext ctx = contextFor(najafConfig());
        Moment m = momentAt(baghdadUtc(2027, 3, 15, 10, 0));
        QCOMPARE(computeWall(ctx, m).state.timeWarning, TimeWarning::None);
        m.noTimeSource = true;
        const WallState s = computeWall(ctx, m).state;
        QCOMPARE(s.timeWarning, TimeWarning::NoTimeSource);
        QVERIFY(s.countdown != strings::timeUnconfirmed());   // Phase 2 leaves it as it was
        QCOMPARE(s.clockTime, QStringLiteral("١٠:٠٠"));
    }

    /// Ruling 896: every state in which the prayer times may be wrong says so. All sixteen combinations of the time bits, tied and not, and the time certainly wrong
    /// with and without readable data: the row, or the sentence of the unset clock in the prayers' place. Another zone is left out only while the time is tied and right.
    void everyWrongTimeIsSaid() {
        const common::UtcMs at = baghdadUtc(2027, 3, 15, 10, 0);
        const WallContext ctx = contextFor(najafConfig());
        config::Config autoMethod = najafConfig();
        autoMethod.method = QStringLiteral("Auto");
        WallData broken = data();
        broken.regions.reset();
        WallContext noData = contextFor(autoMethod);
        noData.data = &broken;
        for (unsigned bits = 1; bits < 16; ++bits)
            for (const bool tied : {false, true}) {
                Moment m = momentAt(at, bits);
                m.tied = tied;
                const QByteArray why = QByteArray::number(bits) + (tied ? " tied" : "");
                const bool unset = bits & time::kTimeWarningBeforeBuild, right = tied && bits == time::kTimeWarningOsOffsetDisagrees;
                const WallState s = computeWall(ctx, m).state;
                QVERIFY2(noticeRowFor(s) == (unset || right ? NoticeRow::None : NoticeRow::Time), why.constData());
                QVERIFY2((s.prayers == PrayerAvailability::ClockUnset) == unset, why.constData());
                const WallState n = computeWall(noData, m).state;   // the sentence there is about the data: the row keeps the time's
                QVERIFY2(n.prayers == PrayerAvailability::NoData, why.constData());
                QVERIFY2(noticeRowFor(n) == (right ? NoticeRow::None : NoticeRow::Time), why.constData());
            }
        Moment m = momentAt(at);
        m.noTimeSource = true;
        QVERIFY(noticeRowFor(computeWall(ctx, m).state) == NoticeRow::NoTimeData);
    }

    /// Ruling 896: one row, in the order of what has to be put right first; the next shows when the first is solved.
    void theRowSaysTheFirstThingToPutRight() {
        WallState s = computeWall(contextFor(najafConfig()), momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        s.timeWarning = TimeWarning::ClockDoubt;
        s.restoreIncomplete = s.restoreWarning = s.defaultLocation = s.securityFile = true;
        QVERIFY(noticeRowFor(s) == NoticeRow::Time);
        s.timeWarning = TimeWarning::NoTimeSource;
        QVERIFY(noticeRowFor(s) == NoticeRow::NoTimeData);
        s.timeWarning = TimeWarning::None;
        QVERIFY(noticeRowFor(s) == NoticeRow::RestoreIncomplete);
        s.restoreIncomplete = false;
        QVERIFY(noticeRowFor(s) == NoticeRow::RestoreWarning);
        s.restoreWarning = false;
        QVERIFY(noticeRowFor(s) == NoticeRow::DefaultLocation);
        s.defaultLocation = false;
        QVERIFY(noticeRowFor(s) == NoticeRow::None);   // the security file alone
        for (const NoticeRow row : {NoticeRow::Time, NoticeRow::NoTimeData, NoticeRow::RestoreIncomplete, NoticeRow::RestoreWarning, NoticeRow::DefaultLocation})
            QVERIFY(noticeText(row).startsWith(QStringLiteral("قد تكون أوقات الصلاة خاطئة. ")));
        QVERIFY(noticeText(NoticeRow::None).isEmpty());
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

    /// Ruling 887: what the wall itself draws. No leading zero, no ص / م, no year; the clock and what remains add up to the time in the column for the
    /// whole of the minute; the night has its full name.
    void theWallsOwnWords() {
        const WallContext ctx = contextFor(najafConfig());
        const WallState noon = computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 10, 0))).state;
        const common::UtcMs at = common::plusMs(common::UtcMs{noon.nextAtMs}, -87 * 60000);
        for (const int ms : {0, 1, 30000, 59999}) QCOMPARE(computeWall(ctx, momentAt(common::plusMs(at, ms))).state.countdown, QStringLiteral("بعد ساعة و ٢٧ دقيقة"));
        QCOMPARE(noon.wallClock, QStringLiteral("١٠:٠٠"));
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 7, 5))).state.wallClock, QStringLiteral("٧:٠٥"));
        QCOMPARE(noon.wallGregorian, QStringLiteral("١٥ مارس"));
        QCOMPARE(noon.wallDate, QStringLiteral("الاثنين ") + hijriDayMonth(jafari().toHijri(common::CivilDate{2027, 3, 15}).value()));
        QCOMPARE(noon.cells[4].wallName, QStringLiteral("منتصف الليل"));
        for (const PrayerCell& cell : noon.cells) QVERIFY2(!cell.wallTime.startsWith(QStringLiteral("٠")) && !cell.wallTime.contains(QLatin1Char(' ')), qPrintable(cell.wallTime));
    }

    /// From maghrib to fajr the line names the night of the coming day, its weekday included, and civil midnight does not change it.
    void theDateLineNamesTheNight() {
        const WallContext ctx = contextFor(najafConfig());
        const common::UtcMs maghrib = *computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 12, 0))).maghribToday;
        const QString tuesday = QStringLiteral("الثلاثاء ") + hijriDayMonth(jafari().toHijri(common::CivilDate{2027, 3, 16}).value());
        const QString night = QStringLiteral("ليلة ") + tuesday;
        QVERIFY(computeWall(ctx, momentAt(common::plusMs(maghrib, -1))).state.wallDate.startsWith(QStringLiteral("الاثنين ")));
        QCOMPARE(computeWall(ctx, momentAt(maghrib)).state.wallDate, night);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 3, 0))).state.wallDate, night);
        QCOMPARE(computeWall(ctx, momentAt(baghdadUtc(2027, 3, 16, 12, 0))).state.wallDate, tuesday);
        QCOMPARE(computeWall(ctx, momentAt(maghrib)).state.wallGregorian, QStringLiteral("١٥ مارس"));   // the civil date does not turn at maghrib
    }

    /// The look is part of the state and of the wake-up: 60 minutes before maghrib and 45 after it, to the millisecond; an unset clock has the day look.
    void theLookTurnsInItsInstant() {
        const WallContext ctx = contextFor(najafConfig());
        const common::UtcMs maghrib = *computeWall(ctx, momentAt(baghdadUtc(2027, 3, 15, 12, 0))).maghribToday;
        for (const int minutes : {-kMaghribLookBeforeMinutes, kMaghribLookAfterMinutes}) {
            const common::UtcMs turn = common::plusMs(maghrib, minutes * common::kMsPerMinute);
            const WallComputation before = computeWall(ctx, momentAt(common::plusMs(turn, -700)));
            const WallComputation after = computeWall(ctx, momentAt(turn));
            QVERIFY(before.state.look != after.state.look);
            QVERIFY(before.nextChangeMs <= 700);
            QVERIFY(changedGroups(before.state, after.state) & kGroupLook);
        }
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 1, 3, 23, 0))).state.look != Look::Day);
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 1, 3, 10, 0))).state.look == Look::Mourning);
        QVERIFY(computeWall(ctx, momentAt(baghdadUtc(2027, 1, 3, 23, 0), time::kTimeWarningBeforeBuild)).state.look == Look::Day);
    }

    /// The bottom line says nothing twice.
    void theEventLineHasTheKindOnlyWhenTheTitleDoesNot() {
        EventLine e;
        e.today = true;
        e.kind = strings::eventKindShahadah();
        e.title = QStringLiteral("شهادة الإمام موسى الكاظم عليه السلام");
        QCOMPARE(eventLineText(e), e.title);
        QVERIFY(isMartyrdom(e));
        e.kind = strings::eventKindEid();
        e.title = QStringLiteral("يوم الغدير");
        QCOMPARE(eventLineText(e), QStringLiteral("عيد: يوم الغدير"));
        EventLine birth = e;   // "ولادة: مولد ..." would say it twice
        birth.kind = QStringLiteral("ولادة");
        birth.title = QStringLiteral("مولد أبي الفضل العباس عليه السلام");
        QCOMPARE(eventLineText(birth), birth.title);
        EventLine twice;   // a title whose second part begins with the first
        twice.daysLabel = daysLabel(33);
        twice.title = QStringLiteral("الأربعين — أربعين الإمام الحسين");
        QCOMPARE(eventLineText(twice), QStringLiteral("بعد ٣٣ يوماً: أربعين الإمام الحسين"));
        twice.title = QStringLiteral("ليلة القدر — ليلة الضربة");   // two different things: both stay
        QCOMPARE(eventLineText(twice), QStringLiteral("بعد ٣٣ يوماً: ليلة القدر — ليلة الضربة"));
        QVERIFY(!isMartyrdom(e));
        e.today = false;
        e.daysLabel = daysLabel(33);
        QCOMPARE(eventLineText(e), QStringLiteral("بعد ٣٣ يوماً: يوم الغدير"));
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
