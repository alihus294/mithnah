#include "time/file_time_store.h"

#include <QElapsedTimer>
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

QJsonValue orNull(const std::optional<std::int64_t>& v) { return v ? QJsonValue(static_cast<double>(*v)) : QJsonValue(QJsonValue::Null); }

struct Parsed {
    std::optional<common::UtcMs> lastSeen;
    SavedTime time;
};

/// An optional flag. Anything odd asks the operator.
bool flag(const QJsonObject& o, const QString& key, SavedTime* s) {
    const QJsonValue v = o.value(key);
    if (v == QJsonValue(true)) return true;
    if (!v.isUndefined() && v != QJsonValue(false)) s->unconfirmed = true;
    return false;
}

/// utcOffsetMs and zoneDiffMs into `s`, whose correctionMs is read. False: they do not fit together.
bool readTie(const QJsonObject& o, SavedTime* s) {
    const QJsonValue tied = o.value(QStringLiteral("utcOffsetMs"));
    const QJsonValue diff = o.value(QStringLiteral("zoneDiffMs"));
    if (tied.isUndefined() && diff.isUndefined()) return true;   // a file of 1.0.0-1.0.2
    const std::optional<std::int64_t> k = integer(tied);
    const std::optional<std::int64_t> d = integer(diff);
    if ((!k && !tied.isNull()) || (!d && !diff.isNull()) || (k && !d)) return false;
    if (s->correctionMs != (k ? *k - *d : 0)) return false;
    s->tiedMs = k;
    s->zoneDiffMs = d;
    return true;
}

/// Both write the same file, but for windowsStartMs: that goes out with the next write and is no reason for one.
bool alike(const SavedTime& a, const SavedTime& b) {
    return a.correctionMs == b.correctionMs && a.tiedMs == b.tiedMs && a.zoneDiffMs == b.zoneDiffMs && a.perRun == b.perRun && a.typedAtWall == b.typedAtWall &&
           (a.unconfirmed || a.askNextStart) == (b.unconfirmed || b.askNextStart);
}

/// Both show the same time.
bool sameTime(const SavedTime& a, const SavedTime& b) { return a.tiedMs == b.tiedMs && (a.tiedMs || a.correctionMs == b.correctionMs); }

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
    p.time.correctionMs = *correction;
    if (!readTie(o, &p.time)) p.time.unconfirmed = true;
    if (flag(o, QStringLiteral("unconfirmed"), &p.time)) p.time.unconfirmed = true;
    p.time.perRun = flag(o, QStringLiteral("perRun"), &p.time);
    p.time.typedAtWall = flag(o, QStringLiteral("typedAtWall"), &p.time);
    if (p.time.tiedMs) p.time.windowsStartMs = integer(o.value(QStringLiteral("windowsStartUtcMs")));   // anything odd: not known
    if (p.time.typedAtWall && !p.time.tiedMs) {   // a typed hour without its time: nobody writes that
        p.time.typedAtWall = false;
        p.time.unconfirmed = true;
    }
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
        onDisk_ = true;
        readOnly_ = r.value().readOnly;
        const std::optional<Parsed> p = parse(r.value().bytes, &newer);
        if (!p) {  // a newer app's file
            saved_ = SavedTime{};
            saved_.unconfirmed = true;
            return {};
        }
        takeLastSeen(p->lastSeen);
        SavedTime s = afterReload(p->time);
        if (loadFailedBefore_ && (!sameTime(s, saved_) || jumpedWhilePending_)) s.unconfirmed = true;
        saved_ = s;
        if (s.unconfirmed != p->time.unconfirmed || p->time.perRun) dirty_ = true;
        return {};
    }

    const bool mainUnreadable = mainIssue != QLatin1String(storage::kErrNotFound) && mainIssue != QLatin1String(storage::kErrCorrupt);
    if (!r.ok() && r.error().code == storage::kErrNotFound && !loadFailedBefore_ && !files_.leftTraces(path_)) {
        loadPending_ = false;  // a first run
        return {};
    }
    saved_.unconfirmed = true;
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
            saved_ = stale ? SavedTime{} : afterReload(p->time);
            saved_.unconfirmed = true;
        } else if (!mainUnreadable) {
            readOnly_ = true;  // a newer app's last-good: writeDurable refuses to go past it
        }
    } else if (stale) {
        saved_ = SavedTime{};
        saved_.unconfirmed = true;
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
    onDisk_ = true;   // or it was, and is damaged or lost
    dirty_ = true;
    return {};
}

