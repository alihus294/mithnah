#include "session/session_store.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>

#include <algorithm>
#include <utility>

namespace mithnah::session {

namespace {

Q_LOGGING_CATEGORY(lcSession, "mithnah.session")

constexpr double kMaxSafeInteger = 9007199254740992.0;

struct Parsed {
    QString deckId;
    int page = 0;
    std::int64_t updatedAtUtcMs = 0;
    bool restoreNotice = false;
};

std::optional<Parsed> parse(const QByteArray& bytes, int* schemaOut) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(bytes, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;
    const QJsonObject o = doc.object();
    const QJsonValue sv = o.value(QStringLiteral("schema"));
    if (!sv.isDouble()) return std::nullopt;
    const double schema = sv.toDouble();
    // Range first: an out-of-range float-to-int cast is undefined behaviour ("schema":1e300).
    if (!(schema >= 1 && schema <= kMaxSafeInteger) || schema != static_cast<double>(static_cast<std::int64_t>(schema))) {
        return std::nullopt;
    }
    if (schemaOut) *schemaOut = schema > kSessionSchema ? kSessionSchema + 1 : static_cast<int>(schema);
    if (schema != kSessionSchema) return std::nullopt;

    Parsed p;
    const QJsonValue deck = o.value(QStringLiteral("deckId"));
    if (deck.isString()) {
        p.deckId = deck.toString();
        if (p.deckId.isEmpty() || p.deckId.size() > kDeckIdMaxChars) return std::nullopt;
    } else if (!deck.isNull()) {
        return std::nullopt;
    }
    const QJsonValue page = o.value(QStringLiteral("page"));
    if (!page.isDouble()) return std::nullopt;
    const double pg = page.toDouble();
    if (!(pg >= 0 && pg <= 1000000) || pg != static_cast<double>(static_cast<int>(pg))) return std::nullopt;
    p.page = static_cast<int>(pg);
    const QJsonValue at = o.value(QStringLiteral("updatedAtUtcMs"));
    if (!at.isDouble()) return std::nullopt;
    const double t = at.toDouble();
    if (!(t >= 0 && t <= kMaxSafeInteger) || t != static_cast<double>(static_cast<std::int64_t>(t))) return std::nullopt;
    p.updatedAtUtcMs = static_cast<std::int64_t>(t);
    p.restoreNotice = o.value(QStringLiteral("restoreNotice")).toBool(false);   // optional; a wrong type never costs the session
    return p;
}

}  // namespace

SessionStore::SessionStore(storage::DurableFiles& files, QString path, const common::Clock& osClock)
    : files_(files), path_(std::move(path)), osClock_(osClock) {}

storage::Verdict SessionStore::judge(const QByteArray& bytes) {
    int schema = 0;
    if (parse(bytes, &schema)) return storage::Verdict::Intact;
    return schema > kSessionSchema ? storage::Verdict::KeepUntouched : storage::Verdict::Corrupt;
}

common::Status SessionStore::readSaved() {
    if (savedRead_) return common::Status();
    storage::ReadOptions once;
    once.retry = storage::RetryPolicy::noWait();
    QString mainIssue;
    once.mainIssue = &mainIssue;
    const common::Result<storage::DurableRead> r = files_.readDurable(path_, &SessionStore::judge, once);
    onlyLastGoodUnread_ = false;
    if (!r.ok() && r.error().code != storage::kErrNotFound && r.error().code != storage::kErrCorrupt) {
        onlyLastGoodUnread_ = mainIssue == QLatin1String(storage::kErrNotFound) || mainIssue == QLatin1String(storage::kErrCorrupt);
        return r.error();
    }
    savedRead_ = true;
    const std::optional<Parsed> p = r.ok() && !r.value().readOnly ? parse(r.value().bytes, nullptr) : std::nullopt;
    if (!p) return common::Status();
    if (!recorded_) {
        deckId_ = p->deckId;
        page_ = p->page;
        savedUpdatedAtUtcMs_ = p->updatedAtUtcMs;
    }
    if (!restoreNotice_) restoreNotice_ = p->restoreNotice;
    return common::Status();
}

bool SessionStore::restoreNotice() {
    if (!restoreNotice_) (void)readSaved();
    return restoreNotice_.value_or(false);
}

common::Status SessionStore::setRestoreNotice(bool pending) {
    if (restoreNotice() == pending && savedRead_) return common::Status();
    restoreNotice_ = pending;
    pending_ = true;
    return writeNow();
}

common::Status SessionStore::writeNow() {
    const std::int64_t now = osClock_.nowUtc().ms;
    if (const common::Status s = readSaved(); !s.ok() && onlyLastGoodUnread_) {
        if (!restoreNotice_) restoreNotice_ = true;  // file comment
    } else if (!s.ok()) {
        lastWriteUtcMs_ = now;
        qCWarning(lcSession).noquote().nospace() << "event=session.write result=postponed reason=" << s.error().code.c_str();
        return s;
    }
    QJsonObject o;
    o.insert(QStringLiteral("schema"), kSessionSchema);
    o.insert(QStringLiteral("deckId"), deckId_.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(deckId_));
    o.insert(QStringLiteral("page"), deckId_.isEmpty() ? 0 : page_);
    o.insert(QStringLiteral("updatedAtUtcMs"), static_cast<double>(recorded_ ? now : savedUpdatedAtUtcMs_));
    if (restoreNotice_.value_or(false)) o.insert(QStringLiteral("restoreNotice"), true);
    // The attempt counts for the throttle even when it fails, so a failing disk is not hammered on every page turn.
    lastWriteUtcMs_ = now;
    storage::PauseBudget budget{kMaxSessionPauseMs};
    storage::RetryPolicy retry;
    retry.budget = &budget;
    QString issue;
    const common::Status s = files_.writeDurable(path_, QJsonDocument(o).toJson(QJsonDocument::Compact), &SessionStore::judge, retry,
                                                 storage::StuckLastGood::Skip, &issue);
    if (issue != lastGoodIssue_ && (s.ok() || !issue.isEmpty())) {
        lastGoodIssue_ = issue;
        qCWarning(lcSession).noquote().nospace() << "event=session.last_good result=" << (issue.isEmpty() ? "ok" : "stuck") << " code=" << issue;
    }
    if (s.ok()) {
        pending_ = false;
        savedRead_ = true;  // this run owns the file now, also when last-good was never read
    } else {
        qCWarning(lcSession).noquote().nospace() << "event=session.write result=failed reason=" << s.error().code.c_str();
    }
    return s;
}

std::int64_t SessionStore::msUntilFlushDue() const {
    if (!pending_) return -1;
    if (!lastWriteUtcMs_) return 0;
    const std::int64_t elapsed = osClock_.nowUtc().ms - *lastWriteUtcMs_;
    if (elapsed < 0) return 0;  // clock went back: do not wait an unknown time
    return std::max<std::int64_t>(0, kSessionWriteIntervalMs - elapsed);
}

common::Status SessionStore::record(const QString& deckId, int page) {
    if (deckId.size() > kDeckIdMaxChars) return common::Error{"session.invalid", "deck id too long"};
    deckId_ = deckId;
    page_ = std::max(0, page);
    recorded_ = true;
    pending_ = true;
    return flushIfDue();
}

common::Status SessionStore::flushIfDue() {
    if (!pending_) return common::Status();
    if (msUntilFlushDue() > 0) return common::Status();
    return writeNow();
}

common::Status SessionStore::flush() {
    if (!pending_) return common::Status();
    return writeNow();
}

ResumeDecision SessionStore::resume(const DeckLookup& lookup) {
    ResumeDecision d;
    const common::Result<storage::DurableRead> r = files_.readDurable(path_, &SessionStore::judge);
    if (!r.ok()) {
        d.skip = r.error().code == storage::kErrNotFound ? ResumeSkip::NoSession : ResumeSkip::Unreadable;
    } else if (r.value().readOnly) {
        d.skip = ResumeSkip::Unreadable;
    } else {
        const std::optional<Parsed> p = parse(r.value().bytes, nullptr);
        // The raw clock on both sides: a time confirmed between the last page and the crash would make the record look old, or from the future.
        const std::int64_t age = osClock_.nowUtc().ms - (p ? p->updatedAtUtcMs : 0);
        if (!p) {
            d.skip = ResumeSkip::Unreadable;
        } else if (p->deckId.isEmpty()) {
            d.skip = ResumeSkip::NoSession;
        } else if (age < 0) {
            d.skip = ResumeSkip::FromFuture;
        } else if (age >= kResumeMaxAgeMs) {
            d.skip = ResumeSkip::Stale;
        } else {
            const std::optional<int> pages = lookup ? lookup(p->deckId) : std::nullopt;
            if (!pages || *pages <= 0) {
                d.skip = ResumeSkip::DeckMissing;
            } else {
                d.point = ResumePoint{p->deckId, std::min(p->page, *pages - 1)};
                d.skip = ResumeSkip::None;
            }
        }
    }
    qCInfo(lcSession).noquote().nospace() << "event=session.resume skip=" << static_cast<int>(d.skip);
    return d;
}

}  // namespace mithnah::session
