// DurableFiles behaviour on the in-memory file system: transient-error retry with backoff (never treated as corruption), corrupt
// main -> last-good + aside copy (idempotent, never deleted), keep-untouched files, last-good rotation, and the OS error mapping.
#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>

#include <cerrno>

#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::storage;
using Op = MemoryFileOps::Op;

namespace {

const QString kPath = QStringLiteral("/data/config.json");
const QString kLastGood = QStringLiteral("/data/config.json.last-good");
const QString kMark = QStringLiteral("/data/config.json.last-good.stale");
const QString kTmp = QStringLiteral("/data/config.json.tmp");

Verdict jsonCheck(const QByteArray& b) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(b, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return Verdict::Corrupt;
    if (doc.object().value(QStringLiteral("future")).toBool()) return Verdict::KeepUntouched;
    return Verdict::Intact;
}

QByteArray doc(const char* v) { return QByteArray("{\"v\":\"") + v + "\"}"; }
const QByteArray kTorn = QByteArrayLiteral("{\"v\":\"tor");

QByteArray fileOf(MemoryFileOps& fs, const QString& path) {
    common::Result<QByteArray> r = fs.readAll(path);
    return r ? r.value() : QByteArrayLiteral("<missing>");
}

}  // namespace

class TestStorageDurable : public QObject {
    Q_OBJECT
private slots:
    // --- transient errors -------------------------------------------------------------------------------------------------------
    void transientReadIsRetriedWithBackoff() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 3);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QCOMPARE(r.value().bytes, doc("main"));
        QVERIFY(r.value().source == Copy::Main);
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200}));
    }

    void exhaustedTransientReadIsNotCorruption() {
        // The main file stays locked: report transient. Never fall back to the older last-good, never copy aside.
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.putDurable(kLastGood, doc("older"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 100);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrTransient));
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200, 400}));
        QCOMPARE(fs.paths(), (QVector<QString>{kPath, kLastGood}));
    }

    void transientReadOfLastGoodIsNotCorruption() {
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, doc("good"));
        fs.injectFailure(Op::ReadAll, kLastGood, kErrTransient, 100);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrTransient));
    }

    void backoffIsCapped() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 6);
        RetryPolicy p;
        p.attempts = 8;
        p.initialDelayMs = 50;
        p.maxDelayMs = 300;
        DurableFiles df(fs, p);
        QVERIFY(df.readDurable(kPath).ok());
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200, 300, 300, 300}));
    }

    void transientWriteStepsAreRetried_data() {
        QTest::addColumn<int>("op");
        QTest::addColumn<QString>("path");
        QTest::newRow("create temp") << int(Op::Create) << kTmp;
        QTest::newRow("write temp") << int(Op::Write) << kTmp;
        QTest::newRow("flush temp") << int(Op::Flush) << kTmp;
        QTest::newRow("close temp") << int(Op::Close) << kTmp;
        QTest::newRow("replace main") << int(Op::Replace) << kPath;
        QTest::newRow("sync dir") << int(Op::SyncDir) << QStringLiteral("/data");
        QTest::newRow("replace last-good") << int(Op::Replace) << kLastGood;
        QTest::newRow("read main") << int(Op::ReadAll) << kPath;
    }
    void transientWriteStepsAreRetried() {
        QFETCH(int, op);
        QFETCH(QString, path);
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("old"));
        fs.injectFailure(static_cast<Op>(op), path, kErrTransient, 2);
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY2(s.ok(), s.ok() ? "" : s.error().message.c_str());
        QCOMPARE(fileOf(fs, kPath), doc("new"));
        QCOMPARE(fileOf(fs, kLastGood), doc("old"));
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100}));
    }

    void exhaustedTransientReplaceLeavesOldMain() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("old"));
        fs.injectFailure(Op::Replace, kPath, kErrTransient, 100);
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrTransient));
        QCOMPARE(fileOf(fs, kPath), doc("old"));
        QVERIFY(!fs.exists(kTmp));  // the failed temp file is cleaned up
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QCOMPARE(r.value().bytes, doc("old"));
    }

    void exhaustedTransientMainReadBlocksWrite() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("old"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 100);
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrTransient));
        QVERIFY(!fs.log().contains(Op::Create));  // nothing was written
    }

    void permanentErrorsAreNotRetried() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("old"));
        fs.injectFailure(Op::Write, kTmp, kErrNoSpace, 1);
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrNoSpace));
        QVERIFY(fs.pauses().isEmpty());
        QCOMPARE(fileOf(fs, kPath), doc("old"));
    }

    // --- corrupt files ----------------------------------------------------------------------------------------------------------
    void corruptMainFallsBackAndIsCopiedAside() {
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, doc("good"));
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QCOMPARE(r.value().bytes, doc("good"));
        QVERIFY(r.value().source == Copy::LastGood);
        QCOMPARE(r.value().mainIssue, QString::fromLatin1(kErrCorrupt));
        QCOMPARE(r.value().corruptAside, QStringLiteral("/data/config.json.corrupt-1"));
        QCOMPARE(fileOf(fs, QStringLiteral("/data/config.json.corrupt-1")), kTorn);
        QCOMPARE(fileOf(fs, kPath), kTorn);  // reading never changes the main file

        // A restart loop reads the same corrupt file again: no second copy.
        common::Result<DurableRead> again = df.readDurable(kPath, jsonCheck);
        QCOMPARE(again.value().corruptAside, QStringLiteral("/data/config.json.corrupt-1"));
        QVERIFY(!fs.exists(QStringLiteral("/data/config.json.corrupt-2")));

        // Different corrupt bytes get the next number; the first copy stays.
        fs.putDurable(kPath, QByteArrayLiteral("\x00\x01garbage"));
        common::Result<DurableRead> third = df.readDurable(kPath, jsonCheck);
        QCOMPARE(third.value().corruptAside, QStringLiteral("/data/config.json.corrupt-2"));
        QCOMPARE(fileOf(fs, QStringLiteral("/data/config.json.corrupt-1")), kTorn);
    }

    void writeOverCorruptMainKeepsLastGood() {
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, doc("good"));
        DurableFiles df(fs);
        QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck).ok());
        QCOMPARE(fileOf(fs, kPath), doc("new"));
        QCOMPARE(fileOf(fs, kLastGood), doc("good"));  // the corrupt main was NOT promoted
        QCOMPARE(fileOf(fs, QStringLiteral("/data/config.json.corrupt-1")), kTorn);
        QVERIFY(df.writeDurable(kPath, doc("newer"), jsonCheck).ok());
        QCOMPARE(fileOf(fs, kLastGood), doc("new"));
        QVERIFY(fs.exists(QStringLiteral("/data/config.json.corrupt-1")));  // never deleted
    }

    void noIntactCopy() {
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, QByteArrayLiteral("also bad"));
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrCorrupt));
        QVERIFY(fs.exists(QStringLiteral("/data/config.json.corrupt-1")));
    }

    void corruptMainWithoutLastGood() {
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrCorrupt));
    }

    void missingEverything() {
        MemoryFileOps fs;
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrNotFound));
        QVERIFY(fs.paths().isEmpty());
    }

    void missingMainUsesLastGood() {
        MemoryFileOps fs;
        fs.putDurable(kLastGood, doc("good"));
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().source == Copy::LastGood);
        QCOMPARE(r.value().mainIssue, QString::fromLatin1(kErrNotFound));
        QVERIFY(r.value().corruptAside.isEmpty());
    }

    // --- ruling 4 (phase 4-6): an unreadable main is never replaced by last-good -----------------------------------------------
    // Win32 codes injected by number through the real classifier, so the mapping itself is part of what is tested: the resource
    // errors of a weak PC, the transient ones, and codes no table lists.
    void unreadableMainIsDegraded_data() {
        QTest::addColumn<int>("win32");
        QTest::newRow("8 NOT_ENOUGH_MEMORY") << 8;
        QTest::newRow("1450 NO_SYSTEM_RESOURCES") << 1450;
        QTest::newRow("4 TOO_MANY_OPEN_FILES") << 4;
        QTest::newRow("170 BUSY") << 170;
        QTest::newRow("21 NOT_READY") << 21;
        QTest::newRow("5 ACCESS_DENIED") << 5;
        QTest::newRow("32 SHARING_VIOLATION") << 32;
        QTest::newRow("23 CRC (unlisted)") << 23;
        QTest::newRow("1117 IO_DEVICE (unlisted)") << 1117;
        QTest::newRow("6 INVALID_HANDLE (unlisted)") << 6;
    }
    void unreadableMainIsDegraded() {
        QFETCH(int, win32);
        const char* code = detail::classifyWin32Error(static_cast<unsigned long>(win32));
        QVERIFY(std::string(code) != kErrNotFound);
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("newer"));
        fs.putDurable(kLastGood, doc("older"));
        fs.injectFailure(Op::ReadAll, kPath, code, 1000);
        DurableFiles df(fs);
        fs.resetCounters();

        // Default: the error, never the older last-good as if it were current.
        common::Result<DurableRead> plain = df.readDurable(kPath, jsonCheck);
        QVERIFY(!plain.ok());
        QCOMPARE(plain.error().code, std::string(code));

        // Opt-in (config: the wall keeps showing prayer times): last-good, flagged degraded, display only.
        ReadOptions shown;
        shown.serveDegraded = true;
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck, shown);
        QVERIFY(r.ok());
        QCOMPARE(r.value().bytes, doc("older"));
        QVERIFY(r.value().source == Copy::LastGood);
        QVERIFY(r.value().degraded);
        QCOMPARE(r.value().mainIssue, QString::fromLatin1(code));
        QVERIFY(r.value().corruptAside.isEmpty());

        // No write of any kind while main is unreadable.
        common::Status s = df.writeDurable(kPath, doc("from-stale-copy"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(code));
        for (Op op : fs.log()) QVERIFY(op == Op::ReadAll || op == Op::Exists);
        QCOMPARE(fs.paths(), (QVector<QString>{kPath, kLastGood}));

        // Main readable again: normal mode, main itself, nothing was overwritten.
        fs.clearFailures();
        common::Result<DurableRead> back = df.readDurable(kPath, jsonCheck, shown);
        QVERIFY(back.ok());
        QVERIFY(back.value().source == Copy::Main);
        QVERIFY(!back.value().degraded);
        QCOMPARE(back.value().bytes, doc("newer"));
        QCOMPARE(fileOf(fs, kPath), doc("newer"));
        QCOMPARE(fileOf(fs, kLastGood), doc("older"));
    }

    void degradedWithoutUsableLastGoodReportsTheMainError() {
        // Last-good missing or corrupt: report why main could not be read, never "corrupt" (main may be fine).
        for (const QByteArray& lg : {QByteArray(), kTorn}) {
            MemoryFileOps fs;
            fs.putDurable(kPath, doc("main"));
            if (!lg.isNull()) fs.putDurable(kLastGood, lg);
            fs.injectFailure(Op::ReadAll, kPath, kErrIo, 1000);
            DurableFiles df(fs);
            ReadOptions shown;
            shown.serveDegraded = true;
            common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck, shown);
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, std::string(kErrIo));
            QVERIFY(!fs.exists(DurableFiles::corruptAsidePath(kPath, 1)));
        }
    }

    // Main missing and last-good present but unreadable (a resource error, not only a lock): data exists, so this is never
    // "neither copy exists". kErrNotFound would make config start a first run and secrets.json mean "no PIN" (gate open).
    void missingMainWithUnreadableLastGoodIsNotNotFound() {
        for (int win32 : {8, 1450, 4, 170, 21, 23, 1117, 32}) {
            const char* code = detail::classifyWin32Error(static_cast<unsigned long>(win32));
            MemoryFileOps fs;
            fs.putDurable(kLastGood, doc("good"));
            fs.injectFailure(Op::ReadAll, kLastGood, code, 1000);
            DurableFiles df(fs);
            common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, std::string(code));
            fs.clearFailures();
            QCOMPARE(df.readDurable(kPath, jsonCheck).value().bytes, doc("good"));
        }
    }

    // Review A, B1: main corrupt and last-good there but unreadable right now. "No intact copy" would make config restore a daily
    // backup over settings that are still on the disk, and the PIN store declare itself broken for good.
    void corruptMainWithUnreadableLastGoodIsNotNoIntactCopy() {
        for (int win32 : {8, 1450, 4, 170, 21, 23, 1117, 32}) {
            const char* code = detail::classifyWin32Error(static_cast<unsigned long>(win32));
            MemoryFileOps fs;
            fs.putDurable(kPath, kTorn);
            fs.putDurable(kLastGood, doc("good"));
            fs.injectFailure(Op::ReadAll, kLastGood, code, 1000);
            DurableFiles df(fs);
            common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
            QVERIFY(!r.ok());
            QCOMPARE(r.error().code, std::string(code));
            QVERIFY(fs.exists(DurableFiles::corruptAsidePath(kPath, 1)));
            // and a save does not go over it either: last-good may be the only intact copy, or a newer version's
            const common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
            QVERIFY(!s.ok());
            QCOMPARE(s.error().code, std::string(code));
            fs.clearFailures();
            QCOMPARE(fileOf(fs, kPath), kTorn);
            QCOMPARE(df.readDurable(kPath, jsonCheck).value().bytes, doc("good"));
        }
    }

    // Phase 7 ruling 13: a caller that gave up on last-good can write main; last-good stays byte for byte, also in later saves.
    void leavingAnUnreadableLastGoodAlone() {
        for (const bool mainMissing : {false, true}) {
            for (const char* code : {kErrIo, kErrTransient}) {
                MemoryFileOps fs;
                if (!mainMissing) fs.putDurable(kPath, kTorn);
                fs.putDurable(kLastGood, doc("newest"));
                fs.injectFailure(Op::ReadAll, kLastGood, code, 100000);
                DurableFiles df(fs);
                QString mainIssue;
                ReadOptions options;
                options.mainIssue = &mainIssue;
                QCOMPARE(df.readDurable(kPath, jsonCheck, options).error().code, std::string(code));
                QCOMPARE(mainIssue, QString::fromLatin1(mainMissing ? kErrNotFound : kErrCorrupt));
                QVERIFY(!df.writeDurable(kPath, doc("a"), jsonCheck).ok());
                QVERIFY(df.writeDurable(kPath, doc("a"), jsonCheck, std::nullopt, StuckLastGood::LeaveAndMark).ok());
                QVERIFY(df.writeDurable(kPath, doc("b"), jsonCheck, std::nullopt, StuckLastGood::LeaveAndMark).ok());
                fs.clearFailures();
                QCOMPARE(fileOf(fs, kPath), doc("b"));
                QCOMPARE(fileOf(fs, kLastGood), doc("newest"));
                // Readable again: the normal rotation.
                QVERIFY(df.writeDurable(kPath, doc("c"), jsonCheck, std::nullopt, StuckLastGood::LeaveAndMark).ok());
                QCOMPARE(fileOf(fs, kLastGood), doc("b"));
            }
        }
    }

    // Phase 7 ruling 60: a last-good that cannot be brought up to date. Skip writes main all the same and says why; Refuse does not.
    void stuckLastGoodIsSkippedOnlyWhenAsked_data() {
        QTest::addColumn<QByteArray>("main");      // empty: missing
        QTest::addColumn<QByteArray>("lastGood");  // empty: missing
        QTest::addColumn<bool>("unreadable");
        const QByteArray old = doc("old");
        QTest::newRow("neither readable nor replaceable") << doc("main") << old << true;
        QTest::newRow("readable, not replaceable") << doc("main") << old << false;
        QTest::newRow("cannot be created") << doc("main") << QByteArray() << false;
        QTest::newRow("unreadable beside a torn main") << kTorn << old << true;
        QTest::newRow("unreadable beside a missing main") << QByteArray() << old << true;
    }
    void stuckLastGoodIsSkippedOnlyWhenAsked() {
        QFETCH(QByteArray, main);
        QFETCH(QByteArray, lastGood);
        QFETCH(bool, unreadable);
        for (const char* code : {kErrIo, kErrTransient}) {
            for (const StuckLastGood mode : {StuckLastGood::Refuse, StuckLastGood::Skip, StuckLastGood::SkipAndMark, StuckLastGood::LeaveAndMark}) {
                const bool marking = mode == StuckLastGood::SkipAndMark || mode == StuckLastGood::LeaveAndMark;
                MemoryFileOps fs;
                if (!main.isEmpty()) fs.putDurable(kPath, main);
                if (!lastGood.isEmpty()) fs.putDurable(kLastGood, lastGood);
                if (unreadable) fs.injectFailure(Op::ReadAll, kLastGood, code, 100000);
                fs.injectFailure(Op::Replace, kLastGood, code, 100000);
                DurableFiles df(fs);
                QString issue = QStringLiteral("untouched");
                const common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck, std::nullopt, mode, &issue);
                QCOMPARE(fs.exists(kMark), marking);
                if (marking) QCOMPARE(fileOf(fs, kMark), QByteArrayLiteral("stale\n"));
                const QString problem = df.lastGoodProblem(kPath);
                QCOMPARE(problem, unreadable ? QString::fromLatin1(code)
                                             : marking && !lastGood.isEmpty() ? QString::fromLatin1(kErrLastGoodStale) : QString());
                fs.clearFailures();
                QCOMPARE(fileOf(fs, kLastGood), lastGood.isEmpty() ? QByteArrayLiteral("<missing>") : lastGood);
                if (mode == StuckLastGood::Refuse) {
                    QVERIFY(!s.ok());
                    QCOMPARE(s.error().code, std::string(code));
                    QCOMPARE(fileOf(fs, kPath), main.isEmpty() ? QByteArrayLiteral("<missing>") : main);
                    continue;
                }
                QVERIFY(s.ok());
                QCOMPARE(issue, QString::fromLatin1(code));
                QCOMPARE(fileOf(fs, kPath), doc("new"));
                // It works again: the next save brings it up to date and the report is withdrawn.
                QVERIFY(df.writeDurable(kPath, doc("newer"), jsonCheck, std::nullopt, mode, &issue).ok());
                QCOMPARE(issue, QString());
                QCOMPARE(fileOf(fs, kLastGood), doc("new"));
                QVERIFY(!fs.exists(kMark));
            }
        }
    }

    // Ruling 75, the reading side: who asks does not get a marked last-good; "pending" counts only beside an intact main.
    void staleMarkIsOnlyForReadersThatAsk() {
        for (const bool mainMissing : {false, true}) {
            for (const char* mark : {"stale\n", "pending\n", "", "x"}) {
                const bool pending = QByteArray(mark) == "pending\n";
                MemoryFileOps fs;
                if (!mainMissing) fs.putDurable(kPath, kTorn);
                fs.putDurable(kLastGood, doc("old"));
                fs.putDurable(kMark, mark);
                DurableFiles df(fs);
                QCOMPARE(df.readDurable(kPath, jsonCheck).value().bytes, doc("old"));
                bool stale = !pending;
                ReadOptions options;
                options.staleLastGood = &stale;
                common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck, options);
                QCOMPARE(stale, !pending);
                QCOMPARE(r.ok(), pending);
                if (!pending) QCOMPARE(r.error().code, std::string(kErrLastGoodStale));
                // a mark that cannot be read: neither trusted nor skipped, the caller tries again
                fs.injectFailure(Op::ReadAll, kMark, kErrIo, 1);
                r = df.readDurable(kPath, jsonCheck, options);
                QVERIFY(!r.ok());
                QCOMPARE(r.error().code, std::string(kErrTransient));
                QVERIFY(!stale);
                // a mark without a last-good means nothing
                QVERIFY(fs.remove(kLastGood).ok());
                r = df.readDurable(kPath, jsonCheck, options);
                QVERIFY(!stale);
                QCOMPARE(r.error().code, std::string(mainMissing ? kErrNotFound : kErrCorrupt));
            }
        }
    }

    void staleMarkIsSettledBesideAnIntactMain() {
        struct Case { const char* mark; QByteArray lastGood; QByteArray after; };
        for (const Case& c : {Case{"pending\n", doc("old"), "stale\n"}, Case{"stale\n", doc("old"), "stale\n"}, Case{"stale\n", doc("main"), "<missing>"},
                              Case{"pending\n", doc("main"), "<missing>"}, Case{"stale\n", QByteArray(), "<missing>"}}) {
            MemoryFileOps fs;
            fs.putDurable(kPath, doc("main"));
            if (!c.lastGood.isEmpty()) fs.putDurable(kLastGood, c.lastGood);
            fs.putDurable(kMark, c.mark);
            DurableFiles df(fs);
            QVERIFY(df.readDurable(kPath, jsonCheck).ok());
            QCOMPARE(fileOf(fs, kMark), QByteArray(c.mark));  // only for who asks
            bool stale = true;
            ReadOptions options;
            options.staleLastGood = &stale;
            QCOMPARE(df.readDurable(kPath, jsonCheck, options).value().bytes, doc("main"));
            QVERIFY(!stale);
            QCOMPARE(fileOf(fs, kMark), c.after);
        }
    }

    // The mark cannot be written, or not removed: the save succeeds and says so.
    void markThatCannotBeWrittenOrRemoved() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.putDurable(kLastGood, doc("old"));
        fs.injectFailure(Op::Replace, kLastGood, kErrIo, 2);
        fs.injectFailure(Op::Replace, kMark, kErrNoSpace, 1);
        DurableFiles df(fs);
        QString issue, markIssue;
        QVERIFY(df.writeDurable(kPath, doc("a"), jsonCheck, std::nullopt, StuckLastGood::SkipAndMark, &issue, &markIssue).ok());
        QCOMPARE(markIssue, QString::fromLatin1(kErrNoSpace));
        QVERIFY(df.writeDurable(kPath, doc("b"), jsonCheck, std::nullopt, StuckLastGood::SkipAndMark, &issue, &markIssue).ok());
        QCOMPARE(markIssue, QString());
        QVERIFY(fs.exists(kMark));
        fs.injectFailure(Op::Remove, kMark, kErrIo, 1);
        QVERIFY(df.writeDurable(kPath, doc("c"), jsonCheck, std::nullopt, StuckLastGood::SkipAndMark, &issue, &markIssue).ok());
        QCOMPARE(markIssue, QString::fromLatin1(kErrIo));
        QCOMPARE(issue, QString::fromLatin1(kErrLastGoodStale));  // still skipped at a start, so the caller keeps its other copy current
        QCOMPARE(fileOf(fs, kPath), doc("c"));
        QVERIFY(df.writeDurable(kPath, doc("d"), jsonCheck, std::nullopt, StuckLastGood::SkipAndMark, &issue, &markIssue).ok());
        QVERIFY(!fs.exists(kMark));
        QCOMPARE(issue, QString());
    }

    // An unreadable last-good that CAN be replaced is replaced (Skip), so a damaged copy heals with the next save.
    void skipStillReplacesAnUnreadableLastGood() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.putDurable(kLastGood, doc("old"));
        fs.injectFailure(Op::ReadAll, kLastGood, kErrIo, 1);
        DurableFiles df(fs);
        QString issue;
        QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck, std::nullopt, StuckLastGood::Skip, &issue).ok());
        QCOMPARE(issue, QString());
        QCOMPARE(fileOf(fs, kLastGood), doc("main"));
    }

    // What Skip does not change: a main that cannot be read, and files of a newer version, are never written over.
    void skipNeverOverridesTheOtherRefusals() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.injectFailure(Op::ReadAll, kPath, kErrIo, 1);
        DurableFiles df(fs);
        QString issue = QStringLiteral("untouched");
        QCOMPARE(df.writeDurable(kPath, doc("new"), jsonCheck, std::nullopt, StuckLastGood::Skip, &issue).error().code, std::string(kErrIo));
        QCOMPARE(issue, QStringLiteral("untouched"));
        const QByteArray future = QByteArrayLiteral("{\"future\":true}");
        fs.putDurable(kLastGood, future);
        QVERIFY(fs.remove(kPath).ok());
        QCOMPARE(df.writeDurable(kPath, doc("new"), jsonCheck, std::nullopt, StuckLastGood::Skip).error().code, std::string(kErrReadOnly));
        QCOMPARE(fileOf(fs, kLastGood), future);
    }

    // A locked last-good does not eat the pauses main needs.
    void stuckLastGoodLeavesMainItsRetries() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.putDurable(kLastGood, doc("old"));
        fs.injectFailure(Op::ReadAll, kLastGood, kErrTransient, 100000);
        fs.injectFailure(Op::Replace, kLastGood, kErrTransient, 100000);
        fs.injectFailure(Op::Replace, kPath, kErrTransient, 1);
        DurableFiles df(fs);
        PauseBudget budget{250};
        RetryPolicy policy;
        policy.budget = &budget;
        QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck, policy, StuckLastGood::Skip).ok());
        int total = 0;
        for (int ms : fs.pauses()) total += ms;
        QVERIFY2(total <= 250, qPrintable(QString::number(total)));
        QCOMPARE(budget.remainingMs, 250 - total);
    }

    // Phase 7: several calls can share one budget of pauses.
    void pauseBudgetIsSharedByCalls() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 1000);
        DurableFiles df(fs);
        PauseBudget budget{250};
        RetryPolicy policy;
        policy.budget = &budget;
        ReadOptions options;
        options.retry = policy;
        QVERIFY(!df.readDurable(kPath, jsonCheck, options).ok());
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 100}));  // the third is cut to what is left
        QCOMPARE(budget.remainingMs, 0);
        const common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck, policy);
        QCOMPARE(s.error().code, std::string(kErrTransient));
        QCOMPARE(fs.pauses().size(), 3);  // nothing left: one try, no pause
    }

    void listFilesOfTheMemoryDisk() {
        MemoryFileOps fs;
        fs.putDurable(QStringLiteral("/data/b"), "1");
        fs.putDurable(QStringLiteral("/data/a"), "1");
        fs.putDurable(QStringLiteral("/data/sub/c"), "1");
        QCOMPARE(fs.listFiles(QStringLiteral("/data")).value(), (QStringList{QStringLiteral("a"), QStringLiteral("b")}));
        QCOMPARE(fs.listFiles(QStringLiteral("/none")).error().code, std::string(kErrNotFound));
    }

    void writesResumeWhenMainIsProvenAbsentOrCorrupt() {
        {  // missing main: last-good is the fallback and a save writes main
            MemoryFileOps fs;
            fs.putDurable(kLastGood, doc("good"));
            DurableFiles df(fs);
            QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck).ok());
            QCOMPARE(fileOf(fs, kPath), doc("new"));
        }
        {  // corrupt main: copied aside, then replaced
            MemoryFileOps fs;
            fs.putDurable(kPath, kTorn);
            fs.putDurable(kLastGood, doc("good"));
            DurableFiles df(fs);
            QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck).ok());
            QCOMPARE(fileOf(fs, kPath), doc("new"));
            QCOMPARE(fileOf(fs, DurableFiles::corruptAsidePath(kPath, 1)), kTorn);
        }
    }

    // --- ruling 7: a per-call no-wait policy ------------------------------------------------------------------------------------
    void noWaitPolicyNeverPauses() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("main"));
        fs.injectFailure(Op::ReadAll, kPath, kErrTransient, 1000);
        DurableFiles df(fs);
        ReadOptions now;
        now.retry = RetryPolicy::noWait();
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck, now);
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, std::string(kErrTransient));
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck, RetryPolicy::noWait());
        QVERIFY(!s.ok());
        QVERIFY(fs.pauses().isEmpty());
        QVERIFY(!fs.log().contains(Op::Create));
        // the object's own policy is unchanged
        QVERIFY(!df.readDurable(kPath, jsonCheck).ok());
        QCOMPARE(fs.pauses(), (QVector<int>{50, 100, 200, 400}));
        fs.clearFailures();
        QCOMPARE(fileOf(fs, kPath), doc("main"));
    }

    void asideCopiesAreBounded() {
        MemoryFileOps fs;
        for (int n = 1; n <= DurableFiles::kMaxCorruptAsides; ++n)
            fs.putDurable(DurableFiles::corruptAsidePath(kPath, n), QByteArray::number(n));
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, doc("good"));
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().corruptAside.isEmpty());
        QCOMPARE(fs.paths().size(), DurableFiles::kMaxCorruptAsides + 2);
    }

    // --- keep-untouched, payload check, last-good rotation ----------------------------------------------------------------------
    void keepUntouchedIsReadOnly() {
        MemoryFileOps fs;
        const QByteArray future = QByteArrayLiteral("{\"future\":true,\"schema\":9}");
        fs.putDurable(kPath, future);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().readOnly);
        QCOMPARE(r.value().bytes, future);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrReadOnly));
        QCOMPARE(fileOf(fs, kPath), future);
        QVERIFY(!fs.exists(kLastGood));
    }

    void keepUntouchedLastGoodIsReadOnly_data() {
        QTest::addColumn<bool>("mainCorrupt");
        QTest::newRow("main corrupt") << true;
        QTest::newRow("main missing") << false;
    }
    void keepUntouchedLastGoodIsReadOnly() {
        // Readers get the last-good copy, flagged read-only; a save must not go through (its successor would overwrite it).
        QFETCH(bool, mainCorrupt);
        MemoryFileOps fs;
        const QByteArray future = QByteArrayLiteral("{\"future\":true,\"schema\":9}");
        if (mainCorrupt) fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, future);
        DurableFiles df(fs);
        common::Result<DurableRead> r = df.readDurable(kPath, jsonCheck);
        QVERIFY(r.ok());
        QVERIFY(r.value().readOnly);
        QVERIFY(r.value().source == Copy::LastGood);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrReadOnly));
        QCOMPARE(fileOf(fs, kLastGood), future);
        QCOMPARE(fileOf(fs, kPath), mainCorrupt ? kTorn : QByteArrayLiteral("<missing>"));
    }

    void failedAsideCopyBlocksTheWrite() {
        // A corrupt main is never replaced before it is kept aside.
        MemoryFileOps fs;
        fs.putDurable(kPath, kTorn);
        fs.putDurable(kLastGood, doc("good"));
        fs.injectFailure(Op::Write, QStringLiteral("/data/config.json.corrupt-1"), kErrNoSpace, 1);
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, doc("new"), jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrNoSpace));
        QCOMPARE(fileOf(fs, kPath), kTorn);
        QVERIFY(!fs.exists(QStringLiteral("/data/config.json.corrupt-1")));  // the partial copy was removed
        QVERIFY(df.writeDurable(kPath, doc("new"), jsonCheck).ok());  // space is back: the copy is made, then the save
        QCOMPARE(fileOf(fs, QStringLiteral("/data/config.json.corrupt-1")), kTorn);
        QCOMPARE(fileOf(fs, kPath), doc("new"));
    }

    void invalidPayloadIsRefused() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("old"));
        DurableFiles df(fs);
        common::Status s = df.writeDurable(kPath, kTorn, jsonCheck);
        QVERIFY(!s.ok());
        QCOMPARE(s.error().code, std::string(kErrInvalidPayload));
        QCOMPARE(fs.steps(), 0);
    }

    void lastGoodFollowsThePreviousSave() {
        MemoryFileOps fs;
        DurableFiles df(fs);
        QVERIFY(df.writeDurable(kPath, doc("a"), jsonCheck).ok());
        QVERIFY(!fs.exists(kLastGood));
        QVERIFY(df.writeDurable(kPath, doc("b"), jsonCheck).ok());
        QCOMPARE(fileOf(fs, kLastGood), doc("a"));
        QVERIFY(df.writeDurable(kPath, doc("c"), jsonCheck).ok());
        QCOMPARE(fileOf(fs, kPath), doc("c"));
        QCOMPARE(fileOf(fs, kLastGood), doc("b"));
        QVERIFY(!fs.exists(kTmp));
        QVERIFY(!fs.exists(DurableFiles::tempPath(kLastGood)));
    }

    void savingTheSameBytesWritesNothing() {
        MemoryFileOps fs;
        fs.putDurable(kPath, doc("same"));
        DurableFiles df(fs);
        fs.resetCounters();
        QVERIFY(df.writeDurable(kPath, doc("same"), jsonCheck).ok());
        QCOMPARE(fs.log(), (QVector<Op>{Op::ReadAll, Op::SyncDir}));
    }

    void writeOrderIsTempFlushCloseReplaceSync() {
        MemoryFileOps fs;
        DurableFiles df(fs);
        QVERIFY(df.writeDurable(kPath, doc("a"), jsonCheck).ok());
        // main missing -> last-good is read too (a keep-untouched last-good would refuse the save)
        QCOMPARE(fs.log(),
                 (QVector<Op>{Op::ReadAll, Op::ReadAll, Op::Create, Op::Write, Op::Flush, Op::Close, Op::Replace, Op::SyncDir}));
    }

    // --- OS error mapping (both platforms' tables, tested everywhere) -----------------------------------------------------------
    void win32Classification() {
        QCOMPARE(std::string(detail::classifyWin32Error(2)), std::string(kErrNotFound));
        QCOMPARE(std::string(detail::classifyWin32Error(3)), std::string(kErrNotFound));
        QCOMPARE(std::string(detail::classifyWin32Error(5)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyWin32Error(32)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyWin32Error(33)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyWin32Error(303)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyWin32Error(1224)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyWin32Error(39)), std::string(kErrNoSpace));
        QCOMPARE(std::string(detail::classifyWin32Error(112)), std::string(kErrNoSpace));
        QCOMPARE(std::string(detail::classifyWin32Error(23)), std::string(kErrIo));  // ERROR_CRC: a bad sector is not transient
    }

    void errnoClassification() {
        QCOMPARE(std::string(detail::classifyErrno(ENOENT)), std::string(kErrNotFound));
        QCOMPARE(std::string(detail::classifyErrno(EAGAIN)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyErrno(EBUSY)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyErrno(EINTR)), std::string(kErrTransient));
        QCOMPARE(std::string(detail::classifyErrno(ENOSPC)), std::string(kErrNoSpace));
        QCOMPARE(std::string(detail::classifyErrno(EIO)), std::string(kErrIo));
        QCOMPARE(std::string(detail::classifyErrno(EACCES)), std::string(kErrIo));
    }
};

QTEST_APPLESS_MAIN(TestStorageDurable)
#include "test_storage_durable.moc"
