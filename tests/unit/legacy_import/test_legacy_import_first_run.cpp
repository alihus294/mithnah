// First-run import on the in-memory file system: imported only when no new config exists; the old file is only ever READ (the call
// log holds nothing but Exists/ReadAll), its bytes are identical afterwards in every case; transient locks are retried and then
// reported as transient, never as "no legacy file". Phase 4-6 ruling 9: after the import was saved, removeLegacyPinHash() rewrites the
// old file atomically without "settingsPinHash" (and only that field), idempotently, never leaving a temp or last-good copy.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <memory>

#include "legacy_import/errors.h"
#include "legacy_import/first_run.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::legacy_import;
using mithnah::storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {

const QString kLegacy = QStringLiteral("/old/Mithnah/prayer-config.json");
const QString kNew = QStringLiteral("/data/Mithnah/config.json");

QByteArray fixture(const char* name) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/prayer-config/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A two-city table is enough here (the golden test uses the real one).
CityIndex smallTable() {
    return CityIndex::fromJson("{\"schema\":\"mithnah-cities/1\",\"zones\":[\"Asia/Baghdad\",\"Asia/Riyadh\"],"
                               "\"cities\":[[98860,\"Najaf\",\"النجف\",\"IQ\",32.0,44.33,0,0],"
                               "[109571,\"Al Hufuf\",null,\"SA\",25.36,49.58,1,0]]}")
        .value();
}

}  // namespace

class TestLegacyFirstRun : public QObject {
    Q_OBJECT

    CityIndex cities_ = smallTable();
    QStringList marjas_ = {QStringLiteral("sistani")};

    MappingContext ctx() const { return MappingContext{cities_, marjas_}; }

    // The old file is untouched and only read: the log of a run holds Exists and ReadAll calls only.
    static void verifyReadOnly(MemoryFileOps& fs, const QByteArray& original) {
        for (Op op : fs.log()) QVERIFY2(op == Op::Exists || op == Op::ReadAll, "the importer called a writing file operation");
        common::Result<QByteArray> after = fs.readAll(kLegacy);
        QVERIFY(after.ok());
        QCOMPARE(after.value(), original);
        QCOMPARE(fs.paths(), QVector<QString>{kLegacy});
    }

private slots:
    void importsWhenNoNewConfig() {
        MemoryFileOps fs;
        const QByteArray original = fixture("typical-v2.input.json");
        fs.putDurable(kLegacy, original);
        fs.resetCounters();
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(r.ok());
        QVERIFY(r.value().outcome == FirstRunOutcome::Imported);
        QVERIFY(r.value().imported.has_value());
        QCOMPARE(r.value().imported->config.zone, QStringLiteral("Asia/Riyadh"));
        QCOMPARE(r.value().imported->config.mosqueName, QStringLiteral("حسينية الإمام الحسن"));
        verifyReadOnly(fs, original);
    }

