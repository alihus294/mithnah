// AppState: one rev counter per epoch, per-topic last-change revs (ifRev), no broadcast and no rev bump on a no-op, the command
// results the server maps onto protocol replies, tracker prayer choice from the injected clock, dashboard fingerprints.
#include <QtTest>

#include <QRegularExpression>
#include <QSignalSpy>

#include "appstate/app_state.h"
#include "common/clock.h"
#include "../slideshow/fake_paginator.h"

using namespace mithnah;
using namespace mithnah::appstate;
using slideshowtest::LinePaginator;
using slideshowtest::makeDeck;
using tracker::Prayer;

namespace {

constexpr std::int64_t kH = common::kMsPerHour;
const std::int64_t kDay0 = 20000LL * common::kMsPerDay;  // an arbitrary day, 00:00 "local"

common::UtcMs at(int day, int hour, int minute = 0) {
    return common::UtcMs{kDay0 + day * common::kMsPerDay + hour * kH + minute * common::kMsPerMinute};
}

tracker::PrayerSchedule schedule(bool friday) {
    tracker::PrayerSchedule s;
    s.yesterdayIsha = at(-1, 19, 30);
    s.fajr = at(0, 5);
    s.dhuhr = at(0, 12);
    s.asr = at(0, 15, 30);
    s.maghrib = at(0, 18);
    s.isha = at(0, 19, 30);
    s.todayIsFriday = friday;
    return s;
}

struct Fx {
    LinePaginator pager{2};
    common::FakeClock clock{at(0, 9)};
    AppState state{pager, clock, QStringLiteral("0123456789abcdef")};
    QSignalSpy spy{&state, &AppState::changed};
    Fx() {}
    void openDeck(int lines = 8) { QVERIFY(state.openDeck(makeDeck(QStringLiteral("kumayl"), lines)).applied()); }
};

}  // namespace

class TestAppState : public QObject {
    Q_OBJECT
private slots:
    // --- epoch and counters -----------------------------------------------------------------------------------------------------------
    void epochIsRandomHexAndInjectable() {
        LinePaginator p;
        common::FakeClock c;
        static const QRegularExpression re(QStringLiteral("^[a-f0-9]{16}$"));
        AppState a(p, c);
        AppState b(p, c);
        QVERIFY(re.match(a.epoch()).hasMatch());
        QVERIFY(re.match(b.epoch()).hasMatch());
        QVERIFY(a.epoch() != b.epoch());  // a restart is a new epoch
        AppState fixed(p, c, QStringLiteral("9f1c2a7b3e4d5f60"));
        QCOMPARE(fixed.epoch(), QStringLiteral("9f1c2a7b3e4d5f60"));
    }

    void startsAtRevZero() {
        Fx f;
        QCOMPARE(f.state.rev(), qint64(0));
        for (Topic t : {Topic::Dashboard, Topic::Slideshow, Topic::Tracker}) QCOMPARE(f.state.topicRev(t), qint64(0));
        const AppSnapshot s = f.state.snapshot();
        QCOMPARE(s.epoch, QStringLiteral("0123456789abcdef"));
        QCOMPARE(s.rev, qint64(0));
        QVERIFY(!s.slideshow.active);
        QVERIFY(!s.tracker.open);
        QCOMPARE(f.spy.count(), 0);
    }

    void topicNames() {
        QCOMPARE(QString::fromLatin1(topicName(Topic::Dashboard)), QStringLiteral("dashboard"));
        QCOMPARE(QString::fromLatin1(topicName(Topic::Slideshow)), QStringLiteral("slideshow"));
        QCOMPARE(QString::fromLatin1(topicName(Topic::Tracker)), QStringLiteral("tracker"));
    }

