// The rakah tracker state machine: sequence 1..N then tasbih, presets, set-rakahs and the prayer name, display-only lock, open clears
// display-only, closed/tasbih snapshots stay schema-valid, every no-op reports "no change".
#include <QtTest>

#include "tracker/tracker.h"

using namespace mithnah::tracker;

class TestTracker : public QObject {
    Q_OBJECT
private slots:
    void defaultsAreTheOldOnes() {
        Tracker t;
        const TrackerSnapshot& s = t.snapshot();
        QVERIFY(!s.open);
        QCOMPARE(s.rakahs, 4);
        QCOMPARE(s.prayer, std::optional<Prayer>(Prayer::Dhuhr));
        QCOMPARE(s.phase, Phase::Rakah);
        QCOMPARE(s.rakah, 1);
        QVERIFY(!s.displayOnly);
    }

    void presets() {
        QCOMPARE(defaultRakahs(Prayer::Fajr), 2);
        QCOMPARE(defaultRakahs(Prayer::Jumuah), 2);
        QCOMPARE(defaultRakahs(Prayer::Maghrib), 3);
        QCOMPARE(defaultRakahs(Prayer::Dhuhr), 4);
        QCOMPARE(defaultRakahs(Prayer::Asr), 4);
        QCOMPARE(defaultRakahs(Prayer::Isha), 4);
        for (Prayer p : {Prayer::Fajr, Prayer::Dhuhr, Prayer::Jumuah, Prayer::Asr, Prayer::Maghrib, Prayer::Isha}) {
            QCOMPARE(parsePrayer(QString::fromLatin1(prayerKey(p))), std::optional<Prayer>(p));
        }
        QVERIFY(!parsePrayer(QStringLiteral("sunrise")));
        QVERIFY(!validRakahs(1));
        QVERIFY(validRakahs(2) && validRakahs(3) && validRakahs(4));
        QVERIFY(!validRakahs(5));
    }

    void sequenceRakahsThenTasbih() {
        for (int n : {2, 3, 4}) {
            Tracker t;
            QVERIFY(t.open(std::nullopt, n) || n == 4);  // 4 is already the default
            QCOMPARE(t.snapshot().rakahs, n);
            QVERIFY(t.isOpen());
            for (int k = 2; k <= n; ++k) {
                QVERIFY(t.next());
                QCOMPARE(t.snapshot().rakah, k);
                QCOMPARE(t.snapshot().phase, Phase::Rakah);
            }
            QVERIFY(t.next());  // after the last rakah: the tasbih
            QCOMPARE(t.snapshot().phase, Phase::Tasbih);
            QCOMPARE(t.snapshot().rakah, n);  // schema: rakah stays 1..4
            QVERIFY(!t.next());               // nothing after the tasbih
            QVERIFY(t.prev());                // back to the last rakah
            QCOMPARE(t.snapshot().phase, Phase::Rakah);
            QCOMPARE(t.snapshot().rakah, n);
            for (int k = n - 1; k >= 1; --k) {
                QVERIFY(t.prev());
                QCOMPARE(t.snapshot().rakah, k);
            }
            QVERIFY(!t.prev());  // nothing before rakah 1
            QCOMPARE(t.snapshot().rakah, 1);
        }
    }

    void resetAndLast() {
        Tracker t;
        t.open(Prayer::Maghrib);
        QVERIFY(!t.reset());  // already at rakah 1
        t.next();
        t.next();
        QCOMPARE(t.snapshot().rakah, 3);
        QVERIFY(t.reset());
        QCOMPARE(t.snapshot().rakah, 1);
        QVERIFY(t.last());
        QCOMPARE(t.snapshot().phase, Phase::Tasbih);
        QCOMPARE(t.snapshot().rakah, 3);
        QVERIFY(!t.last());
        QVERIFY(t.reset());  // from the tasbih back to rakah 1
        QCOMPARE(t.snapshot().phase, Phase::Rakah);
        QCOMPARE(t.snapshot().rakah, 1);
    }

    void closedTrackerIgnoresSteps() {
        Tracker t;
        QVERIFY(!t.next());
        QVERIFY(!t.prev());
        QVERIFY(!t.reset());
        QVERIFY(!t.last());
        QVERIFY(!t.close());
        QCOMPARE(t.snapshot(), TrackerSnapshot());
    }

    void openClosesAndKeepsSelection() {
        Tracker t;
        QVERIFY(t.open(Prayer::Fajr));
        QCOMPARE(t.snapshot().rakahs, 2);
        QCOMPARE(t.snapshot().prayer, std::optional<Prayer>(Prayer::Fajr));
        t.next();
        QVERIFY(t.close());
        QVERIFY(!t.isOpen());
        QCOMPARE(t.snapshot().rakah, 1);  // first step again
        QCOMPARE(t.snapshot().phase, Phase::Rakah);
        QCOMPARE(t.snapshot().rakahs, 2);  // last choice remembered
        QCOMPARE(t.snapshot().prayer, std::optional<Prayer>(Prayer::Fajr));
        QVERIFY(t.open());                 // plain reopen: still fajr
        QCOMPARE(t.snapshot().rakahs, 2);
    }

