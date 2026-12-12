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
