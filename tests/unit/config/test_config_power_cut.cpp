// Work order 3A with the 3-0 fault injection: cut the power after EVERY file-system step of a ConfigStore operation (and every cut
// write after a partial prefix), take EVERY disk state the cut can leave (core/storage MemoryFileOps::powerCutStates), reboot, load:
// the config is always the complete old one or the complete new one, never defaults, never "unavailable"; a change reported saved
// survives; the rebooted store can save again. The migration case also checks that the migrated file never exists on disk without
// its pre-migration backup.
#include <QtTest>

#include <QLoggingCategory>

#include "config_test_support.h"

using namespace mithnah;
using namespace mithnah::config;
using namespace configtest;
using storage::MemoryFileOps;

namespace {

struct Tally {
    int cutPoints = 0;
    int states = 0;
    int violations = 0;
    QString first;
    void violation(const QString& what) {
        if (violations++ == 0) first = what;
    }
};

using Setup = std::function<void(MemoryFileOps&)>;
/// Runs the operation under test on `fs`; true when it reported success.
using Operation = std::function<bool(MemoryFileOps&)>;
/// Checks one rebooted disk; returns an empty string or the violation.
using Check = std::function<QString(MemoryFileOps&, bool reportedSuccess)>;

Tally run(const Setup& setup, const Operation& op, const Check& check) {
    Tally t;
    MemoryFileOps ref;
    setup(ref);
    ref.resetCounters();
    if (!op(ref)) {
        t.violation(QStringLiteral("reference run failed"));
        return t;
    }
    const int total = ref.steps();
    const QVector<MemoryFileOps::Op> ops = ref.log();
    for (const auto& s : ref.powerCutStates()) {
        ++t.states;
        const QString v = check(*s, true);
        if (!v.isEmpty()) t.violation(QStringLiteral("after a completed operation: ") + v);
    }
    for (int k = 0; k < total; ++k) {
        QVector<int> partials{0};
        if (ops[k] == MemoryFileOps::Op::Write) partials << 1 << 37 << 211 << (1 << 20);
        for (int partial : partials) {
            ++t.cutPoints;
            MemoryFileOps fs;
            setup(fs);
            fs.resetCounters();
            fs.failAfterSteps(k);
            fs.setPartialWriteBytes(partial);
            const bool ok = op(fs);
            for (const auto& s : fs.powerCutStates()) {
                ++t.states;
                const QString v = check(*s, ok);
                if (!v.isEmpty()) t.violation(QStringLiteral("cut after step %1 (partial %2): %3").arg(k).arg(partial).arg(v));
            }
        }
    }
    return t;
}

const common::FakeClock& dayClock(int day) {
    static common::FakeClock clocks[3] = {common::FakeClock(common::UtcMs{kT0}, 3 * 3600),
                                          common::FakeClock(common::UtcMs{kT0 + common::kMsPerDay}, 3 * 3600),
                                          common::FakeClock(common::UtcMs{kT0 + 2 * common::kMsPerDay}, 3 * 3600)};
    return clocks[day];
}

const Config& oldConfig() {
    static const Config c = namedConfig(QStringLiteral("القديم"));
    return c;
}
const Config& newConfig() {
    static const Config c = [] {
        Config n = oldConfig();
        n.mosqueName = QStringLiteral("الجديد");
        n.adjustmentsMinutes[0] = 3;
        n.hijriCorrection = HijriCorrection{1448, 6, 1};
        return n;
    }();
    return c;
}

/// Reboot check of a config change: old or new, nothing else; reported success -> new; the store can save again.
QString checkOldOrNew(MemoryFileOps& disk, bool reportedSuccess, const Config& oldC, bool oldIsFirstRun, int day) {
    Rig rig(disk, dayClock(day));
    const LoadReport r = rig.store.load();
    const Config& got = rig.store.config();
    const bool isOld = oldIsFirstRun ? r.state == LoadState::FirstRun : (got == oldC);
    const bool isNew = got == newConfig() && r.state != LoadState::FirstRun;
    if (r.state == LoadState::Unavailable || r.state == LoadState::ResetToDefaults || r.state == LoadState::ReadOnlyNewerSchema)
        return QStringLiteral("load state %1 (%2)").arg(int(r.state)).arg(r.errorCode);
    if (!isOld && !isNew) return QStringLiteral("config is neither old nor new: mosque=%1").arg(got.mosqueName);
    if (reportedSuccess && !isNew) return QStringLiteral("a change reported saved was lost");
    if (!rig.store.update([](Config& c) { c.imamName = QStringLiteral("بعد الإقلاع"); }).ok())
        return QStringLiteral("cannot save after reboot");
    Rig again(disk, dayClock(day));
    again.store.load();
    if (again.store.config().imamName != QStringLiteral("بعد الإقلاع")) return QStringLiteral("save after reboot not durable");
    return QString();
}

}  // namespace

