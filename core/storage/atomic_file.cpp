#include "atomic_file.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

#include <algorithm>
#include <utility>

namespace mithnah::storage {

namespace {

Verdict judge(const Validator& v, const QByteArray& bytes) { return v ? v(bytes) : Verdict::Intact; }

const QByteArray kPendingMark = QByteArrayLiteral("pending\n");
const QByteArray kStaleMark = QByteArrayLiteral("stale\n");

bool marks(StuckLastGood s) { return s == StuckLastGood::SkipAndMark || s == StuckLastGood::LeaveAndMark; }
bool skips(StuckLastGood s) { return s == StuckLastGood::Skip || s == StuckLastGood::SkipAndMark; }

bool isTransient(const common::Error& e) { return e.code == kErrTransient; }

QString dirOf(const QString& path) {
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) return QStringLiteral(".");
    if (slash == 0) return QStringLiteral("/");
    return path.left(slash);
}

}  // namespace

DurableFiles::DurableFiles(FileOps& ops, RetryPolicy retry) : ops_(ops), retry_(retry) { retry_ = sanitized(retry); }

RetryPolicy DurableFiles::sanitized(const std::optional<RetryPolicy>& override) const {
    RetryPolicy p = override ? *override : retry_;
    p.attempts = std::max(1, p.attempts);
    p.initialDelayMs = std::max(0, p.initialDelayMs);
    p.maxDelayMs = std::max(p.initialDelayMs, p.maxDelayMs);
    return p;
}

QMutex* DurableFiles::lockFor(const QString& path) {
    QString key = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#ifdef Q_OS_WIN
    key = key.toCaseFolded();  // NTFS names are case-insensitive: C:/X/Config.json and c:/x/config.json are one file
#endif
    QMutexLocker guard(&mapMutex_);
    std::shared_ptr<QMutex>& m = locks_[key];
    if (!m) m = std::make_shared<QMutex>();
    return m.get();  // entries are never removed, so the pointer outlives every caller
}

template <typename F>
auto DurableFiles::retry(const RetryPolicy& policy, F&& step) -> decltype(step()) {
    int delay = policy.initialDelayMs;
    for (int attempt = 1;; ++attempt) {
        auto r = step();
        if (r.ok() || !isTransient(r.error()) || attempt >= policy.attempts) return r;
        int wait = delay;
        if (policy.budget) {
            if (policy.budget->remainingMs <= 0) return r;
            wait = std::min(wait, policy.budget->remainingMs);
            policy.budget->remainingMs -= wait;
        }
        ops_.pause(wait);
        delay = std::min(policy.maxDelayMs, delay * 2);
    }
}

common::Result<QByteArray> DurableFiles::readWithRetry(const QString& path, const RetryPolicy& policy) {
    return retry(policy, [&] { return ops_.readAll(path); });
}

common::Status DurableFiles::writeFileWithRetry(const QString& path, const QByteArray& bytes, const RetryPolicy& policy) {
    // create + write + flush + close is retried as one unit: a retry starts again from an empty file.
    return retry(policy, [&]() -> common::Status {
        common::Result<std::unique_ptr<WritableFile>> f = ops_.createTruncate(path);
        if (!f) return f.error();
        std::unique_ptr<WritableFile> file = std::move(f).value();
        common::Status s = file->write(bytes);
        if (!s) return s;
        s = file->flush();
        if (!s) return s;
        return file->close();
    });
}

common::Status DurableFiles::putAtomically(const QString& tmp, const QString& target, const QByteArray& bytes,
                                           const RetryPolicy& policy) {
    common::Status s = writeFileWithRetry(tmp, bytes, policy);
    if (s) s = retry(policy, [&] { return ops_.replace(tmp, target); });
    if (!s) {
        (void)ops_.remove(tmp);  // best effort; a leftover temp file is harmless and overwritten by the next write
        return s;
    }
    return retry(policy, [&] { return ops_.syncDir(dirOf(target)); });
}

