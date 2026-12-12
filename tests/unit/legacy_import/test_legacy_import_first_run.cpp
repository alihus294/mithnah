// First-run import on the in-memory file system: imported only when no new config exists; the old file is only ever READ (the call
// log holds nothing but Exists/ReadAll), its bytes are identical afterwards in every case; transient locks are retried and then
// reported as transient, never as "no legacy file". Phase 4-6 ruling 9: after the import was saved, removeLegacyPinHash() rewrites the
// old file atomically without "settingsPinHash" (and only that field), idempotently, never leaving a temp or last-good copy.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>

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

    // Phase 7: the old app set a config it could not read aside as <config>.corrupt-<ms>.bak, PIN hash included.
    void corruptCopiesWithThePinHashAreDeleted() {
        MemoryFileOps fs;
        const QByteArray withHash = fixture("typical-v2.input.json");
        const QByteArray torn = withHash.left(withHash.indexOf("settingsPinHash") + 40);  // cut off inside the hash
        const QByteArray noHash("{\"settingsPinHash\": null, \"mosqueName\": \"x\"");
        const QString dir = QStringLiteral("/old/Mithnah/");
        const QStringList gone = {QStringLiteral("prayer-config.json.corrupt-1733900000000.bak"), QStringLiteral("prayer-config.json.corrupt-1733900000001.bak"),
                                  QStringLiteral("prayer-config.json.corrupt-7.bak")};
        fs.putDurable(dir + gone[0], withHash);
        fs.putDurable(dir + gone[1], torn);
        fs.putDurable(dir + gone[2], QByteArray(16, '\0') + "67d27b6bfda29268779d93a99d38c5fd$" + QByteArray(128, 'a'));
        const QStringList stay = {QStringLiteral("prayer-config.json"), QStringLiteral("prayer-config.json.corrupt-.bak"), QStringLiteral("prayer-config.json.corrupt-12a.bak"),
                                  QStringLiteral("prayer-config.json.corrupt-1.bak.txt"), QStringLiteral("my-prayer-config.json.corrupt-1.bak"),
                                  QStringLiteral("mithnah-config-2026-01-01.json")};
        for (const QString& name : stay) fs.putDurable(dir + name, withHash);
        fs.putDurable(dir + QStringLiteral("prayer-config.json.corrupt-5.bak"), noHash);
        fs.putDurable(QStringLiteral("/old/prayer-config.json.corrupt-1.bak"), withHash);

        const common::Result<LegacyCorruptCopies> r = removeLegacyCorruptCopies(fs, kLegacy);
        QVERIFY(r.ok());
        QCOMPARE(r.value().removed, 3);
        QCOMPARE(r.value().kept, 1);
        QCOMPARE(r.value().failed, 0);
        for (const QString& name : gone) QVERIFY2(!fs.exists(dir + name), qPrintable(name));
        for (const QString& name : stay) QCOMPARE(fs.readAll(dir + name).value(), withHash);
        QCOMPARE(fs.readAll(dir + QStringLiteral("prayer-config.json.corrupt-5.bak")).value(), noHash);
        QCOMPARE(removeLegacyCorruptCopies(fs, kLegacy).value().removed, 0);  // repeatable
    }

    void corruptCopyThatIsLockedIsReportedAndRetriedLater() {
        MemoryFileOps fs;
        const QString copy = kLegacy + QStringLiteral(".corrupt-1.bak");
        const QString other = kLegacy + QStringLiteral(".corrupt-2.bak");
        fs.putDurable(copy, fixture("typical-v2.input.json"));
        fs.putDurable(other, fixture("typical-v2.input.json"));
        fs.injectFailure(Op::Remove, copy, storage::kErrTransient, 1000);
        LegacyCorruptCopies r = removeLegacyCorruptCopies(fs, kLegacy).value();
        QCOMPARE(r.removed, 1);
        QCOMPARE(r.failed, 1);
        fs.clearFailures();
        fs.injectFailure(Op::List, QString(), storage::kErrTransient, 1);
        QCOMPARE(QString::fromStdString(removeLegacyCorruptCopies(fs, kLegacy).error().code), QString::fromLatin1(kErrTransient));
        QCOMPARE(removeLegacyCorruptCopies(fs, kLegacy).value().removed, 1);
        MemoryFileOps empty;
        QCOMPARE(removeLegacyCorruptCopies(empty, kLegacy).value().removed, 0);  // no old app on this PC
    }

    // Phase 7 ruling 16: a crash between write and rename left a whole config as <config>.<pid>.<12 hex>.tmp. On the real disk, because
    // "regular files only" is a property of the disk.
    void tempFilesOfTheOldAppAreDeleted() {
        QTemporaryDir disk;
        const QDir dir(disk.path());
        const QString config = disk.path() + QStringLiteral("/prayer-config.json");
        const QByteArray bytes = fixture("typical-v2.input.json");
        const auto put = [&](const QString& name) {
            QFile f(dir.filePath(name));
            return f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size();
        };
        const QStringList gone = {QStringLiteral("prayer-config.json.1234.0123456789ab.tmp"), QStringLiteral("prayer-config.json.7.ffffffffffff.tmp"),
                                  QStringLiteral("prayer-config.json.4294967295.abcdefabcdef.tmp")};
        const QStringList stay = {QStringLiteral("prayer-config.json"),
                                  QStringLiteral("prayer-config.json.tmp"),
                                  QStringLiteral("prayer-config.json.mithnah-tmp"),
                                  QStringLiteral("prayer-config.json.1234.0123456789a.tmp"),     // 11 digits
                                  QStringLiteral("prayer-config.json.1234.0123456789abc.tmp"),   // 13 digits
                                  QStringLiteral("prayer-config.json.1234.0123456789AC.tmp"),    // the old app wrote lower case
                                  QStringLiteral("prayer-config.json.1234.0123456789xy.tmp"),
                                  QStringLiteral("prayer-config.json.12a4.0123456789ab.tmp"),
                                  QStringLiteral("prayer-config.json..0123456789ab.tmp"),
                                  QStringLiteral("prayer-config.json.1234.0123456789ab.tmp.bak"),
                                  QStringLiteral("prayer-config.json.1234.0123456789ab"),
                                  QStringLiteral("prayer-configXjson.1234.0123456789ab.tmp"),
                                  QStringLiteral("my-prayer-config.json.1234.0123456789ab.tmp"),
                                  QStringLiteral("slideshow-state.json.1234.0123456789ab.tmp")};
        for (const QString& name : gone + stay) QVERIFY2(put(name), qPrintable(name));
        // The exact name, but no regular file directly in the folder.
        const QString folder = QStringLiteral("prayer-config.json.5.0123456789ab.tmp");
        QVERIFY(dir.mkpath(folder + QStringLiteral("/prayer-config.json.6.0123456789ab.tmp")));
        QVERIFY(put(folder + QStringLiteral("/prayer-config.json.8.0123456789ab.tmp")));
#ifdef Q_OS_UNIX
        const QString link = QStringLiteral("prayer-config.json.9.0123456789ab.tmp");
        QVERIFY(QFile::link(config, dir.filePath(link)));
#endif

        const common::Result<LegacyTempFiles> r = removeLegacyTempFiles(storage::platformFileOps(), config);
        QVERIFY(r.ok());
        QCOMPARE(r.value().removed, 3);
        QCOMPARE(r.value().failed, 0);
        for (const QString& name : gone) QVERIFY2(!dir.exists(name), qPrintable(name));
        for (const QString& name : stay) QVERIFY2(QFileInfo(dir.filePath(name)).size() == bytes.size(), qPrintable(name));
        QVERIFY(dir.exists(folder + QStringLiteral("/prayer-config.json.6.0123456789ab.tmp")));
        QVERIFY(dir.exists(folder + QStringLiteral("/prayer-config.json.8.0123456789ab.tmp")));
#ifdef Q_OS_UNIX
        QVERIFY(QFileInfo(dir.filePath(link)).isSymLink());
#endif
        QCOMPARE(removeLegacyTempFiles(storage::platformFileOps(), config).value().removed, 0);  // repeatable
    }

    void tempFileThatIsLockedIsReportedAndRetriedLater() {
        MemoryFileOps fs;
        const QString locked = kLegacy + QStringLiteral(".1.0123456789ab.tmp");
        fs.putDurable(locked, "x");
        fs.putDurable(kLegacy + QStringLiteral(".2.0123456789ab.tmp"), "x");
        fs.injectFailure(Op::Remove, locked, storage::kErrTransient, 1000);
        const LegacyTempFiles r = removeLegacyTempFiles(fs, kLegacy).value();
        QCOMPARE(r.removed, 1);
        QCOMPARE(r.failed, 1);
        fs.clearFailures();
        fs.injectFailure(Op::List, QString(), storage::kErrIo, 1);
        QCOMPARE(QString::fromStdString(removeLegacyTempFiles(fs, kLegacy).error().code), QString::fromLatin1(kErrIo));
        QCOMPARE(removeLegacyTempFiles(fs, kLegacy).value().removed, 1);
        MemoryFileOps empty;
        QCOMPARE(removeLegacyTempFiles(empty, kLegacy).value().removed, 0);  // no old app on this PC
    }
};

QTEST_APPLESS_MAIN(TestLegacyFirstRun)
#include "test_legacy_import_first_run.moc"