    // --- one counter, per-topic last change -------------------------------------------------------------------------------------------
    void oneCounterAcrossTopics() {
        Fx f;
        // the README example: dashboard 1, slideshow 2, dashboard 3 -> the phone gets 3 then 2 and applies both
        QCOMPARE(f.state.dashboardChanged("a").rev, qint64(1));
        f.openDeck();
        QCOMPARE(f.state.rev(), qint64(2));
        QCOMPARE(f.state.dashboardChanged("b").rev, qint64(3));
        QCOMPARE(f.state.topicRev(Topic::Dashboard), qint64(3));
        QCOMPARE(f.state.topicRev(Topic::Slideshow), qint64(2));
        QCOMPARE(f.state.topicRev(Topic::Tracker), qint64(0));
        QCOMPARE(f.state.trackerOpen().rev, qint64(4));
        QCOMPARE(f.state.slideshowNext().rev, qint64(5));
        QCOMPARE(f.state.topicRev(Topic::Tracker), qint64(4));
        QCOMPARE(f.state.topicRev(Topic::Slideshow), qint64(5));
        QCOMPARE(f.state.rev(), qint64(5));
        // every signal: (topic, rev) with unique, increasing revs
        QCOMPARE(f.spy.count(), 5);
        qint64 last = 0;
        const int topics[] = {0, 1, 0, 2, 1};
        for (int i = 0; i < 5; ++i) {
            QCOMPARE(f.spy.at(i).at(0).toInt(), topics[i]);
            const qint64 r = f.spy.at(i).at(1).toLongLong();
            QVERIFY(r == last + 1);
            last = r;
        }
        const AppSnapshot s = f.state.snapshot();
        QCOMPARE(s.rev, qint64(5));
        QCOMPARE(s.topicRevs[0], qint64(3));
        QCOMPARE(s.topicRevs[1], qint64(5));
        QCOMPARE(s.topicRevs[2], qint64(4));
    }

    void signalIsEmittedAfterTheStateIsUpdated() {
        Fx f;
        qint64 seenRev = -1;
        int seenPage = -1;
        QObject::connect(&f.state, &AppState::changed, [&](int, qint64 rev) {
            seenRev = f.state.rev();
            seenPage = f.state.slideshow().page();
            QCOMPARE(rev, f.state.rev());
        });
        f.openDeck();
        QCOMPARE(seenRev, qint64(1));
        f.state.slideshowNext();
        QCOMPARE(seenPage, 1);
        QCOMPARE(seenRev, qint64(2));
    }

    void twoObserversSeeTheSameSequence() {
        Fx f;  // "wall" and "server"
        QSignalSpy wall(&f.state, &AppState::changed);
        QSignalSpy server(&f.state, &AppState::changed);
        f.openDeck();
        f.state.slideshowNext();
        f.state.trackerOpen();
        f.state.slideshowBlank(true);
        QCOMPARE(wall.count(), 4);
        QCOMPARE(server.count(), 4);
        for (int i = 0; i < 4; ++i) QCOMPARE(wall.at(i), server.at(i));
    }

    void reentrantCommandFromAnObserverKeepsNumbering() {
        Fx f;
        bool done = false;
        QObject::connect(&f.state, &AppState::changed, [&](int topic, qint64) {
            if (topic == int(Topic::Slideshow) && !done) {
                done = true;
                f.state.trackerOpen();  // an observer reacting with another command
            }
        });
        f.openDeck();
        QCOMPARE(f.state.rev(), qint64(2));
        QCOMPARE(f.state.topicRev(Topic::Slideshow), qint64(1));
        QCOMPARE(f.state.topicRev(Topic::Tracker), qint64(2));
        QCOMPARE(f.spy.count(), 2);
        QCOMPARE(f.spy.at(0).at(1).toLongLong(), qint64(1));
        QCOMPARE(f.spy.at(1).at(1).toLongLong(), qint64(2));
    }

    // --- no broadcast on a no-op ------------------------------------------------------------------------------------------------------
    void slideshowNoOpsDoNotBroadcast() {
        Fx f;
        f.openDeck();  // 1 title + 4 pages = 5 pages
        const qint64 rev = f.state.rev();
        const int nSignals = f.spy.count();
        auto noop = [&](const CommandResult& r, const char* what) {
            QVERIFY2(r.outcome == Outcome::NoChange, what);
            QVERIFY2(r.accepted() && !r.applied(), what);
            QCOMPARE(r.rev, rev);
            QCOMPARE(f.state.rev(), rev);
            QCOMPARE(f.spy.count(), nSignals);
        };
        noop(f.state.slideshowPrev(), "prev at first page");
        noop(f.state.slideshowFirst(), "first at first page");
        noop(f.state.slideshowGoto(0), "goto current page");
        noop(f.state.slideshowGoto(-5), "goto negative (clamped to the current page)");
        noop(f.state.slideshowBlank(false), "blank off when off");
        QVERIFY(f.state.slideshowLast().applied());
        const qint64 rev2 = f.state.rev();
        const int nSignals2 = f.spy.count();
        QCOMPARE(f.state.slideshowNext().outcome, Outcome::NoChange);   // NEXT at the last page
        QCOMPARE(f.state.slideshowLast().outcome, Outcome::NoChange);
        QCOMPARE(f.state.slideshowGoto(999).outcome, Outcome::NoChange);
        QCOMPARE(f.state.rev(), rev2);
        QCOMPARE(f.spy.count(), nSignals2);
        QVERIFY(f.state.slideshowBlank(true).applied());
        QCOMPARE(f.state.slideshowBlank(true).outcome, Outcome::NoChange);  // explicit to the value it has
        // reopening the very same deck
        QVERIFY(f.state.openDeck(makeDeck(QStringLiteral("kumayl"), 8), 0).applied());  // it was on the last page, blanked: a change
        const qint64 rev3 = f.state.rev();
        QCOMPARE(f.state.openDeck(makeDeck(QStringLiteral("kumayl"), 8), 0).outcome, Outcome::NoChange);
        QCOMPARE(f.state.rev(), rev3);
    }

