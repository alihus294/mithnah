// time.json (core/time/file_time_store.h) with the real TimeSource: the last-seen stamp reaches the disk only through flush(), corrections
// at once; a dead clock battery warns and breaks nothing; damaged, newer, locked files.
#include <QtTest>

#include "common/clock.h"
#include "storage/memory_file_ops.h"
#include "time/build_time.h"
#include "time/file_time_store.h"
#include "time/time_source.h"

using namespace mithnah;
using namespace mithnah::time;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {
const QString kPath = QStringLiteral("/data/time.json");
const QString kLastGood = kPath + QStringLiteral(".last-good");
constexpr std::int64_t kT0 = 1797000000000LL;
constexpr common::UtcMs kBuild{1796000000000LL};

/// What a lost correction looks like: with the bit every screen already knows.
constexpr unsigned kDoubt = unsigned(kTimeWarningCorrectionUnconfirmed) | unsigned(kTimeWarningBeforeLastSeen);

QByteArray timeJson(std::int64_t correction, std::int64_t seen = kT0 - 1000) {
    return "{\"schema\":1,\"lastSeenUtcMs\":" + QByteArray::number(qlonglong(seen)) + ",\"correctionMs\":" + QByteArray::number(qlonglong(correction)) + "}";
}
const QByteArray kNewer = "{\"schema\":2,\"x\":1}";

struct Rig {
    MemoryFileOps fs;
    storage::DurableFiles df{fs};
    common::FakeClock clock{common::UtcMs{kT0}, 10800};
    Zone zone() { return loadZone(QStringLiteral(MITHNAH_CONTENT_DIR "/tz"), QStringLiteral("Asia/Baghdad")).value(); }
};
}  // namespace

