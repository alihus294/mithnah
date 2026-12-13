// Phase 7 rulings 73 and 75: the order in which the stale mark, config.json and its last-good reach the disk, checked with the power cut after
// every step (power_cut_support.h). No cut may leave an old last-good that is trusted silently, nor a fresh one that is skipped for good.
#include <QtTest>

#include <QLoggingCategory>

#include "power_cut_support.h"

using namespace powercut;

class TestConfigStaleMarkPowerCut : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() { QLoggingCategory::setFilterRules(QStringLiteral("mithnah.config.warning=false\nmithnah.config.info=false")); }

    // Ruling 75, the order of mark, main and last-good. After any cut: main is damaged on top (before or after the next start), and the old
    // last-good must not be what comes back as if nothing had happened, unless it is the version right before the one that was in main.
    void staleMarkWhileSavingWithAStuckLastGood() {
        const Config ancient = namedConfig(QStringLiteral("عتيق"));
        const Setup setup = [&](MemoryFileOps& fs) {
            fs.putDurable(kConfig, bytesOf(oldConfig()));
            fs.putDurable(kLastGoodPath, bytesOf(ancient));
            Rig warm(fs, dayClock(0));
            warm.store.load();
            fs.injectFailure(MemoryFileOps::Op::Replace, kLastGoodPath, storage::kErrIo, 1000000);
        };
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0));
            rig.store.load();
            return rig.store.update([](Config& c) { c = newConfig(); }).ok();
        };
        const auto check = [&](bool startBefore) {
            return [&, startBefore](MemoryFileOps& d, bool) -> QString {
                const bool newInMain = d.readAll(kConfig).valueOr(QByteArray()) == bytesOf(newConfig());
                if (startBefore) Rig(d, dayClock(0)).store.load();
                d.putDurable(kConfig, QByteArrayLiteral("{torn"));
                Rig rig(d, dayClock(0));
                const LoadState s = rig.store.load().state;
                if (s == LoadState::RestoredFromLastGood) return newInMain ? QStringLiteral("a stale last-good was trusted") : QString();
                if (s != LoadState::RestoredFromBackup) return QStringLiteral("state %1").arg(int(s));
                return rig.store.config() == oldConfig() || rig.store.config() == newConfig() ? QString() : QStringLiteral("wrong backup");
            };
        };
        report("stale-mark", run(setup, op, check(false)));
        report("stale-mark, start first", run(setup, op, check(true)));
    }

    // Ruling 94: the hook saves the warning. After any cut a main that holds a backup or the defaults has the warning next to it.
    void theWarningIsOnTheDiskBeforeAForeignMain_data() {
        QTest::addColumn<bool>("backup");
        QTest::addColumn<bool>("giveUp");
        QTest::newRow("backup at load") << true << false;
        QTest::newRow("defaults at load") << false << false;
        QTest::newRow("backup at the give-up") << true << true;
        QTest::newRow("defaults at the give-up") << false << true;
    }
    void theWarningIsOnTheDiskBeforeAForeignMain() {
        QFETCH(bool, backup);
        QFETCH(bool, giveUp);
        const QString flag = QStringLiteral("/data/session.json");
        const Setup setup = [&](MemoryFileOps& fs) {
            if (backup) {
                fs.putDurable(kConfig, bytesOf(oldConfig()));
                Rig warm(fs, dayClock(0));
                warm.store.load();
            }
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            fs.putDurable(kLastGoodPath, QByteArrayLiteral("{torn too"));
            if (giveUp) fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGoodPath, storage::kErrIo, 1000000);
        };
        const Operation op = [&](MemoryFileOps& fs) {
            common::FakeClock clk = dayClock(0);
            storage::DurableFiles session(fs);
            ConfigStoreOptions o;
            o.beforeForeignSave = [&] { (void)session.writeDurable(flag, "notice"); };
            Rig rig(fs, clk, o);
            rig.store.load();
            for (int i = 0; i < 20 && rig.store.retryPending(); ++i) {
                clk.advanceMs(rig.store.retryDueInMs());
                rig.store.retryIfDue();
            }
            return rig.store.foreignSaved();
        };
        const Check check = [&](MemoryFileOps& d, bool) -> QString {
            const bool foreign = d.readAll(kConfig).valueOr(QByteArray()) != QByteArrayLiteral("{torn");
            return foreign && d.readAll(flag).valueOr(QByteArray()) != "notice" ? QStringLiteral("a foreign main without the warning") : QString();
        };
        report("warning first", run(setup, op, check));
    }

    // The way back: last-good can be replaced again. After any cut one more save is enough to have it trusted, and a last-good that already
    // equals main does not even need the save.
    void staleMarkGoesWithAReplacedLastGood() {
        const Setup setup = [](MemoryFileOps& fs) {
            fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("أول"))));
            fs.putDurable(kLastGoodPath, bytesOf(namedConfig(QStringLiteral("عتيق"))));
            fs.injectFailure(MemoryFileOps::Op::Replace, kLastGoodPath, storage::kErrIo, 1000000);
            Rig warm(fs, dayClock(0));
            warm.store.load();
            (void)warm.store.update([](Config& c) { c = oldConfig(); });
            fs.clearFailures();
        };
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0));
            rig.store.load();
            return rig.store.update([](Config& c) { c = newConfig(); }).ok() && !fs.exists(storage::DurableFiles::staleMarkPath(kConfig));
        };
        const Check check = [](MemoryFileOps& d, bool) -> QString {
            const QByteArray main = d.readAll(kConfig).valueOr(QByteArray());
            const bool fresh = d.readAll(kLastGoodPath).valueOr(QByteArray()) == main;
            const QString mark = storage::DurableFiles::staleMarkPath(kConfig);
            if (main == bytesOf(newConfig()) && d.exists(mark)) return QStringLiteral("main written before the mark was gone");
            Rig rig(d, dayClock(0));
            rig.store.load();
            if (fresh && d.exists(mark)) return QStringLiteral("a fresh last-good is still marked after a start");
            if (!rig.store.update([](Config& c) { c.imamName = QStringLiteral("بعد"); }).ok()) return QStringLiteral("cannot save");
            d.putDurable(kConfig, QByteArrayLiteral("{torn"));
            Rig again(d, dayClock(0));
            if (again.store.load().state != LoadState::RestoredFromLastGood) return QStringLiteral("a fresh last-good was skipped");
            return bytesOf(again.store.config()) == main ? QString() : QStringLiteral("not the previous version");
        };
        report("stale-mark removal", run(setup, op, check));
    }

    // Rulings 13 and 73 with the mark: main is torn and last-good, the newest copy, cannot be read; the store gives up. Until the new main is on the
    // disk last-good is still the newest copy and comes back with a restart; from then on it is stale.
    void staleMarkAtTheGiveUp_data() {
        QTest::addColumn<bool>("backup");
        QTest::newRow("a backup is restored") << true;
        QTest::newRow("the defaults are saved") << false;
    }
    void staleMarkAtTheGiveUp() {
        QFETCH(bool, backup);
        const Setup setup = [&](MemoryFileOps& fs) {
            if (backup) {
                fs.putDurable(kConfig, bytesOf(oldConfig()));
                Rig warm(fs, dayClock(0));
                warm.store.load();
            }
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            fs.putDurable(kLastGoodPath, bytesOf(newConfig()));
            fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGoodPath, storage::kErrIo, 1000000);
        };
        const Operation op = [&](MemoryFileOps& fs) {
            common::FakeClock clk = dayClock(0);
            Rig rig(fs, clk);
            rig.store.load();
            for (int i = 0; i < 20 && rig.store.retryPending(); ++i) {
                clk.advanceMs(rig.store.retryDueInMs());
                rig.store.retryIfDue();
            }
            return rig.store.state() == (backup ? LoadState::RestoredFromBackup : LoadState::ResetToDefaults) && fs.exists(kConfig) &&
                   fs.readAll(kConfig).valueOr(QByteArray()) == bytesOf(rig.store.config());
        };
        const Check check = [&](MemoryFileOps& d, bool) -> QString {
            const bool written = d.readAll(kConfig).valueOr(QByteArray()) != QByteArrayLiteral("{torn");
            {
                Rig rig(d, dayClock(0));
                const LoadState s = rig.store.load().state;
                if (!written) {
                    if (s != LoadState::RestoredFromLastGood || !(rig.store.config() == newConfig()))
                        return QStringLiteral("the newest copy was skipped: state %1").arg(int(s));
                    return QString();
                }
                if (s != LoadState::Loaded) return QStringLiteral("not an ordinary start: state %1").arg(int(s));
            }
            d.putDurable(kConfig, QByteArrayLiteral("{torn"));
            Rig rig(d, dayClock(0));
            const LoadState s = rig.store.load().state;
            return s == LoadState::RestoredFromBackup ? QString() : QStringLiteral("a stale last-good was trusted: state %1").arg(int(s));
        };
        report("stale-mark at the give-up", run(setup, op, check));
    }
};

QTEST_GUILESS_MAIN(TestConfigStaleMarkPowerCut)
#include "test_config_stale_mark_power_cut.moc"
