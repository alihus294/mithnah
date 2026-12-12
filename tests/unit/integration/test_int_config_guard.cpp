// The config guard: the retry timer really re-reads and ends the wait; the restore warning (rulings 37 and 43) is remembered across
// restarts, goes when the operator opens the settings, and is not remembered when the mosque's own settings come back.
#include <QtTest>

#include "common/clock.h"
#include "integration/config_guard.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::integration;
using config::ConfigHealth;
using config::LoadState;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {

const QString kDir = QStringLiteral("/data");
const QString kMain = QStringLiteral("/data/config.json");
const QString kLastGood = QStringLiteral("/data/config.json.last-good");

/// The store reads time from a clock that follows the test's real waiting.
class LiveClock final : public common::Clock {
public:
    LiveClock() { t_.start(); }
    common::ClockReading read() const override { return common::FakeClock(common::UtcMs{1797000000000LL + jumpMs + t_.elapsed()}, 10800).read(); }
    std::int64_t jumpMs = 0;   ///< somebody sets the PC's clock

private:
    QElapsedTimer t_;
};

log::LoggerOptions quiet() {
    log::LoggerOptions o;
    o.minLevel = log::Level::Critical;
    o.directory = QDir::tempPath() + QStringLiteral("/never-written");
    return o;
}

struct Start {
    storage::DurableFiles files;
    LiveClock clock;
    log::Logger logger;
    config::ConfigStore config;
    session::SessionStore session;
    ConfigGuard guard;

    explicit Start(MemoryFileOps& fs, int giveUpAfterMs = 60000)
        : files(fs), logger(clock, quiet()), config(files, kDir, clock, options(giveUpAfterMs)), session(files, kDir + QStringLiteral("/session.json"), clock),
          guard(config, session, logger) {
        config.load();
        guard.start();
    }
    void firstPaint() { guard.readSavedNotice(); }
    static config::ConfigStoreOptions options(int giveUpAfterMs) {
        config::ConfigStoreOptions o;
        o.ensureDir = [](const QString&) { return true; };
        o.retryInitialMs = 60;
        o.retryMaxMs = 120;
        o.giveUpAfterMs = giveUpAfterMs;
        return o;
    }
};

/// A disk with a saved config, its daily backup and (after the second save) a last-good copy.
void saveConfig(MemoryFileOps& fs) {
    Start s(fs);
    QVERIFY(s.config.update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد النور"); }).ok());
    QVERIFY(s.config.update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); }).ok());
}

void ruin(MemoryFileOps& fs, bool backupsToo) {
    fs.putDurable(kMain, "ruined");
    fs.putDurable(kLastGood, "ruined too");
    if (!backupsToo) return;
    const auto names = fs.listFiles(QStringLiteral("/data/backups"));
    for (const QString& n : names.value()) QVERIFY(fs.remove(QStringLiteral("/data/backups/") + n).ok());
}

}  // namespace

class TestIntConfigGuard : public QObject {
    Q_OBJECT
private slots:
    void aHealthyStartArmsNothingAndReadsNothing() {
        MemoryFileOps fs;
        saveConfig(fs);
        Start s(fs);
        QCOMPARE(s.guard.retryTimerMs(), -1);
        QVERIFY(!s.guard.noticeVisible());
        s.firstPaint();
        QVERIFY(!s.guard.noticeVisible());
        QVERIFY(!fs.exists(kDir + QStringLiteral("/session.json")));
    }

    void theTimerBringsTheSettingsBack() {
        MemoryFileOps fs;
        saveConfig(fs);
        fs.injectFailure(Op::ReadAll, kMain, storage::kErrTransient, 1000);
        Start s(fs);
        QCOMPARE(s.config.state(), LoadState::Degraded);
        QVERIFY(s.guard.retryTimerMs() > 0);
        QVERIFY(!s.guard.noticeVisible());   // last-good is the mosque's own
        QTest::qWait(150);
        QCOMPARE(s.config.state(), LoadState::Degraded);
        QVERIFY(s.guard.retryTimerMs() > 0);   // armed again after a failed retry
        fs.clearFailures();
        QTRY_COMPARE(s.config.state(), LoadState::Loaded);
        QVERIFY(s.config.isWritable());
        QTRY_COMPARE(s.guard.retryTimerMs(), -1);
    }

