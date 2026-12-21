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

void forgetStamp(UpdateLedger& l) {
    l.stagedAtMs = -1;
    l.stagedVersion.clear();
}

void clearCounts(UpdateLedger& l) {
    l.version.clear();
    l.buildsCut = 0;
    l.discards = 0;
    l.badDownloads = 0;
    l.fullOnly = false;
    forgetStamp(l);
}

/// `text` names a version newer than `than`.
bool newerThan(const QString& text, const Version& than) {
    Version v;
    return parseVersion(text.toStdString(), &v) && compareVersions(v, than) > 0;
}

/// Ruling 689: a result about `version` (confirmed, rolled back) ends what is about that version or an older one. The counts and the stamp of a
/// newer version, staged in the run before this result was read, are kept. A result without a version clears all, as before.
void endUpTo(UpdateLedger& l, const QString& version) {
    Version done;
    if (!parseVersion(version.toStdString(), &done)) {
        clearCounts(l);
        return;
    }
    if (!newerThan(l.stagedVersion, done)) forgetStamp(l);
    if (newerThan(l.version, done)) return;
    l.version.clear();
    l.buildsCut = 0;
    l.discards = 0;
    l.badDownloads = 0;
    l.fullOnly = false;
}

void announce(UpdateLedger& l, UpdateNotice notice) {
    l.notice = notice;
    l.noticeMinutes = notice == UpdateNotice::None ? 0 : kNoticeMinutes;
}

/// What the file says, when it is a version; a hand-edited text never reaches the screen.
QString versionOrNothing(const QJsonValue& v) {
    Version parsed;
    const QString text = v.toString();
    return parseVersion(text.toStdString(), &parsed) ? text : QString();
}

QString holdName(update::ClockHold h) {
    switch (h) {
        case update::ClockHold::Unset: return QStringLiteral("unset");
        case update::ClockHold::LostAtRestart: return QStringLiteral("lost");
        case update::ClockHold::None: break;
    }
    return QStringLiteral("none");
}

QString noticeName(UpdateNotice n) {
    switch (n) {
        case UpdateNotice::Updated: return QStringLiteral("updated");
        case UpdateNotice::RolledBack: return QStringLiteral("rolled-back");
        case UpdateNotice::None: break;
    }
    return QString();
}

}  // namespace

void noteRunning(UpdateLedger& l, const Version& installed, bool known) {
    Version last, failed;
    const bool named = parseVersion(l.lastVersion.toStdString(), &last);
    const int step = named ? compareVersions(installed, last) : 1;
    if (known && step > 0) announce(l, UpdateNotice::Updated);
    if (step < 0 && l.notice == UpdateNotice::Updated) announce(l, UpdateNotice::None);   // "updated" is no longer true
    if (parseVersion(l.failedVersion.toStdString(), &failed) && compareVersions(installed, failed) >= 0) {
        l.failedVersion.clear();
        if (l.notice == UpdateNotice::RolledBack) announce(l, UpdateNotice::None);
    }
    l.lastVersion = QString::fromStdString(versionToString(installed));
}

bool noticeRan(UpdateLedger& l, int minutes) {
    if (l.notice == UpdateNotice::None) return false;
    l.noticeMinutes -= minutes;
    if (l.noticeMinutes > 0) return false;
    announce(l, UpdateNotice::None);
    return true;
}

ResultAction applyResult(UpdateLedger& l, const update::ApplyResult& r, const Version& installed) {
    using K = update::ApplyResult::Kind;
    // staging.malformed names no version ("unknown"): it is about the version the app had staged
    const QString version = r.version == QLatin1String("unknown") ? l.version : r.version;
    // Row 56: any result ends the operator's request. Its version is done, gone or has been tried; a request left over would bypass the back-off.
    l.forgetRequest();
    switch (r.kind) {
        case K::Confirmed:
            endUpTo(l, r.version);
            return ResultAction::Updated;
        case K::RolledBack: {
            Version rolledBack;   // a file left over from an earlier failure never marks the version that runs as failed
            if (parseVersion(r.version.toStdString(), &rolledBack) && compareVersions(installed, rolledBack) >= 0) return ResultAction::None;
            endUpTo(l, r.version);   // the launcher keeps it in bad-versions.txt; nothing of ours is about it any more
            // once per version: a last-result.txt that could not be deleted is read again at the next start. The notice takes the place of whatever
            // the ledger held, which the launcher has put back to what it was before the new version ran.
            if (r.version != l.failedVersion) {
                l.failedVersion = r.version;
                announce(l, UpdateNotice::RolledBack);
            }
            return ResultAction::RolledBack;
        }
        case K::Rejected:
            if (r.count <= 0) return ResultAction::None;
            switchTo(l, version);
            l.discards = r.count;
            forgetStamp(l);   // staging\ is gone
            return l.stopStaging() ? ResultAction::NeedsAttention : ResultAction::StageAgain;
        case K::BaseMismatch:
            switchTo(l, version);
            l.fullOnly = true;
            forgetStamp(l);   // staging\ is gone
            return l.stopStaging() ? ResultAction::NeedsAttention : ResultAction::TakeFull;
        case K::Postponed:
            switchTo(l, version);
            if (r.reason == QLatin1String(update::kReasonBuildInterrupted)) l.buildsCut = r.count;
            return l.stopArming() ? ResultAction::NeedsAttention : ResultAction::ArmAgain;
    }
    return ResultAction::None;
}

