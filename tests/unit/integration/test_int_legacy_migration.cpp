// The first start after the old app (integration/legacy_migration.h) with the real ConfigStore on the in-memory file system: imported once,
// after every possible power cut; never over newer settings; a lock is not "nothing to import"; the old PIN hash and copies go away, if
// need be at a later start.
#include <QtTest>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

#include "common/clock.h"
#include "integration/legacy_migration.h"
#include "legacy_import/errors.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::integration;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;
using Result = LegacyMigration::Result;

namespace {

const QString kDir = QStringLiteral("/data");
const QString kOld = QStringLiteral("/data/prayer-config.json");
const QString kNew = QStringLiteral("/data/config.json");
const QString kCorruptCopy = QStringLiteral("/data/prayer-config.json.corrupt-1700000000000.bak");
const QString kTempCopy = QStringLiteral("/data/prayer-config.json.4242.0123456789ab.tmp");

QByteArray fixture(const char* name) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
/// The old app's file with a PIN hash in it, and that (made-up) hash.
QByteArray withHash() { return fixture("typical-v2.input.json"); }
QByteArray oldHash() { return QJsonDocument::fromJson(withHash()).object().value(QStringLiteral("settingsPinHash")).toString().toLatin1(); }

log::LoggerOptions quiet() {
    log::LoggerOptions o;
    o.minLevel = log::Level::Critical;
    o.directory = QDir::tempPath() + QStringLiteral("/never-written");
    return o;
}

/// One start of the app on a disk, as far as the settings go.
struct Start {
    storage::DurableFiles files;
    common::FakeClock clock{common::UtcMs{1797000000000LL}, 10800};
    log::Logger logger;
    config::ConfigStore config;
    LegacyMigration legacy;

    Start(MemoryFileOps& fs, const QString& contentDir)
        : files(fs), logger(clock, quiet()), config(files, kDir, clock, options()), legacy({&fs, &config, &logger, kDir, contentDir}) {
        config.load();
        legacy.importNow();
    }
    static config::ConfigStoreOptions options() {
        config::ConfigStoreOptions o;
        o.ensureDir = [](const QString&) { return true; };
        return o;
    }
};

}  // namespace

class TestIntLegacyMigration : public QObject {
    Q_OBJECT
    QTemporaryDir content_;

private slots:
    void initTestCase() {
        QVERIFY(QDir(content_.path()).mkpath(QStringLiteral("data")));
        QFile cities(content_.filePath(QStringLiteral("data/cities.json")));
        QVERIFY(cities.open(QIODevice::WriteOnly));
        cities.write("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"Asia/Baghdad\",\"Asia/Riyadh\"],"
                     "\"cities\":[[98860,\"Najaf\",\"النجف\",\"IQ\",32.0,44.33,0,0],[109571,\"Al Hufuf\",null,\"SA\",25.36,49.58,1,0]]}");
        QVERIFY(QFile::copy(QStringLiteral(MITHNAH_CONTENT_DIR "/data/marjas.json"), content_.filePath(QStringLiteral("data/marjas.json"))));
    }

    void importsOnceAndKeepsTheOperatorsLaterChanges() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        {
            Start s(fs, content_.path());
            QCOMPARE(s.legacy.result(), Result::Imported);
            QCOMPARE(s.config.config().mosqueName, QStringLiteral("حسينية الإمام الحسن"));
            QCOMPARE(s.config.config().zone, QStringLiteral("Asia/Riyadh"));
            QVERIFY(s.legacy.noticeCodes().contains(QLatin1String(legacy_import::kNoticePinDropped)));
            QVERIFY(fs.readAll(kOld).value().contains("settingsPinHash"));   // not touched before the cleanup
            QVERIFY(s.legacy.cleanUp());
            QVERIFY(!fs.readAll(kOld).value().contains("settingsPinHash"));
            QVERIFY(s.config.update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد جديد"); }).ok());
        }
        Start s(fs, content_.path());
        QCOMPARE(s.legacy.result(), Result::NotNeeded);
        QCOMPARE(s.config.config().mosqueName, QStringLiteral("مسجد جديد"));
    }

    void noOldAppCostsOneLookup() {
        MemoryFileOps fs;
        Start s(fs, content_.path());
        fs.resetCounters();
        QCOMPARE(s.legacy.importNow(), Result::NotNeeded);
        QCOMPARE(fs.log(), QVector<Op>{Op::Exists});
        QVERIFY(s.legacy.cleanUp());
        QVERIFY(fs.paths().isEmpty());
    }

    void powerCutAtEveryStepEndsWithTheImportedSettings() {
        const QByteArray logo = "old logo bytes";
        QJsonObject expected;
        int steps = 0;
        {
            MemoryFileOps fs;
            fs.putDurable(kOld, withHash());
            fs.putDurable(kDir + QStringLiteral("/mosque-logo.png"), logo);
            Start s(fs, content_.path());
            QVERIFY(s.legacy.cleanUp());
            steps = fs.steps();
            expected = config::configToJson(s.config.config());
            QCOMPARE(fs.readAll(kDir + QStringLiteral("/logo.png")).value(), logo);
        }
        QVERIFY(steps > 20);
        int states = 0;
        for (int cut = 0; cut < steps; ++cut) {
            MemoryFileOps fs;
            fs.putDurable(kOld, withHash());
            fs.putDurable(kDir + QStringLiteral("/mosque-logo.png"), logo);
            fs.failAfterSteps(cut);
            {
                Start s(fs, content_.path());
                s.legacy.cleanUp();
            }
            for (const auto& disk : fs.powerCutStates(60)) {
                ++states;
                Start s(*disk, content_.path());
                const QByteArray at = QByteArray::number(cut) + "/" + QByteArray::number(static_cast<int>(s.legacy.result()));
                QVERIFY2(config::configToJson(s.config.config()) == expected, at.constData());
                QVERIFY2(s.legacy.cleanUp(), at.constData());
                QVERIFY2(!disk->readAll(kOld).value().contains(oldHash()), at.constData());
                const auto l = disk->readAll(kDir + QStringLiteral("/logo.png"));
                QVERIFY2(l.ok() && l.value() == logo, at.constData());
            }
        }
        QVERIFY(states > steps);
    }