    // CR-1b point 7: the store counts its waits on the wall clock, so a clock set forward makes every wait look over. A timer armed once per
    // wait still waits; a poll would ask at once and give the mosque's own settings up too early.
    void aClockSetForwardDoesNotShortenTheWait() {
        MemoryFileOps fs;
        saveConfig(fs);
        fs.putDurable(kMain, "ruined");
        fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
        Start s(fs, 600);
        QElapsedTimer waited;
        waited.start();
        QCOMPARE(s.config.state(), LoadState::Unavailable);
        QTimer jumps;
        connect(&jumps, &QTimer::timeout, &s.config, [&s] { s.clock.jumpMs += 3600 * 1000; });
        jumps.start(10);
        QTRY_COMPARE(s.config.state(), LoadState::RestoredFromBackup);
        QVERIFY2(waited.elapsed() >= 500, qPrintable(QString::number(waited.elapsed())));   // 600 less the coarse timer's early firing
    }

    void aRestoreFromABackupWarnsAcrossRestartsUntilTheSettingsAreOpened() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, false);
        {
            Start s(fs);
            QCOMPARE(s.config.health(), ConfigHealth::RestoredFromBackup);
            QVERIFY(s.guard.noticeVisible());
        }   // the power goes before anything else happens
        {
            Start s(fs);
            QCOMPARE(s.config.health(), ConfigHealth::Normal);   // the restored file is an ordinary one now
            QSignalSpy changed(&s.guard, &ConfigGuard::noticeChanged);
            s.firstPaint();
            QVERIFY(s.guard.noticeVisible());
            QCOMPARE(changed.count(), 1);
            QVERIFY(s.session.record(QStringLiteral("kumayl"), 2).ok());
            s.guard.settingsOpened();
            QVERIFY(!s.guard.noticeVisible());
            QCOMPARE(changed.count(), 2);
        }
        Start s(fs);
        s.firstPaint();
        QVERIFY(!s.guard.noticeVisible());
    }

    void defaultsWarnToo() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, true);
        {
            Start s(fs);
            QCOMPARE(s.config.health(), ConfigHealth::Defaults);
            QVERIFY(s.guard.noticeVisible());
            QVERIFY(s.config.update([](config::Config& c) { c.mosqueName = QStringLiteral("م"); }).ok());
            QVERIFY(s.guard.noticeVisible());
        }
        Start s(fs);
        s.firstPaint();
        QVERIFY(s.guard.noticeVisible());
    }

    void aWaitThatEndsWellIsNotRemembered() {
        MemoryFileOps fs;
        saveConfig(fs);
        fs.putDurable(kMain, "ruined");
        fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 1000);
        {
            Start s(fs);
            QCOMPARE(s.config.state(), LoadState::Unavailable);
            QVERIFY(s.guard.noticeVisible());   // an older backup is on the wall meanwhile
            fs.clearFailures();
            QTRY_COMPARE(s.config.health(), ConfigHealth::Normal);
            QVERIFY(!s.guard.noticeVisible());
        }
        Start s(fs);
        s.firstPaint();
        QVERIFY(!s.guard.noticeVisible());
    }

    void aWaitThatIsGivenUpIsRemembered() {
        MemoryFileOps fs;
        saveConfig(fs);
        fs.putDurable(kMain, "ruined");
        fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
        {
            Start s(fs, 300);
            QCOMPARE(s.config.state(), LoadState::Unavailable);
            QTRY_COMPARE(s.config.state(), LoadState::RestoredFromBackup);
            QVERIFY(s.config.isWritable());
        }
        Start s(fs);
        s.firstPaint();
        QVERIFY(s.guard.noticeVisible());
    }

    void anEarlierRestoreStaysRememberedThroughALock() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, false);
        { Start s(fs); }
        fs.injectFailure(Op::ReadAll, kMain, storage::kErrTransient, 8);
        Start s(fs);
        s.firstPaint();
        QTRY_COMPARE(s.config.state(), LoadState::Loaded);
        QVERIFY(s.guard.noticeVisible());
    }
};

QTEST_GUILESS_MAIN(TestIntConfigGuard)
#include "test_int_config_guard.moc"
