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
constexpr std::int64_t kT0 = 1797000000000LL;
constexpr common::UtcMs kBuild{1796000000000LL};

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
        QCOMPARE(source.read().warnings, unsigned(kTimeWarningNone));
        QVERIFY(store.flush().ok());   // and the next start has a good file again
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
        QVERIFY(!store.flush().ok());
        r.fs.clearFailures();
        QVERIFY(store.load().ok());
        QCOMPARE(source.read().correctionMs, std::int64_t(600000));
        QVERIFY(store.flush().ok());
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