class TestIntTimeStore : public QObject {
    Q_OBJECT
private slots:
    void readingWritesNothingUntilFlush() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        for (int i = 0; i < 6; ++i) {
            source.read();
            r.clock.advanceMs(11 * 60 * 1000);
        }
        QVERIFY(!r.fs.exists(kPath));
        QVERIFY(store.dirty());
        QVERIFY(store.flush().ok());
        QVERIFY(!store.dirty());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0 + 5 * 11 * 60 * 1000);
        r.fs.resetCounters();
        QVERIFY(next.flush().ok());
        QCOMPARE(r.fs.steps(), 0);   // nothing new: the disk stays asleep
    }

    void aDeadBatteryAfterARestartWarnsAndKeepsTheStamp() {
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            TimeSource(r.clock, r.zone(), kBuild, store).read();
            QVERIFY(store.flush().ok());
        }
        // between the build and the last-seen time: only the persisted stamp can tell that the clock is wrong
        r.clock.setUtc(common::UtcMs{kT0 - 5LL * 24 * 3600 * 1000});
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningBeforeLastSeen));
        QVERIFY(store.flush().ok());
        QCOMPARE(store.lastSeen()->ms, kT0);   // a suspect clock never moves it
        r.clock.setUtc(common::UtcMs{1230768000000LL});   // 2009, the BIOS date
        QVERIFY(source.read().warnings & kTimeWarningBeforeBuild);
        r.clock.setUtc(common::UtcMs{kT0 + 60000});       // the operator fixes the clock
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
    }

    void aConfirmedCorrectionAndAnAcknowledgedClockAreWrittenAtOnce() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
        QVERIFY(source.confirmProposal(p.id).ok());
        {
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.correctionMs(), std::int64_t(600000));
            QCOMPARE(next.lastSeen()->ms, kT0);   // moving forward waits for flush(); the older stamp does no harm
        }
        r.clock.setUtc(common::UtcMs{kT0 - 3600000});
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0 - 3600000 + 600000);
    }

    void aRefusedWriteLeavesTheCorrectionAlone() {
        Rig r;
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        r.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1);
        QVERIFY(!store.setCorrectionMs(600000).ok());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
    }

    // Ruling 77: last-good can be neither read nor replaced, or only not replaced. Corrections and stamps are saved, also after restarts.
    void aStuckLastGoodStopsNoSave() {
        for (const bool unreadable : {true, false}) {
            Rig r;
            r.fs.putDurable(kPath, "{\"schema\":1,\"lastSeenUtcMs\":1796900000000,\"correctionMs\":0}");
            r.fs.putDurable(kLastGood, "{\"schema\":1,\"lastSeenUtcMs\":1796800000000,\"correctionMs\":5000}");
            if (unreadable) r.fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
            r.fs.injectFailure(Op::Replace, kLastGood, storage::kErrTransient, 100000);
            for (int start = 1; start <= 3; ++start) {
                FileTimeStore store(r.df, kPath);
                QVERIFY(store.load().ok());
                QCOMPARE(store.correctionMs(), std::int64_t(60000) * (start - 1));
                r.fs.resetCounters();
                QVERIFY(store.setCorrectionMs(60000 * start).ok());
                int waited = 0;
                for (const int ms : r.fs.pauses()) waited += ms;
                QVERIFY2(waited <= FileTimeStore::kMaxPauseMs, qPrintable(QString::number(waited)));
                QVERIFY(store.setLastSeen(common::UtcMs{kT0 + start}).ok());
                QVERIFY(store.flush().ok());
                QVERIFY(!store.dirty());
            }
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.lastSeen()->ms, kT0 + 3);
        }
    }

    // The main file is damaged or gone as well, and last-good, unreadable, may hold a correction: the hourly stamp never writes over it, a
    // correction confirmed at the wall does.
    void anUnreadableLastGoodBesideADamagedMain() {
        for (const bool missing : {true, false}) {
            Rig r;
            if (!missing) r.fs.putDurable(kPath, "garbage");
            r.fs.putDurable(kLastGood, "{\"schema\":1,\"lastSeenUtcMs\":1796900000000,\"correctionMs\":600000}");
            r.fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            FileTimeStore store(r.df, kPath);
            QVERIFY(!store.load().ok());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
            QVERIFY(!store.flush().ok());
            QVERIFY(store.loadPending());
            {
                r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
                QVERIFY(!store.setCorrectionMs(7000).ok());   // refused: everything as before
                QCOMPARE(store.correctionMs(), std::int64_t(0));
                QVERIFY(store.loadPending());
            }
            QVERIFY(store.setCorrectionMs(7000).ok());
            QVERIFY(!store.loadPending());
            r.fs.clearFailures();
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QCOMPARE(next.correctionMs(), std::int64_t(7000));
            QCOMPARE(next.lastSeen()->ms, kT0);
        }
    }

    // Ruling 97, every state of the two files and the mark: the correction in use is the confirmed one, or the operator is asked.
    void noStateShiftsTheTimeSilently_data() {
        QTest::addColumn<QString>("main");
        QTest::addColumn<QString>("lastGood");
        QTest::addColumn<QString>("mark");
        for (const char* m : {"ok", "missing", "damaged", "unreadable", "newer"})
            for (const char* l : {"ok", "missing", "damaged", "unreadable", "newer"})
                for (const char* k : {"none", "stale", "pending", "unreadable"})
                    QTest::newRow(qPrintable(QStringLiteral("main %1, last-good %2, mark %3").arg(QLatin1String(m), QLatin1String(l), QLatin1String(k))))
                        << QString::fromLatin1(m) << QString::fromLatin1(l) << QString::fromLatin1(k);
    }
    void noStateShiftsTheTimeSilently() {
        QFETCH(QString, main);
        QFETCH(QString, lastGood);
        QFETCH(QString, mark);
        const QString markPath = storage::DurableFiles::staleMarkPath(kPath);
        constexpr std::int64_t kConfirmed = 7200000, kOlder = 3600000;
        Rig r;
        const auto put = [&](const QString& path, const QString& state, std::int64_t correction) {
            if (state == "missing") return;
            r.fs.putDurable(path, state == "damaged" ? QByteArray("garbage") : state == "newer" ? kNewer : timeJson(correction));
            if (state == "unreadable") r.fs.injectFailure(Op::ReadAll, path, storage::kErrIo, 100000);
        };
        put(kPath, main, kConfirmed);
        put(kLastGood, lastGood, kOlder);
        if (mark != "none") r.fs.putDurable(markPath, mark == "pending" ? "pending\n" : "stale\n");
        if (mark == "unreadable") r.fs.injectFailure(Op::ReadAll, markPath, storage::kErrIo, 100000);
        const QByteArray mainBytes = main == "unreadable" ? timeJson(kConfirmed) : r.fs.readAll(kPath).valueOr(QByteArray());

        FileTimeStore store(r.df, kPath);
        const bool loaded = store.load().ok();
        TimeSource source(r.clock, r.zone(), kBuild, store);
        const TimeReading shown = source.read();
        const bool silent = (shown.warnings & kTimeWarningCorrectionUnconfirmed) == 0;
        const bool firstRun = main == "missing" && lastGood == "missing" && mark == "none";
        QCOMPARE(silent, main == "ok" || firstRun);
        if (!silent) QVERIFY(shown.warnings & kTimeWarningBeforeLastSeen);
        const bool trusted = lastGood == "ok" && (mark == "none" || mark == "pending") && main != "newer";
        QCOMPARE(shown.correctionMs, main == "ok" ? kConfirmed : trusted ? kOlder : std::int64_t(0));
        if (main == "unreadable") QVERIFY(!loaded);

        // The hour passes, the PC restarts: nobody has answered, so the question is still there.
        (void)store.flush();
        if (main == "unreadable") QCOMPARE(r.fs.readAll(kPath).ok(), false);
        if (!firstRun) {
            FileTimeStore next(r.df, kPath);
            (void)next.load();
            QCOMPARE(next.correctionUnconfirmed(), !silent);
            QCOMPARE(next.correctionMs(), shown.correctionMs);
        }

        // The answer. It cannot be saved over a main file that cannot be read: refused, and the question stays.
        const common::Status answered = source.acknowledgeClock();
        QCOMPARE(answered.ok(), main != "unreadable");
        QCOMPARE((source.read().warnings & kTimeWarningCorrectionUnconfirmed) == 0, main != "unreadable");
        QCOMPARE(source.read().correctionMs, shown.correctionMs);
        const bool newer = main == "newer" || (lastGood == "newer" && main != "ok" && main != "unreadable");
        if (main == "newer") QCOMPARE(r.fs.readAll(kPath).value(), kNewer);
        if (main == "unreadable") {
            r.fs.clearFailures();
            QCOMPARE(r.fs.readAll(kPath).value(), mainBytes);
            QVERIFY(store.load().ok());
            QCOMPARE(store.correctionMs(), kConfirmed);
            QCOMPARE(store.correctionUnconfirmed(), shown.correctionMs != kConfirmed);
            return;
        }
        FileTimeStore next(r.df, kPath);
        QCOMPARE(next.load().ok(), !(newer && main != "newer" && mark == "unreadable"));   // the newer last-good is still behind its mark
        QCOMPARE(next.correctionUnconfirmed(), newer);
        if (!newer) QCOMPARE(next.correctionMs(), shown.correctionMs);
    }

    // A main file that comes back with the correction that was in use all the time: no question.
    void aPassingLockAsksNothingWhenLastGoodAgrees() {
        Rig r;
        r.fs.putDurable(kPath, timeJson(600000));
        r.fs.putDurable(kLastGood, timeJson(600000, kT0 - 5000));
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        FileTimeStore store(r.df, kPath);
        QVERIFY(!store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(600000));
        QVERIFY(store.correctionUnconfirmed());
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QVERIFY(!store.correctionUnconfirmed());
    }

    void aConfirmationThatCannotBeSavedChangesNothing() {
        Rig r;
        r.fs.putDurable(kPath, "garbage");
        r.fs.putDurable(kLastGood, timeJson(3600000));
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        r.fs.injectFailure(Op::Create, kPath + QStringLiteral(".tmp"), storage::kErrNoSpace, 1);
        QVERIFY(!source.acknowledgeClock().ok());
        QCOMPARE(source.read().warnings, kDoubt);
        QCOMPARE(store.lastSeen()->ms, kT0 - 1000);
        // the phone's way ends it too
        const TimeProposal p = source.proposeFromPhone(common::UtcMs{kT0 + 600000});
        QVERIFY(source.confirmProposal(p.id).ok());
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
    }

    // Ruling 75 for the time: a save that had to pass over a stuck last-good marks it. When main is lost afterwards, the correction from before
    // that save is not used; its stamp still is.
    void aStuckLastGoodIsMarkedAndItsCorrectionNotUsed() {
        Rig r;
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.setLastSeen(common::UtcMs{kT0 - 1000}).ok());
            QVERIFY(store.setCorrectionMs(3600000).ok());
            QVERIFY(store.setCorrectionMs(3600001).ok());   // last-good now holds 3600000
            r.fs.injectFailure(Op::Replace, kLastGood, storage::kErrTransient, 1000);
            QVERIFY(store.setCorrectionMs(600000).ok());
            r.fs.clearFailures();
        }
        QVERIFY(r.fs.exists(storage::DurableFiles::staleMarkPath(kPath)));
        QVERIFY(r.fs.readAll(kLastGood).value().contains("\"correctionMs\":3600000,"));
        r.fs.putDurable(kPath, "garbage");
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        QCOMPARE(store.lastSeen()->ms, kT0 - 1000);
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);
    }

    // The open question is saved with the values by the next flush(), so it does not hang on the damaged files still being there.
    void theOpenQuestionIsSavedByTheNextFlush() {
        Rig r;
        r.fs.putDurable(kPath, "garbage");
        r.fs.putDurable(kLastGood, timeJson(3600000));
        {
            FileTimeStore store(r.df, kPath);
            QVERIFY(store.load().ok());
            QVERIFY(store.dirty());
            QVERIFY(store.flush().ok());
        }
        for (const QString& p : r.fs.paths())
            if (p != kPath) QVERIFY(r.fs.remove(p).ok());
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QCOMPARE(store.correctionMs(), std::int64_t(3600000));
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QVERIFY(!next.correctionUnconfirmed());
        QCOMPARE(next.correctionMs(), std::int64_t(3600000));
    }

    // The same with the power cut after every step of a save, and main lost on top of it: whatever is on the disk, a correction that is used without
    // the question is the last confirmed one.
    void powerCutsNeverShiftTheTimeSilently_data() {
        QTest::addColumn<QByteArray>("main");
        QTest::addColumn<bool>("unreadable");   // last-good
        QTest::addColumn<bool>("stuck");
        QTest::addColumn<bool>("answer");       // confirm a new correction, or only save what is known
        for (const char* m : {"ok", "damaged", "missing"})
            for (const bool unreadable : {false, true})
                for (const bool stuck : {false, true})
                    for (const bool answer : {true, false})
                        QTest::newRow(qPrintable(QStringLiteral("main %1, last-good%2%3%4").arg(QLatin1String(m), unreadable ? QStringLiteral(" unreadable") : QString(),
                                                 stuck ? QStringLiteral(" stuck") : QString(), answer ? QStringLiteral(", confirmed") : QString())))
                            << (QByteArray(m) == "ok" ? timeJson(7200000) : QByteArray(m) == "damaged" ? QByteArray("garbage") : QByteArray()) << unreadable << stuck << answer;
    }
    void powerCutsNeverShiftTheTimeSilently() {
        QFETCH(QByteArray, main);
        QFETCH(bool, unreadable);
        QFETCH(bool, stuck);
        QFETCH(bool, answer);
        constexpr std::int64_t kOld = 7200000, kNew = 1800000;
        const bool mainOk = main == timeJson(kOld);
        const auto setup = [&](MemoryFileOps& fs) {
            if (!main.isEmpty()) fs.putDurable(kPath, main);
            fs.putDurable(kLastGood, timeJson(3600000, kT0 - 900000));
            if (unreadable) fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            if (stuck) fs.injectFailure(Op::Replace, kLastGood, storage::kErrIo, 100000);
        };
        const auto op = [&](MemoryFileOps& fs) {   // how far it got: 0 nothing confirmed, 1 confirmed
            storage::DurableFiles df(fs, storage::RetryPolicy::noWait());
            FileTimeStore store(df, kPath);
            (void)store.load();
            const bool confirmed = answer && store.setCorrectionMs(kNew).ok();
            (void)store.setLastSeen(common::UtcMs{kT0});
            (void)store.flush();
            (void)store.setLastSeen(common::UtcMs{kT0 + 1});
            (void)store.flush();
            return confirmed;
        };
        MemoryFileOps ref;
        setup(ref);
        ref.resetCounters();
        QCOMPARE(op(ref), answer);
        const int total = ref.steps();
        int states = 0;
        for (int k = 0; k <= total; ++k) {
            for (const int partial : {0, 9, 1 << 20}) {
                MemoryFileOps fs;
                setup(fs);
                fs.resetCounters();
                if (k < total) fs.failAfterSteps(k);
                fs.setPartialWriteBytes(partial);
                const bool confirmed = op(fs);
                for (const char* then : {"nothing", "main damaged", "main gone"}) {
                    for (const auto& d : fs.powerCutStates()) {
                        ++states;
                        const bool lost = QByteArray(then) != "nothing";
                        if (lost) d->putDurable(kPath, "{torn");
                        if (QByteArray(then) == "main gone") QVERIFY(d->remove(kPath).ok());
                        storage::DurableFiles df(*d, storage::RetryPolicy::noWait());
                        FileTimeStore store(df, kPath);
                        QVERIFY(store.load().ok());
                        const QByteArray where = QByteArray("step ") + QByteArray::number(k) + ", then " + then + ": " + QByteArray::number(qlonglong(store.correctionMs()));
                        if (store.correctionUnconfirmed()) {
                            // asked although nothing was lost?
                            QVERIFY2(lost || (!mainOk && !confirmed), where.constData());
                            continue;
                        }
                        QVERIFY2(!lost, where.constData());
                        if (confirmed) QVERIFY2(store.correctionMs() == kNew, where.constData());
                        else QVERIFY2(store.correctionMs() == kNew ? answer : mainOk && store.correctionMs() == kOld, where.constData());
                    }
                }
            }
        }
        QVERIFY(states > 100);
    }

    void damagedFilesMeanNothingKnown_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("garbage") << QByteArray("\x00\x01garbage", 9);
        QTest::newRow("no schema") << QByteArray("{\"lastSeenUtcMs\":5,\"correctionMs\":0}");
        QTest::newRow("huge schema") << QByteArray("{\"schema\":1e300}");
        QTest::newRow("text stamp") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":\"5\",\"correctionMs\":0}");
        QTest::newRow("no correction") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":5}");
        QTest::newRow("fraction") << QByteArray("{\"schema\":1,\"lastSeenUtcMs\":5.5,\"correctionMs\":0}");
    }
    void damagedFilesMeanNothingKnown() {
        QFETCH(QByteArray, bytes);
        Rig r;
        r.fs.putDurable(kPath, bytes);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QVERIFY(!store.lastSeen());
        QCOMPARE(store.correctionMs(), std::int64_t(0));
        TimeSource source(r.clock, r.zone(), kBuild, store);
        QCOMPARE(source.read().warnings, kDoubt);   // a correction may have been in it
        QVERIFY(source.acknowledgeClock().ok());    // and the next start has a good file again
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.lastSeen()->ms, kT0);
    }

    void aFileOfANewerAppIsNeverReplaced() {
        Rig r;
        const QByteArray newer = "{\"schema\":2,\"x\":1}";
        r.fs.putDurable(kPath, newer);
        FileTimeStore store(r.df, kPath);
        QVERIFY(store.load().ok());
        QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
        QVERIFY(store.flush().ok());
        QCOMPARE(r.fs.readAll(kPath).value(), newer);
    }

    void aLockedFileIsReadLaterAndNotOverwritten() {
        Rig r;
        r.fs.putDurable(kPath, "{\"schema\":1,\"lastSeenUtcMs\":1796900000000,\"correctionMs\":600000}");
        FileTimeStore store(r.df, kPath);
        r.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        QVERIFY(!store.load().ok());
        int waited = 0;
        for (const int ms : r.fs.pauses()) waited += ms;
        QVERIFY2(waited <= FileTimeStore::kMaxPauseMs, qPrintable(QString::number(waited)));
        QVERIFY(store.loadPending());
        TimeSource source(r.clock, r.zone(), kBuild, store);
        source.read();
        QVERIFY(store.setLastSeen(common::UtcMs{kT0}).ok());
        QVERIFY(!store.flush().ok());
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
        // The wall showed the time without it meanwhile, and the operator may have set the Windows clock by that.
        QCOMPARE(source.read().warnings, kDoubt);
        QVERIFY(store.flush().ok());
        {
            FileTimeStore next(r.df, kPath);
            QVERIFY(next.load().ok());
            QVERIFY(next.correctionUnconfirmed());
        }
        QVERIFY(source.acknowledgeClock().ok());
        FileTimeStore next(r.df, kPath);
        QVERIFY(next.load().ok());
        QCOMPARE(next.correctionMs(), std::int64_t(600000));
        QVERIFY(next.lastSeen()->ms >= kT0);
    }

    void theBuildTimeIsSane() {
        QVERIFY(buildTimeFloor().ms >= 1767225600000LL);
        QVERIFY(buildTimeFloor().ms <= common::systemClock().nowUtc().ms + 24LL * 3600 * 1000);
    }
};

QTEST_GUILESS_MAIN(TestIntTimeStore)
#include "test_int_time_store.moc"
