// Ruling 6: every core ProposalOutcome maps to a reply the protocol defines. The values are read back from
// remote/protocol/remote-protocol.schema.json (time.synced outcome enum, ErrorCode enum), so a renamed or missing wire value fails
// here, not on a phone.
#include <QtTest>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <set>
#include <string>

#include "protocol/time_sync_reply.h"

using namespace mithnah;

namespace {

std::set<std::string> enumOf(const QJsonObject& def) {
    std::set<std::string> out;
    for (const QJsonValue& v : def.value(QStringLiteral("enum")).toArray()) out.insert(v.toString().toStdString());
    return out;
}

}  // namespace

class TestTimeSyncReply : public QObject {
    Q_OBJECT
private slots:
    void everyOutcomeMapsToASchemaValue() {
        QFile f(QStringLiteral(MITHNAH_SOURCE_DIR "/remote/protocol/remote-protocol.schema.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonObject defs = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("$defs")).toObject();
        const std::set<std::string> outcomes = enumOf(defs.value(QStringLiteral("ServerPayload.time.synced"))
                                                          .toObject()
                                                          .value(QStringLiteral("properties"))
                                                          .toObject()
                                                          .value(QStringLiteral("outcome"))
                                                          .toObject());
        const std::set<std::string> codes = enumOf(defs.value(QStringLiteral("ErrorCode")).toObject());
        QCOMPARE(outcomes, (std::set<std::string>{"ignored", "wall_confirm", "suppressed"}));
        QVERIFY(codes.count("time_too_early") == 1);

        const time::ProposalOutcome all[] = {time::ProposalOutcome::IgnoredSmall, time::ProposalOutcome::RejectedBeforeBuild,
                                             time::ProposalOutcome::RejectedOutOfRange, time::ProposalOutcome::NeedsConfirmation,
                                             time::ProposalOutcome::Suppressed};
        std::set<std::string> usedOutcomes;
        for (const time::ProposalOutcome o : all) {
            const remote::TimeSyncReply r = remote::timeSyncReply(o);
            if (r.synced) {
                QVERIFY2(outcomes.count(r.value) == 1, r.value);
                usedOutcomes.insert(r.value);
            } else {
                QVERIFY2(codes.count(r.value) == 1, r.value);
            }
        }
        QCOMPARE(usedOutcomes, outcomes);  // every wire outcome is produced by some core outcome
        QCOMPARE(std::string(remote::timeSyncReply(time::ProposalOutcome::Suppressed).value), std::string("suppressed"));
        QVERIFY(remote::timeSyncReply(time::ProposalOutcome::Suppressed).synced);
        QCOMPARE(std::string(remote::timeSyncReply(time::ProposalOutcome::RejectedBeforeBuild).value), std::string("time_too_early"));
        QVERIFY(!remote::timeSyncReply(time::ProposalOutcome::RejectedBeforeBuild).synced);
    }
};

QTEST_APPLESS_MAIN(TestTimeSyncReply)
#include "test_time_sync_reply.moc"
