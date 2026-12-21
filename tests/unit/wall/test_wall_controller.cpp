// WallController with a fake clock: the accelerated-clock test (a day and a bit crossing minute, prayer instants, maghrib and midnight,
// advanced only by the timer's own delay), the single timer, config changes, the theme occasion and the tracker schedule.
#include <QtTest>

#include <QSignalSpy>

#include <chrono>

#include "../slideshow/fake_paginator.h"
#include "appstate/app_state.h"
#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"
#include "theme/theme_controller.h"
#include "time/time_source.h"
#include "wall/wall_strings.h"
#include "wall/wall_controller.h"
#include "wall/wall_layout.h"
#include "wall/wall_format.h"
#include "wall_rig.h"

using namespace mithnah;
using namespace mithnah::wall;
using namespace walltest;

class TestWallController : public QObject {
    Q_OBJECT
private slots:
    /// A day and a bit with nothing but the timer's own delays: every wake-up shows a change, the minute changes at second 0, the next prayer
    /// turns at its instant, the Hijri date at maghrib (once), the Gregorian date at midnight (once).
    void acceleratedClockCrossesMinutePrayerMaghribAndMidnight() {
        const common::UtcMs start = baghdadUtc(2027, 3, 15, 14, 0, 0);
        Rig rig(start);
        auto c = rig.make();
        QSignalSpy spy(c.get(), &WallController::changed);
        c->start();
        QCOMPARE(spy.size(), 1);
        QCOMPARE(spy.takeFirst().at(0).toUInt(), ~0u);   // the first tick shows everything
        const WallComputation day0 = c->computation();
        const common::UtcMs maghrib = *day0.maghribToday;
        const common::UtcMs end = common::plusMs(start, 26 * 3600 * 1000LL);   // 14:00 -> 16:00 next day

        QString lastClock = c->state().clockTime, lastHijri = c->state().hijri, lastGreg = c->state().gregorian, lastNext = c->state().nextName;
        int minuteChanges = 0, hijriChanges = 0, gregChanges = 0, nextChanges = 0, noOps = 0, ticks = 0;
        QVector<common::UtcMs> nextTurnedAt, hijriTurnedAt, gregTurnedAt;
        std::vector<std::pair<qint64, QString>> countdownMismatch;
        const auto t0 = std::chrono::steady_clock::now();
        while (rig.clock.read().utc < end) {
            const qint64 armed = c->armedDelayMs();
            const qint64 expectedArm = std::min<qint64>(c->computation().nextChangeMs, 60000);
            QCOMPARE(armed, expectedArm);   // the timer is armed for exactly what the model says
            const common::UtcMs before = rig.clock.read().utc;
            const qint64 announcedNext = c->state().nextAtMs;
            advance(rig, *c);
            ++ticks;
            const WallState& s = c->state();
            QCOMPARE(c->tickCount(), ticks + 1);
            if (spy.isEmpty()) {
                ++noOps;
            } else {
                const unsigned g = spy.takeLast().at(0).toUInt();
                QVERIFY2(g != 0, "changed() with no group");
                spy.clear();
            }
            const common::UtcMs now = rig.clock.read().utc;
            QCOMPARE(now.ms - before.ms, armed);
            if (s.clockTime != lastClock) {
                ++minuteChanges;
                QCOMPARE(c->context().zone != nullptr, true);
                const common::CivilDateTime w = baghdad().wallAt(now);
                QVERIFY2(w.second == 0 && w.millisecond == 0, qPrintable(QStringLiteral("minute changed at %1:%2").arg(w.second).arg(w.millisecond)));
                lastClock = s.clockTime;
            }
            if (s.hijri != lastHijri) {
                ++hijriChanges;
                hijriTurnedAt.push_back(now);
                lastHijri = s.hijri;
            }
            if (s.gregorian != lastGreg) {
                ++gregChanges;
                gregTurnedAt.push_back(now);
                lastGreg = s.gregorian;
            }
            if (s.nextName != lastNext) {
                ++nextChanges;
                nextTurnedAt.push_back(now);
                QVERIFY2(now.ms >= announcedNext, "the next prayer turned before the instant the wall announced");
                QVERIFY2(now.ms - announcedNext < 1000, "the next prayer turned later than the instant the wall announced");
                lastNext = s.nextName;
            }
            // the countdown on screen always matches the model's own remaining time to the next prayer
            if (s.hasNext && s.countdown != QStringLiteral("بعد ") + countdownText(s.nextAtMs - now.ms)) countdownMismatch.push_back({now.ms, s.countdown});
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
        qInfo("accelerated day: %d ticks, %d no-op wake-ups, %d minute changes, %d next-prayer changes, %.1f ms total (%.3f ms/tick)", ticks, noOps,
              minuteChanges, nextChanges, ms, ms / ticks);

        QVERIFY2(countdownMismatch.empty(), qPrintable(QStringLiteral("%1 mismatching countdowns").arg(countdownMismatch.size())));
        QCOMPARE(noOps, 0);   // every wake-up shows something new: no polling
        QCOMPARE(minuteChanges, 26 * 60);
        // the Hijri text changes twice: at maghrib ("ليلة" and the new day) and at fajr (the word goes), never at midnight
        QCOMPARE(hijriChanges, 2);
        QCOMPARE(hijriTurnedAt.size(), 2);
        QCOMPARE(hijriTurnedAt[0].ms, maghrib.ms);   // at maghrib, to the millisecond
        Rig morning(baghdadUtc(2027, 3, 16, 12, 0, 0));
        auto mc = morning.make();
        mc->start();
        QVERIFY(mc->computation().schedule.fajr);
        QCOMPARE(hijriTurnedAt[1].ms, mc->computation().schedule.fajr->ms);   // at the next fajr, to the millisecond
        QCOMPARE(gregChanges, 1);
        QCOMPARE(gregTurnedAt[0].ms, baghdadUtc(2027, 3, 16, 0, 0, 0).ms);   // at local midnight, not at maghrib
        QVERIFY(nextChanges >= 4);   // maghrib, the night, fajr, sunrise ... over the 26 hours
        QVERIFY2(ms / ticks < 5.0, "a wake-up costs more than 5 ms");
    }

    /// Maghrib from both sides: the Hijri date is the old one at maghrib - 1 ms and the new one ("ليلة ...") at maghrib, and does not move again at midnight.
    void maghribAndMidnightFromEitherSide() {
        Rig probe(baghdadUtc(2027, 3, 15, 12, 0, 0));
        auto pc = probe.make();
        pc->start();
        const common::UtcMs maghrib = *pc->computation().maghribToday;

        Rig rig(common::plusMs(maghrib, -1500));
        auto c = rig.make();
        c->start();
        const QString before = c->state().hijri;
        int guard = 0;
        while (c->state().hijri == before && guard++ < 10) {
            QVERIFY(rig.clock.read().utc < maghrib);   // never changes early
            advance(rig, *c);
        }
        QCOMPARE(rig.clock.read().utc.ms, maghrib.ms);   // the first tick that shows the new date is exactly maghrib
        const QString after = c->state().hijri;
        // from here to past midnight the Hijri date does not move again
        int ticks = 0;
        while (rig.clock.read().utc < baghdadUtc(2027, 3, 16, 1, 0, 0)) {
            advance(rig, *c);
            ++ticks;
            QCOMPARE(c->state().hijri, after);
        }
        QVERIFY(ticks > 100);
        QCOMPARE(c->state().gregorian, gregorianText(common::CivilDate{2027, 3, 16}));
    }

    void secondsAreCountedDownOnlyInTheLastHour() {
        const common::UtcMs t = baghdadUtc(2027, 3, 15, 8, 0, 10);
        Rig rig(t);
        auto c = rig.make();
        c->start();
        QCOMPARE(c->armedDelayMs(), qint64(50000));   // the next minute: nothing counts seconds in the morning
        const qint64 nextAt = c->state().nextAtMs;
        rig.clock.setUtc(common::UtcMs{nextAt - 3600000 - 30000});
        c->tick();
        QVERIFY(c->armedDelayMs() <= 30000);
        rig.clock.setUtc(common::UtcMs{nextAt - 600000 - 250});
        c->tick();
        QCOMPARE(c->armedDelayMs(), qint64(250 + 0));   // a second boundary or the next minute: the nearest
        QVERIFY(c->armedDelayMs() <= 1000);
    }

    void changesCarryTheirGroups() {
        Rig rig(baghdadUtc(2027, 3, 15, 8, 0, 0));
        auto c = rig.make();
        QSignalSpy spy(c.get(), &WallController::changed);
        c->start();
        spy.clear();
        // the countdown's minute turns at the prayer's seconds, not at the clock's: take wake-ups until the clock minute turns
        const QString clockBefore = c->state().clockTime;
        unsigned g = 0, all = 0;
        for (int i = 0; i < 4 && c->state().clockTime == clockBefore; ++i) {
            spy.clear();
            advance(rig, *c);
            QCOMPARE(spy.size(), 1);
            g = spy.takeFirst().at(0).toUInt();
            all |= g;
        }
        QVERIFY(c->state().clockTime != clockBefore);
        QVERIFY(g & kGroupClock);
        QVERIFY(!(all & kGroupMasthead));
        QVERIFY(!(all & kGroupRow));
        QVERIFY(!(all & kGroupDates));
    }

    void configChangesApplyAtOnce() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        QSignalSpy spy(c.get(), &WallController::changed);
        QSignalSpy applied(c.get(), &WallController::configApplied);
        c->start();
        spy.clear();
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.mosqueName = QStringLiteral("مسجد جديد"); }).ok());
        QCOMPARE(c->state().mosqueName, QStringLiteral("مسجد جديد"));
        QCOMPARE(applied.size(), 1);
        QVERIFY(!spy.isEmpty());
        QVERIFY(spy.last().at(0).toUInt() & kGroupMasthead);

        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.clockFormat = QStringLiteral("24"); }).ok());
        QCOMPARE(c->state().clockTime, QStringLiteral("١٠:٠٠"));
        QVERIFY(c->state().clockSuffix.isEmpty());

        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.calendar = QStringLiteral("umm-al-qura"); }).ok());
        QVERIFY(!c->state().hijri.isEmpty());
        QVERIFY(c->context().calendar != nullptr);

        // the timer was re-armed from the new state
        QVERIFY(c->armedDelayMs() >= 1);
    }

    /// The OS clock's own fields are the local time (the mosque's PC shows the right time); the zone translates them. A zone whose offset
    /// disagrees with the OS's is a warning, never a silent shift of the clock.
    void aZoneChangeKeepsTheOsFieldsAndWarnsAboutTheOffset() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));   // OS offset +3 h
        auto c = rig.make();
        c->start();
        QCOMPARE(c->state().timeWarning, TimeWarning::None);
        QCOMPARE(c->state().clockTime, QStringLiteral("١٠:٠٠"));
        const qint64 utcBefore = c->state().utcMs;
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("America/New_York"); }).ok());
        QCOMPARE(c->state().clockTime, QStringLiteral("١٠:٠٠"));
        QCOMPARE(c->state().timeWarning, TimeWarning::ZoneOffset);
        QVERIFY(c->state().utcMs != utcBefore);   // 10:00 in New York is another instant
        QCOMPARE(c->state().utcMs - utcBefore, qint64(7) * 3600 * 1000);
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("Asia/Baghdad"); }).ok());
        // back in the OS's own zone the offset agrees again; the instant went back 7 h, but the reading under the mismatch left no stamp behind
        // (M-G5 Phase 1), so the right time is not called old
        QCOMPARE(c->state().timeWarning, TimeWarning::None);
        QCOMPARE(c->state().utcMs, utcBefore);
    }

    /// Ruling 84: the restore warning is an input of the wall. Off at first; setting it changes the masthead rows (and only those groups)
    /// at once, setting the same value again does nothing, and it survives a config change.
    void theRestoreWarningIsAnInputOfTheWall() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        std::vector<unsigned> groups;
        connect(c.get(), &WallController::changed, this, [&](unsigned g) { groups.push_back(g); });
        c->start();
        QVERIFY(!c->state().restoreWarning);
        QVERIFY(!c->restoreWarning());
        groups.clear();
        const int ticks = c->tickCount();
        c->setRestoreWarning(false);   // no change: no work
        QCOMPARE(c->tickCount(), ticks);
        QVERIFY(groups.empty());
        c->setRestoreWarning(true);
        QVERIFY(c->state().restoreWarning);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);   // only the rows at the top are repainted
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.mosqueName = QStringLiteral("مسجد آخر"); }).ok());
        QVERIFY(c->state().restoreWarning);   // a config change does not clear it: only the caller does
        groups.clear();
        c->setRestoreWarning(false);
        QVERIFY(!c->state().restoreWarning);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
    }

    /// Ruling 110: "restore incomplete" is its own input, in the same row as the restore warning. Off at first; on/off repaints only the masthead
    /// rows; the same value does nothing; both on is one row (the layout input is the same) whose text is the incomplete one.
    void theRestoreIncompleteNoticeIsAnInputOfTheWall() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        std::vector<unsigned> groups;
        connect(c.get(), &WallController::changed, this, [&](unsigned g) { groups.push_back(g); });
        c->start();
        QVERIFY(!c->state().restoreIncomplete);
        QVERIFY(!c->restoreIncomplete());
        groups.clear();
        const int ticks = c->tickCount();
        c->setRestoreIncomplete(false);   // no change: no work
        QCOMPARE(c->tickCount(), ticks);
        QVERIFY(groups.empty());
        const LayoutInput none = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY(!none.restoreWarning);
        c->setRestoreIncomplete(true);
        QVERIFY(c->state().restoreIncomplete);
        QVERIFY(!c->state().restoreWarning);   // independent of the other flag
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
        const LayoutInput one = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY2(one.restoreWarning && one.restoreIncomplete, "it takes the shared notice row");
        // the older-backup warning joins: still one row, and only the text decides (the incomplete one wins)
        groups.clear();
        c->setRestoreWarning(true);
        const LayoutInput both = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY(both.restoreWarning && both.restoreIncomplete);
        QVERIFY(computeLayout(both).restoreWarning == computeLayout(one).restoreWarning);
        // the restore is run again: the marker is gone, the older-backup warning is shown as before
        groups.clear();
        c->setRestoreIncomplete(false);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
        QVERIFY(c->state().restoreWarning && !c->state().restoreIncomplete);
        QVERIFY(!layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false).restoreIncomplete);
    }

    /// UX-B6 (ruling 817): the unreadable security file is an input of the wall. Off at first; a change repaints the masthead rows only; the same value does nothing;
    /// it takes the shared notice row (never a second one), is second in the order (an unfinished restore wins it, it wins the older-backup warning and the update's
    /// note), and a time warning neither hides it nor is hidden by it.
    void theSecurityFileRowIsAnInputOfTheWall() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        std::vector<unsigned> groups;
        connect(c.get(), &WallController::changed, this, [&](unsigned g) { groups.push_back(g); });
        c->start();
        QVERIFY(!c->state().securityFile && !c->securityFile());
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::None);
        QVERIFY(!layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false).securityFile);
        groups.clear();
        const int ticks = c->tickCount();
        c->setSecurityFile(false);   // no change: no work
        QCOMPARE(c->tickCount(), ticks);
        QVERIFY(groups.empty());
        c->setSecurityFile(true);
        QVERIFY(c->state().securityFile && c->securityFile());
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::SecurityFile);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
        const LayoutInput one = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY2(one.securityFile && !one.restoreWarning && !one.updateNotice, "its own flag, in the row of the restore warning");
        const QRectF row = computeLayout(one).restoreWarning;
        QVERIFY(!row.isEmpty());
        // the order: restore incomplete, security file, older backup, rolled back, updated
        c->setUpdateNote(UpdateNote::RolledBack);
        QVERIFY2(noticeRowFor(c->state()) == NoticeRow::SecurityFile, "it wins the note of the update");
        c->setRestoreWarning(true);
        QVERIFY2(noticeRowFor(c->state()) == NoticeRow::SecurityFile, "and the older-backup warning");
        c->setRestoreIncomplete(true);
        QVERIFY2(noticeRowFor(c->state()) == NoticeRow::RestoreIncomplete, "an unfinished restore wins it");
        QVERIFY(computeLayout(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false)).restoreWarning == row);   // always the one row
        c->setRestoreIncomplete(false);
        c->setSecurityFile(false);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RestoreWarning);
        c->setRestoreWarning(false);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RolledBack);
        groups.clear();
        c->setSecurityFile(true);
        QCOMPARE(int(groups.size()), 1);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::SecurityFile);
        c->setSecurityFile(false);   // the store reads again: the row is gone, the note is still there
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RolledBack);
    }

    /// UX-B6: with a time warning the time row keeps its place and the security row is drawn with it (both fit: test_wall_readable); the update's note is the one
    /// that waits. A config change does not clear it.
    void theSecurityFileRowIsDrawnWithATimeWarning() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));   // OS offset +3 h
        auto c = rig.make();
        c->start();
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("America/New_York"); }).ok());   // Windows' zone is not the mosque's
        QCOMPARE(c->state().timeWarning, TimeWarning::ZoneOffset);
        c->setUpdateNote(UpdateNote::Updated);
        QVERIFY2(c->state().updateNote == UpdateNote::None, "the note waits for a calm wall (D8)");
        c->setSecurityFile(true);
        QVERIFY(c->state().securityFile);
        const LayoutInput in = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY(in.timeWarning && in.securityFile);
        const WallLayout L = computeLayout(in);
        QVERIFY2(!L.timeWarning.isEmpty() && !L.restoreWarning.isEmpty(), "both rows");
        QVERIFY2(L.restoreWarning.bottom() <= L.timeWarning.top() || L.timeWarning.bottom() <= L.restoreWarning.top(), "and they do not overlap");
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.mosqueName = QStringLiteral("مسجد آخر"); }).ok());
        QVERIFY(c->state().securityFile);
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("Asia/Baghdad"); }).ok());   // the zone is right again: the note comes, the row stays
        QVERIFY(c->state().securityFile && c->state().updateNote == UpdateNote::Updated);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::SecurityFile);
    }

    /// D8 (ruling 569): the note of the last update is an input of the wall. Off at first; setting it repaints the masthead rows only; the same value
    /// does nothing; it survives a config change; it takes the shared notice row (never a second one) and both restore warnings win it, in their order.
    void theLastUpdateNoteIsAnInputOfTheWall() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        std::vector<unsigned> groups;
        connect(c.get(), &WallController::changed, this, [&](unsigned g) { groups.push_back(g); });
        c->start();
        QVERIFY(c->state().updateNote == UpdateNote::None);
        QVERIFY(c->updateNote() == UpdateNote::None);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::None);
        const LayoutInput none = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY(!none.updateNotice);
        QVERIFY(computeLayout(none).restoreWarning.isEmpty());   // a wall that never updated: no row, nothing moved
        groups.clear();
        const int ticks = c->tickCount();
        c->setUpdateNote(UpdateNote::None);   // no change: no work
        QCOMPARE(c->tickCount(), ticks);
        QVERIFY(groups.empty());
        c->setUpdateNote(UpdateNote::Updated);
        QVERIFY(c->state().updateNote == UpdateNote::Updated);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::Updated);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);   // only the rows at the top are repainted
        const LayoutInput one = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY2(one.updateNotice && !one.restoreWarning, "its own flag, in the row of the restore warning");
        QVERIFY(!computeLayout(one).restoreWarning.isEmpty());
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.mosqueName = QStringLiteral("مسجد آخر"); }).ok());
        QVERIFY(c->state().updateNote == UpdateNote::Updated);   // a config change does not clear it: only the caller does
        groups.clear();
        c->setUpdateNote(UpdateNote::RolledBack);   // a newer event replaces it
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RolledBack);
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
        // the restore warnings win the row; the row is the same one, at the same place
        const QRectF row = computeLayout(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false)).restoreWarning;
        c->setRestoreWarning(true);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RestoreWarning);
        QVERIFY(computeLayout(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false)).restoreWarning == row);
        c->setRestoreIncomplete(true);
        QVERIFY(noticeRowFor(c->state()) == NoticeRow::RestoreIncomplete);
        QVERIFY(computeLayout(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false)).restoreWarning == row);
        c->setRestoreIncomplete(false);
        c->setRestoreWarning(false);
        QVERIFY2(noticeRowFor(c->state()) == NoticeRow::RolledBack, "the note is still there when the restore warnings end");
        groups.clear();
        c->setUpdateNote(UpdateNote::None);   // the day is over
        QCOMPARE(int(groups.size()), 1);
        QCOMPARE(groups[0], kGroupMasthead);
        QVERIFY(computeLayout(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false)).restoreWarning.isEmpty());
    }

    /// D8: a warning about the time wins over the note and is not disturbed by it: nothing changes on the screen while Windows' zone is not the mosque's, and
    /// the note is there again once it is. Whoever sets the note need not know.
    void theLastUpdateNoteWaitsForAClockWarning() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));   // OS offset +3 h
        auto c = rig.make();
        std::vector<unsigned> groups;
        connect(c.get(), &WallController::changed, this, [&](unsigned g) { groups.push_back(g); });
        c->start();
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("America/New_York"); }).ok());
        QCOMPARE(c->state().timeWarning, TimeWarning::ZoneOffset);
        groups.clear();
        c->setUpdateNote(UpdateNote::RolledBack);
        QVERIFY(c->updateNote() == UpdateNote::RolledBack);   // kept
        QVERIFY(c->state().updateNote == UpdateNote::None);   // not shown
        QVERIFY(groups.empty());                               // and nothing repaints
        const LayoutInput in = layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false);
        QVERIFY(!in.updateNotice);
        QVERIFY(in.timeWarning);
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("Asia/Baghdad"); }).ok());   // the zone is right again
        QCOMPARE(c->state().timeWarning, TimeWarning::None);
        QVERIFY(c->state().updateNote == UpdateNote::RolledBack);
        QVERIFY(layoutInputFor(c->state(), QSize(1280, 720), 1.25, false, false).updateNotice);
    }

    void aClockBeforeTheBuildIsAWarning() {
        Rig rig(common::UtcMs{1577836800000LL + 10 * 3600 * 1000LL}, 10800);   // 2020-01-01: a dead CMOS battery
        auto c = rig.make();
        c->start();
        QCOMPARE(c->state().timeWarning, TimeWarning::ClockUnset);
    }

    void withoutZoneDataTheOsClockIsUsedAndTheWallSaysSo() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        WallControllerOptions o;
        o.osClock = &rig.clock;
        o.config = &rig.store;
        o.data = WallData();   // no tz dir, no regions, no events
        o.theme = &rig.theme;
        o.state = &rig.state;
        WallController c(std::move(o));
        c.start();
        QCOMPARE(c.state().clockTime, QStringLiteral("١٠:٠٠"));   // the OS offset's fields
        QCOMPARE(c.state().timeWarning, TimeWarning::NoTimeSource);   // ruling 105: never silently: the broken install is said on the wall
        QVERIFY(c.context().zone == nullptr);
        QVERIFY(c.armedDelayMs() >= 1);
    }

    /// Ruling 105's wall without zone rules, then the settings name a zone that exists: the source comes from the maker, so everybody who asks
    /// the host gets the same one, and the wall never makes a second one beside it.
    void aLateTimeSourceComesFromTheMaker() {
        config::Config cfg = najafConfig();
        cfg.zone = QStringLiteral("Asia/Nowhere");
        Rig rig(common::UtcMs{1577836800000LL + 10 * 3600 * 1000LL}, 10800, cfg);   // 2020: before the build
        time::MemoryTimeStore store;
        std::unique_ptr<time::TimeSource> shared;
        bool refuse = false;
        WallControllerOptions o;
        o.osClock = &rig.clock;
        o.config = &rig.store;
        o.data = data();
        o.theme = &rig.theme;
        o.state = &rig.state;
        o.makeTimeSource = [&](const QString& zone) -> time::TimeSource* {
            auto rules = time::loadZone(data().tzDir, zone);
            if (refuse || !rules.ok()) return nullptr;
            shared = std::make_unique<time::TimeSource>(rig.clock, std::move(rules.value()), common::UtcMs{1767225600000LL}, store);
            return shared.get();
        };
        WallController c(std::move(o));
        c.start();
        QVERIFY(!shared);
        QCOMPARE(c.state().timeWarning, TimeWarning::NoTimeSource);
        refuse = true;   // the maker could not read the rules: the wall goes on saying so and makes none of its own
        QVERIFY(rig.store.update([](config::Config& x) { x.zone = QStringLiteral("Asia/Baghdad"); }).ok());
        QCOMPARE(c.state().timeWarning, TimeWarning::NoTimeSource);
        refuse = false;
        QVERIFY(rig.store.update([](config::Config& x) { x.mosqueName = QStringLiteral("مسجد"); }).ok());   // any later change asks again
        QVERIFY(shared);
        QCOMPARE(c.context().zone, &shared->zone());
        QCOMPARE(c.state().timeWarning, TimeWarning::ClockUnset);
    }

    void aSharedTimeSourceIsUsedAndFollowsTheConfigZone() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        time::MemoryTimeStore store;
        time::TimeSource shared(rig.clock, baghdad(), common::UtcMs{1767225600000LL}, store);
        auto c = rig.make(&shared);
        c->start();
        QCOMPARE(c->state().clockTime, QStringLiteral("١٠:٠٠"));
        QCOMPARE(c->context().zone, &shared.zone());
        QVERIFY(rig.store.update([](config::Config& cfg) { cfg.zone = QStringLiteral("America/New_York"); }).ok());
        QCOMPARE(QString::fromStdString(shared.zone().name()), QStringLiteral("America/New_York"));
        QCOMPARE(c->state().timeWarning, TimeWarning::ZoneOffset);
    }

    /// Item 70 through the controller (M-J plan 2.8, Phase 2): the reading's `tied` reaches the model, so a phone's time under a zone warning is
    /// counted down to, with the warning row up; the same wall without the phone's time is not.
    void aPhoneTimeUnderAZoneWarningIsCountedDownOnTheWall() {
        for (const bool phone : {true, false}) {
            Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
            time::MemoryTimeStore store;
            time::TimeSource shared(rig.clock, baghdad(), common::UtcMs{1767225600000LL}, store);
            if (phone) QVERIFY(shared.confirmProposal(shared.proposeFromPhone(baghdadUtc(2027, 3, 15, 10, 30, 0)).id).ok());
            rig.clock.setOsOffsetSeconds(14400);   // Windows' zone is not the mosque's
            auto c = rig.make(&shared);
            c->start();
            QCOMPARE(c->state().timeWarning, TimeWarning::ZoneOffset);
            QCOMPARE(c->state().countdown == strings::timeUnconfirmed(), !phone);
        }
    }

    void theThemeFollowsTheDayAtMaghrib() {
        // 2027-01-12 is a birthday (wiladah) by the Hijri date that turns at maghrib: the occasion is already on the evening before
        Rig rig(baghdadUtc(2027, 1, 12, 10, 0, 0));
        auto c = rig.make();
        c->start();
        QVERIFY(rig.theme.occasion() == theme::Occasion::Wiladah);
        QVERIFY(c->state().autoOccasion == theme::Occasion::Wiladah);
        rig.clock.setUtc(baghdadUtc(2027, 3, 15, 10, 0, 0));
        c->tick();
        QVERIFY(rig.theme.occasion() == theme::Occasion::Normal);
        rig.clock.setUtc(baghdadUtc(2027, 3, 9, 10, 0, 0));
        c->tick();
        QVERIFY(rig.theme.occasion() == theme::Occasion::Eid);
    }

    void theTrackerGetsTheDaysSchedule() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));   // a Monday: after fajr, before dhuhr
        auto c = rig.make();
        c->start();
        QVERIFY(rig.state.trackerOpen().accepted());
        QVERIFY(rig.state.snapshot().tracker.prayer == tracker::Prayer::Fajr);
        QVERIFY(rig.state.trackerClose().accepted());
        rig.clock.setUtc(common::plusMs(*c->computation().maghribToday, 60000));   // a minute after maghrib
        c->tick();
        QVERIFY(rig.state.trackerOpen().accepted());
        QVERIFY(rig.state.snapshot().tracker.prayer == tracker::Prayer::Maghrib);
        QVERIFY(rig.state.trackerClose().accepted());
        rig.clock.setUtc(baghdadUtc(2027, 3, 19, 13, 30, 0));   // a Friday after the noon prayer
        c->tick();
        QVERIFY(rig.state.trackerOpen().accepted());
        QVERIFY(rig.state.snapshot().tracker.prayer == tracker::Prayer::Jumuah);
    }

    /// The wall never publishes a dashboard itself (the remote server owns dashboardChanged).
    void theWallDoesNotPublishTheDashboard() {
        Rig rig(baghdadUtc(2027, 3, 15, 10, 0, 0));
        auto c = rig.make();
        const qint64 rev = rig.state.snapshot().rev;
        c->start();
        advance(rig, *c);
        QCOMPARE(rig.state.snapshot().rev, rev);
    }
};

QTEST_GUILESS_MAIN(TestWallController)
#include "test_wall_controller.moc"
