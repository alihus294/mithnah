// The restore notice in session.json (rulings 37, 43): survives restarts and page turns, never disturbs the saved deck, and is not lost when
// the file is locked.
#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>

#include "common/clock.h"
#include "session/session_store.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::session;
using storage::MemoryFileOps;

namespace {
const QString kPath = QStringLiteral("/data/session.json");
const QString kLastGood = kPath + QStringLiteral(".last-good");
constexpr std::int64_t kT0 = 1797000000000LL;

struct Rig {
    MemoryFileOps fs;
    common::FakeClock clock{common::UtcMs{kT0}};
    storage::DurableFiles df{fs, storage::RetryPolicy::noWait()};
    SessionStore open() { return SessionStore(df, kPath, clock); }
    QJsonObject file() { return QJsonDocument::fromJson(fs.readAll(kPath).value()).object(); }
};
std::optional<int> library(const QString& id) { return id == QStringLiteral("kumayl") ? std::optional<int>(40) : std::nullopt; }
}  // namespace

class TestIntSessionNotice : public QObject {
    Q_OBJECT
private slots:
    void survivesARestartAndPageTurnsUntilCleared() {
        Rig r;
        {
            SessionStore s = r.open();
            QVERIFY(!s.restoreNotice());
            QVERIFY(s.setRestoreNotice(true).ok());
        }
        {
            SessionStore s = r.open();
            QVERIFY(s.restoreNotice());
            QVERIFY(s.record(QStringLiteral("kumayl"), 3).ok());   // an ordinary write keeps it
        }
        {
            // also when nobody asked for the notice before the first write of the run
            SessionStore s = r.open();
            QVERIFY(s.record(QStringLiteral("kumayl"), 4).ok());
        }
        SessionStore s = r.open();
        QVERIFY(s.restoreNotice());
        QVERIFY(s.setRestoreNotice(false).ok());
        QVERIFY(!r.open().restoreNotice());
        QVERIFY(!r.file().contains(QStringLiteral("restoreNotice")));
    }

    void settingItBeforeTheResumeKeepsTheOpenDeck() {
        Rig r;
        {
            SessionStore s = r.open();
            QVERIFY(s.record(QStringLiteral("kumayl"), 7).ok());
        }
        r.clock.advanceMs(20 * 60 * 1000);
        SessionStore s = r.open();
        QVERIFY(s.setRestoreNotice(true).ok());
        QCOMPARE(static_cast<std::int64_t>(r.file().value(QStringLiteral("updatedAtUtcMs")).toDouble()), kT0);   // not "now": the age must stay
        const ResumeDecision d = s.resume(library);
        QVERIFY(d.point.has_value());
        QCOMPARE(d.point->page, 7);
        r.clock.advanceMs(11 * 60 * 1000);
        QCOMPARE(r.open().resume(library).skip, ResumeSkip::Stale);
    }

    void nothingIsWrittenWhenNothingChanges() {
        Rig r;
        SessionStore s = r.open();
        QVERIFY(s.setRestoreNotice(false).ok());
        QVERIFY(!r.fs.exists(kPath));
    }

    void aLockedFileNeverCostsTheNotice() {
        Rig r;
        {
            SessionStore s = r.open();
            QVERIFY(s.setRestoreNotice(true).ok());
        }
        SessionStore s = r.open();
        r.fs.injectFailure(MemoryFileOps::Op::ReadAll, kPath, storage::kErrTransient, 1);
        QVERIFY(!s.record(QStringLiteral("kumayl"), 1).ok());   // locked: refused instead of writing without the notice
        QVERIFY(s.hasPending());
        QVERIFY(s.flush().ok());
        QVERIFY(r.file().value(QStringLiteral("restoreNotice")).toBool());
        QCOMPARE(r.file().value(QStringLiteral("page")).toInt(), 1);
    }

