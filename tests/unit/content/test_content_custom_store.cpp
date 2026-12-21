// CustomStore on the in-memory file system: limits rejected with their own codes (never cut), no eviction at 100 items, old export
// import (v2 golden, v1, over-limit, duplicates, refused files), verbatim text, load states (missing, corrupt, transient, newer
// schema) and a power cut at every step of a save.
#include <QtTest>

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>

#include <memory>

#include "content/custom_store.h"
#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::content;
using mithnah::storage::DurableFiles;
using mithnah::storage::MemoryFileOps;
using Op = MemoryFileOps::Op;
using Outcome = ImportEntry::Outcome;

namespace {

const QString kPath = QStringLiteral("/data/custom-content.json");

QByteArray fixture(const char* name) {
    QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/tests/fixtures/legacy/custom/") + QLatin1String(name));
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

CustomItem item(const QString& id, const QString& title = QStringLiteral("عنوان"), const QString& body = QStringLiteral("نص")) {
    return CustomItem{id, title, QString(), body};
}

QString code(const common::Status& s) { return s.ok() ? QStringLiteral("ok") : QString::fromStdString(s.error().code); }
template <typename T>
QString code(const common::Result<T>& r) {
    return r.ok() ? QStringLiteral("ok") : QString::fromStdString(r.error().code);
}

// A store over a fresh in-memory disk, loaded.
struct Fixture {
    MemoryFileOps fs;
    std::unique_ptr<DurableFiles> files;
    std::unique_ptr<CustomStore> store;
    Fixture() {
        fs.putDurable(QStringLiteral("/data/.keep"), QByteArray());  // the directory exists
        files = std::make_unique<DurableFiles>(fs);
        store = std::make_unique<CustomStore>(*files, kPath);
    }
};

}  // namespace

class TestCustomStore : public QObject {
    Q_OBJECT
private slots:
    // --- limits ---------------------------------------------------------------------------------------------------------------------
    void limits_data() {
        QTest::addColumn<QString>("id");
        QTest::addColumn<int>("title");
        QTest::addColumn<int>("source");
        QTest::addColumn<int>("body");
        QTest::addColumn<QString>("code");
        QTest::newRow("all at limit") << QStringLiteral("custom:") + QString(73, QLatin1Char('a')) << 200 << 120 << 20000 << "ok";
        QTest::newRow("id 81") << QStringLiteral("custom:") + QString(74, QLatin1Char('a')) << 1 << 0 << 1 << kErrIdInvalid;
        QTest::newRow("id prefix only") << QStringLiteral("custom:") << 1 << 0 << 1 << kErrIdInvalid;
        QTest::newRow("id without prefix") << QStringLiteral("dua:x") << 1 << 0 << 1 << kErrIdInvalid;
        QTest::newRow("title 201") << QStringLiteral("custom:x") << 201 << 0 << 1 << kErrTitleTooLong;
        QTest::newRow("title empty") << QStringLiteral("custom:x") << 0 << 0 << 1 << kErrTitleEmpty;
        QTest::newRow("source 121") << QStringLiteral("custom:x") << 1 << 121 << 1 << kErrSourceTooLong;
        QTest::newRow("body 20001") << QStringLiteral("custom:x") << 1 << 0 << 20001 << kErrBodyTooLong;
        QTest::newRow("body empty") << QStringLiteral("custom:x") << 1 << 0 << 0 << kErrBodyEmpty;
    }
    void limits() {
        QFETCH(QString, id);
        QFETCH(int, title);
        QFETCH(int, source);
        QFETCH(int, body);
        QFETCH(QString, code);
        const CustomItem it{id, QString(title, QChar(0x0639)), QString(source, QChar(0x0645)), QString(body, QChar(0x0646))};
        QCOMPARE(::code(validateCustomItem(it)), code);

        // add() rejects with the same code and changes nothing: no file is written.
        Fixture f;
        QVERIFY(f.store->load().ok());
        f.fs.resetCounters();
        common::Result<CustomItem> r = f.store->add(CustomTab::Duas, normalizedItem(it));
        if (code == QLatin1String("ok")) {
            QVERIFY(r.ok());
            QCOMPARE(r.value().body.size(), body);  // stored whole, not cut
            return;
        }
        QCOMPARE(::code(r), code);
        QVERIFY(f.store->items(CustomTab::Duas).isEmpty());
        QVERIFY(!f.fs.log().contains(Op::Create));
    }