    void aLockedOldFileIsTriedAgainUntilItOpens() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        fs.injectFailure(Op::ReadAll, kOld, storage::kErrTransient, 1000);
        Start s(fs, content_.path());
        QCOMPARE(s.legacy.result(), Result::Retry);
        QVERIFY(s.config.isFirstRun());
        int waited = 0;
        for (const int ms : fs.pauses()) waited += ms;
        QVERIFY2(waited <= LegacyMigration::kMaxPauseMs, qPrintable(QString::number(waited)));
        QSignalSpy late(&s.legacy, &LegacyMigration::importedLate);
        s.legacy.scheduleRetries(10);
        QTest::qWait(60);
        QCOMPARE(late.count(), 0);
        fs.clearFailures();
        QTRY_COMPARE(late.count(), 1);
        QCOMPARE(s.config.config().mosqueName, QStringLiteral("حسينية الإمام الحسن"));
    }

    void aLateRetryNeverOverwritesWhatTheOperatorEnteredMeanwhile() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        fs.injectFailure(Op::ReadAll, kOld, storage::kErrTransient, 1000);
        Start s(fs, content_.path());
        QSignalSpy late(&s.legacy, &LegacyMigration::importedLate);
        s.legacy.scheduleRetries(10);
        QVERIFY(s.config.update([](config::Config& c) { c.mosqueName = QStringLiteral("مسجد جديد"); }).ok());
        fs.clearFailures();
        QTest::qWait(150);
        QCOMPARE(late.count(), 0);
        QCOMPARE(s.config.config().mosqueName, QStringLiteral("مسجد جديد"));
    }

    void aRefusedSaveIsTriedAgain() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1);
        Start s(fs, content_.path());
        QCOMPARE(s.legacy.result(), Result::Retry);
        QCOMPARE(s.legacy.importNow(), Result::Imported);
    }

    void neverWhileBackupsOfANewerConfigExist() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        fs.putDurable(QStringLiteral("/data/backups/config.daily-0.json"), "{}");
        Start s(fs, content_.path());
        QCOMPARE(s.legacy.result(), Result::NotNeeded);
        QVERIFY(s.config.config() == config::defaultConfig());  // ruling 96: the defaults are saved, nothing is imported
        QCOMPARE(fs.readAll(kOld).value(), withHash());
    }

    void unusableOldFilesAndMissingTablesSaveNothing_data() {
        QTest::addColumn<QByteArray>("old");
        QTest::addColumn<bool>("tables");
        QTest::addColumn<QString>("code");
        QTest::newRow("corrupt") << QByteArray("{\"schemaVersion\":") << true << QString::fromLatin1(legacy_import::kErrCorrupt);
        QTest::newRow("future") << fixture("future-schema.input.json") << true << QString::fromLatin1(legacy_import::kErrFutureSchema);
        QTest::newRow("no city table") << withHash() << false << QString::fromLatin1(legacy_import::kErrCityTable);
    }
    void unusableOldFilesAndMissingTablesSaveNothing() {
        QFETCH(QByteArray, old);
        QFETCH(bool, tables);
        QFETCH(QString, code);
        MemoryFileOps fs;
        fs.putDurable(kOld, old);
        Start s(fs, tables ? content_.path() : QStringLiteral("/nowhere"));
        QCOMPARE(s.legacy.result(), Result::Failed);
        QCOMPARE(s.legacy.errorCode(), code);
        QVERIFY(s.legacy.cleanUp());
        QCOMPARE(fs.paths(), QVector<QString>{kOld});
        QCOMPARE(fs.readAll(kOld).value(), old);
    }

    void cleanupThatFailsIsDoneAtTheNextStart() {
        MemoryFileOps fs;
        fs.putDurable(kOld, withHash());
        fs.putDurable(kCorruptCopy, withHash().left(withHash().indexOf(oldHash()) + 60));
        fs.putDurable(kTempCopy, withHash());
        {
            Start s(fs, content_.path());
            fs.injectFailure(Op::Remove, kCorruptCopy, storage::kErrTransient, 100);
            fs.injectFailure(Op::Remove, kTempCopy, storage::kErrTransient, 100);
            fs.injectFailure(Op::Replace, kOld, storage::kErrTransient, 100);
            fs.resetCounters();
            QVERIFY(!s.legacy.cleanUp());
            QVERIFY(fs.pauses().isEmpty());   // it runs while the wall is up: no waiting
            fs.clearFailures();
        }
        QVERIFY(fs.exists(kCorruptCopy));
        Start s(fs, content_.path());
        QCOMPARE(s.legacy.result(), Result::NotNeeded);
        QVERIFY(s.legacy.cleanUp());
        QVERIFY(!fs.exists(kCorruptCopy));
        QVERIFY(!fs.exists(kTempCopy));
        QVERIFY(!fs.readAll(kOld).value().contains(oldHash()));
        QVERIFY(fs.readAll(kOld).value().contains("schemaVersion"));   // the rest of the old file stays
    }
};

QTEST_GUILESS_MAIN(TestIntLegacyMigration)
#include "test_int_legacy_migration.moc"
