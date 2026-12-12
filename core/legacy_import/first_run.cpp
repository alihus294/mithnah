#include "legacy_import/first_run.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cstring>
#include <memory>

#include "legacy_import/errors.h"
#include "storage/atomic_file.h"

namespace mithnah::legacy_import {

namespace {

/// readAll with the storage module's default transient backoff (through ops.pause, so tests never sleep).
common::Result<QByteArray> readWithRetry(storage::FileOps& ops, const QString& path) {
    const storage::RetryPolicy policy;
    int delay = policy.initialDelayMs;
    common::Result<QByteArray> bytes = ops.readAll(path);
    for (int attempt = 1; !bytes && std::strcmp(bytes.error().code.c_str(), storage::kErrTransient) == 0 && attempt < policy.attempts;
         ++attempt) {
        ops.pause(delay);
        delay = std::min(delay * 2, policy.maxDelayMs);
        bytes = ops.readAll(path);
    }
    return bytes;
}

QString dirOf(const QString& path) {
    const int slash = path.lastIndexOf(QLatin1Char('/'));
    if (slash < 0) return QStringLiteral(".");
    if (slash == 0) return QStringLiteral("/");
    return path.left(slash);
}

common::Status writeAll(storage::FileOps& ops, const QString& path, const QByteArray& bytes) {
    common::Result<std::unique_ptr<storage::WritableFile>> f = ops.createTruncate(path);
    if (!f) return f.error();
    std::unique_ptr<storage::WritableFile> file = std::move(f).value();
    common::Status s = file->write(bytes);
    if (s) s = file->flush();
    if (s) s = file->close();
    return s;
}

}  // namespace

common::Result<FirstRunImport> importOnFirstRun(storage::FileOps& ops, const QString& newConfigPath, const QString& legacyConfigPath,
                                                const MappingContext& ctx) {
    using storage::DurableFiles;
    // Any trace of a new config means the new app has run here: its own recovery (last-good, defaults) applies, never a re-import of
    // stale old settings.
    if (ops.exists(newConfigPath) || ops.exists(DurableFiles::lastGoodPath(newConfigPath))
        || ops.exists(DurableFiles::corruptAsidePath(newConfigPath, 1))) {
        return FirstRunImport{FirstRunOutcome::NewConfigExists, std::nullopt};
    }

    common::Result<QByteArray> bytes = readWithRetry(ops, legacyConfigPath);
    if (!bytes) {
        const std::string& code = bytes.error().code;
        if (code == storage::kErrNotFound) return FirstRunImport{FirstRunOutcome::NoLegacyFile, std::nullopt};
        if (code == storage::kErrTransient) {
            return common::Error{kErrTransient, "legacy config stayed locked after retries: " + bytes.error().message};
        }
        return common::Error{kErrIo, "legacy config unreadable (" + code + "): " + bytes.error().message};
    }
    common::Result<ImportedConfig> imported = importLegacyConfig(bytes.value(), ctx);
    if (!imported) return imported.error();
    return FirstRunImport{FirstRunOutcome::Imported, std::move(imported).value()};
}

common::Result<LegacyPinScrub> removeLegacyPinHash(storage::FileOps& ops, const QString& legacyConfigPath) {
    const common::Result<QByteArray> bytes = readWithRetry(ops, legacyConfigPath);
    if (!bytes) {
        const std::string& code = bytes.error().code;
        if (code == storage::kErrTransient) return common::Error{kErrTransient, "legacy config locked: " + bytes.error().message};
        return common::Error{kErrIo, "legacy config unreadable (" + code + "): " + bytes.error().message};
    }
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(bytes.value(), &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject())
        return common::Error{kErrCorrupt, "legacy config is no longer a JSON object; left untouched"};
    QJsonObject root = doc.object();
    if (!root.contains(QLatin1String("settingsPinHash"))) return LegacyPinScrub::NotPresent;
    root.remove(QLatin1String("settingsPinHash"));
    const QByteArray out = QJsonDocument(root).toJson(QJsonDocument::Indented);

    // temp -> flush -> close -> atomic replace -> directory sync; the temp is removed on any failure.
    const QString tmp = legacyConfigPath + QStringLiteral(".mithnah-tmp");
    const storage::RetryPolicy policy;
    int delay = policy.initialDelayMs;
    common::Status s;
    for (int attempt = 1;; ++attempt) {
        s = writeAll(ops, tmp, out);
        if (s) s = ops.replace(tmp, legacyConfigPath);
        if (s || s.error().code != storage::kErrTransient || attempt >= policy.attempts) break;
        ops.pause(delay);
        delay = std::min(delay * 2, policy.maxDelayMs);
    }
    if (!s) {
        (void)ops.remove(tmp);
        const bool locked = s.error().code == storage::kErrTransient;
        return common::Error{locked ? kErrTransient : kErrIo, "legacy config rewrite failed: " + s.error().message};
    }
    (void)ops.syncDir(dirOf(legacyConfigPath));  // the rename is atomic either way; durability of the removal is best effort
    return LegacyPinScrub::Removed;
}

}  // namespace mithnah::legacy_import
