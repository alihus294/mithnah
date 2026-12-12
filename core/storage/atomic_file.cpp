#include "atomic_file.h"

#include <QDir>
#include <QFileInfo>
#include <QMutexLocker>

#include <algorithm>
#include <utility>

namespace mithnah::storage {

namespace {

Verdict judge(const Validator& v, const QByteArray& bytes) { return v ? v(bytes) : Verdict::Intact; }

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

common::Result<DurableRead> DurableFiles::readDurable(const QString& path, const Validator& validator, const ReadOptions& options) {
    const RetryPolicy policy = sanitized(options.retry);
    QMutexLocker guard(lockFor(path));

    DurableRead out;
    bool sawCorrupt = false;
    bool degraded = false;
    common::Error mainError;

    if (options.mainIssue) options.mainIssue->clear();
    common::Result<QByteArray> main = readWithRetry(path, policy);
    if (main) {
        const Verdict v = judge(validator, main.value());
        if (v != Verdict::Corrupt) {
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
        if (!degraded) sawCorrupt = true;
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

common::Status DurableFiles::writeDurable(const QString& path, const QByteArray& bytes, const Validator& validator,
                                          const std::optional<RetryPolicy>& retryOverride, UnreadableLastGood unreadableLastGood) {
    const auto leave = [unreadableLastGood](const common::Result<QByteArray>& lastGood) {
        return !lastGood && lastGood.error().code != kErrNotFound && unreadableLastGood == UnreadableLastGood::Leave;
    };
    if (judge(validator, bytes) != Verdict::Intact)
        return common::Status::failure(kErrInvalidPayload, "refusing to write bytes the store's own check rejects: " +
                                                               path.toStdString());
    const RetryPolicy policy = sanitized(retryOverride);
    // A copy the caller has given up on is not worth the pauses of a save: they are for the main file.
    const RetryPolicy lastGoodPolicy = unreadableLastGood == UnreadableLastGood::Leave ? RetryPolicy::noWait() : policy;
    QMutexLocker guard(lockFor(path));

    common::Result<QByteArray> main = readWithRetry(path, policy);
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
            case Verdict::Intact: {
                // Same bytes: nothing to write; sync the directory in case an earlier save failed after its rename.
                if (main.value() == bytes) return retry(policy, [&] { return ops_.syncDir(dirOf(path)); });
                common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), lastGoodPolicy);
                if (!leave(lastGood) && (!lastGood || lastGood.value() != main.value())) {
                    common::Status s = putAtomically(tempPath(lastGoodPath(path)), lastGoodPath(path), main.value(), policy);
                    if (!s) return s;
                }
                break;
            }
        }
    } else if (main.error().code != kErrNotFound) {
        // Ruling 4: a main file that exists but cannot be read (held by another process, out of memory or handles, device not
        // ready, bad sector ...) may hold newer data than anything we have. It is never replaced; the caller retries later.
        return main.error();
    }
    // Here main is missing (first write) or proven corrupt (and kept aside).

    if (!main || judge(validator, main.value()) != Verdict::Intact) {
        // The main file is not the copy readers get: last-good is. If THAT copy is keep-untouched (a newer version's file), a
        // save would make the next write's last-good refresh overwrite it: refuse, exactly as for a keep-untouched main.
        common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path), lastGoodPolicy);
        // It exists and cannot be read: it may be such a copy, or the only intact one. Refuse, the caller tries again later.
        if (!lastGood && lastGood.error().code != kErrNotFound && !leave(lastGood)) return lastGood.error();
        if (lastGood && judge(validator, lastGood.value()) == Verdict::KeepUntouched)
            return common::Status::failure(kErrReadOnly, "last-good copy is marked keep-untouched: " + path.toStdString());
    }

    return putAtomically(tempPath(path), path, bytes, policy);
}

}  // namespace mithnah::storage