    void navigationWhileBlankedIsAChangeEvenWhenThePageStays() {
        Fx f;
        f.openDeck();
        f.state.slideshowLast();
        f.state.slideshowBlank(true);
        const CommandResult r = f.state.slideshowNext();
        QVERIFY(r.applied());  // blank cleared: a change, a broadcast
        QVERIFY(!f.state.slideshow().blanked());
        QCOMPARE(f.state.slideshowNext().outcome, Outcome::NoChange);
    }

    void trackerNoOpsDoNotBroadcast() {
        Fx f;
        QVERIFY(f.state.trackerOpen().applied());
        const qint64 rev = f.state.rev();
        const int n = f.spy.count();
        QCOMPARE(f.state.trackerPrev().outcome, Outcome::NoChange);     // at rakah 1
        QCOMPARE(f.state.trackerReset().outcome, Outcome::NoChange);    // already there
        QCOMPARE(f.state.trackerOpen().outcome, Outcome::NoChange);     // already open
        QCOMPARE(f.state.trackerSetRakahs(f.state.tracker().snapshot().rakahs).outcome, Outcome::NoChange);
        QCOMPARE(f.state.trackerSetDisplayOnly(false).outcome, Outcome::NoChange);
        QCOMPARE(f.state.trackerLast().outcome, Outcome::Applied);
        const qint64 rev2 = f.state.rev();
        const int n2 = f.spy.count();
        QCOMPARE(f.state.trackerNext().outcome, Outcome::NoChange);     // after the tasbih
        QCOMPARE(f.state.trackerLast().outcome, Outcome::NoChange);
        QCOMPARE(f.state.rev(), rev2);
        QCOMPARE(f.spy.count(), n2);
        QVERIFY(rev < rev2 && n < n2);
        QVERIFY(f.state.trackerSetDisplayOnly(true).applied());
        QCOMPARE(f.state.trackerNext().outcome, Outcome::NoChange);     // display-only: steps locked
        QCOMPARE(f.state.trackerPrev().outcome, Outcome::NoChange);
    }

    void dashboardFingerprint() {
        Fx f;
        QVERIFY(f.state.dashboardChanged("v1").applied());
        QCOMPARE(f.state.dashboardChanged("v1").outcome, Outcome::NoChange);
        QCOMPARE(f.state.dashboardChanged("v1").outcome, Outcome::NoChange);
        QCOMPARE(f.spy.count(), 1);
        QVERIFY(f.state.dashboardChanged("v2").applied());
        QVERIFY(f.state.dashboardChanged("v1").applied());  // back to an earlier value is still a change
        QCOMPARE(f.state.topicRev(Topic::Dashboard), qint64(3));
        QVERIFY(f.state.dashboardChanged(QByteArray()).applied());  // empty fingerprint is a value too
        QCOMPARE(f.state.dashboardChanged(QByteArray()).outcome, Outcome::NoChange);
    }

    // --- preconditions, conflicts, rejections -----------------------------------------------------------------------------------------
    void noDeckAndTrackerClosed() {
        Fx f;
        for (const CommandResult& r : {f.state.slideshowNext(), f.state.slideshowPrev(), f.state.slideshowFirst(), f.state.slideshowLast(),
                                       f.state.slideshowGoto(2), f.state.slideshowBlank(), f.state.slideshowBlank(true),
                                       f.state.slideshowClose(), f.state.repaginateSlideshow()}) {
            QCOMPARE(r.outcome, Outcome::NoDeck);
            QVERIFY(!r.accepted());
            QCOMPARE(r.rev, qint64(0));
        }
        for (const CommandResult& r : {f.state.trackerClose(), f.state.trackerNext(), f.state.trackerPrev(), f.state.trackerReset(),
                                       f.state.trackerLast(), f.state.trackerSetDisplayOnly(true)}) {
            QCOMPARE(r.outcome, Outcome::TrackerClosed);
        }
        QCOMPARE(f.spy.count(), 0);
        QCOMPARE(f.state.rev(), qint64(0));
        // setRakahs works while closed
        QVERIFY(f.state.trackerSetRakahs(3).applied());
        QVERIFY(!f.state.tracker().isOpen());
        QCOMPARE(f.state.tracker().snapshot().rakahs, 3);
    }

