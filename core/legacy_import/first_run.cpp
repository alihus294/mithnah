#include "legacy_import/first_run.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QRegularExpression>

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

/// `<ms>` of Date.now() in `<config>.corrupt-<ms>.bak` (old src/main/prayer-times/config.js load()).
bool isCorruptCopyName(const QString& name, const QString& configName) {
    const QString prefix = configName + QStringLiteral(".corrupt-");
    const QString suffix = QStringLiteral(".bak");
    if (!name.startsWith(prefix) || !name.endsWith(suffix) || name.size() <= prefix.size() + suffix.size()) return false;
    for (int i = prefix.size(); i < name.size() - suffix.size(); ++i) {
        if (name.at(i) < QLatin1Char('0') || name.at(i) > QLatin1Char('9')) return false;
    }
    return true;
}

/// `<config>.${process.pid}.${crypto.randomBytes(6).toString('hex')}.tmp` (old src/main/prayer-times/config.js).
bool isTempName(const QString& name, const QString& configName) {
    if (!name.startsWith(configName)) return false;  // compared as text: the config's own name is no pattern
    static const QRegularExpression rest(QStringLiteral("\\A\\.[0-9]{1,10}\\.[0-9a-f]{12}\\.tmp\\z"));
    return rest.match(name.mid(configName.size())).hasMatch();
}

QString nameOf(const QString& path) { return path.mid(path.lastIndexOf(QLatin1Char('/')) + 1); }

/// The regular files next to the old config; a missing folder is an empty list.
common::Result<QStringList> filesNextTo(storage::FileOps& ops, const QString& legacyConfigPath) {
    common::Result<QStringList> names = ops.listFiles(dirOf(legacyConfigPath));
    if (names) return names;
    const std::string& code = names.error().code;
    if (code == storage::kErrNotFound) return QStringList();
    return common::Error{code == storage::kErrTransient ? kErrTransient : kErrIo, "legacy folder not listed: " + names.error().message};
}

/// The copies are files that did not parse, so this looks at the text. Latin-1 keeps every byte as one character.
bool mayHoldPinHash(const QByteArray& bytes) {
    const QString text = QString::fromLatin1(bytes.constData(), bytes.size());  // with the size: a torn file can hold NUL bytes
    static const QRegularExpression field(QStringLiteral("settingsPinHash[^0-9A-Fa-f]{0,8}[0-9A-Fa-f]{4,}"));
    static const QRegularExpression shape(QStringLiteral("[0-9A-Fa-f]{16,64}\\$[0-9A-Fa-f]{16,}"));
    return field.match(text).hasMatch() || shape.match(text).hasMatch();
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

common::Result<LegacyCorruptCopies> removeLegacyCorruptCopies(storage::FileOps& ops, const QString& legacyConfigPath) {
    const QString dir = dirOf(legacyConfigPath);
    const QString configName = nameOf(legacyConfigPath);
    LegacyCorruptCopies result;
    const common::Result<QStringList> names = filesNextTo(ops, legacyConfigPath);
    if (!names) return names.error();
    for (const QString& name : names.value()) {
        if (!isCorruptCopyName(name, configName)) continue;
        const QString path = dir + QLatin1Char('/') + name;
        const common::Result<QByteArray> bytes = readWithRetry(ops, path);
        if (!bytes) {
            ++result.failed;
        } else if (!mayHoldPinHash(bytes.value())) {
            ++result.kept;
        } else if (ops.remove(path)) {
            ++result.removed;
        } else {
            ++result.failed;
        }
    }
    if (result.removed > 0) (void)ops.syncDir(dir);
    return result;
}

common::Result<LegacyTempFiles> removeLegacyTempFiles(storage::FileOps& ops, const QString& legacyConfigPath) {
    const QString dir = dirOf(legacyConfigPath);
    const QString configName = nameOf(legacyConfigPath);
    LegacyTempFiles result;
    const common::Result<QStringList> names = filesNextTo(ops, legacyConfigPath);
    if (!names) return names.error();
    for (const QString& name : names.value()) {
        if (!isTempName(name, configName)) continue;
        if (ops.remove(dir + QLatin1Char('/') + name)) ++result.removed;
        else ++result.failed;
    }
    if (result.removed > 0) (void)ops.syncDir(dir);
    return result;
}

}  // namespace mithnah::legacy_import