common::Result<QString> DurableFiles::copyAside(const QString& path, const QByteArray& corruptBytes, const RetryPolicy& policy) {
    for (int n = 1; n <= kMaxCorruptAsides; ++n) {
        const QString aside = corruptAsidePath(path, n);
        if (ops_.exists(aside)) {
            common::Result<QByteArray> existing = readWithRetry(aside, policy);
            if (existing && existing.value() == corruptBytes) return aside;  // already kept: a restart loop adds no copies
            continue;
        }
        // Written in place, not via a temp file: a torn aside copy differs from the bytes and the next attempt uses the next N.
        common::Status s = writeFileWithRetry(aside, corruptBytes, policy);
        if (s) s = retry(policy, [&] { return ops_.syncDir(dirOf(aside)); });
        if (!s) {
            (void)ops_.remove(aside);  // best effort: do not leave a partial copy that would push the next attempt to N+1
            return s.error();
        }
        return aside;
    }
    return QString();  // kMaxCorruptAsides distinct corrupt versions already kept: keep no more
}

DurableFiles::Mark DurableFiles::readMark(const QString& path) {
    const QString mark = staleMarkPath(path);
    if (!ops_.exists(mark)) return Mark::None;
    const common::Result<QByteArray> r = ops_.readAll(mark);
    if (!r) return r.error().code == kErrNotFound ? Mark::None : Mark::Unknown;
    return r.value() == kPendingMark ? Mark::Pending : Mark::Stale;
}

common::Status DurableFiles::putMark(const QString& path, Mark mark) {
    const QString p = staleMarkPath(path);
    return putAtomically(tempPath(p), p, mark == Mark::Pending ? kPendingMark : kStaleMark, RetryPolicy::noWait());
}

common::Status DurableFiles::removeMark(const QString& path) {
    const common::Status s = ops_.remove(staleMarkPath(path));
    if (!s && s.error().code != kErrNotFound) return s;
    return ops_.syncDir(dirOf(path));
}

common::Status DurableFiles::removeCopies(const QString& path, bool withMain) {
    QMutexLocker guard(lockFor(path));
    const auto removeAll = [this](const QStringList& paths) -> common::Status {
        for (const QString& p : paths) {
            const common::Status s = ops_.remove(p);
            if (!s && s.error().code != kErrNotFound) return s;
        }
        return common::Status();
    };
    common::Status s = removeAll({tempPath(lastGoodPath(path)), lastGoodPath(path), tempPath(staleMarkPath(path)), staleMarkPath(path)});
    if (s) s = ops_.syncDir(dirOf(path));
    if (!s || !withMain) return s;
    s = removeAll({tempPath(path), path});
    if (s) s = ops_.syncDir(dirOf(path));
    return s;
}

void DurableFiles::settleMark(const QString& path, const QByteArray& mainBytes) {
    const Mark mark = readMark(path);
    if (mark == Mark::None) return;
    const common::Result<QByteArray> lastGood = ops_.readAll(lastGoodPath(path));
    const bool applies = lastGood ? lastGood.value() != mainBytes : lastGood.error().code != kErrNotFound;
    if (!applies) (void)removeMark(path);
    else if (mark == Mark::Pending) (void)putMark(path, Mark::Stale);
}