    // Ruling 77: last-good can be neither read nor replaced, or only not replaced. Every save works, also after restarts, and the notice lives.
    void aStuckLastGoodStopsNoSaveAndCostsNoNotice() {
        for (const bool unreadable : {true, false}) {
            Rig r;
            {
                SessionStore s = r.open();
                QVERIFY(s.record(QStringLiteral("kumayl"), 1).ok());
                r.clock.advanceMs(3000);
                QVERIFY(s.record(QStringLiteral("kumayl"), 2).ok());
            }
            if (unreadable) r.fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrIo, 100000);
            r.fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrIo, 100000);
            {
                SessionStore s = r.open();
                QVERIFY(s.setRestoreNotice(true).ok());
            }
            for (int start = 0; start < 2; ++start) {
                SessionStore s = r.open();
                QVERIFY(s.restoreNotice());
                r.clock.advanceMs(3000);
                QVERIFY(s.record(QStringLiteral("kumayl"), 10 + start).ok());
                QVERIFY(!s.hasPending());
                QCOMPARE(r.file().value(QStringLiteral("page")).toInt(), 10 + start);
            }
            QVERIFY(r.open().setRestoreNotice(false).ok());
            QVERIFY(!r.open().restoreNotice());
        }
    }

    // The main file is gone or damaged as well: what this run knows is written; what nobody knows counts as "a notice is pending".
    void anUnreadableLastGoodBesideADamagedMain() {
        for (const bool missing : {true, false}) {
            for (const int known : {-1, 0, 1}) {
                Rig r;
                r.fs.putDurable(kLastGood, "{\"schema\":1,\"deckId\":null,\"page\":0,\"updatedAtUtcMs\":5,\"restoreNotice\":true}");
                if (!missing) r.fs.putDurable(kPath, "garbage");
                r.fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrIo, 100000);
                r.fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrIo, 100000);
                {
                    SessionStore s = r.open();
                    QVERIFY(!s.restoreNotice());   // unknown: not shown, not written
                    QCOMPARE(r.fs.exists(kPath), !missing);
                    if (known >= 0) QVERIFY(s.setRestoreNotice(known == 1).ok());
                    else QVERIFY(s.record(QStringLiteral("kumayl"), 6).ok());
                    r.clock.advanceMs(3000);
                    QVERIFY(s.record(QStringLiteral("kumayl"), 7).ok());
                }
                QCOMPARE(r.open().restoreNotice(), known != 0);
                QCOMPARE(r.open().resume(library).point->page, 7);
            }
        }
    }

    // A save runs on the UI thread: a locked last-good may not hold it up for long, every time.
    void aLockedLastGoodDoesNotBlockTheWall() {
        Rig r;
        storage::DurableFiles patient{r.fs};
        r.fs.putDurable(kPath, "{\"schema\":1,\"deckId\":null,\"page\":0,\"updatedAtUtcMs\":5}");
        r.fs.injectFailure(MemoryFileOps::Op::ReadAll, kLastGood, storage::kErrTransient, 100000);
        r.fs.injectFailure(MemoryFileOps::Op::Replace, kLastGood, storage::kErrTransient, 100000);
        SessionStore s(patient, kPath, r.clock);
        QVERIFY(s.record(QStringLiteral("kumayl"), 1).ok());
        int waited = 0;
        for (const int ms : r.fs.pauses()) waited += ms;
        QVERIFY2(waited <= kMaxSessionPauseMs, qPrintable(QString::number(waited)));
    }

    void damagedAndForeignValues() {
        Rig r;
        r.fs.putDurable(kPath, "{\"schema\":1,\"deckId\":null,\"page\":0,\"updatedAtUtcMs\":5,\"restoreNotice\":\"yes\"}");
        QVERIFY(!r.open().restoreNotice());
        r.fs.putDurable(kPath, "garbage");
        SessionStore s = r.open();
        QVERIFY(!s.restoreNotice());
        QVERIFY(s.setRestoreNotice(true).ok());
        QVERIFY(r.open().restoreNotice());
    }

    void aFailedWriteIsWrittenOnQuit() {
        Rig r;
        SessionStore s = r.open();
        r.fs.injectFailure(MemoryFileOps::Op::Create, QString(), storage::kErrNoSpace, 1);
        QVERIFY(!s.setRestoreNotice(true).ok());
        QVERIFY(s.restoreNotice());
        QVERIFY(s.flush().ok());
        QVERIFY(r.open().restoreNotice());
    }
};

QTEST_GUILESS_MAIN(TestIntSessionNotice)
#include "test_int_session_notice.moc"
