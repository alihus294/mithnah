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
    bool unconfirmed = false;
    bool perRun = false;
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
    const QJsonValue unconfirmed = o.value(QStringLiteral("unconfirmed"));
    p.unconfirmed = !unconfirmed.isUndefined() && unconfirmed != QJsonValue(false);  // anything odd asks the operator
    const QJsonValue perRun = o.value(QStringLiteral("perRun"));
    p.perRun = perRun == QJsonValue(true);
    if (!p.perRun && !perRun.isUndefined() && perRun != QJsonValue(false)) p.unconfirmed = true;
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

void FileTimeStore::takeLastSeen(const std::optional<common::UtcMs>& seen) {
    // A late load: the stamp of this run stands only where it is the later one.
    if (seen && (!lastSeen_ || *seen > *lastSeen_)) {
        lastSeen_ = seen;
        dirty_ = false;
    }
}

common::Status FileTimeStore::load() {
    if (!loadPending_) return {};
    storage::PauseBudget budget{kMaxPauseMs};
    storage::ReadOptions options;
    options.retry = within(budget);
    QString mainIssue;
    options.mainIssue = &mainIssue;
    options.serveDegraded = true;
    bool stale = false;
    options.staleLastGood = &stale;
    onlyLastGoodUnread_ = false;
    common::Result<storage::DurableRead> r = files_.readDurable(path_, &FileTimeStore::judge, options);
    bool newer = false;

    if (r.ok() && r.value().source == storage::Copy::Main) {
        loadPending_ = false;
        readOnly_ = r.value().readOnly;
        const std::optional<Parsed> p = parse(r.value().bytes, &newer);
        if (!p) {  // a newer app's file
            correctionMs_ = 0;
            unconfirmed_ = true;
            return {};
        }
        takeLastSeen(p->lastSeen);
        const ReloadedCorrection c = correctionAfterReload(p->correctionMs, p->perRun);
        unconfirmed_ = p->unconfirmed || c.unconfirmed || (loadFailedBefore_ && c.ms != correctionMs_);
        correctionMs_ = c.ms;
        if (unconfirmed_ != p->unconfirmed || p->perRun) dirty_ = true;
        return {};
    }

    const bool mainUnreadable = mainIssue != QLatin1String(storage::kErrNotFound) && mainIssue != QLatin1String(storage::kErrCorrupt);
    if (!r.ok() && r.error().code == storage::kErrNotFound && !loadFailedBefore_ && !files_.leftTraces(path_)) {
        loadPending_ = false;  // a first run
        return {};
    }
    unconfirmed_ = true;
    qCWarning(lcTime).noquote().nospace() << "event=time_store.load result=unconfirmed main=" << mainIssue << " last_good="
                                          << (stale ? "stale" : r.ok() ? "used" : r.error().code.c_str());
    if (stale) {  // for its stamp
        options.staleLastGood = nullptr;
        options.retry = storage::RetryPolicy::noWait();
        options.mainIssue = nullptr;
        r = files_.readDurable(path_, &FileTimeStore::judge, options);
        if (r.ok() && r.value().source == storage::Copy::Main) r = common::Error{storage::kErrTransient, "readable again just now"};
    }
    if (r.ok()) {
        if (const std::optional<Parsed> p = parse(r.value().bytes, &newer)) {
            takeLastSeen(p->lastSeen);
            correctionMs_ = stale ? 0 : correctionAfterReload(p->correctionMs, p->perRun).ms;   // the question is asked already
        } else if (!mainUnreadable) {
            readOnly_ = true;  // a newer app's last-good: writeDurable refuses to go past it
        }
    } else if (stale) {
        correctionMs_ = 0;
    }
    if (mainUnreadable) {
        loadFailedBefore_ = true;
        return common::Error{mainIssue.toStdString(), "time.json cannot be read"};
    }
    if (!r.ok() && !stale && r.error().code != storage::kErrNotFound && r.error().code != storage::kErrCorrupt) {
        onlyLastGoodUnread_ = true;
        loadFailedBefore_ = true;
        return r.error();
    }
    loadPending_ = false;
    dirty_ = true;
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
    if (unconfirmed_) o.insert(QStringLiteral("unconfirmed"), true);
    if (perRun_) o.insert(QStringLiteral("perRun"), true);
    storage::PauseBudget budget{kMaxPauseMs};
    QString issue;
    QString markIssue;
    const common::Status s = files_.writeDurable(path_, QJsonDocument(o).toJson(QJsonDocument::Compact), &FileTimeStore::judge, within(budget),
                                                 storage::StuckLastGood::SkipAndMark, &issue, &markIssue);
    if (!markIssue.isEmpty()) qCWarning(lcTime).noquote().nospace() << "event=time_store.last_good_mark result=failed code=" << markIssue;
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
    if (lastSeen_ && t == *lastSeen_) return {};
    const std::optional<common::UtcMs> before = lastSeen_;
    lastSeen_ = t;
    dirty_ = true;
    if (!before || t > *before) return {};
    const common::Status s = write();
    if (s.ok()) return s;
    if (s.error().code == storage::kErrReadOnly) {  // a newer app's file: the operator's answer holds for this run, as in confirmTime()
        heldInMemory_ = true;
        return {};
    }
    // Nothing was confirmed: the question has to stay. (write() may have loaded the file first and taken its later stamp: that one stays.)
    if (lastSeen_ == t) lastSeen_ = before;
    return s;
}