    void ifRevConflictsAreCheckedPerTopic() {
        Fx f;
        f.openDeck();                                   // slideshow rev 1
        QVERIFY(f.state.trackerOpen().applied());       // tracker rev 2
        QVERIFY(f.state.dashboardChanged("x").applied());  // dashboard rev 3
        // the phone last saw slideshow rev 1: the slideshow has not changed since, other topics do not matter
        const CommandResult ok = f.state.slideshowNext(1);
        QVERIFY(ok.applied());
        QCOMPARE(ok.rev, qint64(4));
        // the phone still believes rev 1: the slideshow changed at 4 -> conflict, nothing executed
        const CommandResult c = f.state.slideshowNext(1);
        QCOMPARE(c.outcome, Outcome::Conflict);
        QCOMPARE(c.currentRev, qint64(4));
        QCOMPARE(c.rev, qint64(4));
        QCOMPARE(f.state.slideshow().page(), 1);
        QCOMPARE(f.state.rev(), qint64(4));
        // equal to the topic's last change is fresh
        QVERIFY(f.state.slideshowNext(4).applied());
        // a newer ifRev than the topic has is fine
        QVERIFY(f.state.slideshowNext(1000).applied());
        // tracker: ifRev 1 is older than its change at 2
        QCOMPARE(f.state.trackerNext(1).outcome, Outcome::Conflict);
        QCOMPARE(f.state.trackerNext(1).currentRev, qint64(2));
        QVERIFY(f.state.trackerNext(2).applied());
        QCOMPARE(f.state.trackerClose(2).outcome, Outcome::Conflict);
        QCOMPARE(f.state.trackerClose(f.state.topicRev(Topic::Tracker)).outcome, Outcome::Applied);
    }