    void refusedFilesStayUntouched_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("code");
        QTest::newRow("corrupt") << QByteArray("{\"schemaVersion\": 2, \"location\": {") << QString::fromLatin1(kErrCorrupt);
        QTest::newRow("future") << fixture("future-schema.input.json") << QString::fromLatin1(kErrFutureSchema);
        QTest::newRow("too large") << (QByteArray("{\"a\":\"") + QByteArray(1024 * 1024, 'x') + "\"}") << QString::fromLatin1(kErrTooLarge);
    }
    void refusedFilesStayUntouched() {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, code);
        MemoryFileOps fs;
        fs.putDurable(kLegacy, bytes);
        fs.resetCounters();
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), code);
        verifyReadOnly(fs, bytes);
    }

    void noLegacyFile() {
        MemoryFileOps fs;
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(r.ok());
        QVERIFY(r.value().outcome == FirstRunOutcome::NoLegacyFile);
        QVERIFY(!r.value().imported);
        QVERIFY(fs.paths().isEmpty());
    }

    // Any trace of the new config (main, last-good, a corrupt-aside copy) means "not a first run": the old file is not even read.
    void notFirstRun_data() {
        QTest::addColumn<QString>("trace");
        QTest::newRow("main") << kNew;
        QTest::newRow("last-good") << kNew + QStringLiteral(".last-good");
        QTest::newRow("corrupt aside") << kNew + QStringLiteral(".corrupt-1");
    }
    void notFirstRun() {
        QFETCH(QString, trace);
        MemoryFileOps fs;
        fs.putDurable(kLegacy, fixture("typical-v2.input.json"));
        fs.putDurable(trace, QByteArray("{}"));
        fs.resetCounters();
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(r.ok());
        QVERIFY(r.value().outcome == FirstRunOutcome::NewConfigExists);
        for (Op op : fs.log()) QVERIFY(op == Op::Exists);
    }

    void transientLockIsRetriedThenSucceeds() {
        MemoryFileOps fs;
        const QByteArray original = fixture("defaults-v2.input.json");
        fs.putDurable(kLegacy, original);
        fs.injectFailure(Op::ReadAll, kLegacy, storage::kErrTransient, 3);
        fs.resetCounters();
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(r.ok());
        QVERIFY(r.value().outcome == FirstRunOutcome::Imported);
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200}));
        verifyReadOnly(fs, original);
    }

    // A lock that outlasts the retries is "transient", never "no legacy file" (that would skip the import for good).
    void persistentLockIsTransientNotMissing() {
        MemoryFileOps fs;
        const QByteArray original = fixture("defaults-v2.input.json");
        fs.putDurable(kLegacy, original);
        fs.injectFailure(Op::ReadAll, kLegacy, storage::kErrTransient, 100);
        fs.resetCounters();
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrTransient));
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200, 400}));
    }

    // --- ruling 9 ---------------------------------------------------------------------------------------------------------------
    static QJsonObject objectOf(const QByteArray& b) { return QJsonDocument::fromJson(b).object(); }

    void pinHashIsRemovedAtomicallyAndNothingElseChanges() {
        MemoryFileOps fs;
        const QByteArray original = fixture("typical-v2.input.json");
        QVERIFY(objectOf(original).contains(QStringLiteral("settingsPinHash")));
        fs.putDurable(kLegacy, original);
        common::Result<FirstRunImport> first = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(first.ok() && first.value().imported);
        fs.resetCounters();

        common::Result<LegacyPinScrub> r = removeLegacyPinHash(fs, kLegacy);
        QVERIFY(r.ok());
        QVERIFY(r.value() == LegacyPinScrub::Removed);
        QCOMPARE(fs.log(), (QVector<Op>{Op::ReadAll, Op::Create, Op::Write, Op::Flush, Op::Close, Op::Replace, Op::SyncDir}));
        QCOMPARE(fs.paths(), QVector<QString>{kLegacy});  // no temp, no last-good copy of the old bytes (hash included)
        const QByteArray after = fs.readAll(kLegacy).value();
        QVERIFY(!after.contains("settingsPinHash"));
        QVERIFY(!after.contains("67d27b6bfda29268779d93a99d38c5fd"));
        QJsonObject expected = objectOf(original);
        expected.remove(QStringLiteral("settingsPinHash"));
        QCOMPARE(objectOf(after), expected);  // every other field, value for value

        // The rewritten file imports to the same settings (a re-run, or the old app started again, sees the same data).
        common::Result<ImportedConfig> again = importLegacyConfig(after, ctx());
        QVERIFY(again.ok());
        const MappedConfig& a = first.value().imported->config;
        const MappedConfig& b = again.value().config;
        QCOMPARE(b.zone, a.zone);
        QCOMPARE(b.mosqueName, a.mosqueName);
        QCOMPARE(b.lat, a.lat);
        QCOMPARE(b.lng, a.lng);
        QCOMPARE(b.method, a.method);
        QCOMPARE(b.calendar, a.calendar);
        QCOMPARE(b.adjustments, a.adjustments);
        QCOMPARE(b.imamList, a.imamList);
        QCOMPARE(b.features, a.features);
        QCOMPARE(b.announcementText, a.announcementText);

        // Idempotent: a second call writes nothing.
        fs.resetCounters();
        r = removeLegacyPinHash(fs, kLegacy);
        QVERIFY(r.ok() && r.value() == LegacyPinScrub::NotPresent);
        for (Op op : fs.log()) QVERIFY(op == Op::ReadAll);
    }

    void scrubLeavesAnUnparsableFileUntouched() {
        MemoryFileOps fs;
        const QByteArray bad("{\"settingsPinHash\":\"x\", ");
        fs.putDurable(kLegacy, bad);
        fs.resetCounters();
        common::Result<LegacyPinScrub> r = removeLegacyPinHash(fs, kLegacy);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrCorrupt));
        verifyReadOnly(fs, bad);
    }

    void failedRewriteLeavesTheOldFileAndNoTemp() {
        MemoryFileOps fs;
        const QByteArray original = fixture("typical-v2.input.json");
        fs.putDurable(kLegacy, original);
        fs.injectFailure(Op::Replace, kLegacy, storage::kErrNoSpace, 1);
        common::Result<LegacyPinScrub> r = removeLegacyPinHash(fs, kLegacy);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrIo));
        QCOMPARE(fs.readAll(kLegacy).value(), original);
        QCOMPARE(fs.paths(), QVector<QString>{kLegacy});
    }

    // A power cut after any step leaves the complete old file or the complete new one, never a torn or missing file.
    void powerCutAtAnyStepLeavesOldOrNew() {
        const QByteArray original = fixture("typical-v2.input.json");
        QByteArray scrubbed;
        {
            MemoryFileOps clean;
            clean.putDurable(kLegacy, original);
            QVERIFY(removeLegacyPinHash(clean, kLegacy).ok());
            scrubbed = clean.readAll(kLegacy).value();
        }
        int states = 0;
        for (int n = 0; n <= 7; ++n) {
            for (int partial : {0, 10}) {
                MemoryFileOps fs;
                fs.putDurable(kLegacy, original);
                fs.resetCounters();
                fs.failAfterSteps(n);
                fs.setPartialWriteBytes(partial);
                (void)removeLegacyPinHash(fs, kLegacy);
                for (const auto& st : fs.powerCutStates()) {
                    ++states;
                    common::Result<QByteArray> b = st->readAll(kLegacy);
                    QVERIFY2(b.ok(), qPrintable(QStringLiteral("n=%1: old file missing").arg(n)));
                    QVERIFY2(b.value() == original || b.value() == scrubbed, qPrintable(QStringLiteral("n=%1: torn file").arg(n)));
                }
            }
        }
        QVERIFY(states > 16);
    }

    void ioErrorIsNotMissing() {
        MemoryFileOps fs;
        fs.putDurable(kLegacy, fixture("defaults-v2.input.json"));
        fs.injectFailure(Op::ReadAll, kLegacy, storage::kErrIo, 1);
        common::Result<FirstRunImport> r = importOnFirstRun(fs, kNew, kLegacy, ctx());
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.error().code), QString::fromLatin1(kErrIo));
        QVERIFY(fs.pauses().isEmpty());
    }
};

QTEST_APPLESS_MAIN(TestLegacyFirstRun)
#include "test_legacy_import_first_run.moc"