common::Result<DurableRead> DurableFiles::readDurable(const QString& path, const Validator& validator, const ReadOptions& options) {
    const RetryPolicy policy = sanitized(options.retry);
    QMutexLocker guard(lockFor(path));

    DurableRead out;
    bool sawCorrupt = false;
    bool degraded = false;
    common::Error mainError;

    if (options.mainIssue) options.mainIssue->clear();
    if (options.staleLastGood) *options.staleLastGood = false;
    common::Result<QByteArray> main = readWithRetry(path, policy);
    if (main) {
        const Verdict v = judge(validator, main.value());
        if (v != Verdict::Corrupt) {
            if (v == Verdict::Intact && options.staleLastGood) settleMark(path, main.value());
            out.bytes = std::move(main).value();
            out.source = Copy::Main;
            out.readOnly = v == Verdict::KeepUntouched;
            return out;
        }
        sawCorrupt = true;
        out.mainIssue = QLatin1String(kErrCorrupt);
        if (options.mainIssue) *options.mainIssue = out.mainIssue;
        out.corruptAside = copyAside(path, main.value(), policy).valueOr(QString());
    } else {
        mainError = main.error();
        out.mainIssue = QString::fromStdString(mainError.code);
        if (options.mainIssue) *options.mainIssue = out.mainIssue;
        if (mainError.code != kErrNotFound) {
            // Ruling 4: neither missing nor invalid. Main may hold newer data than last-good: never a silent fallback.
            if (!options.serveDegraded) return mainError;
            degraded = true;
        }
    }

    if (options.staleLastGood && ops_.exists(lastGoodPath(path))) {
        const Mark mark = readMark(path);
        if (mark == Mark::Stale || (mark == Mark::Unknown && degraded)) {
            *options.staleLastGood = true;
            if (degraded) return mainError;
            return common::Error{kErrLastGoodStale, "last-good is marked out of date: " + path.toStdString()};
        }
        // Last-good may be the newest copy or an old one: as if it could not be read itself, so the caller waits and tries again.
        if (mark == Mark::Unknown) return common::Error{kErrTransient, "the mark of last-good cannot be read: " + path.toStdString()};
    }

    common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), policy);
    if (lastGood) {
        const Verdict v = judge(validator, lastGood.value());
        if (v != Verdict::Corrupt) {
            out.bytes = std::move(lastGood).value();
            out.source = Copy::LastGood;
            out.readOnly = v == Verdict::KeepUntouched;
            out.degraded = degraded;
            return out;
        }
        if (!degraded) {
            (void)copyAside(path, lastGood.value(), policy);  // best effort
            sawCorrupt = true;
        }
    } else if (degraded) {
        // fall through: the main file's error is the one to report
    } else if (lastGood.error().code != kErrNotFound) {
        // Main is missing or corrupt, and last-good exists but cannot be read now: neither "neither copy exists" nor "no intact
        // copy". A caller that took it for kErrNotFound would start a first run (config) or open the PIN gate (secrets.json); one
        // that took it for kErrCorrupt would restore an older backup, or declare the PIN store broken, over a good last-good.
        return lastGood.error();
    }

    if (degraded) return mainError;  // no usable last-good: report why main could not be read (not "corrupt": main may be fine)
    if (sawCorrupt)
        return common::Error{kErrCorrupt, "no intact copy of " + path.toStdString() +
                                              (out.corruptAside.isEmpty() ? std::string(" (aside copy failed)")
                                                                          : " (corrupt main kept as " +
                                                                                out.corruptAside.toStdString() + ")")};
    return mainError;  // kErrNotFound: neither copy exists
}

common::Status DurableFiles::refreshLastGood(const QString& path, const QByteArray& mainBytes, const RetryPolicy& policy,
                                             StuckLastGood stuck) {
    const common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), policy);
    if (lastGood && lastGood.value() == mainBytes) return common::Status();
    const bool unreadable = !lastGood && lastGood.error().code != kErrNotFound;
    if (unreadable && stuck == StuckLastGood::LeaveAndMark) return lastGood.error();
    // Skip: the pauses for this file were spent on reading it.
    const RetryPolicy replacePolicy = unreadable && skips(stuck) ? RetryPolicy::noWait() : policy;
    return putAtomically(tempPath(lastGoodPath(path)), lastGoodPath(path), mainBytes, replacePolicy);
}

QString DurableFiles::lastGoodProblem(const QString& path) {
    QMutexLocker guard(lockFor(path));
    const common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), RetryPolicy::noWait());
    if (!lastGood) return lastGood.error().code == kErrNotFound ? QString() : QString::fromStdString(lastGood.error().code);
    return readMark(path) == Mark::None ? QString() : QString::fromLatin1(kErrLastGoodStale);
}

bool DurableFiles::leftTraces(const QString& path) {
    QMutexLocker guard(lockFor(path));
    return ops_.exists(staleMarkPath(path)) || ops_.exists(corruptAsidePath(path, 1));
}