// Ruling 866 (3): in the app's own flow the Rejected and Postponed rules cannot match a request: every path that takes one (install now, the stick's
// «نعم», check now) also calls operatorRetry in the same flow and saves (check now and the stick before takeArm, install now just after it), which
// resets discards and buildsCut, so a request saved after a reading never sits beside the count that reading wrote. They are kept for a ledger written otherwise, and err towards no install (the request is kept, and passes every check again).
// Ruling 866 (1): the Confirmed rule stands; a confirmation of the running version ends only what is about that version or an older one (ruling 689).
bool resultAlreadyApplied(const UpdateLedger& l, const update::ApplyResult& r) {
    using K = update::ApplyResult::Kind;
    const QString version = r.version == QLatin1String("unknown") ? l.version : r.version;
    switch (r.kind) {
        case K::Confirmed: return !r.version.isEmpty() && l.lastVersion == r.version;
        case K::RolledBack: return !r.version.isEmpty() && l.failedVersion == r.version;
        case K::Rejected: return r.count > 0 && !version.isEmpty() && l.version == version && l.discards == r.count;
        case K::BaseMismatch: return !version.isEmpty() && l.version == version && l.fullOnly;
        case K::Postponed:
            return r.reason == QLatin1String(update::kReasonBuildInterrupted) && !version.isEmpty() && l.version == version && l.buildsCut == r.count;
    }
    return false;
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
                        {QStringLiteral("stagedAtMs"), static_cast<qint64>(l.stagedAtMs)},
                        {QStringLiteral("stagedVersion"), l.stagedVersion},
                        {QStringLiteral("requestVersion"), l.requestVersion},
                        {QStringLiteral("requestHold"), holdName(l.requestHold)},
                        {QStringLiteral("lastVersion"), l.lastVersion},
                        {QStringLiteral("failedVersion"), l.failedVersion},
                        {QStringLiteral("notice"), noticeName(l.notice)},
                        {QStringLiteral("noticeMinutes"), l.noticeMinutes}};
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
    l.stampVersionMissing = !o.contains(QStringLiteral("stagedVersion"));
    l.stagedVersion = versionOrNothing(o.value(QStringLiteral("stagedVersion")));
    // Row 56: a request whose version or hold cannot be read is no request (the reading errs towards "no request").
    l.requestVersion = versionOrNothing(o.value(QStringLiteral("requestVersion")));
    const QString hold = o.value(QStringLiteral("requestHold")).toString();
    bool holdRead = false;
    for (const update::ClockHold h : {update::ClockHold::None, update::ClockHold::Unset, update::ClockHold::LostAtRestart}) {
        if (hold != holdName(h)) continue;
        l.requestHold = h;
        holdRead = true;
    }
    if (!holdRead || l.requestVersion.isEmpty()) l.forgetRequest();
    l.lastVersion = versionOrNothing(o.value(QStringLiteral("lastVersion")));
    l.failedVersion = versionOrNothing(o.value(QStringLiteral("failedVersion")));
    const int minutes = std::clamp(o.value(QStringLiteral("noticeMinutes")).toInt(), 0, kNoticeMinutes);
    for (const UpdateNotice n : {UpdateNotice::Updated, UpdateNotice::RolledBack}) {
        if (minutes == 0 || o.value(QStringLiteral("notice")).toString() != noticeName(n)) continue;
        l.notice = n;
        l.noticeMinutes = minutes;
    }
    return l;
}

}  // namespace mithnah::integration
