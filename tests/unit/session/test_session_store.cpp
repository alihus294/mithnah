// SessionStore: resume only when fresh (< 30 min, injected clock), the deck still exists and the page is clamped; stale, future,
// missing-deck, corrupt and newer-schema files never resume; writes throttled to one per 2 s without losing the last update.
#include <QtTest>

#include <QJsonDocument>
#include <QJsonObject>

#include "common/clock.h"
#include "session/session_store.h"
#include "storage/memory_file_ops.h"

using namespace mithnah;
using namespace mithnah::session;
using storage::MemoryFileOps;
using Op = MemoryFileOps::Op;

namespace {

const QString kPath = QStringLiteral("/data/session.json");
constexpr std::int64_t kT0 = 1767225600000LL;
constexpr std::int64_t kMin = 60 * 1000;

std::optional<int> library(const QString& id) {
    if (id == QStringLiteral("kumayl")) return 40;
    if (id == QStringLiteral("empty")) return 0;
    return std::nullopt;
}

QByteArray sessionJson(const char* deck, int page, std::int64_t at) {
    QJsonObject o;
    o.insert(QStringLiteral("schema"), 1);
    o.insert(QStringLiteral("deckId"), deck ? QJsonValue(QString::fromUtf8(deck)) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("page"), page);
    o.insert(QStringLiteral("updatedAtUtcMs"), static_cast<double>(at));
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

struct Rig {
    MemoryFileOps fs;
    common::FakeClock clock{common::UtcMs{kT0}};
    storage::DurableFiles df{fs};
    SessionStore store{df, kPath, clock};
    QJsonObject file() { return QJsonDocument::fromJson(fs.readAll(kPath).value()).object(); }
    int diskPage() { return file().value(QStringLiteral("page")).toInt(-1); }
};

}  // namespace

class TestSessionStore : public QObject {
    Q_OBJECT
private slots:
    void resumeFresh() {
        Rig rig;
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 7).ok());
        rig.clock.advanceMs(30 * kMin - 1);
        SessionStore restarted(rig.df, kPath, rig.clock);
        const ResumeDecision d = restarted.resume(library);
        QCOMPARE(d.skip, ResumeSkip::None);
        QVERIFY(d.point.has_value());
        QCOMPARE(d.point->deckId, QStringLiteral("kumayl"));
        QCOMPARE(d.point->page, 7);
    }

    void stale() {
        Rig rig;
        rig.fs.putDurable(kPath, sessionJson("kumayl", 3, kT0 - 30 * kMin));
        const ResumeDecision d = rig.store.resume(library);
        QCOMPARE(d.skip, ResumeSkip::Stale);
        QVERIFY(!d.point);
        rig.fs.putDurable(kPath, sessionJson("kumayl", 3, kT0 - 5 * 24 * 60 * kMin));
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::Stale);
    }

    void fromTheFuture() {
        Rig rig;
        rig.fs.putDurable(kPath, sessionJson("kumayl", 3, kT0 + 1));  // the clock went back after the write
        const ResumeDecision d = rig.store.resume(library);
        QCOMPARE(d.skip, ResumeSkip::FromFuture);
        QVERIFY(!d.point);
    }

    void missingDeck() {
        Rig rig;
        rig.fs.putDurable(kPath, sessionJson("deleted-deck", 3, kT0 - kMin));
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::DeckMissing);
        rig.fs.putDurable(kPath, sessionJson("empty", 0, kT0 - kMin));
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::DeckMissing);
        QCOMPARE(rig.store.resume(DeckLookup()).skip, ResumeSkip::DeckMissing);
    }

    void pageClamped() {
        Rig rig;
        rig.fs.putDurable(kPath, sessionJson("kumayl", 500, kT0 - kMin));  // the deck got shorter
        const ResumeDecision d = rig.store.resume(library);
        QCOMPARE(d.skip, ResumeSkip::None);
        QCOMPARE(d.point->page, 39);
        QCOMPARE(rig.store.record(QStringLiteral("kumayl"), -4).ok(), true);
        QCOMPARE(rig.file().value(QStringLiteral("page")).toInt(), 0);
    }

    void noSessionCases() {
        Rig rig;
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::NoSession);  // first run
        rig.fs.putDurable(kPath, sessionJson(nullptr, 0, kT0 - kMin));    // nothing was open
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::NoSession);
    }

    void corrupt_data() {
        QTest::addColumn<QByteArray>("bytes");
        QTest::newRow("torn") << QByteArray("{\"schema\":1,\"deckId\":\"kum");
        QTest::newRow("empty") << QByteArray();
        QTest::newRow("binary") << QByteArray("\x00\x01\x02", 3);
        QTest::newRow("negative-page") << QByteArray("{\"schema\":1,\"deckId\":\"kumayl\",\"page\":-1,\"updatedAtUtcMs\":1}");
        QTest::newRow("fraction-page") << QByteArray("{\"schema\":1,\"deckId\":\"kumayl\",\"page\":1.5,\"updatedAtUtcMs\":1}");
        QTest::newRow("string-time") << QByteArray("{\"schema\":1,\"deckId\":\"kumayl\",\"page\":1,\"updatedAtUtcMs\":\"x\"}");
        QTest::newRow("number-deck") << QByteArray("{\"schema\":1,\"deckId\":5,\"page\":1,\"updatedAtUtcMs\":1}");
        QTest::newRow("empty-deck") << QByteArray("{\"schema\":1,\"deckId\":\"\",\"page\":1,\"updatedAtUtcMs\":1}");
        QTest::newRow("huge-schema") << QByteArray("{\"schema\":1e300,\"deckId\":\"kumayl\",\"page\":1,\"updatedAtUtcMs\":1}");
        QTest::newRow("huge-page") << QByteArray("{\"schema\":1,\"deckId\":\"kumayl\",\"page\":1e300,\"updatedAtUtcMs\":1}");
        QTest::newRow("huge-time") << QByteArray("{\"schema\":1,\"deckId\":\"kumayl\",\"page\":1,\"updatedAtUtcMs\":1e300}");
        QTest::newRow("no-schema") << QByteArray("{\"deckId\":\"kumayl\",\"page\":1,\"updatedAtUtcMs\":1}");
    }
    void corrupt() {
        QFETCH(QByteArray, bytes);
        QCOMPARE(SessionStore::judge(bytes), storage::Verdict::Corrupt);
        Rig rig;
        rig.fs.putDurable(kPath, bytes);
        const ResumeDecision d = rig.store.resume(library);
        QCOMPARE(d.skip, ResumeSkip::Unreadable);
        QVERIFY(!d.point);
        // The next write still works (the corrupt main is copied aside by the storage layer, never lost).
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 1).ok());
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::None);
    }

    void corruptMainUsesFreshLastGood() {
        Rig rig;
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 4).ok());
        rig.clock.advanceMs(3000);
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 5).ok());  // last-good now holds page 4
        rig.fs.putDurable(kPath, QByteArray("garbage"));
        const ResumeDecision d = rig.store.resume(library);
        QCOMPARE(d.skip, ResumeSkip::None);
        QCOMPARE(d.point->page, 4);
    }

    void largeWholeSchemaIsNewer() { QCOMPARE(SessionStore::judge("{\"schema\":2147483648}"), storage::Verdict::KeepUntouched); }

    void newerSchemaNeverResumesNorOverwritten() {
        Rig rig;
        const QByteArray v2("{\"schema\":2,\"whatever\":true}");
        rig.fs.putDurable(kPath, v2);
        QCOMPARE(SessionStore::judge(v2), storage::Verdict::KeepUntouched);
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::Unreadable);
        QCOMPARE(rig.store.record(QStringLiteral("kumayl"), 1).error().code, std::string(storage::kErrReadOnly));
        QCOMPARE(rig.fs.readAll(kPath).value(), v2);
    }

    void throttleOnePerTwoSecondsKeepsLastUpdate() {
        Rig rig;
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 1).ok());  // first write: at once
        QCOMPARE(rig.diskPage(), 1);
        QCOMPARE(rig.store.msUntilFlushDue(), std::int64_t(-1));
        for (int page = 2; page <= 6; ++page) {  // five page turns within 2 s
            rig.clock.advanceMs(300);
            QVERIFY(rig.store.record(QStringLiteral("kumayl"), page).ok());
        }
        QCOMPARE(rig.diskPage(), 1);  // throttled
        QVERIFY(rig.store.hasPending());
        QCOMPARE(rig.store.msUntilFlushDue(), std::int64_t(2000 - 1500));
        rig.clock.advanceMs(499);
        QVERIFY(rig.store.flushIfDue().ok());
        QCOMPARE(rig.diskPage(), 1);
        rig.clock.advanceMs(1);
        QCOMPARE(rig.store.msUntilFlushDue(), std::int64_t(0));
        QVERIFY(rig.store.flushIfDue().ok());
        QCOMPARE(rig.diskPage(), 6);  // the LAST update, not the first in the window
        QCOMPARE(rig.file().value(QStringLiteral("updatedAtUtcMs")).toDouble(), static_cast<double>(kT0 + 2000));
        QVERIFY(!rig.store.hasPending());
        // Nothing pending: no write.
        rig.fs.resetCounters();
        rig.clock.advanceMs(5000);
        QVERIFY(rig.store.flushIfDue().ok());
        QVERIFY(rig.store.flush().ok());
        QCOMPARE(rig.fs.steps(), 0);
        // A page turn 2 s or more after the last write goes out at once.
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 7).ok());
        QCOMPARE(rig.diskPage(), 7);
    }

    void flushOnExitAndClear() {
        Rig rig;
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 1).ok());
        rig.clock.advanceMs(100);
        QVERIFY(rig.store.record(QStringLiteral("kumayl"), 9).ok());
        QVERIFY(rig.store.flush().ok());  // clean exit inside the window
        QCOMPARE(rig.file().value(QStringLiteral("page")).toInt(), 9);
        rig.clock.advanceMs(2000);
        QVERIFY(rig.store.clear().ok());
        QVERIFY(rig.file().value(QStringLiteral("deckId")).isNull());
        QCOMPARE(rig.store.resume(library).skip, ResumeSkip::NoSession);
    }

    /// The throttle is real time (ruling 621, B6): the PC's clock set back does not stall it, set ahead it does not skip it.
    void settingThePcsClockDoesNotMoveTheThrottle() {
        for (const std::int64_t jump : {-60 * kMin, 60 * kMin}) {
            Rig rig;
            QVERIFY(rig.store.record(QStringLiteral("kumayl"), 1).ok());
            rig.clock.setUtc(common::UtcMs{kT0 + jump});
            QVERIFY(rig.store.record(QStringLiteral("kumayl"), 2).ok());
            QCOMPARE(rig.diskPage(), 1);
            QCOMPARE(rig.store.msUntilFlushDue(), kSessionWriteIntervalMs);
            rig.clock.advanceMs(kSessionWriteIntervalMs);
            QVERIFY(rig.store.flushIfDue().ok());
            QCOMPARE(rig.diskPage(), 2);
            QCOMPARE(static_cast<std::int64_t>(rig.file().value(QStringLiteral("updatedAtUtcMs")).toDouble()), rig.clock.nowUtc().ms);   // the stamp is the PC's clock
        }
    }

    void failedWriteStaysPending() {
        Rig rig;
        rig.fs.injectFailure(Op::Create, QString(), storage::kErrNoSpace, 1);
        QVERIFY(!rig.store.record(QStringLiteral("kumayl"), 3).ok());
        QVERIFY(rig.store.hasPending());
        rig.clock.advanceMs(2000);
        QVERIFY(rig.store.flushIfDue().ok());
        QCOMPARE(rig.file().value(QStringLiteral("page")).toInt(), 3);
    }
};

QTEST_APPLESS_MAIN(TestSessionStore)
#include "test_session_store.moc"