common::Status FileTimeStore::write(qint64* tookMs) {
    if (loadPending_) {
        if (const common::Status s = load(); !s.ok()) return s;
    }
    QJsonObject o;
    o.insert(QStringLiteral("schema"), kSchema);
    o.insert(QStringLiteral("lastSeenUtcMs"), lastSeen_ ? QJsonValue(static_cast<double>(lastSeen_->ms)) : QJsonValue(QJsonValue::Null));
    o.insert(QStringLiteral("correctionMs"), static_cast<double>(saved_.correctionMs));
    if (!saved_.oldForm()) {
        o.insert(QStringLiteral("utcOffsetMs"), orNull(saved_.tiedMs));
        o.insert(QStringLiteral("zoneDiffMs"), orNull(saved_.zoneDiffMs));
    }
    if (saved_.unconfirmed || saved_.askNextStart) o.insert(QStringLiteral("unconfirmed"), true);
    if (saved_.perRun) o.insert(QStringLiteral("perRun"), true);
    if (saved_.typedAtWall) o.insert(QStringLiteral("typedAtWall"), true);
    if (saved_.tiedMs && saved_.windowsStartMs) o.insert(QStringLiteral("windowsStartUtcMs"), static_cast<double>(*saved_.windowsStartMs));
    storage::PauseBudget budget{kMaxPauseMs};
    QString issue;
    QString markIssue;
    QElapsedTimer timer;   // monotonic
    timer.start();
    const common::Status s = files_.writeDurable(path_, QJsonDocument(o).toJson(QJsonDocument::Compact), &FileTimeStore::judge, within(budget),
                                                 storage::StuckLastGood::SkipAndMark, &issue, &markIssue);
    const qint64 ms = timer.elapsed();   // the flush to the disk and the retry pauses included
    if (tookMs) *tookMs = ms;
    if (!markIssue.isEmpty()) qCWarning(lcTime).noquote().nospace() << "event=time_store.last_good_mark result=failed code=" << markIssue;
    if (issue != lastGoodIssue_ && (s.ok() || !issue.isEmpty())) {
        lastGoodIssue_ = issue;
        qCWarning(lcTime).noquote().nospace() << "event=time_store.last_good result=" << (issue.isEmpty() ? "ok" : "stuck") << " code=" << issue;
    }
    if (s.ok()) {
        onDisk_ = true;
        dirty_ = false;
        heldInMemory_ = false;
    } else {
        qCWarning(lcTime).noquote().nospace() << "event=time_store.write result=failed reason=" << s.error().code.c_str() << " ms=" << ms;
    }
    return s;
}

common::Status FileTimeStore::flush() {
    if (!dirty_ || readOnly_) return {};
    return write();
}

common::Status FileTimeStore::setLastSeen(common::UtcMs t) {
    if (lastSeen_ && t == *lastSeen_) return {};
    lastSeen_ = t;
    dirty_ = true;
    return {};
}

void FileTimeStore::endPerRun() {
    if (!saved_.perRun) return;
    saved_ = afterReload(saved_);
    heldInMemory_ = false;
    dirty_ = true;
    (void)flush();   // on failure it is logged there, dirty() stays true and the hourly flush tries again
}

void FileTimeStore::keep(const SavedTime& time, bool atOnce) {
    if (loadPending_) return;   // not over a file that is not read yet; a set clock meanwhile is jumpJudged()'s
    const bool same = alike(saved_, time);
    const bool firstDifference = !saved_.zoneDiffMs && time.zoneDiffMs;
    saved_ = time;
    if (same) return;
    dirty_ = true;
    // An open question is written even as the first save (ruling 732 as amended for 1.0.6): it comes from an event of this run, never from starting and
    // reading, and a power cut before the hourly flush() would leave a wrong date with no question.
    if (!((atOnce || firstDifference) && (onDisk_ || time.unconfirmed)) || readOnly_) return;
    // On failure as in endPerRun(). A success is logged here only: the first frame may be waiting for this write (ruling 784). A WARNING on purpose: the
    // app's log keeps warnings and above only (AppRuntime's logLevel; city_table.cpp does the same), and the cold-start step reads the number there.
    qint64 ms = 0;
    if (write(&ms).ok()) qCWarning(lcTime).noquote().nospace() << "event=time_store.write result=ok ms=" << ms;
}

void FileTimeStore::jumpJudged() {
    // Only while the file is not read: an intact file read later would otherwise end the question of a time that was not the file's (row 26).
    if (loadPending_) jumpedWhilePending_ = true;
}

void FileTimeStore::moveLastSeenBack(common::UtcMs t) {
    if (lastSeen_ && t >= *lastSeen_) return;
    lastSeen_ = t;
    dirty_ = true;
    // As keep(): not over a file that is not read yet (a late load would take its stamp back), not on a PC that has saved nothing (ruling 732).
    if (loadPending_ || !onDisk_ || readOnly_) return;
    qint64 ms = 0;
    if (write(&ms).ok()) qCWarning(lcTime).noquote().nospace() << "event=time_store.write result=ok ms=" << ms;
}

common::Status FileTimeStore::confirmTime(const SavedTime& time, common::UtcMs now) {
    if (loadPending_) {
        // before taking `time`: a late load would overwrite it
        if (const common::Status s = load(); !s.ok() && !onlyLastGoodUnread_) return s;
    }
    const SavedTime savedBefore = saved_;
    const std::optional<common::UtcMs> seenBefore = lastSeen_;
    const bool pendingBefore = loadPending_;
    loadPending_ = false;  // `time` takes the place of whatever an unreadable last-good holds
    saved_ = time;
    lastSeen_ = now;
    const common::Status s = write();
    if (s.ok()) return s;
    if (s.error().code == storage::kErrReadOnly) {
        // A newer app's file: nothing can be saved, and nothing will be read later that could differ. The answer holds for this run.
        readOnly_ = true;
        heldInMemory_ = true;
        return {};
    }
    saved_ = savedBefore;
    lastSeen_ = seenBefore;
    loadPending_ = pendingBefore;
    return s;
}

}  // namespace mithnah::time