    void everySlideshowCommandHonoursIfRev() {
        Fx f;
        f.openDeck();
        f.state.slideshowNext();  // rev 2
        const std::optional<qint64> stale = 1;
        QCOMPARE(f.state.slideshowNext(stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowPrev(stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowFirst(stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowLast(stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowGoto(3, stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowBlank(true, stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.slideshowClose(stale).outcome, Outcome::Conflict);
        QCOMPARE(f.state.rev(), qint64(2));
        QVERIFY(f.state.slideshow().active());  // the stale CLOSE did not close the deck someone else is reading
        QCOMPARE(f.state.slideshow().page(), 1);
        QCOMPARE(f.spy.count(), 2);
    }

    void noDeckComesBeforeConflict() {
        Fx f;
        f.openDeck();
        f.state.slideshowClose();
        QCOMPARE(f.state.slideshowNext(0).outcome, Outcome::NoDeck);
        QCOMPARE(f.state.trackerNext(0).outcome, Outcome::TrackerClosed);
    }

    void rejections() {
        Fx f;
        content::Deck none = makeDeck(QStringLiteral("x"), 0);
        none.slides.clear();
        CommandResult r = f.state.openDeck(none);
        QCOMPARE(r.outcome, Outcome::Rejected);
        QCOMPARE(QString::fromStdString(r.errorCode), QString(slideshow::errors::kEmptyDeck));
        r = f.state.openDeck(makeDeck(QString(), 2));
        QCOMPARE(QString::fromStdString(r.errorCode), QString(slideshow::errors::kBadDeck));
        for (int bad : {-1, 0, 1, 5, 99}) {
            r = f.state.trackerSetRakahs(bad);
            QCOMPARE(r.outcome, Outcome::Rejected);
            QCOMPARE(QString::fromStdString(r.errorCode), QString(appstate_errors::kBadRakahs));
            r = f.state.trackerOpen(bad);
            QCOMPARE(r.outcome, Outcome::Rejected);
        }
        QVERIFY(!f.state.tracker().isOpen());  // a rejected open opened nothing
        QCOMPARE(f.state.rev(), qint64(0));
        QCOMPARE(f.spy.count(), 0);
    }

    // --- slideshow behaviour through AppState ---------------------------------------------------------------------------------------------
    void slideshowFlow() {
        Fx f;
        f.openDeck(8);  // 5 pages
        const AppSnapshot s0 = f.state.snapshot();
        QCOMPARE(s0.slideshow.pageCount, 5);
        QCOMPARE(s0.slideshow.page, 0);
        QVERIFY(f.state.slideshowGoto(99).applied());
        QCOMPARE(f.state.slideshow().page(), 4);                        // clamped
        QVERIFY(f.state.slideshowBlank().applied());                    // toggle
        QVERIFY(f.state.slideshow().blanked());
        QVERIFY(f.state.slideshowPrev().applied());                     // navigation clears blank
        QVERIFY(!f.state.slideshow().blanked());
        QCOMPARE(f.state.slideshow().page(), 3);
        QVERIFY(f.state.slideshowFirst().applied());
        QCOMPARE(f.state.slideshow().page(), 0);
        QVERIFY(f.state.slideshowClose().applied());
        QVERIFY(!f.state.slideshow().active());
        QCOMPARE(f.state.slideshowClose().outcome, Outcome::NoDeck);
        // replace: opening while open starts at page 0
        f.openDeck(8);
        f.state.slideshowLast();
        QVERIFY(f.state.openDeck(makeDeck(QStringLiteral("other"), 2)).applied());
        QCOMPARE(f.state.snapshot().slideshow.deck.id, QStringLiteral("other"));
        QCOMPARE(f.state.slideshow().page(), 0);
    }

    void crashResumeOpensAtThePage() {
        Fx f;
        QVERIFY(f.state.openDeck(makeDeck(QStringLiteral("kumayl"), 20), 6).applied());
        QCOMPARE(f.state.slideshow().page(), 6);
        QVERIFY(f.state.openDeck(makeDeck(QStringLiteral("kumayl"), 20), 6).outcome == Outcome::NoChange);  // identical state
    }

    void repaginateBumpsOnlyWhenTheNumbersChange() {
        Fx f;
        f.openDeck(12);
        QCOMPARE(f.state.repaginateSlideshow().outcome, Outcome::NoChange);
        f.pager.maxLines = 4;
        const CommandResult r = f.state.repaginateSlideshow();
        QVERIFY(r.applied());
        QCOMPARE(f.state.slideshow().pageCount(), 4);
        QCOMPARE(f.state.topicRev(Topic::Slideshow), r.rev);
        QCOMPARE(f.state.repaginateSlideshow().outcome, Outcome::NoChange);
    }

    /// Ruling 901: a phone shows the reading size, so a new size is a change even when every page stays as it was.
    void aNewReadingSizeIsAChangeEvenWhenNoPageMoves() {
        Fx f;
        QCOMPARE(f.state.repaginateSlideshow(true).outcome, Outcome::NoDeck);
        f.openDeck(12);
        const auto before = f.state.slideshow().snapshot();
        const CommandResult r = f.state.repaginateSlideshow(true);
        QVERIFY(r.applied());
        QCOMPARE(f.state.slideshow().snapshot(), before);
        QCOMPARE(f.state.topicRev(Topic::Slideshow), r.rev);
    }

    // --- tracker prayer choice ----------------------------------------------------------------------------------------------------------------
    void trackerOpensOnThePrayerThatIsNow() {
        Fx f;
        f.state.setPrayerSchedule(schedule(false));
        f.clock.setUtc(at(0, 13));
        QVERIFY(f.state.trackerOpen().applied());
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Dhuhr));
        // already open: a later open does not re-choose
        f.clock.setUtc(at(0, 20));
        QCOMPARE(f.state.trackerOpen().outcome, Outcome::NoChange);
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Dhuhr));
        f.state.trackerClose();
        QVERIFY(f.state.trackerOpen().applied());
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Isha));
        QCOMPARE(f.state.tracker().snapshot().rakahs, 4);
    }

