// Work order 3A: ConfigStore load states, the single mutation entry (order: validate, diff, save, then memory/undo/signal),
// the newer-schema read-only state, transient errors, daily and pre-migration backups, and the real file system.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QThread>

#include "config_test_support.h"

using namespace mithnah;
using namespace mithnah::config;
using namespace configtest;
using storage::MemoryFileOps;

namespace {

common::FakeClock clockAt(std::int64_t ms = kT0) { return common::FakeClock(common::UtcMs{ms}, 3 * 3600); }

bool writesHappened(const MemoryFileOps& fs) {
    for (MemoryFileOps::Op op : fs.log()) {
        if (op == MemoryFileOps::Op::Create || op == MemoryFileOps::Op::Write || op == MemoryFileOps::Op::Replace ||
            op == MemoryFileOps::Op::Remove)
            return true;
    }
    return false;
}

QByteArray newerSchemaFile() {
    QJsonObject j = configToJson(namedConfig(QStringLiteral("مسجد المستقبل")));
    j.insert(QStringLiteral("schemaVersion"), 4);
    j.insert(QStringLiteral("someFutureField"), QJsonArray{1, 2});
    return QJsonDocument(j).toJson();
}

/// A synthetic v2 -> v3 step: renames "oldName" to "mosqueName" (the production chain is empty, see migrations.h).
MigrationChain syntheticChain(bool failing = false) {
    return MigrationChain({MigrationStep{2, [failing](const QJsonObject& in) -> common::Result<QJsonObject> {
                                             if (failing) return common::Error{"test.fail", "synthetic failure"};
                                             QJsonObject out = in;
                                             out.insert(QStringLiteral("mosqueName"), in.value(QStringLiteral("oldName")));
                                             out.remove(QStringLiteral("oldName"));
                                             return out;
                                         }}});
}

QByteArray v2File() {
    QJsonObject j = configToJson(namedConfig(QStringLiteral("x")));
    j.remove(QStringLiteral("mosqueName"));
    j.insert(QStringLiteral("oldName"), QStringLiteral("مسجد قديم"));
    j.insert(QStringLiteral("schemaVersion"), 2);
    return QJsonDocument(j).toJson();
}

/// What the app's timer does with a waiting store, for `ms` at most or until it stops waiting. Returns the time that passed.
std::int64_t runRetries(ConfigStore& store, common::FakeClock& clk, std::int64_t ms) {
    std::int64_t passed = 0;
    while (store.retryPending() && passed + store.retryDueInMs() <= ms) {
        const std::int64_t step = store.retryDueInMs();
        clk.advanceMs(step);
        passed += step;
        store.retryIfDue();
    }
    return passed;
}

const QString kLastGood = kConfig + QStringLiteral(".last-good");
QString slotPath(int k) { return QStringLiteral("/data/backups/config.daily-%1.json").arg(k); }

/// Main torn; last-good holds the newest settings ("الأحدث"); today's backup an older state ("قديم").
void breakMain(MemoryFileOps& fs, const common::FakeClock& clk) {
    Rig rig(fs, clk);
    rig.store.load();
    (void)rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("قديم"); });
    (void)rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("الأحدث"); });
    (void)rig.store.update([](Config& c) { c.hideAsr = true; });
    fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
}

/// The first slot, with its own last-good.
void removeTodaysBackup(MemoryFileOps& fs) {
    (void)fs.remove(slotPath(0));
    (void)fs.remove(slotPath(0) + QStringLiteral(".last-good"));
}

}  // namespace