    // JavaScript String.length counts UTF-16 units: an emoji counts 2.
    void lengthsAreUtf16Units() {
        QCOMPARE(::code(validateCustomItem(item(QStringLiteral("custom:e"), QString::fromUtf8("\xF0\x9F\x95\x8C").repeated(100)))),
                 QStringLiteral("ok"));
        QCOMPARE(::code(validateCustomItem(item(QStringLiteral("custom:e"), QString::fromUtf8("\xF0\x9F\x95\x8C").repeated(100) + 'x'))),
                 QString::fromLatin1(kErrTitleTooLong));
    }

    // --- add / update / remove ------------------------------------------------------------------------------------------------------
    void addUpdateRemovePersist() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        common::Result<CustomItem> a = f.store->add(CustomTab::Ziyarat, item(QString(), QStringLiteral("  زيارة  "), QStringLiteral(" نص ")));
        QVERIFY(a.ok());
        QVERIFY(a.value().id.startsWith(QLatin1String("custom:")));
        QCOMPARE(a.value().title, QStringLiteral("زيارة"));
        QCOMPARE(a.value().source, defaultCustomSource());
        QVERIFY(f.store->add(CustomTab::Ziyarat, item(QStringLiteral("custom:two"))).ok());
        QCOMPARE(f.store->items(CustomTab::Ziyarat).first().id, QStringLiteral("custom:two"));  // newest first, as the old app
        QCOMPARE(code(f.store->add(CustomTab::Ziyarat, item(QStringLiteral("custom:two")))), QString::fromLatin1(kErrIdExists));

