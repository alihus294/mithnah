#include "integration/update_ledger.h"

#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>

#include "common/civil_date.h"

namespace mithnah::integration {

namespace {

constexpr int kFormat = 1;

/// The counts belong to one version: another one starts them again (and drops its "full only").
void switchTo(UpdateLedger& l, const QString& version) {
    if (version.isEmpty() || version == l.version) return;
    l.version = version;
    l.buildsCut = 0;
    l.discards = 0;
    l.badDownloads = 0;
    l.fullOnly = false;
}

void clearCounts(UpdateLedger& l) {
    l.version.clear();
    l.buildsCut = 0;
    l.discards = 0;
    l.badDownloads = 0;
    l.fullOnly = false;
    l.stagedAtMs = -1;
}

}  // namespace

ResultAction applyResult(UpdateLedger& l, const update::ApplyResult& r) {
    using K = update::ApplyResult::Kind;
    // staging.malformed names no version ("unknown"): it is about the version the app had staged
    const QString version = r.version == QLatin1String("unknown") ? l.version : r.version;
    switch (r.kind) {
        case K::Confirmed:
            clearCounts(l);
            return ResultAction::Updated;
        case K::RolledBack:
            clearCounts(l);   // the launcher keeps it in bad-versions.txt; nothing of ours is about it any more
            return ResultAction::RolledBack;
        case K::Rejected:
            if (r.count <= 0) return ResultAction::None;
            switchTo(l, version);
            l.discards = r.count;
            l.stagedAtMs = -1;
            return l.stopStaging() ? ResultAction::NeedsAttention : ResultAction::StageAgain;
        case K::BaseMismatch:
            switchTo(l, version);
            l.fullOnly = true;
            l.stagedAtMs = -1;
            return l.stopStaging() ? ResultAction::NeedsAttention : ResultAction::TakeFull;
        case K::Postponed:
            switchTo(l, version);
            if (r.reason == QLatin1String(update::kReasonBuildInterrupted)) l.buildsCut = r.count;
            return l.stopArming() ? ResultAction::NeedsAttention : ResultAction::ArmAgain;
    }
    return ResultAction::None;
}

bool countBadDownload(UpdateLedger& l, const QString& version) {
    switchTo(l, version);
    ++l.badDownloads;
    return l.stopStaging();
}

void operatorRetry(UpdateLedger& l) {
    l.buildsCut = 0;
    l.discards = 0;
    l.badDownloads = 0;
}

std::int64_t nightOf(int year, int month, int day, int hour) {
    const std::int64_t d = common::daysFromCivil(common::CivilDate{year, month, day});
    return hour < 12 ? d - 1 : d;
}

QByteArray renderLedger(const UpdateLedger& l) {
    const QJsonObject o{{QStringLiteral("format"), kFormat},
                        {QStringLiteral("version"), l.version},
                        {QStringLiteral("buildsCut"), l.buildsCut},
                        {QStringLiteral("discards"), l.discards},
                        {QStringLiteral("badDownloads"), l.badDownloads},
                        {QStringLiteral("fullOnly"), l.fullOnly},
                        {QStringLiteral("lastArmNight"), static_cast<qint64>(l.lastArmNight)},
                        {QStringLiteral("stagedAtMs"), static_cast<qint64>(l.stagedAtMs)}};
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

std::optional<UpdateLedger> parseLedger(const QByteArray& bytes) {
    QJsonParseError e;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &e);
    if (e.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("format")).toInt() != kFormat) return std::nullopt;
    const auto count = [&](const char* key) { return std::clamp(o.value(QLatin1String(key)).toInt(), 0, 1000); };
    UpdateLedger l;
    l.version = o.value(QStringLiteral("version")).toString().left(32);
    l.buildsCut = count("buildsCut");
    l.discards = count("discards");
    l.badDownloads = count("badDownloads");
    l.fullOnly = o.value(QStringLiteral("fullOnly")).toBool();
    l.lastArmNight = static_cast<std::int64_t>(o.value(QStringLiteral("lastArmNight")).toDouble(-1));
    l.stagedAtMs = static_cast<std::int64_t>(o.value(QStringLiteral("stagedAtMs")).toDouble(-1));
    return l;
}

}  // namespace mithnah::integration