class TestConfigStore : public QObject {
    Q_OBJECT
private slots:
    void firstRunWritesNothingUntilTheFirstChange() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QVERIFY(!rig.store.isWritable());
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("أ"); })), std::string(kErrNotLoaded));
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::FirstRun);
        QVERIFY(rig.store.isFirstRun());
        QVERIFY(rig.store.config() == defaultConfig());
        QVERIFY(!writesHappened(fs));
        QVERIFY(fs.paths().isEmpty());
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("مسجد الكوفة"); }).ok());
        QCOMPARE(rig.store.state(), LoadState::Loaded);
        QVERIFY(fs.exists(kConfig));
        QCOMPARE(spy.count(), 1);
    }

    void replaceAllOnFirstRunAlwaysWrites() {
        // The legacy importer (3C) calls replaceAll() on FirstRun; even a config equal to the defaults must create the file, so
        // the import does not run again on every start.
        MemoryFileOps fs;
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        const auto r = rig.store.replaceAll(defaultConfig());
        QVERIFY(r.ok());
        QVERIFY(r.value().fields.isEmpty());
        QCOMPARE(spy.count(), 0);
        QVERIFY(fs.exists(kConfig));
        QVERIFY(!rig.store.isFirstRun());
    }

    void loadsAndRepairsFields() {
        MemoryFileOps fs;
        QJsonObject j = configToJson(namedConfig(QStringLiteral("مسجد")));
        QJsonObject adj = j.value(QStringLiteral("adjustmentsMinutes")).toObject();
        adj.insert(QStringLiteral("fajr"), 1e12);
        j.insert(QStringLiteral("adjustmentsMinutes"), adj);
        fs.putDurable(kConfig, QJsonDocument(j).toJson());
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::Loaded);
        QCOMPARE(r.issues, QStringList{QStringLiteral("adjustmentsMinutes.fajr")});
        QCOMPARE(rig.store.config().adjustmentsMinutes[0], 0);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("مسجد"));
    }

    void corruptMainFallsBackToLastGood() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, QByteArrayLiteral("{\"schemaVersion\":3,\"mos"));
        fs.putDurable(storage::DurableFiles::lastGoodPath(kConfig), bytesOf(namedConfig(QStringLiteral("آخر نسخة سليمة"))));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::RestoredFromLastGood);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("آخر نسخة سليمة"));
        QVERIFY(!r.corruptAside.isEmpty());
        QVERIFY(fs.exists(r.corruptAside));
        QVERIFY(rig.store.isWritable());
    }

    void bothCorruptRestoresNewestDailyBackup() {
        MemoryFileOps fs;
        const auto clk0 = clockAt(kT0 - 3 * common::kMsPerDay);
        {  // three days of history: one backup per day
            Rig rig(fs, clk0);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("اليوم الأول"); }).ok());
        }
        const auto clk1 = clockAt(kT0 - 1 * common::kMsPerDay);
        {
            Rig rig(fs, clk1);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("أمس"); }).ok());
        }
        fs.putDurable(kConfig, QByteArrayLiteral("garbage"));
        fs.putDurable(storage::DurableFiles::lastGoodPath(kConfig), QByteArrayLiteral("also garbage"));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::RestoredFromBackup);
        // Yesterday's backup was taken at its first load (before that day's change): the previous day's name.
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("اليوم الأول"));
        // ...and saved as the main file again.
        Rig again(fs, clk);
        QCOMPARE(again.store.load().state, LoadState::Loaded);
    }

    void nothingReadableResetsToDefaults() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, QByteArrayLiteral("\xff\xfe"));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::ResetToDefaults);
        QCOMPARE(r.errorCode, QString::fromLatin1(storage::kErrCorrupt));
        QVERIFY(rig.store.config() == defaultConfig());
        QVERIFY(rig.store.isWritable());
        QCOMPARE(fs.readAll(kConfig).value(), bytesOf(defaultConfig()));  // ruling 96
        QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
        // The corrupt bytes were copied aside and are still there.
        QVERIFY(fs.exists(storage::DurableFiles::corruptAsidePath(kConfig, 1)));
    }

    // Ruling 96: every copy is damaged. The defaults are saved at once, the next start is an ordinary one, and what support could still use is
    // there weeks later: each damaged file, byte for byte, in its place or copied aside.
    void everyCopyDamagedSavesTheDefaultsAndKeepsTheDamagedFiles() {
        for (const bool mainMissing : {false, true}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            QVector<QByteArray> damaged{QByteArrayLiteral("{torn main"), QByteArrayLiteral("{torn last-good")};
            if (!mainMissing) fs.putDurable(kConfig, damaged[0]);
            fs.putDurable(kLastGood, damaged[1]);
            for (int k = 0; k < 3; ++k) {
                damaged.append("{torn backup " + QByteArray::number(k));
                fs.putDurable(slotPath(k), damaged.last());
            }
            if (mainMissing) damaged.removeFirst();
            {
                Rig rig(fs, clk);
                QCOMPARE(rig.store.load().state, LoadState::ResetToDefaults);
                QVERIFY(rig.store.health() == ConfigHealth::Defaults);
                QCOMPARE(fs.readAll(kConfig).value(), bytesOf(defaultConfig()));
            }
            {
                Rig rig(fs, clk);
                QCOMPARE(rig.store.load().state, LoadState::Loaded);
                QVERIFY(rig.store.health() == ConfigHealth::Normal);
            }
            for (int day = 0; day < 20; ++day) {
                Rig rig(fs, clk);
                rig.store.load();
                QVERIFY(rig.store.update([day](Config& c) { c = namedConfig(QString::number(day)); }).ok());
                clk.advanceMs(common::kMsPerDay);
            }
            for (const QByteArray& bytes : damaged) {
                bool kept = false;
                for (const QString& p : fs.paths()) kept = kept || fs.readAll(p).value() == bytes;
                QVERIFY2(kept, bytes.constData());
            }
        }
        // A damaged main that cannot be copied aside is not replaced; the next start tries again.
        MemoryFileOps fs;
        const auto clk = clockAt();
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        fs.injectFailure(MemoryFileOps::Op::Create, storage::DurableFiles::corruptAsidePath(kConfig, 1), storage::kErrNoSpace, 100);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::ResetToDefaults);
        QCOMPARE(fs.readAll(kConfig).value(), QByteArrayLiteral("{torn"));
    }

    // Ruling 94: the hook runs before anything of a foreign write is on the disk, in every way such a write comes about, and never otherwise.
    void beforeForeignSave_data() {
        QTest::addColumn<QString>("origin");
        for (const char* o : {"backup at load", "missing files, backup", "stale last-good", "every copy damaged", "give-up, backup", "give-up, defaults"})
            QTest::newRow(o) << QString::fromLatin1(o);
    }
    void beforeForeignSave() {
        QFETCH(QString, origin);
        using Op = MemoryFileOps::Op;
        for (const bool firstWriteFails : {false, true}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            breakMain(fs, clk);
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            if (origin == "missing files, backup") {
                QVERIFY(fs.remove(kConfig).ok());
                QVERIFY(fs.remove(kLastGood).ok());
            } else if (origin == "stale last-good") {
                fs.putDurable(kLastGood, bytesOf(namedConfig(QStringLiteral("عتيق"))));
                fs.putDurable(storage::DurableFiles::staleMarkPath(kConfig), "stale\n");
                removeTodaysBackup(fs);
            } else if (origin == "every copy damaged") {
                removeTodaysBackup(fs);
            } else if (origin == "give-up, backup") {
                fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            } else if (origin == "give-up, defaults") {
                fs.injectFailure(Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
            }
            if (firstWriteFails) fs.injectFailure(Op::Replace, kConfig, storage::kErrNoSpace, 1);
            const QByteArray before = fs.readAll(kConfig).valueOr(QByteArray());
            // Main, its last-good and the mark, with what is in them. (The list of kept backups is written earlier, and is no settings.)
            const auto settingsFiles = [&fs] {
                QMap<QString, QByteArray> m;
                for (const QString& p : fs.paths())
                    if (p == kConfig || p == kLastGood || p == storage::DurableFiles::staleMarkPath(kConfig)) m.insert(p, fs.readAll(p).valueOr("unreadable"));
                return m;
            };
            const auto filesBefore = settingsFiles();
            int calls = 0;
            ConfigStoreOptions o;
            o.beforeForeignSave = [&] {
                ++calls;
                if (calls == 1) QVERIFY(settingsFiles() == filesBefore);
                QCOMPARE(fs.readAll(kConfig).valueOr(QByteArray()), before);
            };
            Rig rig(fs, clk, o);
            fs.resetCounters();
            rig.store.load();
            const bool waits = origin.startsWith(QStringLiteral("give-up"));
            if (waits) {
                QCOMPARE(calls, 0);
                QVERIFY(!rig.store.foreignSaved());
                fs.resetCounters();
                runRetries(rig.store, clk, 60000);
            }
            QVERIFY(rig.store.state() == LoadState::RestoredFromBackup || rig.store.state() == LoadState::ResetToDefaults);
            QCOMPARE(calls, 1);
            QCOMPARE(rig.store.foreignSaved(), !firstWriteFails);
            if (firstWriteFails) {
                QCOMPARE(fs.readAll(kConfig).valueOr(QByteArray()), before);
                fs.resetCounters();
                QVERIFY(rig.store.update([](Config& c) { c.hideIsha = !c.hideIsha; }).ok());
                QCOMPARE(calls, 2);
                QVERIFY(rig.store.foreignSaved());
            }
            fs.resetCounters();
            QVERIFY(rig.store.update([](Config& c) { c.imamName = QStringLiteral("بعد"); }).ok());
            QCOMPARE(calls, firstWriteFails ? 2 : 1);  // the operator's own change from here on
            QVERIFY(rig.store.foreignSaved());
        }
    }

    void beforeForeignSaveIsNotForTheMosquesOwnSettings() {
        int calls = 0;
        ConfigStoreOptions o;
        o.beforeForeignSave = [&calls] { ++calls; };
        const auto clk = clockAt();
        {  // a first run
            MemoryFileOps fs;
            Rig rig(fs, clk, o);
            rig.store.load();
            QVERIFY(rig.store.replaceAll(namedConfig(QStringLiteral("أ"))).ok());
            QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
            QVERIFY(!rig.store.foreignSaved());
            // main lost, last-good there: the mosque's own
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            Rig again(fs, clk, o);
            QCOMPARE(again.store.load().state, LoadState::RestoredFromLastGood);
            QVERIFY(again.store.update([](Config& c) { c.hideIsha = false; }).ok());
            QVERIFY(!again.store.foreignSaved());
        }
        {  // a migration
            MemoryFileOps fs;
            fs.putDurable(kConfig, v2File());
            ConfigStoreOptions m = o;
            m.migrations = syntheticChain();
            Rig rig(fs, clk, m);
            QCOMPARE(rig.store.load().migratedFrom, 2);
            QVERIFY(!rig.store.foreignSaved());
        }
        {  // an import over a restored backup that could not be saved
            MemoryFileOps fs;
            breakMain(fs, clk);
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrNoSpace, 2);
            Rig rig(fs, clk, o);
            QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
            QCOMPARE(calls, 1);
            QVERIFY(!rig.store.replaceAll(namedConfig(QStringLiteral("ب"))).ok());
            QCOMPARE(calls, 1);
            QVERIFY(rig.store.replaceAll(namedConfig(QStringLiteral("ب"))).ok());
            QCOMPARE(calls, 1);
            QVERIFY(!rig.store.foreignSaved());
        }
        {  // the import fails and the operator goes on with the restored backup: that save is a foreign one
            calls = 0;
            MemoryFileOps fs;
            breakMain(fs, clk);
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrNoSpace, 2);
            Rig rig(fs, clk, o);
            QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
            QVERIFY(!rig.store.replaceAll(namedConfig(QStringLiteral("ب"))).ok());
            QCOMPARE(calls, 1);
            QVERIFY(rig.store.update([](Config& c) { c.hideIsha = !c.hideIsha; }).ok());
            QCOMPARE(calls, 2);
            QVERIFY(rig.store.foreignSaved());
        }
    }

    // The rename worked and the step after it did not: the write is reported failed, but the backup's settings are on the disk, so the warning must stay.
    void foreignSavedWhenTheWriteMayHaveReachedTheDisk() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        breakMain(fs, clk);
        fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
        ConfigStoreOptions o;
        o.beforeForeignSave = [&fs] { fs.injectFailure(MemoryFileOps::Op::SyncDir, kDir, storage::kErrIo, 1); };
        Rig rig(fs, clk, o);
        QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
        QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
        QVERIFY(rig.store.foreignSaved());
    }

    void newerSchemaIsReadOnlyAndNeverWritten() {
        MemoryFileOps fs;
        const QByteArray future = newerSchemaFile();
        fs.putDurable(kConfig, future);
        const auto clk = clockAt();
        Rig rig(fs, clk);
        fs.resetCounters();
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::ReadOnlyNewerSchema);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("مسجد المستقبل"));  // known fields readable
        QVERIFY(!rig.store.isWritable());
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("x"); })), std::string(kErrReadOnly));
        QCOMPARE(codeOf(rig.store.replaceAll(defaultConfig())), std::string(kErrReadOnly));
        QVERIFY(!rig.store.undo().ok());
        QCOMPARE(spy.count(), 0);
        QVERIFY2(!writesHappened(fs), "a newer-schema file must cause no create/write/replace/remove (no backup either)");
        auto bytes = fs.readAll(kConfig);
        QCOMPARE(bytes.value(), future);
    }

    void newerSchemaLastGoodBehindCorruptMainIsReadOnly() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, QByteArrayLiteral("torn"));
        fs.putDurable(storage::DurableFiles::lastGoodPath(kConfig), newerSchemaFile());
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::ReadOnlyNewerSchema);
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })), std::string(kErrReadOnly));
    }

    void transientReadErrorIsUnavailableNeverDefaults() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("محفوظ"))));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrTransient, 1000);
        const auto clk = clockAt();
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::Unavailable);
        QCOMPARE(r.errorCode, QString::fromLatin1(storage::kErrTransient));
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })), std::string(kErrUnavailable));
        QCOMPARE(fs.readAll(kConfig).ok(), false);  // still locked
        // The lock goes away: load again finds the data, nothing was lost.
        MemoryFileOps clean;
        clean.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("محفوظ"))));
        Rig later(clean, clk);
        QCOMPARE(later.store.load().state, LoadState::Loaded);
        QCOMPARE(later.store.config().mosqueName, QStringLiteral("محفوظ"));
    }

    // --- ruling 4 (phase 4-6): main unreadable -> Degraded: last-good shown, nothing written, retried, recovers without a write ---
    void degradedShowsLastGoodWritesNothingAndRecovers_data() {
        QTest::addColumn<int>("win32");
        QTest::newRow("8 NOT_ENOUGH_MEMORY") << 8;
        QTest::newRow("1450 NO_SYSTEM_RESOURCES") << 1450;
        QTest::newRow("4 TOO_MANY_OPEN_FILES") << 4;
        QTest::newRow("170 BUSY") << 170;
        QTest::newRow("21 NOT_READY") << 21;
        QTest::newRow("32 SHARING_VIOLATION") << 32;
        QTest::newRow("1117 IO_DEVICE (unlisted)") << 1117;
    }
    void degradedShowsLastGoodWritesNothingAndRecovers() {
        QFETCH(int, win32);
        const char* code = storage::detail::classifyWin32Error(static_cast<unsigned long>(win32));
        MemoryFileOps fs;
        const QByteArray newer = bytesOf(namedConfig(QStringLiteral("الإعداد الأحدث")));
        const QByteArray older = bytesOf(namedConfig(QStringLiteral("الإعداد الأقدم")));
        fs.putDurable(kConfig, newer);
        fs.putDurable(kConfig + QStringLiteral(".last-good"), older);
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, code, 100000);
        auto clk = clockAt();
        ConfigStoreOptions opts;
        opts.retryInitialMs = 2000;
        opts.retryMaxMs = 8000;
        Rig rig(fs, clk, opts);
        fs.resetCounters();

        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::Degraded);
        QCOMPARE(r.errorCode, QString::fromLatin1(code));
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الإعداد الأقدم"));  // the wall keeps showing something
        QVERIFY(!rig.store.isWritable());
        QVERIFY(rig.store.retryPending());

        // Every mutation entry is refused; nothing is written.
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })), std::string(kErrUnavailable));
        QCOMPARE(codeOf(rig.store.replaceAll(namedConfig(QStringLiteral("استيراد")))), std::string(kErrUnavailable));
        QCOMPARE(codeOf(rig.store.undo()), std::string(kErrNothingToUndo));

        // Backoff: not due yet; due after 2 s; a failed retry doubles the wait (capped) and changes nothing shown.
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(2000));
        QVERIFY(!rig.store.retryIfDue());
        clk.advanceMs(2000);
        QVERIFY(!rig.store.retryIfDue());
        QCOMPARE(rig.store.state(), LoadState::Degraded);
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(4000));
        clk.advanceMs(4000);
        QVERIFY(!rig.store.retryIfDue());
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(8000));
        clk.advanceMs(8000);
        QVERIFY(!rig.store.retryIfDue());
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(8000));  // capped
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الإعداد الأقدم"));
        QVERIFY2(!writesHappened(fs), "a degraded store must write nothing (no save, backup, migration or restore)");

        // The main file becomes readable: normal mode with ITS content, and main / last-good are not overwritten.
        fs.clearFailures();
        QSignalSpy changedSpy(&rig.store, &ConfigStore::changed);
        QSignalSpy stateSpy(&rig.store, &ConfigStore::stateChanged);
        clk.advanceMs(8000);
        QVERIFY(rig.store.retryIfDue());
        QCOMPARE(rig.store.state(), LoadState::Loaded);
        QVERIFY(!rig.store.retryPending());
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الإعداد الأحدث"));
        QCOMPARE(stateSpy.count(), 1);
        QCOMPARE(changedSpy.count(), 1);
        QVERIFY(changedSpy.at(0).at(0).value<ConfigChange>().touches(QStringLiteral("mosqueName")));
        QCOMPARE(fs.readAll(kConfig).value(), newer);
        QCOMPARE(fs.readAll(kConfig + QStringLiteral(".last-good")).value(), older);

        // Writes resume, on top of the newer data.
        QVERIFY(rig.store.update([](Config& c) { c.hideAsr = true; }).ok());
        const Config saved = parseConfig(QJsonDocument::fromJson(fs.readAll(kConfig).value()).object()).config;
        QCOMPARE(saved.mosqueName, QStringLiteral("الإعداد الأحدث"));
        QCOMPARE(fs.readAll(kConfig + QStringLiteral(".last-good")).value(), newer);
    }

    // The scheduled re-read runs on the UI thread and is repeated anyway: one try, no pause (the wall's clock must not freeze).
    void retryNeverPauses() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("رئيسي"))));
        fs.putDurable(kConfig + QStringLiteral(".last-good"), bytesOf(namedConfig(QStringLiteral("احتياطي"))));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrTransient, 100000);
        const auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Degraded);
        fs.resetCounters();
        QVERIFY(!rig.store.retryNow());
        QVERIFY(fs.pauses().isEmpty());
        QCOMPARE(rig.store.state(), LoadState::Degraded);
    }

    void degradedOldLastGoodIsMigratedInMemoryOnly() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("x"))));
        fs.putDurable(kConfig + QStringLiteral(".last-good"), v2File());
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
        const auto clk = clockAt();
        ConfigStoreOptions opts;
        opts.migrations = syntheticChain();
        Rig rig(fs, clk, opts);
        fs.resetCounters();
        QCOMPARE(rig.store.load().state, LoadState::Degraded);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("مسجد قديم"));
        QVERIFY(!writesHappened(fs));  // no pre-migration backup, no migrated file, no daily backup
    }

    void degradedRecoversWhenMainIsProvenMissing() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("رئيسي"))));
        fs.putDurable(kConfig + QStringLiteral(".last-good"), bytesOf(namedConfig(QStringLiteral("احتياطي"))));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
        auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Degraded);
        fs.clearFailures();
        QVERIFY(fs.remove(kConfig).ok());
        QVERIFY(rig.store.retryNow());
        QCOMPARE(rig.store.state(), LoadState::RestoredFromLastGood);
        QVERIFY(rig.store.isWritable());
        QVERIFY(rig.store.update([](Config& c) { c.hideAsr = true; }).ok());
    }

    void unavailableAfterReadErrorIsRetried() {
        // No last-good: Unavailable (defaults, nothing written), retried; the lock clears -> the saved data, not defaults.
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("محفوظ"))));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrTransient, 100000);
        auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Unavailable);
        QVERIFY(rig.store.retryPending());
        QVERIFY(!rig.store.retryNow());
        QCOMPARE(rig.store.state(), LoadState::Unavailable);
        fs.clearFailures();
        clk.advanceMs(1);
        QVERIFY(rig.store.retryNow());
        QCOMPARE(rig.store.state(), LoadState::Loaded);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("محفوظ"));
    }

    // Review A, B1: main corrupt, last-good locked for a moment at start. The newest settings are in last-good: an older daily backup
    // must not be written over them.
    void corruptMainWithUnreadableLastGoodWaitsInsteadOfRestoringABackup() {
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            {
                Rig rig(fs, clk);
                rig.store.load();
                QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("قديم"); }).ok());  // the daily backup
                QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("الأحدث"); }).ok());
                QVERIFY(rig.store.update([](Config& c) { c.hideAsr = true; }).ok());  // last-good: name الأحدث
            }
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            fs.injectFailure(MemoryFileOps::Op::ReadAll, storage::DurableFiles::lastGoodPath(kConfig), code, 100000);
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::Unavailable);
            QVERIFY(rig.store.retryPending());
            QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideIsha = true; })), std::string(kErrUnavailable));
            QCOMPARE(fs.readAll(kConfig).value(), QByteArrayLiteral("{torn"));  // nothing restored, nothing reset
            fs.clearFailures();
            QVERIFY(rig.store.retryNow());
            QCOMPARE(rig.store.state(), LoadState::RestoredFromLastGood);
            QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الأحدث"));
        }
    }

    // Ruling 13: a last-good that stays unreadable. The wall may not stay without settings: after a minute the daily backup is restored.
    void lastGoodUnreadableForAMinuteRestoresTheBackup() {
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            breakMain(fs, clk);
            const QByteArray newest = fs.readAll(kLastGood).value();
            fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, code, 100000);
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::Unavailable);
            // Meanwhile the backup is shown (not the defaults), read-only.
            QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
            QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
            QVERIFY(!rig.store.isWritable());

            QCOMPARE(runRetries(rig.store, clk, 59999), std::int64_t(30000));  // 2 + 4 + 8 + 16 s; the next one is due at 60 s
            QCOMPARE(rig.store.state(), LoadState::Unavailable);
            QCOMPARE(fs.readAll(kConfig).value(), QByteArrayLiteral("{torn"));
            QSignalSpy stateSpy(&rig.store, &ConfigStore::stateChanged);
            fs.resetCounters();
            QCOMPARE(runRetries(rig.store, clk, 3600 * 1000), std::int64_t(30000));
            QCOMPARE(rig.store.state(), LoadState::RestoredFromBackup);
            QVERIFY(fs.pauses().isEmpty());  // it ran on the UI thread
            QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
            QCOMPARE(stateSpy.count(), 1);
            QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
            QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));

            // The operator can work again, and no save touches the unreadable file.
            QVERIFY(rig.store.update([](Config& c) { c.imamName = QStringLiteral("إمام"); }).ok());
            QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
            fs.clearFailures();
            QCOMPARE(fs.readAll(kLastGood).value(), newest);
            Rig again(fs, clk);
            QCOMPARE(again.store.load().state, LoadState::Loaded);
            QCOMPARE(again.store.config().imamName, QStringLiteral("إمام"));
        }
    }

    // A main file that is missing instead of torn is the same case.
    void lastGoodUnreadableAndMainMissingRestoresTheBackup() {
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        QVERIFY(fs.remove(kConfig).ok());
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrIo, 100000);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Unavailable);
        runRetries(rig.store, clk, 60000);
        QCOMPARE(rig.store.state(), LoadState::RestoredFromBackup);
    }

    // Only waiting counts. A dead battery corrected by network time is a jump of years, and the file may be back a second later.
    void clockJumpDoesNotEndTheWait() {
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
        Rig rig(fs, clk);
        rig.store.load();
        const common::UtcMs before = clk.nowUtc();
        clk.setUtc(common::plusMs(before, 3000 * common::kMsPerDay));   // the PC's clock is set; no time passes
        QVERIFY(!rig.store.retryIfDue());
        clk.setUtc(before);
        QVERIFY(!rig.store.retryIfDue());
        QCOMPARE(rig.store.state(), LoadState::Unavailable);
        fs.clearFailures();
        QVERIFY(rig.store.retryNow());
        QCOMPARE(rig.store.state(), LoadState::RestoredFromLastGood);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الأحدث"));
        QVERIFY(rig.store.health() == ConfigHealth::Normal);
    }

    void lastGoodUnreadableWithoutAnyBackupGivesDefaults() {
        MemoryFileOps fs;
        auto clk = clockAt();
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        const QByteArray newest = bytesOf(namedConfig(QStringLiteral("الأحدث")));
        fs.putDurable(kLastGood, newest);
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrIo, 100000);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Unavailable);
        QVERIFY(rig.store.health() == ConfigHealth::Defaults);  // the warning is due at once
        QCOMPARE(runRetries(rig.store, clk, 3600 * 1000), std::int64_t(60000));
        QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
        QVERIFY(rig.store.health() == ConfigHealth::Defaults);
        QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
        fs.clearFailures();
        QCOMPARE(fs.readAll(kLastGood).value(), newest);
    }

    // Ruling 45: nothing is readable but the backups exist. They are waited for as long as a last-good is, then the operator may set the
    // wall up again. The backups are not touched in this run, not even when they can be read again and it would be their turn.
    void unreadableOnlyBackupsGiveWritableDefaultsAfterAMinute_data() {
        QTest::addColumn<int>("backupCount");
        QTest::addColumn<bool>("mainMissing");
        QTest::newRow("one backup, main torn") << 1 << false;
        QTest::newRow("one backup, main and last-good missing") << 1 << true;
        QTest::newRow("every slot, main torn") << kDailyBackups << false;
    }
    void unreadableOnlyBackupsGiveWritableDefaultsAfterAMinute() {
        QFETCH(int, backupCount);
        QFETCH(bool, mainMissing);
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            MemoryFileOps fs;
            auto clk = clockAt(kT0 - (backupCount - 1) * common::kMsPerDay);
            breakMain(fs, clk);
            const QByteArray whole = bytesOf(namedConfig(QStringLiteral("قديم")));
            for (int day = 1; day < backupCount; ++day) {
                fs.putDurable(kConfig, whole);
                clk.advanceMs(common::kMsPerDay);
                Rig rig(fs, clk);
                rig.store.load();
            }
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            if (mainMissing) {
                QVERIFY(fs.remove(kConfig).ok());
                QVERIFY(fs.remove(kLastGood).ok());
            }
            QVector<QByteArray> before;
            for (int k = 0; k < backupCount; ++k) {
                before.append(fs.readAll(slotPath(k)).value());
                fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(k), code, 100000);
            }
            Rig rig(fs, clk);
            const LoadReport r = rig.store.load();
            QCOMPARE(r.state, LoadState::Unavailable);
            QCOMPARE(r.errorCode, QString::fromLatin1(code));
            QVERIFY(rig.store.health() == ConfigHealth::Defaults);
            QCOMPARE(runRetries(rig.store, clk, 59999), std::int64_t(30000));
            QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideIsha = true; })), std::string(kErrUnavailable));
            fs.resetCounters();
            QSignalSpy stateSpy(&rig.store, &ConfigStore::stateChanged);
            QCOMPARE(runRetries(rig.store, clk, 3600 * 1000), std::int64_t(30000));
            QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
            QVERIFY(!rig.store.isFirstRun());
            QVERIFY(rig.store.health() == ConfigHealth::Defaults);
            QVERIFY(rig.store.isWritable());
            QVERIFY(!rig.store.config().onboardingCompleted);
            QCOMPARE(stateSpy.count(), 1);
            // Ruling 73: the defaults are the main file now, so a restart neither waits again nor reports a loss again.
            QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
            {
                Rig restarted(fs, clk);
                QCOMPARE(restarted.store.load().state, LoadState::Loaded);
                QVERIFY(!restarted.store.retryPending());
                QVERIFY(restarted.store.health() == ConfigHealth::Normal);
                QVERIFY(!restarted.store.config().onboardingCompleted);
            }

            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
            QVERIFY(rig.store.health() == ConfigHealth::Defaults);  // the warning stays
            fs.clearFailures();
            for (int day = 1; day <= 9; ++day) {
                clk.advanceMs(common::kMsPerDay);
                QVERIFY(rig.store.update([day](Config& c) { c.imamName = QString::number(day); }).ok());
            }
            for (int k = 0; k < backupCount; ++k) QCOMPARE(fs.readAll(slotPath(k)).value(), before.at(k));
            Rig again(fs, clk);
            QCOMPARE(again.store.load().state, LoadState::Loaded);
            QCOMPARE(again.store.config().mosqueName, QStringLiteral("جديد"));
            QVERIFY(again.store.health() == ConfigHealth::Normal);
        }
    }

    // The defaults cannot be written at the give-up: changes are accepted all the same, and the next start finds everything as it was.
    void defaultsThatCannotBeWrittenAtTheGiveUp() {
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
        fs.injectFailure(MemoryFileOps::Op::Replace, kConfig + QStringLiteral(".tmp"), storage::kErrNoSpace, 100000);
        fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrNoSpace, 100000);
        Rig rig(fs, clk);
        rig.store.load();
        runRetries(rig.store, clk, 60000);
        QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
        QVERIFY(rig.store.isWritable());
        QCOMPARE(fs.readAll(kConfig).value(), QByteArrayLiteral("{torn"));
        fs.clearFailures();
        Rig restarted(fs, clk);
        QCOMPARE(restarted.store.load().state, LoadState::RestoredFromBackup);
        QCOMPARE(restarted.store.config().mosqueName, QStringLiteral("قديم"));
    }

    // Ruling 73: after the give-up every start is an ordinary one, with its own daily backups. They never go over a backup that still cannot be
    // read, nor over the newest of those that can be read again: not on the same day, not weeks later.
    void rotationSparesTheBackupsOfAGiveUp_data() {
        QTest::addColumn<int>("backupCount");
        QTest::newRow("one backup, from today") << 1;
        QTest::newRow("three") << 3;
        QTest::newRow("every slot") << kDailyBackups;
    }
    void rotationSparesTheBackupsOfAGiveUp() {
        QFETCH(int, backupCount);
        MemoryFileOps fs;
        auto clk = clockAt();
        for (int day = 0; day < backupCount; ++day) {
            if (day) clk.advanceMs(common::kMsPerDay);
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([day](Config& c) { c = namedConfig(QStringLiteral("قبل %1").arg(day)); }).ok());
        }
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
        QVector<QByteArray> before;
        const auto lockBackups = [&] {
            for (int k = 0; k < backupCount; ++k) fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(k), storage::kErrIo, 100000);
        };
        for (int k = 0; k < backupCount; ++k) before.append(fs.readAll(slotPath(k)).value());
        lockBackups();
        {
            Rig rig(fs, clk);
            rig.store.load();
            runRetries(rig.store, clk, 60000);
            QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
        }
        const auto useForADay = [&](int n) {
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::Loaded);
            QVERIFY(rig.store.update([n](Config& c) { c = namedConfig(QStringLiteral("بعد %1").arg(n)); }).ok());
        };
        for (int n = 0; n < 10; ++n) {  // still unreadable
            useForADay(n);
            clk.advanceMs(common::kMsPerDay);
        }
        fs.clearFailures();
        for (int k = 0; k < backupCount; ++k) QCOMPARE(fs.readAll(slotPath(k)).value(), before.at(k));
        clk.advanceMs(-10 * common::kMsPerDay);  // readable again, on the very day of the give-up
        for (int n = 0; n < 20; ++n) {
            useForADay(100 + n);
            QCOMPARE(fs.readAll(slotPath(backupCount - 1)).value(), before.last());
            Rig rig(fs, clk);
            ConfigBackups backups(rig.files, QStringLiteral("/data/backups"), [](const QString&) { return true; });
            QVERIFY(backups.hasDaily(clk.read().wall.date));
            clk.advanceMs(common::kMsPerDay);
        }
        // The settings used since then are the ones a later loss brings back.
        QVERIFY(fs.remove(kConfig).ok());
        (void)fs.remove(kLastGood);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
        QVERIFY(rig.store.config().mosqueName.startsWith(QStringLiteral("بعد")));
    }

    // Both from the same day: the kept backup is the older one.
    void aKeptBackupFromTodayIsTheOlderOne() {
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
        {
            Rig rig(fs, clk);
            rig.store.load();
            runRetries(rig.store, clk, 60000);
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
        }
        fs.clearFailures();
        QVERIFY(fs.remove(kConfig).ok());
        QVERIFY(fs.remove(kLastGood).ok());
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("جديد"));
    }

    // The start after a give-up, on the same day, with the backup readable again: it is not taken for today's backup of the new settings, and the
    // bare defaults are not worth one. So a loss brings the mosque's old settings back until there are new ones, and then the new ones.
    void theStartAfterAGiveUpMakesItsOwnBackup() {
        for (const bool changed : {false, true}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            breakMain(fs, clk);
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
            {
                Rig rig(fs, clk);
                rig.store.load();
                runRetries(rig.store, clk, 60000);
                QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
            }
            fs.clearFailures();
            {
                Rig rig(fs, clk);
                QCOMPARE(rig.store.load().state, LoadState::Loaded);
                if (changed) QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
            }
            QVERIFY(fs.remove(kConfig).ok());
            QVERIFY(fs.remove(kLastGood).ok());
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
            QCOMPARE(rig.store.config().mosqueName, changed ? QStringLiteral("جديد") : QStringLiteral("قديم"));
        }
    }

    // CR-1 N2 still holds: an unreadable backup is not "no backup". It is restored when it comes back during the wait. After the give-up the
    // wall belongs to the new settings (ruling 73): the backup stays on the disk, untouched.
    void unreadableOnlyBackupIsRestoredWhenItComesBack() {
        for (const bool afterGivingUp : {false, true}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            breakMain(fs, clk);
            fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
            fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
            Rig rig(fs, clk);
            rig.store.load();
            QSignalSpy changedSpy(&rig.store, &ConfigStore::changed);
            if (afterGivingUp) {
                runRetries(rig.store, clk, 60000);
                QCOMPARE(rig.store.state(), LoadState::ResetToDefaults);
            }
            fs.clearFailures();
            Rig restarted(fs, clk);
            ConfigStore& store = afterGivingUp ? restarted.store : rig.store;
            if (afterGivingUp) store.load();
            else QVERIFY(store.retryNow());
            QCOMPARE(store.state(), afterGivingUp ? LoadState::Loaded : LoadState::RestoredFromBackup);
            if (!afterGivingUp) QCOMPARE(store.config().mosqueName, QStringLiteral("قديم"));
            QVERIFY(fs.readAll(slotPath(0)).value().contains(QStringLiteral("قديم").toUtf8()));
            QCOMPARE(changedSpy.count(), afterGivingUp ? 0 : 1);
        }
    }

    // Ruling 61: the config files are gone but the backups are there. A loss, not a first run: the settings come back, with the warning.
    void missingMainAndLastGoodRestoreTheBackup() {
        MemoryFileOps fs;
        auto clk = clockAt();
        {
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c = namedConfig(QStringLiteral("أمس")); }).ok());
            clk.advanceMs(common::kMsPerDay);
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("اليوم"); }).ok());
            QVERIFY(rig.store.update([](Config& c) { c.hideAsr = true; }).ok());  // after today's backup: lost with the two files
        }
        QVERIFY(fs.remove(kConfig).ok());
        QVERIFY(fs.remove(kLastGood).ok());
        Rig rig(fs, clk);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::RestoredFromBackup);
        QCOMPARE(r.errorCode, QString::fromLatin1(storage::kErrNotFound));
        QVERIFY(!rig.store.isFirstRun());
        QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
        QVERIFY(rig.store.isWritable());
        QVERIFY(rig.store.config().onboardingCompleted);  // what the first-run screen looks at
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("اليوم"));
        QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
        Rig again(fs, clk);
        QCOMPARE(again.store.load().state, LoadState::Loaded);

        // Every backup is damaged as well: still not a first run (the legacy import must not run), but nothing to restore.
        QVERIFY(fs.remove(kConfig).ok());
        QVERIFY(!fs.exists(kLastGood));
        for (int k = 0; k < 2; ++k) fs.putDurable(slotPath(k), QByteArrayLiteral("{torn"));
        Rig damaged(fs, clk);
        QCOMPARE(damaged.store.load().state, LoadState::ResetToDefaults);
        QVERIFY(damaged.store.health() == ConfigHealth::Defaults);
        QVERIFY(damaged.store.isWritable());

        // Nothing at all: a first run.
        MemoryFileOps empty;
        Rig fresh(empty, clk);
        QCOMPARE(fresh.store.load().state, LoadState::FirstRun);
        QVERIFY(fresh.store.health() == ConfigHealth::Normal);
    }

    // Ruling 60: main can be written, last-good cannot be refreshed. Saving works, in this run and after restarts, and it is reported.
    void stuckLastGoodNeverStopsASave_data() {
        QTest::addColumn<bool>("unreadable");
        QTest::newRow("neither readable nor replaceable") << true;
        QTest::newRow("readable, not replaceable") << false;
    }
    void stuckLastGoodNeverStopsASave() {
        QFETCH(bool, unreadable);
        using Op = MemoryFileOps::Op;
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            breakMain(fs, clk);
            fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
            const QByteArray stuck = fs.readAll(kLastGood).value();
            if (unreadable) fs.injectFailure(Op::ReadAll, kLastGood, code, 100000);
            fs.injectFailure(Op::Replace, kLastGood, code, 100000);
            for (int start = 0; start < 3; ++start) {
                Rig rig(fs, clk);
                QCOMPARE(rig.store.load().state, LoadState::Loaded);
                // seen before any save
                QCOMPARE(rig.store.lastGoodIssue(), unreadable ? QString::fromLatin1(code)
                                                               : start ? QString::fromLatin1(storage::kErrLastGoodStale) : QString());
                for (int i = 0; i < 2; ++i) {
                    fs.resetCounters();
                    QVERIFY(rig.store.update([&](Config& c) { c.imamName = QStringLiteral("%1-%2").arg(start).arg(i); }).ok());
                    int total = 0;
                    for (int ms : fs.pauses()) total += ms;
                    QVERIFY(total <= kMaxSavePauseMs);
                    QCOMPARE(rig.store.lastGoodIssue(), QString::fromLatin1(code));
                    QVERIFY(rig.store.health() == ConfigHealth::Normal);
                    QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
                }
                QVERIFY(rig.store.undo().ok());
            }
            // It can be replaced again: the next save does, and the report is withdrawn.
            fs.clearFailures();
            QCOMPARE(fs.readAll(kLastGood).value(), stuck);
            const QByteArray main = fs.readAll(kConfig).value();
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
            QCOMPARE(rig.store.lastGoodIssue(), QString());
            QCOMPARE(fs.readAll(kLastGood).value(), main);
        }
    }

    // What protects the settings meanwhile: today's backup follows every save, so a main damaged later loses nothing that was saved.
    void stuckLastGoodLosesNoSavedChange() {
        using Op = MemoryFileOps::Op;
        for (const char* code : {storage::kErrTransient, storage::kErrIo}) {
            for (const bool mainMissing : {false, true}) {
                MemoryFileOps fs;
                auto clk = clockAt();
                breakMain(fs, clk);
                fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
                fs.injectFailure(Op::ReadAll, kLastGood, code, 100000);
                fs.injectFailure(Op::Replace, kLastGood, code, 100000);
                Config saved;
                {
                    Rig rig(fs, clk);
                    rig.store.load();
                    for (int i = 0; i < 3; ++i) QVERIFY(rig.store.update([i](Config& c) { c.imamName = QString::number(i); }).ok());
                    saved = rig.store.config();
                }
                fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
                if (mainMissing) QVERIFY(fs.remove(kConfig).ok());
                Rig rig(fs, clk);
                QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);  // marked stale: not worth the wait
                QVERIFY(rig.store.config() == saved);
                QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
            }
        }
    }

    // Ruling 75: last-good can be read but not replaced, and main is damaged later. The old copy is never restored as if nothing had happened.
    void staleLastGoodIsNotRestored_data() {
        QTest::addColumn<bool>("mainMissing");
        QTest::addColumn<bool>("backups");
        QTest::newRow("torn main, backups") << false << true;
        QTest::newRow("missing main, backups") << true << true;
        QTest::newRow("torn main, no backups") << false << false;
        QTest::newRow("missing main, no backups") << true << false;
    }
    void staleLastGoodIsNotRestored() {
        QFETCH(bool, mainMissing);
        QFETCH(bool, backups);
        MemoryFileOps fs;
        auto clk = clockAt();
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
        fs.putDurable(kLastGood, bytesOf(namedConfig(QStringLiteral("عتيق"))));
        fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrIo, 100000);
        Config saved;
        {
            Rig rig(fs, clk);
            rig.store.load();
            for (int i = 0; i < 3; ++i) QVERIFY(rig.store.update([i](Config& c) { c.imamName = QString::number(i); }).ok());
            saved = rig.store.config();
        }
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        if (mainMissing) QVERIFY(fs.remove(kConfig).ok());
        if (!backups) removeTodaysBackup(fs);
        {
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::RestoredFromBackup);
            QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
            QVERIFY(rig.store.isWritable());
            QCOMPARE(rig.store.lastLoad().errorCode, QString::fromLatin1(storage::kErrLastGoodStale));
            if (backups) QVERIFY(rig.store.config() == saved);
            else QCOMPARE(rig.store.config().mosqueName, QStringLiteral("عتيق"));  // better than the defaults, and with the warning
        }
        {
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::Loaded);
            // Replaced at last: the mark goes, and last-good is trusted again.
            fs.clearFailures();
            QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
            QVERIFY(!fs.exists(storage::DurableFiles::staleMarkPath(kConfig)));
            QCOMPARE(rig.store.lastGoodIssue(), QString());
        }
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::RestoredFromLastGood);
        if (backups) QVERIFY(rig.store.config() == saved);
    }

    // The same while main is only unreadable: the backup is on the wall, not the stale copy, and the store waits for main.
    void staleLastGoodIsNotShownBesideAnUnreadableMain() {
        for (const bool backups : {true, false}) {
            MemoryFileOps fs;
            auto clk = clockAt();
            fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
            fs.putDurable(kLastGood, bytesOf(namedConfig(QStringLiteral("عتيق"))));
            fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrIo, 100000);
            Rig first(fs, clk);
            first.store.load();
            QVERIFY(first.store.update([](Config& c) { c.mosqueName = QStringLiteral("الأحدث"); }).ok());
            if (!backups) removeTodaysBackup(fs);
            fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
            Rig rig(fs, clk);
            QCOMPARE(rig.store.load().state, LoadState::Unavailable);
            QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
            QCOMPARE(rig.store.config().mosqueName, backups ? QStringLiteral("الأحدث") : QStringLiteral("عتيق"));
            QVERIFY(!rig.store.isWritable());
            runRetries(rig.store, clk, 600000);
            QCOMPARE(rig.store.state(), LoadState::Unavailable);  // never given up on
            fs.clearFailures();
            QVERIFY(rig.store.retryNow());
            QCOMPARE(rig.store.state(), LoadState::Loaded);
            QCOMPARE(rig.store.config().mosqueName, QStringLiteral("الأحدث"));
        }
    }

    // A mark that cannot be written costs no save and is logged; the next save writes it.
    void unwritableMarkIsLogged() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        const QString mark = storage::DurableFiles::staleMarkPath(kConfig);
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
        fs.putDurable(kLastGood, bytesOf(namedConfig(QStringLiteral("عتيق"))));
        fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrIo, 100000);
        fs.injectFailure(MemoryFileOps::Op::Replace, mark, storage::kErrIo, 1);
        Rig rig(fs, clk);
        rig.store.load();
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("event=config.last_good_mark result=failed")));
        QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
        QVERIFY(!fs.exists(mark));
        QVERIFY(rig.store.update([](Config& c) { c.hideIsha = false; }).ok());
        QVERIFY(fs.exists(mark));
    }

    // Main is damaged while the app runs and last-good is stuck: memory holds the newest settings, and a save puts them back on the disk.
    void mainDamagedWhileRunningAndLastGoodStuck() {
        using Op = MemoryFileOps::Op;
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("سليم"))));
        Rig rig(fs, clk);
        rig.store.load();
        for (const bool missing : {false, true}) {
            fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
            if (missing) QVERIFY(fs.remove(kConfig).ok());
            fs.injectFailure(Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            QVERIFY(rig.store.update([&](Config& c) { c.hideAsr = missing; c.hideIsha = !missing; }).ok());
            QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
            QCOMPARE(rig.store.config().mosqueName, QStringLiteral("سليم"));
        }
    }

    // A daily slot with a stuck last-good of its own does not stop the daily backups.
    void dailyBackupsGoOnWithAStuckSlotLastGood() {
        MemoryFileOps fs;
        auto clk = clockAt();
        for (int k = 0; k < kDailyBackups; ++k)
            fs.injectFailure(MemoryFileOps::Op::Replace, slotPath(k) + QStringLiteral(".last-good"), storage::kErrIo, 100000);
        Rig rig(fs, clk);
        rig.store.load();
        ConfigBackups backups(rig.files, QStringLiteral("/data/backups"), [](const QString&) { return true; });
        for (int day = 0; day < 2 * kDailyBackups; ++day) {
            QVERIFY(rig.store.update([day](Config& c) { c.imamName = QString::number(day); }).ok());
            QVERIFY(backups.hasDaily(clk.read().wall.date));
            clk.advanceMs(common::kMsPerDay);
        }
    }

    // What the header promises to a single-shot timer: the wait is never shorter than giveUpAfterMs of real time, whatever the clock does.
    void clockJumpsNeverShortenTheWaitOfASingleShotTimer() {
        for (const std::int64_t jump : {3000 * common::kMsPerDay, std::int64_t(45000), -3000 * common::kMsPerDay}) {
            for (int jumpAt = 0; jumpAt < 5; ++jumpAt) {
                MemoryFileOps fs;
                auto clk = clockAt();
                breakMain(fs, clk);
                fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrIo, 100000);
                Rig rig(fs, clk);
                rig.store.load();
                std::int64_t realMs = 0;
                for (int shot = 0; rig.store.retryPending() && shot < 100; ++shot) {
                    const std::int64_t due = rig.store.retryDueInMs();
                    realMs += due;
                    clk.advanceMs(due);
                    if (shot == jumpAt) clk.setUtc(common::plusMs(clk.nowUtc(), jump));
                    rig.store.retryIfDue();
                }
                QCOMPARE(rig.store.state(), LoadState::RestoredFromBackup);
                QVERIFY2(realMs >= 60000, qPrintable(QStringLiteral("jump %1 at shot %2: %3 ms").arg(jump).arg(jumpAt).arg(realMs)));
            }
        }
    }

    // The newest backup cannot be read, an older one can: it is worth the minute, and it is not written over afterwards.
    void unreadableNewestBackupIsWaitedForAndKept() {
        MemoryFileOps fs;
        auto clk = clockAt(kT0 - common::kMsPerDay);
        breakMain(fs, clk);  // slot 0: yesterday
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("اليوم"))));
        clk.setUtc(common::UtcMs{kT0});
        {
            Rig rig(fs, clk);
            rig.store.load();  // slot 1: today
        }
        const QByteArray newer = fs.readAll(slotPath(1)).value();
        fs.putDurable(kConfig, QByteArrayLiteral("{torn"));
        fs.putDurable(kLastGood, QByteArrayLiteral("{torn too"));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(1), storage::kErrTransient, 100000);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Unavailable);
        QCOMPARE(runRetries(rig.store, clk, 3600 * 1000), std::int64_t(60000));
        QCOMPARE(rig.store.state(), LoadState::RestoredFromBackup);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
        for (int day = 1; day <= 9; ++day) {  // the slots go round
            clk.advanceMs(common::kMsPerDay);
            QVERIFY(rig.store.update([day](Config& c) { c.imamName = QString::number(day); }).ok());
        }
        fs.clearFailures();
        QCOMPARE(fs.readAll(slotPath(1)).value(), newer);
    }

    void dailyBackupUsesAnotherSlotThanAnUnreadableOne() {
        MemoryFileOps fs;
        auto clk = clockAt(kT0 - common::kMsPerDay);
        {
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("أمس"); }).ok());
        }
        const QByteArray yesterday = fs.readAll(slotPath(0)).value();
        fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrIo, 100000);
        clk.setUtc(common::UtcMs{kT0});
        Rig rig(fs, clk);
        rig.store.load();
        fs.clearFailures();
        QCOMPARE(fs.readAll(slotPath(0)).value(), yesterday);
        QVERIFY(fs.exists(slotPath(1)));  // a bad slot does not stop the daily backups
        // No slot can be read: no backup, but also nothing written over.
        for (int k = 0; k < kDailyBackups; ++k) fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(k), storage::kErrIo, 100000);
        fs.resetCounters();
        ConfigBackups backups(rig.files, QStringLiteral("/data/backups"), [](const QString&) { return true; });
        QCOMPARE(codeOf(backups.writeDaily(configToJson(defaultConfig()), clk.read().wall.date)), std::string(storage::kErrIo));
        QVERIFY(!writesHappened(fs));
    }

    // Main itself is unreadable for good: it is never replaced (ruling 4), but the wall shows the backup instead of the defaults.
    void unreadableMainShowsTheBackupAndIsNeverReplaced() {
        MemoryFileOps fs;
        auto clk = clockAt();
        breakMain(fs, clk);
        const QByteArray main = bytesOf(namedConfig(QStringLiteral("في الملف")));
        fs.putDurable(kConfig, main);
        QVERIFY(fs.remove(kLastGood).ok());
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
        fs.injectFailure(MemoryFileOps::Op::ReadAll, slotPath(0), storage::kErrTransient, 100000);
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Unavailable);
        QVERIFY(rig.store.health() == ConfigHealth::Defaults);
        // The backup was only locked: it is shown as soon as it can be read.
        QSignalSpy changedSpy(&rig.store, &ConfigStore::changed);
        QSignalSpy stateSpy(&rig.store, &ConfigStore::stateChanged);
        fs.clearFailures();
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
        fs.resetCounters();
        runRetries(rig.store, clk, 3600 * 1000);
        QCOMPARE(rig.store.state(), LoadState::Unavailable);
        QVERIFY(rig.store.health() == ConfigHealth::RestoredFromBackup);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
        QCOMPARE(changedSpy.count(), 1);
        QCOMPARE(stateSpy.count(), 1);
        QVERIFY(!writesHappened(fs));
        fs.clearFailures();
        QVERIFY(rig.store.retryNow());
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("في الملف"));
        QVERIFY(rig.store.health() == ConfigHealth::Normal);
        QCOMPARE(fs.readAll(kConfig).value(), main);
    }

    void healthOfEveryOtherLoad() {
        const auto clk = clockAt();
        const auto healthOf = [&](const QByteArray& main, const QByteArray& lastGood, bool mainLocked) {
            MemoryFileOps fs;
            if (!main.isEmpty()) fs.putDurable(kConfig, main);
            if (!lastGood.isEmpty()) fs.putDurable(kLastGood, lastGood);
            if (mainLocked) fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
            Rig rig(fs, clk);
            rig.store.load();
            return rig.store.health();
        };
        const QByteArray own = bytesOf(namedConfig(QStringLiteral("م")));
        QVERIFY(healthOf(QByteArray(), QByteArray(), false) == ConfigHealth::Normal);  // first run
        QVERIFY(healthOf(own, QByteArray(), false) == ConfigHealth::Normal);
        QVERIFY(healthOf("{torn", own, false) == ConfigHealth::Normal);  // the version before the last change
        QVERIFY(healthOf("{torn", QByteArray(), false) == ConfigHealth::Defaults);
        QVERIFY(healthOf(own, own, true) == ConfigHealth::ReadOnly);
        QVERIFY(healthOf(newerSchemaFile(), QByteArray(), false) == ConfigHealth::ReadOnly);
    }

    // Phase 7: a file held by another program is "busy", not a fault; and it never freezes the UI thread for more than 250 ms.
    void lockedFileIsBusy() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("قديم"))));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        fs.injectFailure(MemoryFileOps::Op::Replace, kConfig, storage::kErrTransient, 100000);
        fs.resetCounters();
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); })), std::string(storage::kErrTransient));
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
        QCOMPARE(spy.count(), 0);
        QVERIFY(!rig.store.canUndo());
        int total = 0;
        for (int ms : fs.pauses()) total += ms;
        QVERIFY2(total > 0 && total <= kMaxSavePauseMs, qPrintable(QString::number(total)));
        fs.clearFailures();
        QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }).ok());
    }

    void oneSaveNeverPausesLongerThanItsBudget_data() {
        QTest::addColumn<int>("perStep");
        QTest::addColumn<bool>("saved");
        // every file operation of the save fails this many times before it works (each step alone stays inside its own retries)
        QTest::newRow("each step once") << 1 << true;
        QTest::newRow("each step twice") << 2 << false;
        QTest::newRow("each step four times") << 4 << false;
    }
    void oneSaveNeverPausesLongerThanItsBudget() {
        QFETCH(int, perStep);
        QFETCH(bool, saved);
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("قديم"))));
        auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        clk.advanceMs(common::kMsPerDay);  // a new day: the save also makes a daily backup
        const QString lastGood = storage::DurableFiles::lastGoodPath(kConfig);
        using Op = MemoryFileOps::Op;
        fs.injectFailure(Op::ReadAll, kConfig, storage::kErrTransient, perStep);
        fs.injectFailure(Op::Create, storage::DurableFiles::tempPath(lastGood), storage::kErrTransient, perStep);
        fs.injectFailure(Op::Replace, lastGood, storage::kErrTransient, perStep);
        fs.injectFailure(Op::Create, storage::DurableFiles::tempPath(kConfig), storage::kErrTransient, perStep);
        fs.injectFailure(Op::Replace, kConfig, storage::kErrTransient, perStep);
        for (int k = 0; k < 7; ++k) {
            const QString slot = QStringLiteral("/data/backups/config.daily-%1.json").arg(k);
            fs.injectFailure(Op::ReadAll, slot, storage::kErrTransient, perStep);
            fs.injectFailure(Op::Create, storage::DurableFiles::tempPath(slot), storage::kErrTransient, perStep);
        }
        fs.resetCounters();
        const auto r = rig.store.update([](Config& c) { c.hideAsr = true; });
        QCOMPARE(codeOf(r), saved ? std::string("<ok>") : std::string(storage::kErrTransient));
        int total = 0;
        for (int ms : fs.pauses()) total += ms;
        QVERIFY2(total <= kMaxSavePauseMs, qPrintable(QStringLiteral("one save paused %1 ms").arg(total)));
        // Later saves finish what the budget left out, the daily backup included.
        fs.clearFailures();
        QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
        QCOMPARE(fs.readAll(kConfig).value(), bytesOf(rig.store.config()));
        ConfigBackups backups(rig.files, QStringLiteral("/data/backups"), [](const QString&) { return true; });
        QVERIFY(backups.hasDaily(clk.read().wall.date));
    }

    /// The wait is real time (ruling 621, B7): somebody setting the PC's clock neither makes a retry due nor holds it back.
    void settingThePcsClockDoesNotMoveARetry() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("a"))));
        fs.putDurable(kConfig + QStringLiteral(".last-good"), bytesOf(namedConfig(QStringLiteral("b"))));
        fs.injectFailure(MemoryFileOps::Op::ReadAll, kConfig, storage::kErrIo, 100000);
        auto clk = clockAt();
        Rig rig(fs, clk);
        QCOMPARE(rig.store.load().state, LoadState::Degraded);
        const std::int64_t wait = rig.store.retryDueInMs();
        QVERIFY(wait > 0);
        for (const std::int64_t jump : {-3000 * common::kMsPerDay, std::int64_t(-3600 * 1000), 3000 * common::kMsPerDay}) {
            clk.setUtc(common::UtcMs{kT0 + jump});
            QCOMPARE(rig.store.retryDueInMs(), wait);
        }
        clk.advanceMs(wait - 1);
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(1));
        clk.advanceMs(1);
        QCOMPARE(rig.store.retryDueInMs(), std::int64_t(0));
    }

    void mutationOrderAndNoOps() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("قديم"))));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        QSignalSpy spy(&rig.store, &ConfigStore::changed);

        // No-op: no write, no undo, no signal.
        fs.resetCounters();
        auto r = rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("  قديم "); });  // normalised to the same value
        QVERIFY(r.ok());
        QVERIFY(r.value().fields.isEmpty());
        QCOMPARE(fs.steps(), 0);  // not even a read: a no-op never reaches the disk
        QVERIFY(!rig.store.canUndo());
        QCOMPARE(spy.count(), 0);

        // Invalid: refused whole, nothing else changes.
        r = rig.store.update([](Config& c) {
            c.mosqueName = QStringLiteral("جديد");
            c.location.lat = 0;
            c.location.lng = 0;
        });
        QCOMPARE(codeOf(r), std::string(kErrInvalidValue));
        QVERIFY(!r.ok() && QString::fromStdString(r.error().message).contains(QStringLiteral("location")));
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
        QVERIFY(!writesHappened(fs));

        // Real change: one signal with the diff, after the file holds the new bytes.
        bool fileWasNewInSlot = false;
        connect(&rig.store, &ConfigStore::changed, this, [&](const ConfigChange& ch) {
            fileWasNewInSlot = fs.readAll(kConfig).value() == bytesOf(rig.store.config()) && ch.touches(QStringLiteral("mosqueName"));
        });
        r = rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); }, Origin::Phone);
        QVERIFY(r.ok());
        QCOMPARE(r.value().fields.size(), 1);
        QCOMPARE(r.value().origin, Origin::Phone);
        QCOMPARE(spy.count(), 1);
        QVERIFY(fileWasNewInSlot);
        const ConfigChange ch = spy.at(0).at(0).value<ConfigChange>();
        QCOMPARE(ch.fields.at(0).key, QStringLiteral("mosqueName"));
        QCOMPARE(ch.fields.at(0).before.toString(), QStringLiteral("قديم"));
        QCOMPARE(ch.fields.at(0).after.toString(), QStringLiteral("جديد"));
    }

    void failedSaveChangesNothing() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, bytesOf(namedConfig(QStringLiteral("قديم"))));
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        QSignalSpy spy(&rig.store, &ConfigStore::changed);
        fs.injectFailure(MemoryFileOps::Op::Create, storage::DurableFiles::tempPath(kConfig), storage::kErrNoSpace, 1);
        const auto r = rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("جديد"); });
        QCOMPARE(codeOf(r), std::string(kErrSaveFailed));
        QVERIFY(!r.ok() && QString::fromStdString(r.error().message).contains(QLatin1String(storage::kErrNoSpace)));
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("قديم"));
        QVERIFY(!rig.store.canUndo());
        QCOMPARE(spy.count(), 0);
        QCOMPARE(fs.readAll(kConfig).value(), bytesOf(namedConfig(QStringLiteral("قديم"))));
    }

    void reentrantUpdateFromSlot() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        int calls = 0;
        connect(&rig.store, &ConfigStore::changed, this, [&](const ConfigChange& ch) {
            ++calls;
            if (ch.touches(QStringLiteral("mosqueName"))) {
                // The outer change is complete: memory, file and undo agree before the slot runs.
                QCOMPARE(rig.store.config().mosqueName, QStringLiteral("أ"));
                QVERIFY(rig.store.update([](Config& c) { c.imamName = QStringLiteral("ب"); }).ok());
            }
        });
        QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("أ"); }).ok());
        QCOMPARE(calls, 2);
        QCOMPARE(rig.store.config().imamName, QStringLiteral("ب"));
        Rig reread(fs, clk);
        reread.store.load();
        QVERIFY(reread.store.config() == rig.store.config());
        QCOMPARE(rig.store.undoList().size(), 2);
    }

    void wrongThreadIsRefused() {
        MemoryFileOps fs;
        const auto clk = clockAt();
        Rig rig(fs, clk);
        rig.store.load();
        std::string codeSeen;
        QThread* t = QThread::create([&]() { codeSeen = codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })); });
        t->start();
        QVERIFY(t->wait(10000));
        delete t;
        QCOMPARE(codeSeen, std::string(kErrWrongThread));
        QVERIFY(!rig.store.config().hideAsr);
    }

    void dailyBackupsUseSevenSlots() {
        MemoryFileOps fs;
        auto clk = clockAt();
        for (int day = 0; day < 10; ++day) {
            clk.setUtc(common::UtcMs{kT0 + day * common::kMsPerDay});
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([day](Config& c) { c.mosqueName = QStringLiteral("يوم ") + QString::number(day); }).ok());
            QVERIFY(rig.store.update([day](Config& c) { c.imamName = QStringLiteral("إمام ") + QString::number(day); }).ok());
        }
        int daily = 0;
        for (const QString& p : fs.paths()) {
            if (p.startsWith(QStringLiteral("/data/backups/config.daily-")) && !p.contains(QStringLiteral(".last-good")) &&
                !p.endsWith(QStringLiteral(".tmp")))
                ++daily;
        }
        QCOMPARE(daily, kDailyBackups);
        // One backup write per day at most: a second change the same day does not touch the slot.
        Rig rig(fs, clk);
        rig.store.load();
        fs.resetCounters();
        QVERIFY(rig.store.update([](Config& c) { c.hideIsha = true; }).ok());
        int replaces = 0;
        for (MemoryFileOps::Op op : fs.log()) replaces += op == MemoryFileOps::Op::Replace;
        QCOMPARE(replaces, 2);  // config.json last-good + config.json; no backup write
    }

    // A PC switched on once a week must still keep 7 daily backups (one per day it ran), not overwrite one slot forever.
    void dailyBackupsSurviveSparseDays() {
        MemoryFileOps fs;
        auto clk = clockAt();
        for (int run = 0; run < 9; ++run) {
            clk.setUtc(common::UtcMs{kT0 + run * 7 * common::kMsPerDay});
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([run](Config& c) { c.mosqueName = QStringLiteral("أسبوع ") + QString::number(run); }).ok());
        }
        QStringList days;
        for (int k = 0; k < kDailyBackups; ++k) {
            const QString p = QStringLiteral("/data/backups/config.daily-%1.json").arg(k);
            if (!fs.exists(p)) continue;
            days.append(QJsonDocument::fromJson(fs.readAll(p).value()).object().value(QStringLiteral("day")).toString());
        }
        days.sort();
        QCOMPARE(days.size(), kDailyBackups);
        // The 7 newest run days are kept; the 2 oldest were replaced.
        QCOMPARE(days.first(), QStringLiteral("2026-12-26"));
        QCOMPARE(days.last(), QStringLiteral("2027-02-06"));
    }

    // A slot dated in the future (the clock was wrong, then fixed) is replaced first, never kept forever.
    void futureDatedBackupIsReplacedFirst() {
        MemoryFileOps fs;
        auto clk = clockAt(kT0 + 400 * common::kMsPerDay);
        {
            Rig rig(fs, clk);
            rig.store.load();
            QVERIFY(rig.store.update([](Config& c) { c.mosqueName = QStringLiteral("مستقبل"); }).ok());
        }
        for (int day = 0; day < kDailyBackups; ++day) {
            clk.setUtc(common::UtcMs{kT0 + day * common::kMsPerDay});
            Rig rig(fs, clk);
            rig.store.load();
        }
        QStringList days;
        for (int k = 0; k < kDailyBackups; ++k) {
            const QString p = QStringLiteral("/data/backups/config.daily-%1.json").arg(k);
            if (fs.exists(p)) days.append(QJsonDocument::fromJson(fs.readAll(p).value()).object().value(QStringLiteral("day")).toString());
        }
        days.sort();
        QCOMPARE(days.size(), kDailyBackups);
        QCOMPARE(days.last(), QStringLiteral("2026-12-18"));  // the future-dated 2028 slot is gone
    }

    void migrationTakesBackupFirst() {
        MemoryFileOps fs;
        const QByteArray original = v2File();
        fs.putDurable(kConfig, original);
        const auto clk = clockAt();
        ConfigStoreOptions o;
        o.migrations = syntheticChain();
        Rig rig(fs, clk, o);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::Loaded);
        QCOMPARE(r.migratedFrom, 2);
        QCOMPARE(rig.store.config().mosqueName, QStringLiteral("مسجد قديم"));
        const QString bk = QStringLiteral("/data/backups/config.pre-migration-v2.json");
        QVERIFY(fs.exists(bk));
        const QJsonObject wrapper = QJsonDocument::fromJson(fs.readAll(bk).value()).object();
        QCOMPARE(wrapper.value(QStringLiteral("reason")).toString(), QStringLiteral("pre-migration"));
        QVERIFY(wrapper.value(QStringLiteral("config")).toObject() == QJsonDocument::fromJson(original).object());
        QCOMPARE(QJsonDocument::fromJson(fs.readAll(kConfig).value()).object().value(QStringLiteral("schemaVersion")).toInt(), 3);
    }

    void migrationBackupFailureKeepsTheOldFile() {
        MemoryFileOps fs;
        const QByteArray original = v2File();
        fs.putDurable(kConfig, original);
        const QString bk = QStringLiteral("/data/backups/config.pre-migration-v2.json");
        fs.injectFailure(MemoryFileOps::Op::Create, storage::DurableFiles::tempPath(bk), storage::kErrIo, 1000);
        const auto clk = clockAt();
        ConfigStoreOptions o;
        o.migrations = syntheticChain();
        Rig rig(fs, clk, o);
        QCOMPARE(rig.store.load().state, LoadState::Loaded);
        QCOMPARE(fs.readAll(kConfig).value(), original);  // not migrated on disk without its backup
        // A change cannot be saved either while the backup cannot be made.
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })), std::string(kErrSaveFailed));
        QCOMPARE(fs.readAll(kConfig).value(), original);
    }

    void failedMigrationIsUnavailable() {
        MemoryFileOps fs;
        fs.putDurable(kConfig, v2File());
        const auto clk = clockAt();
        ConfigStoreOptions o;
        o.migrations = syntheticChain(true);
        Rig rig(fs, clk, o);
        const LoadReport r = rig.store.load();
        QCOMPARE(r.state, LoadState::Unavailable);
        QCOMPARE(r.errorCode, QString::fromLatin1(kErrMigration));
        QCOMPARE(codeOf(rig.store.update([](Config& c) { c.hideAsr = true; })), std::string(kErrUnavailable));
    }

    void productionChainJudgesOldVersionsCorrupt() {
        QCOMPARE(MigrationChain::production().minReadableVersion(), kSchemaVersion);
        QVERIFY(codeOf(MigrationChain::production().migrate(QJsonObject{{"schemaVersion", 2}}, 2)) == kErrMigration);
        // A chain with a gap is unusable rather than half-applied.
        const MigrationChain gap({MigrationStep{1, [](const QJsonObject& j) { return common::Result<QJsonObject>(j); }}});
        QCOMPARE(gap.minReadableVersion(), kSchemaVersion);
    }

    // The real file system (POSIX here, Win32 on Windows CI): the data folder exists, backups/ does not until the first backup.
    void realFileSystem() {
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());
        const auto clk = clockAt();
        storage::DurableFiles files(storage::platformFileOps());
        {
            ConfigStore store(files, tmp.path(), clk);
            QCOMPARE(store.load().state, LoadState::FirstRun);
            QVERIFY(!QDir(tmp.path() + QStringLiteral("/backups")).exists());
            QVERIFY(store.update([](Config& c) { c.mosqueName = QStringLiteral("مسجد على القرص"); }).ok());
            QVERIFY(QFile::exists(tmp.path() + QStringLiteral("/config.json")));
            QVERIFY(QDir(tmp.path() + QStringLiteral("/backups")).exists());
            QCOMPARE(QDir(tmp.path() + QStringLiteral("/backups")).entryList({QStringLiteral("config.daily-*.json")}, QDir::Files).size(), 1);
        }
        ConfigStore again(files, tmp.path(), clk);
        QCOMPARE(again.load().state, LoadState::Loaded);
        QCOMPARE(again.config().mosqueName, QStringLiteral("مسجد على القرص"));
        // A fresh install: the data folder itself does not exist yet; the first save creates it.
        const QString fresh = tmp.path() + QStringLiteral("/Mithnah");
        ConfigStore first(files, fresh, clk);
        QCOMPARE(first.load().state, LoadState::FirstRun);
        const auto saved = first.update([](Config& c) { c.mosqueName = QStringLiteral("أول حفظ"); });
        QVERIFY2(saved.ok(), saved.ok() ? "" : saved.error().code.c_str());
        QVERIFY(QFile::exists(fresh + QStringLiteral("/config.json")));
        // A backup directory that cannot be created does not block saving the config.
        ConfigStoreOptions o;
        o.ensureDir = [](const QString& d) { return !d.endsWith(QStringLiteral("/backups")) && QDir().mkpath(d); };
        QTemporaryDir tmp2;
        ConfigStore noBackups(files, tmp2.path(), clk, o);
        noBackups.load();
        QVERIFY(noBackups.update([](Config& c) { c.hideIsha = true; }).ok());
        QVERIFY(!QDir(tmp2.path() + QStringLiteral("/backups")).exists());
    }
};

QTEST_GUILESS_MAIN(TestConfigStore)
#include "test_config_store.moc"