    void trackerAfterMidnightAndOnFriday() {
        Fx f;
        f.state.setPrayerSchedule(schedule(false));
        f.clock.setUtc(at(0, 0, 40));
        f.state.trackerOpen();
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Isha));  // yesterday's isha
        f.state.trackerClose();
        f.state.trackerSelectPrayer(Prayer::Fajr);  // the previous choice must not stick
        f.state.setPrayerSchedule(schedule(true));
        f.clock.setUtc(at(0, 13));
        f.state.trackerOpen();
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Jumuah));
        QCOMPARE(f.state.tracker().snapshot().rakahs, 2);
    }

    void trackerWithoutScheduleKeepsTheLastChoice() {
        Fx f;
        f.state.trackerSelectPrayer(Prayer::Maghrib);
        QVERIFY(f.state.trackerOpen().applied());
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Maghrib));
        QCOMPARE(f.state.tracker().snapshot().rakahs, 3);
    }

    /// Ruling 682: a wall without a time chooses no prayer, not even the last one (that one was chosen by a time, or is the default).
    void trackerWithoutATimeChoosesNoPrayer() {
        Fx f;
        tracker::PrayerSchedule unset;
        unset.timeUnset = true;
        f.state.setPrayerSchedule(unset);
        QVERIFY(f.state.trackerOpen().applied());   // the first open of all: the default is not shown as a choice
        QVERIFY(!f.state.tracker().snapshot().prayer.has_value());
        QCOMPARE(f.state.tracker().snapshot().rakahs, 4);
        QVERIFY(f.state.trackerSelectPrayer(Prayer::Jumuah).applied());   // the person chooses
        QCOMPARE(f.state.trackerOpen().outcome, Outcome::NoChange);       // and an open screen keeps it
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Jumuah));
        f.state.trackerClose();
        QVERIFY(f.state.trackerOpen(3).applied());   // the phone's own count
        QVERIFY(!f.state.tracker().snapshot().prayer.has_value());
        QCOMPARE(f.state.tracker().snapshot().rakahs, 3);
        f.state.trackerClose();
        f.state.setPrayerSchedule(schedule(true));   // the clock was set
        f.clock.setUtc(at(0, 13));
        f.state.trackerOpen();
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Jumuah));
    }

    /// The clock falls back years and the tracker opens before the wall's next tick: the schedule is still the old day's.
    void trackerAsksWhetherThereIsATimeWhenItOpens() {
        Fx f;
        bool unset = false;
        f.state.setTimeUnsetCheck([&unset] { return unset; });
        f.state.setPrayerSchedule(schedule(false));
        f.clock.setUtc(at(0, 13));
        f.state.trackerOpen();
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Dhuhr));
        f.state.trackerClose();
        unset = true;
        f.clock.setUtc(at(-6000, 13));
        QVERIFY(f.state.trackerOpen().applied());
        QVERIFY(!f.state.tracker().snapshot().prayer.has_value());
    }

    void phoneOpenWithRakahsOverridesThePrayerName() {
        Fx f;
        f.state.setPrayerSchedule(schedule(false));
        f.clock.setUtc(at(0, 13));  // dhuhr, 4
        QVERIFY(f.state.trackerOpen(3).applied());
        QCOMPARE(f.state.tracker().snapshot().rakahs, 3);
        QVERIFY(!f.state.tracker().snapshot().prayer.has_value());  // no stale "dhuhr" on a 3-rakah count
        QCOMPARE(f.state.tracker().snapshot().rakah, 1);
        f.state.trackerClose();
        QVERIFY(f.state.trackerOpen(4).applied());                   // 4 matches the chosen prayer: name kept
        QCOMPARE(f.state.tracker().snapshot().prayer, std::optional<Prayer>(Prayer::Dhuhr));
    }

    void phoneOpenClearsDisplayOnly() {
        Fx f;
        f.state.trackerOpen();
        f.state.trackerSetDisplayOnly(true);
        QVERIFY(f.state.tracker().snapshot().displayOnly);
        QVERIFY(f.state.trackerOpen().applied());
        QVERIFY(!f.state.tracker().snapshot().displayOnly);
    }

    void trackerFlow() {
        Fx f;
        f.state.trackerOpen();
        f.state.trackerSetRakahs(2);
        f.state.trackerNext();
        QCOMPARE(f.state.tracker().snapshot().rakah, 2);
        f.state.trackerNext();
        QCOMPARE(f.state.tracker().snapshot().phase, tracker::Phase::Tasbih);
        f.state.trackerPrev();
        QCOMPARE(f.state.tracker().snapshot().phase, tracker::Phase::Rakah);
        f.state.trackerReset();
        QCOMPARE(f.state.tracker().snapshot().rakah, 1);
        QVERIFY(f.state.trackerClose().applied());
        QVERIFY(!f.state.tracker().isOpen());
        QCOMPARE(f.state.trackerClose().outcome, Outcome::TrackerClosed);
    }
};

QTEST_GUILESS_MAIN(TestAppState)
#include "test_appstate.moc"