        CustomItem changed = a.value();
        changed.body = QStringLiteral("نص جديد");
        QVERIFY(f.store->update(CustomTab::Ziyarat, changed).ok());
        QCOMPARE(code(f.store->update(CustomTab::Duas, changed)), QString::fromLatin1(kErrNotFound));
        QVERIFY(f.store->remove(CustomTab::Ziyarat, QStringLiteral("custom:two")).ok());
        QCOMPARE(code(f.store->remove(CustomTab::Ziyarat, QStringLiteral("custom:two"))), QString::fromLatin1(kErrNotFound));

        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Ziyarat).size(), 1);
        QCOMPARE(again.items(CustomTab::Ziyarat).first().body, QStringLiteral("نص جديد"));
    }

    // A full tab refuses the 101st item; the old app's save kept list.slice(0, 100) and so dropped the oldest item silently.
    void fullTabRefusesNeverEvicts() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        for (int i = 0; i < kItemsPerTab; ++i) QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:%1").arg(i))).ok());
        const QVector<CustomItem> before = f.store->items(CustomTab::Duas);
        QCOMPARE(code(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:extra")))), QString::fromLatin1(kErrTabFull));
        QCOMPARE(f.store->items(CustomTab::Duas), before);
        QVERIFY(f.store->add(CustomTab::Taqibat, item(QStringLiteral("custom:extra"))).ok());  // the limit is per tab
        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Duas), before);
    }

    // --- import of old exports ------------------------------------------------------------------------------------------------------
    void importV2Golden() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        common::Result<ImportReport> r = f.store->importLegacyExport(fixture("export-v2.json"));
        QVERIFY2(r.ok(), r.ok() ? "" : r.error().message.c_str());
        QCOMPARE(r.value().added(), 4);
        QCOMPARE(r.value().skipped(), 0);
        QCOMPARE(r.value().rejected(), 0);
        const QJsonObject got = QJsonDocument::fromJson(CustomStore::serialize({f.store->items(CustomTab::Duas),
                                                                               f.store->items(CustomTab::Ziyarat),
                                                                               f.store->items(CustomTab::Taqibat)}))
                                    .object();
        // The INPUT (export-v2.json) is what the old app wrote and is never edited. The expected store is what THIS store makes of it: a source the file carries is kept
        // byte for byte (the old «مضاف من القائم» stays on the two items that have it), and an item without one gets defaultCustomSource(), «مضاف من المسجد» since lane S1 (row 12.1).
        const QJsonObject want = QJsonDocument::fromJson(fixture("export-v2.expected-store.json")).object();
        QVERIFY(!want.isEmpty());
        QCOMPARE(got, want);
        // On disk too.
        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Duas), f.store->items(CustomTab::Duas));

        // Importing the same file again adds nothing and skips all four.
        f.fs.resetCounters();
        common::Result<ImportReport> twice = f.store->importLegacyExport(fixture("export-v2.json"));
        QVERIFY(twice.ok());
        QCOMPARE(twice.value().added(), 0);
        QCOMPARE(twice.value().skipped(), 4);
        for (const ImportEntry& e : twice.value().entries) QVERIFY(e.outcome == Outcome::SkippedExisting);
        QVERIFY(!f.fs.log().contains(Op::Create));  // nothing new: no write
    }

    void importV1DuasOnly() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        common::Result<ImportReport> r = f.store->importLegacyExport(fixture("export-v1.json"));
        QVERIFY(r.ok());
        QCOMPARE(r.value().added(), 2);
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 2);
        QCOMPARE(f.store->items(CustomTab::Duas).at(0).id, QStringLiteral("custom:1700000000000-aaa11"));  // file order
        QVERIFY(f.store->items(CustomTab::Ziyarat).isEmpty());
    }

    void importOverLimitRejectsEachWithItsCode() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        common::Result<ImportReport> r = f.store->importLegacyExport(fixture("export-over-limit.json"));
        QVERIFY(r.ok());
        const QVector<ImportEntry>& e = r.value().entries;
        QCOMPARE(e.size(), 10);
        const QStringList want = {QStringLiteral("added"),     QString::fromLatin1(kErrTitleTooLong), QString::fromLatin1(kErrBodyTooLong),
                                  QString::fromLatin1(kErrIdInvalid), QString::fromLatin1(kErrSourceTooLong),
                                  QString::fromLatin1(kErrIdInvalid), QString::fromLatin1(kErrItemInvalid),
                                  QString::fromLatin1(kErrBodyEmpty), QStringLiteral("added"), QString::fromLatin1(kErrTitleTooLong)};
        for (int i = 0; i < e.size(); ++i) {
            QCOMPARE(e[i].index, i);
            QCOMPARE(e[i].outcome == Outcome::Added ? QStringLiteral("added") : e[i].errorCode, want[i]);
        }
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 2);
        const CustomItem& atLimit = f.store->items(CustomTab::Duas).at(0);
        QCOMPARE(atLimit.title.size(), kTitleMax);
        QCOMPARE(atLimit.body.size(), kBodyMax);
        QCOMPARE(atLimit.source.size(), kSourceMax);
        QCOMPARE(atLimit.id.size(), kIdMax);
    }

    // 98 items + 5 new: 2 added, the other 3 rejected as tab_full; the existing 98 untouched.
    void importStopsAtTabLimitWithoutEviction() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        for (int i = 0; i < 98; ++i) QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:old%1").arg(i))).ok());
        const QVector<CustomItem> before = f.store->items(CustomTab::Duas);
        QByteArray json = "{\"format\":\"mithnah.custom-content\",\"version\":2,\"duas\":[";
        for (int i = 0; i < 5; ++i) json += QStringLiteral("%1{\"id\":\"custom:new%2\",\"title_ar\":\"t\",\"body\":\"b\"}").arg(i ? "," : "").arg(i).toUtf8();
        json += "]}";
        common::Result<ImportReport> r = f.store->importLegacyExport(json);
        QVERIFY(r.ok());
        QCOMPARE(r.value().added(), 2);
        QCOMPARE(r.value().rejected(), 3);
        for (int i = 2; i < 5; ++i) QCOMPARE(r.value().entries[i].errorCode, QString::fromLatin1(kErrTabFull));
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 100);
        QCOMPARE(f.store->items(CustomTab::Duas).mid(2), before);
    }

    void importSkipsDuplicatesInsideTheFile() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        const QByteArray json = "{\"format\":\"mithnah.custom-content\",\"duas\":[{\"id\":\"custom:a\",\"title_ar\":\"1\",\"body\":\"x\"},"
                                "{\"id\":\"custom:a\",\"title_ar\":\"2\",\"body\":\"y\"}],\"ziyarat\":null}";
        common::Result<ImportReport> r = f.store->importLegacyExport(json);
        QVERIFY(r.ok());
        QVERIFY(r.value().entries[1].outcome == Outcome::SkippedDuplicate);
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 1);
        QCOMPARE(f.store->items(CustomTab::Duas).at(0).title, QStringLiteral("1"));
    }

    void refusedExports_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::addColumn<QString>("code");
        QTest::newRow("future version") << fixture("export-future.json") << QString::fromLatin1(kErrImportVersion);
        QTest::newRow("tab not array") << fixture("export-bad-tab.json") << QString::fromLatin1(kErrImportInvalid);
        QTest::newRow("not json") << QByteArray("{\"format\":") << QString::fromLatin1(kErrImportInvalid);
        QTest::newRow("array") << QByteArray("[]") << QString::fromLatin1(kErrImportInvalid);
        QTest::newRow("other format") << QByteArray("{\"format\":\"something\",\"duas\":[]}") << QString::fromLatin1(kErrImportInvalid);
        QTest::newRow("v1 with version 2") << QByteArray("{\"format\":\"mithnah.custom-duas\",\"version\":2,\"duas\":[]}")
                                           << QString::fromLatin1(kErrImportVersion);
        QByteArray big = "{\"format\":\"mithnah.custom-content\",\"duas\":[],\"pad\":\"";
        big += QByteArray(kImportMaxBytes - big.size() - 1, 'x') + "\"}";
        QTest::newRow("over 5 MB") << big << QString::fromLatin1(kErrImportTooLarge);
    }
    void refusedExports() {
        QFETCH(QByteArray, bytes);
        QFETCH(QString, code);
        Fixture f;
        QVERIFY(f.store->load().ok());
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:keep"))).ok());
        f.fs.resetCounters();
        common::Result<ImportReport> r = f.store->importLegacyExport(bytes);
        QCOMPARE(::code(r), code);
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 1);
        QVERIFY(!f.fs.log().contains(Op::Create));
    }

    // A failed write leaves memory and disk as they were.
    void importWriteFailureChangesNothing() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:keep"))).ok());
        f.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 100);
        common::Result<ImportReport> r = f.store->importLegacyExport(fixture("export-v2.json"));
        QCOMPARE(::code(r), QString::fromLatin1(storage::kErrNoSpace));
        QCOMPARE(f.store->items(CustomTab::Duas).size(), 1);
        QVERIFY(f.store->items(CustomTab::Ziyarat).isEmpty());
    }

    // --- load states ----------------------------------------------------------------------------------------------------------------
    void corruptFileLoadsEmptyAndIsKeptAside() {
        Fixture f;
        f.fs.putDurable(kPath, QByteArray("{\"format\":\"mithnah.custom-content-store\",\"schema\":1,\"duas\":[{\"id\":"));
        QCOMPARE(code(f.store->load()), QString::fromLatin1(storage::kErrCorrupt));
        QVERIFY(f.store->items(CustomTab::Duas).isEmpty());
        QVERIFY(f.fs.exists(DurableFiles::corruptAsidePath(kPath, 1)));
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:new"))).ok());
    }

    // An item over a limit inside the store file means damage (our writer never writes one): the file is judged corrupt.
    void overLimitInsideStoreIsCorrupt() {
        const QByteArray good = CustomStore::serialize({QVector<CustomItem>{CustomItem{QStringLiteral("custom:a"), QStringLiteral("t"),
                                                                                      defaultCustomSource(), QStringLiteral("b")}},
                                                        {}, {}});
        QVERIFY(CustomStore::judge(good) == storage::Verdict::Intact);
        QByteArray longTitle = good;
        longTitle.replace("\"title\":\"t\"", "\"title\":\"" + QByteArray(201, 't') + "\"");
        QVERIFY(CustomStore::judge(longTitle) == storage::Verdict::Corrupt);
        QByteArray future = good;
        future.replace("\"schema\":1", "\"schema\":2");
        QVERIFY(CustomStore::judge(future) == storage::Verdict::KeepUntouched);
    }

    void transientLoadRefusesChanges() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:keep"))).ok());
        CustomStore second(*f.files, kPath);
        f.fs.injectFailure(Op::ReadAll, kPath, storage::kErrTransient, 100);
        QCOMPARE(code(second.load()), QString::fromLatin1(storage::kErrTransient));
        QCOMPARE(code(second.add(CustomTab::Duas, item(QStringLiteral("custom:x")))), QString::fromLatin1(kErrNotLoaded));
        QCOMPARE(code(second.importLegacyExport(fixture("export-v1.json"))), QString::fromLatin1(kErrNotLoaded));
    }

    void newerSchemaIsReadOnly() {
        Fixture f;
        const QByteArray future("{\"format\":\"mithnah.custom-content-store\",\"schema\":2,\"duas\":[],\"ziyarat\":[],\"taqibat\":[]}");
        f.fs.putDurable(kPath, future);
        QVERIFY(f.store->load().ok());
        QVERIFY(f.store->readOnly());
        QCOMPARE(code(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:x")))), QString::fromLatin1(storage::kErrReadOnly));
        QCOMPARE(f.fs.readAll(kPath).value(), future);
    }

    // Arabic marks, ZWJ, RLM and line breaks come back byte for byte.
    void textIsStoredVerbatim() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        const QString body = QStringLiteral("بِسْمِ اللَّهِ‍‏\nسطر ثان‌");
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:v"), QStringLiteral("عنوان"), body)).ok());
        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Duas).at(0).body, body);
    }

    // A lone UTF-16 surrogate cannot be written to a UTF-8 file unchanged: storing it would alter the text silently on the next load.
    // It is refused (item_invalid), whether typed or imported; the old exporter could produce one ("\\ud83d" in JSON).
    void loneSurrogateIsRefusedNotAltered() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        const QString lone = QStringLiteral("نص ") + QChar(0xD83D);
        QCOMPARE(code(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:s"), QStringLiteral("عنوان"), lone))),
                 QString::fromLatin1(kErrItemInvalid));
        QCOMPARE(code(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:t"), QStringLiteral("عنوان") + QChar(0xDC00)))),
                 QString::fromLatin1(kErrItemInvalid));
        const QString pair = QStringLiteral("نص ") + QString::fromUtf8("\xF0\x9F\x95\x8C");  // a whole pair is fine
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:u"), QStringLiteral("عنوان"), pair)).ok());
        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Duas).at(0).body, pair);
        common::Result<ImportReport> r = f.store->importLegacyExport(
            "{\"format\":\"mithnah.custom-content\",\"duas\":[{\"id\":\"custom:x\",\"title_ar\":\"t\",\"body\":\"a\\ud83d\"}]}");
        QVERIFY(r.ok());
        QCOMPARE(r.value().entries.at(0).errorCode, QString::fromLatin1(kErrItemInvalid));
    }

    // Review A, B1: the list in last-good is intact but cannot be read at this start. "Nothing intact to lose" would let the next
    // add save a list without the mosque's own texts over it.
    void corruptMainWithUnreadableLastGoodRefusesChanges() {
        for (const char* errorCode : {storage::kErrTransient, storage::kErrIo}) {
            Fixture f;
            QVERIFY(f.store->load().ok());
            QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:mine"))).ok());
            QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:second"))).ok());
            f.fs.putDurable(kPath, QByteArray("{torn"));
            f.fs.injectFailure(Op::ReadAll, kPath + QStringLiteral(".last-good"), errorCode, 100000);
            CustomStore again(*f.files, kPath);
            QCOMPARE(code(again.load()), QString::fromLatin1(errorCode));
            QVERIFY(again.unreadable() && again.readOnly());  // ruling 13: empty and read-only, and the caller can say why
            QVERIFY(again.items(CustomTab::Duas).isEmpty());
            QCOMPARE(code(again.add(CustomTab::Duas, item(QStringLiteral("custom:new")))), QString::fromLatin1(kErrNotLoaded));
            f.fs.clearFailures();
            QVERIFY(again.load().ok());
            QVERIFY(!again.unreadable() && !again.readOnly());
            QCOMPARE(again.items(CustomTab::Duas).last().id, QStringLiteral("custom:mine"));
            QVERIFY(again.add(CustomTab::Duas, item(QStringLiteral("custom:new"))).ok());
        }
    }

    // Phase 7 ruling 60, as in ConfigStore: a last-good that cannot be refreshed is reported and does not stop a save, after restarts too.
    void stuckLastGoodNeverStopsASave() {
        for (const bool unreadable : {true, false}) {
            for (const char* errorCode : {storage::kErrTransient, storage::kErrIo}) {
                Fixture f;
                QVERIFY(f.store->load().ok());
                QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:a"))).ok());
                QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:b"))).ok());
                QCOMPARE(f.store->lastGoodIssue(), QString());
                const QString lastGood = kPath + QStringLiteral(".last-good");
                if (unreadable) f.fs.injectFailure(Op::ReadAll, lastGood, errorCode, 100000);
                f.fs.injectFailure(Op::Replace, lastGood, errorCode, 100000);
                for (int start = 0; start < 2; ++start) {
                    CustomStore again(*f.files, kPath);
                    QVERIFY(again.load().ok());
                    QCOMPARE(again.lastGoodIssue(), unreadable ? QString::fromLatin1(errorCode) : QString());
                    QVERIFY(again.add(CustomTab::Duas, item(QStringLiteral("custom:c%1").arg(start))).ok());
                    QCOMPARE(again.lastGoodIssue(), QString::fromLatin1(errorCode));
                    QVERIFY(!again.readOnly());
                }
                f.fs.clearFailures();
                CustomStore after(*f.files, kPath);
                QVERIFY(after.load().ok());
                QCOMPARE(after.items(CustomTab::Duas).size(), 4);
                QVERIFY(after.remove(CustomTab::Duas, QStringLiteral("custom:a")).ok());
                QCOMPARE(after.lastGoodIssue(), QString());
            }
        }
    }

    // The main file is gone, last-good is there: the texts come back. Both gone: nothing to restore from, an empty store.
    void missingMainUsesLastGood() {
        Fixture f;
        QVERIFY(f.store->load().ok());
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:a"))).ok());
        QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:b"))).ok());
        QVERIFY(f.fs.remove(kPath).ok());
        CustomStore again(*f.files, kPath);
        QVERIFY(again.load().ok());
        QCOMPARE(again.items(CustomTab::Duas).last().id, QStringLiteral("custom:a"));
        QVERIFY(f.fs.remove(kPath + QStringLiteral(".last-good")).ok());
        QVERIFY(again.load().ok());
        QVERIFY(again.items(CustomTab::Duas).isEmpty() && !again.readOnly());
    }

    // Power cut after every step of an add: after reboot the store holds the complete old or the complete new list.
    void powerCutDuringAdd() {
        int states = 0;
        for (int cut = 0;; ++cut) {
            Fixture f;
            QVERIFY(f.store->load().ok());
            QVERIFY(f.store->add(CustomTab::Duas, item(QStringLiteral("custom:old"))).ok());
            f.fs.resetCounters();
            f.fs.failAfterSteps(cut);
            const bool done = f.store->add(CustomTab::Duas, item(QStringLiteral("custom:new"))).ok();
            for (const std::unique_ptr<MemoryFileOps>& disk : f.fs.powerCutStates()) {
                ++states;
                DurableFiles files(*disk);
                CustomStore after(files, kPath);
                QVERIFY(after.load().ok());
                const int n = after.items(CustomTab::Duas).size();
                QVERIFY2(n == 1 || n == 2, qPrintable(QStringLiteral("cut %1: %2 items").arg(cut).arg(n)));
                if (done) QCOMPARE(n, 2);  // a reported success survives the cut
                QCOMPARE(after.items(CustomTab::Duas).last().id, QStringLiteral("custom:old"));
            }
            if (done) break;
        }
        QVERIFY(states > 10);
    }
};

QTEST_APPLESS_MAIN(TestCustomStore)
#include "test_content_custom_store.moc"
