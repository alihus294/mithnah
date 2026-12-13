#include "time/file_time_store.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <cmath>
#include <utility>

namespace mithnah::time {

namespace {

Q_LOGGING_CATEGORY(lcTime, "mithnah.time")

constexpr int kSchema = 1;
constexpr double kMaxSafeInteger = 9007199254740992.0;

/// An integer a double holds exactly; nullopt for anything else (the range check comes first: the cast is undefined outside it).
std::optional<std::int64_t> integer(const QJsonValue& v) {
    if (!v.isDouble()) return std::nullopt;
    const double d = v.toDouble();
    if (!(d >= -kMaxSafeInteger && d <= kMaxSafeInteger) || d != std::floor(d)) return std::nullopt;
    return static_cast<std::int64_t>(d);
}

struct Parsed {
    std::optional<common::UtcMs> lastSeen;
    std::int64_t correctionMs = 0;
};

std::optional<Parsed> parse(const QByteArray& bytes, bool* newer) {
    *newer = false;
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    const std::optional<std::int64_t> schema = integer(o.value(QStringLiteral("schema")));
    if (!schema || *schema < 1) return std::nullopt;
    if (*schema > kSchema) {
        *newer = true;
        return std::nullopt;
    }
    Parsed p;
    const QJsonValue seen = o.value(QStringLiteral("lastSeenUtcMs"));
    if (!seen.isNull()) {
        const std::optional<std::int64_t> ms = integer(seen);
        if (!ms) return std::nullopt;
        p.lastSeen = common::UtcMs{*ms};
    }
    const std::optional<std::int64_t> correction = integer(o.value(QStringLiteral("correctionMs")));
    if (!correction) return std::nullopt;
    p.correctionMs = *correction;
    return p;
}

storage::RetryPolicy within(storage::PauseBudget& budget) {
    storage::RetryPolicy r;
    r.budget = &budget;
    return r;
}

}  // namespace

FileTimeStore::FileTimeStore(storage::DurableFiles& files, QString path) : files_(files), path_(std::move(path)) {}

storage::Verdict FileTimeStore::judge(const QByteArray& bytes) {
    bool newer = false;
    if (parse(bytes, &newer)) return storage::Verdict::Intact;
    return newer ? storage::Verdict::KeepUntouched : storage::Verdict::Corrupt;
}

common::Status FileTimeStore::load() {
    if (!loadPending_) return {};
    storage::PauseBudget budget{kMaxPauseMs};
    storage::ReadOptions options;
    options.retry = within(budget);
    QString mainIssue;
    options.mainIssue = &mainIssue;
    onlyLastGoodUnread_ = false;
    const auto r = files_.readDurable(path_, &FileTimeStore::judge, options);
    if (!r.ok()) {
        if (r.error().code != storage::kErrNotFound && r.error().code != storage::kErrCorrupt) {
            onlyLastGoodUnread_ = mainIssue == QLatin1String(storage::kErrNotFound) || mainIssue == QLatin1String(storage::kErrCorrupt);
            return r.error();
        }
        if (r.error().code == storage::kErrCorrupt) qCWarning(lcTime) << "event=time_store.load result=corrupt";
        loadPending_ = false;
        return {};
    }
    loadPending_ = false;
    readOnly_ = r.value().readOnly;
    bool newer = false;
    if (const std::optional<Parsed> p = parse(r.value().bytes, &newer)) {
        // A late load: the stamp of this run stands only where it is the later one.
        if (p->lastSeen && (!lastSeen_ || *p->lastSeen > *lastSeen_)) {
            lastSeen_ = p->lastSeen;
            dirty_ = false;
        }
        correctionMs_ = p->correctionMs;
    }
    return {};
}

common::Status FileTimeStore::write() {
    if (loadPending_) {
        if (const common::Status s = load(); !s.ok()) return s;
    }
    QJsonObject o;
    o.insert(QStringLiteral("schema"), kSchema);
    o.insert(QStringLiteral("lastSeenUtcMs"), lastSeen_ ? QJsonValue(static_cast<double>(lastSeen_->ms)) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("correctionMs"), static_cast<double>(correctionMs_));
    storage::PauseBudget budget{kMaxPauseMs};
    QString issue;
    const common::Status s = files_.writeDurable(path_, QJsonDocument(o).toJson(QJsonDocument::Compact), &FileTimeStore::judge, within(budget),
                                                 storage::StuckLastGood::Skip, &issue);
    if (issue != lastGoodIssue_ && (s.ok() || !issue.isEmpty())) {
        lastGoodIssue_ = issue;
        qCWarning(lcTime).noquote().nospace() << "event=time_store.last_good result=" << (issue.isEmpty() ? "ok" : "stuck") << " code=" << issue;
    }
    if (s.ok()) dirty_ = false;
    else qCWarning(lcTime).noquote().nospace() << "event=time_store.write result=failed reason=" << s.error().code.c_str();
    return s;
}

common::Status FileTimeStore::flush() {
    if (!dirty_ || readOnly_) return {};
    return write();
}

common::Status FileTimeStore::setLastSeen(common::UtcMs t) {
    const bool back = lastSeen_ && t < *lastSeen_;
    if (lastSeen_ && t == *lastSeen_) return {};
    lastSeen_ = t;
    dirty_ = true;
    return back ? write() : common::Status();
}

common::Status FileTimeStore::setCorrectionMs(std::int64_t ms) {
    if (loadPending_) {
        // before taking `ms`: a late load would overwrite it
        if (const common::Status s = load(); !s.ok() && !onlyLastGoodUnread_) return s;
    }
    const std::int64_t before = correctionMs_;
    const bool pendingBefore = loadPending_;
    loadPending_ = false;  // `ms` takes the place of whatever an unreadable last-good holds
    correctionMs_ = ms;
    const common::Status s = write();
    if (!s.ok()) {
        correctionMs_ = before;
        loadPending_ = pendingBefore;
    }
    return s;
}

}  // namespace mithnah::time