class TestConfigPowerCut : public QObject {
    Q_OBJECT
private:
    void report(const char* name, const Tally& t) {
        qInfo("scenario=%s cut_points=%d states_checked=%d violations=%d", name, t.cutPoints, t.states, t.violations);
        if (t.violations) QFAIL(qPrintable(QStringLiteral("%1: %2").arg(QLatin1String(name), t.first)));
        QVERIFY(t.cutPoints >= 5);
        QVERIFY(t.states > t.cutPoints);
    }

private slots:
    void initTestCase() {
        // Thousands of expected warnings (cut writes) would hit QtTest's message cap and hide the tallies.
        QLoggingCategory::setFilterRules(QStringLiteral("mithnah.config.warning=false\nmithnah.config.info=false"));
    }

    // A change on an existing config, same day as the last backup (main file + its last-good).
    void updateExistingConfig() {
        const Setup setup = [](MemoryFileOps& fs) {
            fs.putDurable(kConfig, bytesOf(oldConfig()));
            Rig warm(fs, dayClock(0));
            warm.store.load();  // takes today's backup
        };
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0));
            rig.store.load();
            return rig.store.update([](Config& c) { c = newConfig(); }).ok();
        };
        report("update", run(setup, op, [](MemoryFileOps& d, bool ok) { return checkOldOrNew(d, ok, oldConfig(), false, 0); }));
    }

    // Ruling 60: the same change while last-good can be neither read nor replaced. Skipping it must not cost main its atomicity. The second
    // half of the operation is the next start. After the reboot the old last-good can be read again: it must never win over main.
    void updateWithAStuckLastGood() {
        const Setup setup = [](MemoryFileOps& fs) {
            fs.putDurable(kConfig, bytesOf(oldConfig()));
            fs.putDurable(kConfig + QStringLiteral(".last-good"), bytesOf(namedConfig(QStringLiteral("أقدم"))));
            Rig warm(fs, dayClock(0));
            warm.store.load();
            fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig + QStringLiteral(".last-good"), storage::kErrIo, 1000000);
            fs.injectFailure(MemoryFileOps::Op::Replace, kConfig + QStringLiteral(".last-good"), storage::kErrIo, 1000000);
        };
        const Operation op = [](MemoryFileOps& fs) {
            {
                Rig rig(fs, dayClock(0));
                rig.store.load();
                if (!rig.store.update([](Config& c) { c = newConfig(); }).ok()) return false;
            }
            Rig again(fs, dayClock(0));
            again.store.load();
            return again.store.config() == newConfig() && !again.store.lastGoodIssue().isEmpty();
        };
        report("stuck-last-good", run(setup, op, [](MemoryFileOps& d, bool ok) { return checkOldOrNew(d, ok, oldConfig(), false, 0); }));
    }

    // First change of a new day: load writes the daily backup, then the change is saved.
    void updateOnANewDay() {
        const Setup setup = [](MemoryFileOps& fs) {
            fs.putDurable(kConfig, bytesOf(oldConfig()));
            Rig warm(fs, dayClock(0));
            warm.store.load();
        };
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(1));
            rig.store.load();
            return rig.store.update([](Config& c) { c = newConfig(); }).ok();
        };
        report("new-day", run(setup, op, [](MemoryFileOps& d, bool ok) { return checkOldOrNew(d, ok, oldConfig(), false, 1); }));
    }

    // The very first save (legacy import on first run): no file before, the backup directory is created by the write.
    void firstSaveOnFirstRun() {
        const Setup setup = [](MemoryFileOps&) {};
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0));
            rig.store.load();
            return rig.store.replaceAll(newConfig()).ok();
        };
        report("first-run", run(setup, op, [](MemoryFileOps& d, bool ok) { return checkOldOrNew(d, ok, oldConfig(), true, 0); }));
    }

    // Undo is a save like any other.
    void undoAChange() {
        const Setup setup = [](MemoryFileOps& fs) { fs.putDurable(kConfig, bytesOf(oldConfig())); };
        const Operation op = [](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0));
            rig.store.load();
            // Set up in the same process (undo is RAM only): change to old -> X, then undo back to old... reversed here so that
            // "new" is the undone state: start from new.
            return rig.store.update([](Config& c) { c = newConfig(); }).ok() &&
                   rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("مؤقت"); }).ok() && rig.store.undo().ok();
        };
        // After any cut the disk holds old, new, or the temporary name; the temporary one is a complete config of its own.
        const Check check = [](MemoryFileOps& d, bool ok) -> QString {
            Rig rig(d, dayClock(0));
            const LoadReport r = rig.store.load();
            if (r.state != LoadState::Loaded && r.state != LoadState::RestoredFromLastGood) return QStringLiteral("bad state");
            const QString m = rig.store.config().mosqueName;
            if (m != QStringLiteral("القديم") && m != QStringLiteral("الجديد") && m != QStringLiteral("مؤقت"))
                return QStringLiteral("torn config: ") + m;
            if (ok && !(rig.store.config() == newConfig())) return QStringLiteral("undone state lost");
            return QString();
        };
        report("undo", run(setup, op, check));
    }

    // Migration on load: the migrated file never exists without its durable pre-migration backup, and every reboot migrates to
    // the same result.
    void migrateOnLoad() {
        QJsonObject v2 = configToJson(oldConfig());
        v2.remove(QStringLiteral("mosqueName"));
        v2.insert(QStringLiteral("oldName"), QStringLiteral("مسجد قديم"));
        v2.insert(QStringLiteral("schemaVersion"), 2);
        const QByteArray original = QJsonDocument(v2).toJson();
        auto options = [] {
            ConfigStoreOptions o;
            o.migrations = MigrationChain({MigrationStep{2, [](const QJsonObject& in) -> common::Result<QJsonObject> {
                                                             QJsonObject out = in;
                                                             out.insert(QStringLiteral("mosqueName"), in.value(QStringLiteral("oldName")));
                                                             out.remove(QStringLiteral("oldName"));
                                                             return out;
                                                         }}});
            return o;
        };
        const Setup setup = [original](MemoryFileOps& fs) { fs.putDurable(kConfig, original); };
        const Operation op = [options](MemoryFileOps& fs) {
            Rig rig(fs, dayClock(0), options());
            return rig.store.load().state == LoadState::Loaded &&
                   QJsonDocument::fromJson(fs.readAll(kConfig).valueOr(QByteArray())).object().value(QStringLiteral("schemaVersion")).toInt() == 3;
        };
        const QString bk = QStringLiteral("/data/backups/config.pre-migration-v2.json");
        const Check check = [&](MemoryFileOps& d, bool ok) -> QString {
            storage::DurableFiles files(d);
            const auto main = files.readDurable(kConfig, [](const QByteArray& b) { return judgeConfigBytes(b, 2); });
            if (!main) return QStringLiteral("main unreadable: ") + QString::fromStdString(main.error().code);
            const int version = QJsonDocument::fromJson(main.value().bytes).object().value(QStringLiteral("schemaVersion")).toInt();
            if (version == 3) {
                const auto b = files.readDurable(bk, &ConfigBackups::judge);
                if (!b) return QStringLiteral("migrated main without a durable pre-migration backup");
                if (QJsonDocument::fromJson(b.value().bytes).object().value(QStringLiteral("config")).toObject() !=
                    QJsonDocument::fromJson(original).object())
                    return QStringLiteral("backup differs from the original");
            } else if (ok) {
                return QStringLiteral("migration reported done but main is v%1").arg(version);
            }
            Rig rig(d, dayClock(0), options());
            if (rig.store.load().state != LoadState::Loaded) return QStringLiteral("reboot load failed");
            if (rig.store.config().mosqueName != QStringLiteral("مسجد قديم")) return QStringLiteral("migrated value lost");
            return QString();
        };
        report("migrate", run(setup, op, check));
    }
};

QTEST_GUILESS_MAIN(TestConfigPowerCut)
#include "test_config_power_cut.moc"