void FileTimeStore::endPerRun() {
    if (!perRun_) return;
    const ReloadedCorrection c = correctionAfterReload(correctionMs_, true);
    correctionMs_ = c.ms;
    unconfirmed_ = unconfirmed_ || c.unconfirmed;
    perRun_ = false;
    heldInMemory_ = false;
    dirty_ = true;
    (void)flush();   // on failure it is logged there, dirty() stays true and the hourly flush tries again
}

common::Status FileTimeStore::commitConfirmed(std::int64_t ms, std::optional<common::UtcMs> seen, bool perRun) {
    if (loadPending_) {
        // before taking `ms`: a late load would overwrite it
        if (const common::Status s = load(); !s.ok() && !onlyLastGoodUnread_) return s;
    }
    const std::int64_t correctionBefore = correctionMs_;
    const std::optional<common::UtcMs> seenBefore = lastSeen_;
    const bool unconfirmedBefore = unconfirmed_;
    const bool perRunBefore = perRun_;
    const bool pendingBefore = loadPending_;
    loadPending_ = false;  // `ms` takes the place of whatever an unreadable last-good holds
    unconfirmed_ = false;
    correctionMs_ = ms;
    perRun_ = perRun;
    if (seen) lastSeen_ = seen;
    const common::Status s = write();
    if (!s.ok()) {
        correctionMs_ = correctionBefore;
        lastSeen_ = seenBefore;
        unconfirmed_ = unconfirmedBefore;
        perRun_ = perRunBefore;
        loadPending_ = pendingBefore;
    } else {
        heldInMemory_ = false;
    }
    return s;
}

common::Status FileTimeStore::setCorrectionMs(std::int64_t ms) { return commitConfirmed(ms, std::nullopt, false); }

common::Status FileTimeStore::confirmTime(std::int64_t correctionMs, common::UtcMs now, bool perRun) {
    const common::Status s = commitConfirmed(correctionMs, now, perRun);
    if (s.ok() || s.error().code != storage::kErrReadOnly) return s;
    // A newer app's file: nothing can be saved, and nothing will be read later that could differ. The answer holds for this run.
    readOnly_ = true;
    loadPending_ = false;
    correctionMs_ = correctionMs;
    perRun_ = perRun;
    heldInMemory_ = true;
    lastSeen_ = now;
    unconfirmed_ = false;
    return {};
}

}  // namespace mithnah::time