    void openWhileOpenKeepsTheStep() {
        Tracker t;
        t.open();
        t.next();
        QCOMPARE(t.snapshot().rakah, 2);
        QVERIFY(!t.open());  // a second tap on the phone: nothing changes
        QCOMPARE(t.snapshot().rakah, 2);
        QVERIFY(t.open(std::nullopt, 3));  // new rakahs: the sequence restarts
        QCOMPARE(t.snapshot().rakah, 1);
        QCOMPARE(t.snapshot().rakahs, 3);
    }

    void setRakahsAndThePrayerName() {
        Tracker t;
        t.open(Prayer::Dhuhr);
        t.next();
        QVERIFY(!t.setRakahs(4));  // same count: no change, the step stays
        QCOMPARE(t.snapshot().rakah, 2);
        QVERIFY(t.setRakahs(3));
        QCOMPARE(t.snapshot().rakahs, 3);
        QCOMPARE(t.snapshot().rakah, 1);                 // back to the first step
        QVERIFY(!t.snapshot().prayer.has_value());       // old defect: the name of a 4-rakah prayer stayed on a 3-rakah count
        t.selectPrayer(Prayer::Maghrib);
        QCOMPARE(t.snapshot().rakahs, 3);
        QCOMPARE(t.snapshot().prayer, std::optional<Prayer>(Prayer::Maghrib));
        QVERIFY(!t.setRakahs(3));
        QVERIFY(t.setRakahs(2));
        QVERIFY(!t.snapshot().prayer.has_value());
        // a name whose count matches is kept
        Tracker f;
        f.selectPrayer(Prayer::Fajr);
        f.open();
        QVERIFY(!f.setRakahs(2));
        QCOMPARE(f.snapshot().prayer, std::optional<Prayer>(Prayer::Fajr));
        // invalid counts change nothing
        for (int bad : {-1, 0, 1, 5, 100}) QVERIFY(!f.setRakahs(bad));
        QCOMPARE(f.snapshot().rakahs, 2);
        // works while closed
        Tracker c;
        QVERIFY(c.setRakahs(2));
        QVERIFY(!c.isOpen());
        QCOMPARE(c.snapshot().rakahs, 2);
    }

    void selectPrayerRestarts() {
        Tracker t;
        t.open(Prayer::Isha);
        t.next();
        t.next();
        QVERIFY(t.selectPrayer(Prayer::Asr));  // same rakahs, but the step restarts and the name changes
        QCOMPARE(t.snapshot().rakah, 1);
        QCOMPARE(t.snapshot().prayer, std::optional<Prayer>(Prayer::Asr));
        QVERIFY(!t.selectPrayer(Prayer::Asr));
        QVERIFY(t.selectPrayer(Prayer::Jumuah));
        QCOMPARE(t.snapshot().rakahs, 2);
    }

    void displayOnlyLocksSteps() {
        Tracker t;
        t.open(Prayer::Isha);
        t.next();
        QVERIFY(t.setDisplayOnly(true));
        QVERIFY(!t.setDisplayOnly(true));
        QVERIFY(!t.next());
        QVERIFY(!t.prev());
        QVERIFY(!t.reset());
        QVERIFY(!t.last());
        QCOMPARE(t.snapshot().rakah, 2);  // the hidden step did not move
        QVERIFY(t.setDisplayOnly(false));
        QCOMPARE(t.snapshot().rakah, 2);  // and tracking resumes where it was
        QVERIFY(t.next());
    }

    void openClearsDisplayOnly() {
        Tracker t;
        t.open();
        t.setDisplayOnly(true);
        QVERIFY(t.open());  // already open, the phone taps "open": display-only is cleared, which IS a change
        QVERIFY(!t.snapshot().displayOnly);
        t.setDisplayOnly(true);
        t.close();
        QVERIFY(!t.snapshot().displayOnly);
        t.open();
        QVERIFY(!t.snapshot().displayOnly);
    }

    void snapshotsAreAlwaysSchemaValid() {
        auto valid = [](const TrackerSnapshot& s) {
            return validRakahs(s.rakahs) && s.rakah >= 1 && s.rakah <= 4 && s.rakah <= s.rakahs &&
                   (s.phase == Phase::Rakah || s.phase == Phase::Tasbih);
        };
        Tracker t;
        quint32 seed = 7;
        auto rnd = [&seed](int n) { seed = seed * 1664525u + 1013904223u; return static_cast<int>((seed >> 8) % static_cast<quint32>(n)); };
        for (int i = 0; i < 2000; ++i) {
            switch (rnd(11)) {
                case 0: t.open(); break;
                case 1: t.close(); break;
                case 2: t.next(); break;
                case 3: t.prev(); break;
                case 4: t.reset(); break;
                case 5: t.last(); break;
                case 6: t.setRakahs(rnd(8)); break;
                case 7: t.selectPrayer(static_cast<Prayer>(rnd(6))); break;
                case 8: t.setDisplayOnly(rnd(2) == 1); break;
                case 9: t.open(static_cast<Prayer>(rnd(6)), 2 + rnd(3)); break;
                default: t.open(std::nullopt, rnd(7)); break;
            }
            QVERIFY(valid(t.snapshot()));
            if (!t.snapshot().open) {
                QCOMPARE(t.snapshot().rakah, 1);
                QCOMPARE(t.snapshot().phase, Phase::Rakah);
                QVERIFY(!t.snapshot().displayOnly);
            }
            if (t.snapshot().prayer) QVERIFY(defaultRakahs(*t.snapshot().prayer) == t.snapshot().rakahs);
        }
    }
};

QTEST_APPLESS_MAIN(TestTracker)
#include "test_tracker.moc"
