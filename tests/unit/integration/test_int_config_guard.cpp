// The config guard: the retry timer really re-reads and ends the wait; the restore warning (rulings 37 and 43) is remembered across
// restarts, goes when the operator opens the settings, and is not remembered when the mosque's own settings come back.
#include <QtTest>

#include <QLoggingCategory>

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
    session::SessionStore session;
    ConfigGuard* hooked = nullptr;
    config::ConfigStore config;
    ConfigGuard guard;

    explicit Start(MemoryFileOps& fs, int giveUpAfterMs = 60000)
        : files(fs), logger(clock, quiet()), session(files, kDir + QStringLiteral("/session.json"), clock), config(files, kDir, clock, withHook(giveUpAfterMs)),
          guard(config, session, logger) {
        hooked = &guard;
        config.load();
        guard.start();
    }
    void firstPaint() { guard.readSavedNotice(); }
    config::ConfigStoreOptions withHook(int giveUpAfterMs) {
        config::ConfigStoreOptions o = options(giveUpAfterMs);
        o.beforeForeignSave = [this] { hooked->beforeForeignSave(); };
        return o;
    }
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

    /// Ruling 94, with the power cut after every single step on the disk: a start that finds foreign settings as ordinary ones warns.
    void noPowerCutLeavesForeignSettingsWithoutAWarning_data() {
        QTest::addColumn<bool>("backups");
        QTest::addColumn<bool>("giveUp");
        QTest::newRow("backup, at the start") << true << false;
        QTest::newRow("backup, given up") << true << true;
        QTest::newRow("every copy damaged, at the start (ruling 96), then a change") << false << false;
        QTest::newRow("every copy damaged, given up") << false << true;
    }
    void noPowerCutLeavesForeignSettingsWithoutAWarning() {
        QFETCH(bool, backups);
        QFETCH(bool, giveUp);
        int states = 0, foreign = 0, cuts = 0;
        QLoggingCategory::setFilterRules(QStringLiteral("mithnah.*=false"));   // hundreds of starts: their log lines cost minutes under ASan
        struct Restore { ~Restore() { QLoggingCategory::setFilterRules(QString()); } } restore;
        for (bool cut = true; cut; ++cuts) {
            QVERIFY(cuts < 500);
            MemoryFileOps fs;
            saveConfig(fs);
            ruin(fs, !backups);
            if (giveUp) fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
            fs.resetCounters();
            if (!giveUp) fs.failAfterSteps(cuts);
            {
                Start s(fs, 1);
                if (giveUp) {
                    QCOMPARE(s.config.state(), LoadState::Unavailable);
                    fs.resetCounters();
                    fs.failAfterSteps(cuts);
                    QTest::qSleep(3);
                    (void)s.config.retryNow();
                }
                if (!backups) (void)s.config.update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); });
            }
            cut = fs.powerCut();
            for (const auto& disk : fs.powerCutStates()) {
                ++states;
                disk->clearFailures();
                Start next(*disk);
                next.firstPaint();
                if (next.config.state() == LoadState::FirstRun || next.config.state() == LoadState::NotLoaded) continue;
                const bool fromRestore = next.config.health() != ConfigHealth::Normal || next.session.restoreNotice();
                ++foreign;
                QVERIFY2(next.guard.noticeVisible() && fromRestore, qPrintable(QStringLiteral("cut after %1 steps: state %2, name \"%3\"").arg(cuts).arg(int(next.config.state())).arg(next.config.config().mosqueName)));
            }
        }
        QVERIFY2(states > 20 && foreign == states, qPrintable(QStringLiteral("%1 of %2 states after %3 cuts").arg(foreign).arg(states).arg(cuts)));
    }
    void aGiveUpThatCouldNotSaveLeavesNoFlag() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, false);
        fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
        Start s(fs, 1);
        s.firstPaint();
        fs.injectFailure(Op::Replace, kMain, storage::kErrIo, 1);
        QTest::qSleep(3);
        (void)s.config.retryNow();
        QCOMPARE(s.config.state(), LoadState::RestoredFromBackup);
        QVERIFY(!s.config.foreignSaved());
        QVERIFY(s.guard.noticeVisible());   // this run still warns
        QVERIFY(!s.session.restoreNotice());
        QVERIFY(!fs.readAll(QStringLiteral("/data/session.json")).value().contains("restoreNotice"));
        // a later change saves the old settings after all: flag first again
        QVERIFY(s.config.update([](config::Config& c) { c.announcementText = QStringLiteral("نص"); }).ok());
        QVERIFY(s.session.restoreNotice());
    }
    void aFlagFromAnEarlierRestoreSurvivesAFailedSave() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, false);
        { Start s(fs); QVERIFY(s.session.restoreNotice()); }
        ruin(fs, false);
        fs.injectFailure(Op::Replace, kMain, storage::kErrIo, 1);
        Start s(fs);
        QVERIFY(!s.config.foreignSaved());
        QVERIFY(s.session.restoreNotice());
    }
    void aDiskThatRefusesTheNoticeIsTriedAgainAndLoggedOnce() {
        MemoryFileOps fs;
        saveConfig(fs);
        ruin(fs, false);
        QTemporaryDir logs;
        LiveClock clock;
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(clock, lo);
        QVERIFY(logger.open().ok());
        storage::DurableFiles files(fs);
        config::ConfigStore config(files, kDir, clock, Start::options(60000));
        const QString sessionFile = kDir + QStringLiteral("/session.json");
        session::SessionStore session(files, sessionFile, clock);
        ConfigGuard guard(config, session, logger);
        config.load();
        fs.injectFailure(Op::Create, QString(), storage::kErrIo, 1000);
        guard.start();
        QTimer& again = guard.saveAgainTimer();
        for (int i = 0; i < 5; ++i) {
            QVERIFY(again.isActive());   // and it goes on trying
            again.start(0);
            QTest::qWait(5);
        }
        QFile f(logs.filePath(QStringLiteral("mithnah.log")));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll().count("restore notice not saved"), 1);
        fs.clearFailures();
        again.start(0);   // the next try, a minute later
        QTest::qWait(5);
        QVERIFY(!again.isActive());
        session::SessionStore afterACrash(files, sessionFile, clock);
        QVERIFY(afterACrash.restoreNotice());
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
