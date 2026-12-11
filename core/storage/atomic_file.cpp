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

DurableFiles::DurableFiles(FileOps& ops, RetryPolicy retry) : ops_(ops), retry_(retry) {
    retry_.attempts = std::max(1, retry_.attempts);
    retry_.initialDelayMs = std::max(0, retry_.initialDelayMs);
    retry_.maxDelayMs = std::max(retry_.initialDelayMs, retry_.maxDelayMs);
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
auto DurableFiles::retry(F&& step) -> decltype(step()) {
    int delay = retry_.initialDelayMs;
    for (int attempt = 1;; ++attempt) {
        auto r = step();
        if (r.ok() || !isTransient(r.error()) || attempt >= retry_.attempts) return r;
        ops_.pause(delay);
        delay = std::min(retry_.maxDelayMs, delay * 2);
    }
}

common::Result<QByteArray> DurableFiles::readWithRetry(const QString& path) {
    return retry([&] { return ops_.readAll(path); });
}

common::Status DurableFiles::writeFileWithRetry(const QString& path, const QByteArray& bytes) {
    // create + write + flush + close is retried as one unit: a retry starts again from an empty file.
    return retry([&]() -> common::Status {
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

common::Status DurableFiles::replaceWithRetry(const QString& from, const QString& to) {
    return retry([&] { return ops_.replace(from, to); });
}

common::Status DurableFiles::putAtomically(const QString& tmp, const QString& target, const QByteArray& bytes) {
    common::Status s = writeFileWithRetry(tmp, bytes);
    if (s) s = replaceWithRetry(tmp, target);
    if (!s) {
        (void)ops_.remove(tmp);  // best effort; a leftover temp file is harmless and overwritten by the next write
        return s;
    }
    return retry([&] { return ops_.syncDir(dirOf(target)); });
}

common::Result<QString> DurableFiles::copyAside(const QString& path, const QByteArray& corruptBytes) {
    for (int n = 1; n <= kMaxCorruptAsides; ++n) {
        const QString aside = corruptAsidePath(path, n);
        if (ops_.exists(aside)) {
            common::Result<QByteArray> existing = readWithRetry(aside);
            if (existing && existing.value() == corruptBytes) return aside;  // already kept: a restart loop adds no copies
            continue;
        }
        // Written in place, not via a temp file: a torn aside copy differs from the bytes and the next attempt uses the next N.
        common::Status s = writeFileWithRetry(aside, corruptBytes);
        if (s) s = retry([&] { return ops_.syncDir(dirOf(aside)); });
        if (!s) {
            (void)ops_.remove(aside);  // best effort: do not leave a partial copy that would push the next attempt to N+1
            return s.error();
        }
        return aside;
    }
    return QString();  // kMaxCorruptAsides distinct corrupt versions already kept: keep no more
}

common::Result<DurableRead> DurableFiles::readDurable(const QString& path, const Validator& validator) {
    QMutexLocker guard(lockFor(path));

    DurableRead out;
    bool sawCorrupt = false;
    common::Error mainError;

    common::Result<QByteArray> main = readWithRetry(path);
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
        out.corruptAside = copyAside(path, main.value()).valueOr(QString());
    } else {
        if (isTransient(main.error())) return main.error();
        mainError = main.error();
        out.mainIssue = QString::fromStdString(mainError.code);
    }

    common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path));
    if (lastGood) {
        const Verdict v = judge(validator, lastGood.value());
        if (v != Verdict::Corrupt) {
            out.bytes = std::move(lastGood).value();
            out.source = Copy::LastGood;
            out.readOnly = v == Verdict::KeepUntouched;
            return out;
        }
        sawCorrupt = true;
    } else if (isTransient(lastGood.error())) {
        return lastGood.error();
    } else if (lastGood.error().code != kErrNotFound && mainError.code.empty()) {
        mainError = lastGood.error();
    }

    if (sawCorrupt)
        return common::Error{kErrCorrupt, "no intact copy of " + path.toStdString() +
                                              (out.corruptAside.isEmpty() ? std::string(" (aside copy failed)")
                                                                          : " (corrupt main kept as " +
                                                                                out.corruptAside.toStdString() + ")")};
    return mainError;  // kErrNotFound when neither copy exists, else the main file's (or last-good's) I/O error
}

common::Status DurableFiles::writeDurable(const QString& path, const QByteArray& bytes, const Validator& validator) {
    if (judge(validator, bytes) != Verdict::Intact)
        return common::Status::failure(kErrInvalidPayload, "refusing to write bytes the store's own check rejects: " +
                                                               path.toStdString());
    QMutexLocker guard(lockFor(path));

    common::Result<QByteArray> main = readWithRetry(path);
    if (main) {
        switch (judge(validator, main.value())) {
            case Verdict::KeepUntouched:
                return common::Status::failure(kErrReadOnly, "main file is marked keep-untouched: " + path.toStdString());
            case Verdict::Corrupt: {
                // Never replace a corrupt main before it is kept aside. Last-good stays as it is: it is the newest intact copy.
                common::Result<QString> aside = copyAside(path, main.value());
                if (!aside) return aside.error();
                break;
            }
            case Verdict::Intact: {
                // Same bytes: nothing to write; sync the directory in case an earlier save failed after its rename.
                if (main.value() == bytes) return retry([&] { return ops_.syncDir(dirOf(path)); });
                common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path));
                if (!lastGood || lastGood.value() != main.value()) {
                    common::Status s = putAtomically(tempPath(lastGoodPath(path)), lastGoodPath(path), main.value());
                    if (!s) return s;
                }
                break;
            }
        }
    } else if (isTransient(main.error())) {
        return main.error();  // the main file is held by someone else; replacing it now would very likely fail the same way
    }
    // Not found: first write. Other read errors: the main file is unreadable and replacing it is the repair.

    if (!main || judge(validator, main.value()) != Verdict::Intact) {
        // The main file is not the copy readers get: last-good is. If THAT copy is keep-untouched (a newer version's file), a
        // save would make the next write's last-good refresh overwrite it: refuse, exactly as for a keep-untouched main.
        common::Result<QByteArray> lastGood = readWithRetry(lastGoodPath(path));
        if (!lastGood && isTransient(lastGood.error())) return lastGood.error();
        if (lastGood && judge(validator, lastGood.value()) == Verdict::KeepUntouched)
            return common::Status::failure(kErrReadOnly, "last-good copy is marked keep-untouched: " + path.toStdString());
    }

    return putAtomically(tempPath(path), path, bytes);
}

}  // namespace mithnah::storage