common::Status DurableFiles::writeDurable(const QString& path, const QByteArray& bytes, const Validator& validator,
                                          const std::optional<RetryPolicy>& retryOverride, StuckLastGood stuckLastGood,
                                          QString* lastGoodIssue, QString* markIssue) {
    if (judge(validator, bytes) != Verdict::Intact)
        return common::Status::failure(kErrInvalidPayload, "refusing to write bytes the store's own check rejects: " +
                                                               path.toStdString());
    const RetryPolicy policy = sanitized(retryOverride);
    QMutexLocker guard(lockFor(path));

    common::Result<QByteArray> main = readWithRetry(path, policy);
    bool mainIntact = false;
    if (main) {
        switch (judge(validator, main.value())) {
            case Verdict::KeepUntouched:
                return common::Status::failure(kErrReadOnly, "main file is marked keep-untouched: " + path.toStdString());
            case Verdict::Corrupt: {
                // Never replace a corrupt main before it is kept aside. Last-good stays as it is: it is the newest intact copy.
                common::Result<QString> aside = copyAside(path, main.value(), policy);
                if (!aside) return aside.error();
                break;
            }
            case Verdict::Intact:
                // Same bytes: nothing to write; sync the directory in case an earlier save failed after its rename.
                if (main.value() == bytes) return retry(policy, [&] { return ops_.syncDir(dirOf(path)); });
                mainIntact = true;
                break;
        }
    } else if (main.error().code != kErrNotFound) {
        // Ruling 4: a main file that exists but cannot be read (held by another process, out of memory or handles, device not
        // ready, bad sector ...) may hold newer data than anything we have. It is never replaced; the caller retries later.
        return main.error();
    }

    // The pauses of last-good: a copy that may be passed over gets at most half of what is left of a shared budget, so that main keeps
    // its own retries; one the caller has given up on gets none.
    RetryPolicy lastGoodPolicy = stuckLastGood == StuckLastGood::LeaveAndMark ? RetryPolicy::noWait() : policy;
    PauseBudget share;
    const bool shared = skips(stuckLastGood) && policy.budget;
    if (shared) {
        share.remainingMs = policy.budget->remainingMs / 2;
        policy.budget->remainingMs -= share.remainingMs;
        lastGoodPolicy.budget = &share;
    }
    common::Status lastGoodStatus;
    if (mainIntact) {
        lastGoodStatus = refreshLastGood(path, main.value(), lastGoodPolicy, stuckLastGood);
    } else {
        // Main is missing (first write) or proven corrupt (and kept aside): the copy readers get is last-good. If THAT copy is
        // keep-untouched (a newer version's file), a save would make the next write's last-good refresh overwrite it: refuse, exactly
        // as for a keep-untouched main. If it exists and cannot be read it may be such a copy, or the only intact one.
        common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), lastGoodPolicy);
        if (!lastGood && lastGood.error().code != kErrNotFound) lastGoodStatus = lastGood.error();
        if (lastGood && judge(validator, lastGood.value()) == Verdict::KeepUntouched)
            return common::Status::failure(kErrReadOnly, "last-good copy is marked keep-untouched: " + path.toStdString());
    }
    if (shared) policy.budget->remainingMs += share.remainingMs;
    if (!lastGoodStatus && stuckLastGood == StuckLastGood::Refuse) return lastGoodStatus;
    QString issue = lastGoodStatus ? QString() : QString::fromStdString(lastGoodStatus.error().code);

    // The stale mark: the file comment has the order and why.
    common::Status marked;
    bool markAfterMain = false;
    if (marks(stuckLastGood)) {
        const Mark mark = readMark(path);
        if (!lastGoodStatus) {
            if (mark != Mark::Stale) {
                marked = putMark(path, mainIntact ? Mark::Stale : Mark::Pending);
                markAfterMain = !mainIntact;
            }
        } else if (mark != Mark::None) {
            // Beside an intact main last-good was brought up to date just now. Otherwise it was left as it was: a stale one is still stale.
            if (mainIntact || mark == Mark::Pending) marked = removeMark(path);
            if (!marked || (!mainIntact && mark != Mark::Pending)) issue = QString::fromLatin1(kErrLastGoodStale);
        }
    }
    if (lastGoodIssue) *lastGoodIssue = issue;

    const common::Status written = putAtomically(tempPath(path), path, bytes, policy);
    if (written && markAfterMain) marked = putMark(path, Mark::Stale);
    if (markIssue) *markIssue = marked ? QString() : QString::fromStdString(marked.error().code);
    return written;
}

}  // namespace mithnah::storage
