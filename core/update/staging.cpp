#include "update/staging.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#include "update/update_errors.h"

namespace mithnah::update {
namespace {

common::Error io(const std::string& why) { return common::Error{errors::kIo, why}; }

bool removeDir(const QString& path) { return !QFileInfo::exists(path) || QDir(path).removeRecursively(); }

/// Windows: an antivirus scanning the fresh .exe/.dll files holds them open for a moment, which makes deleting or renaming their
/// directory fail. 5 tries, 750 ms of pauses at most (same shape as storage::RetryPolicy); staging runs on the update worker thread.
template <typename F>
bool withRetry(F&& step) {
    int delay = 50;
    for (int attempt = 1;; ++attempt) {
        if (step()) return true;
        if (attempt == 5) return false;
        QThread::msleep(static_cast<unsigned long>(delay));
        delay *= 2;
    }
}

}  // namespace

QByteArray renderStagingDescriptor(const Manifest& m) {
    QByteArray out;
    out += "mithnah-staging 1\n";
    out += "version " + QByteArray::fromStdString(versionToString(m.version)) + "\n";
    if (m.baseVersion) out += "base " + QByteArray::fromStdString(versionToString(*m.baseVersion)) + "\n";
    for (const ManifestFile& f : m.files) out += "file " + f.sha512.toHex() + " " + QByteArray::number(f.size) + " " + f.path.toUtf8() + "\n";
    return out;
}

common::Result<void> clearStaging(const QString& updateDir) {
    const QDir dir(updateDir);
    if (!removeDir(dir.filePath(QLatin1String(kStagingTmpDir)))) return io("cannot remove staging.tmp");
    if (!removeDir(dir.filePath(QLatin1String(kStagingDir)))) return io("cannot remove staging");
    return {};
}

common::Result<StagedUpdate> stagePackage(const QString& mupPath, const VerifyContext& ctx, const QString& updateDir) {
    if (!QDir().mkpath(updateDir)) return io("cannot create update directory");
    const QDir dir(updateDir);
    const QString tmp = dir.filePath(QLatin1String(kStagingTmpDir));
    const QString finalDir = dir.filePath(QLatin1String(kStagingDir));
    if (!removeDir(tmp)) return io("cannot remove a leftover staging.tmp");
    const QString filesDir = tmp + QLatin1Char('/') + QLatin1String(kStagedFilesDir);
    if (!QDir().mkpath(filesDir)) return io("cannot create staging.tmp");

    // README section 7: never stage a version in bad-versions.txt. Read here too, so it holds even if the caller forgot.
    VerifyContext full = ctx;
    for (const Version& v : readBadVersions(updateDir)) full.badVersions.push_back(v);
    auto verified = verifyAndExtract(mupPath, full, filesDir);
    if (!verified) {
        removeDir(tmp);
        return verified.error();
    }
    const Manifest& m = verified.value().manifest;
    {
        QFile f(tmp + QLatin1Char('/') + QLatin1String(kStagingDescriptor));
        const QByteArray text = renderStagingDescriptor(m);
        if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly) || f.write(text) != text.size() || !f.flush()) {
            f.close();
            removeDir(tmp);
            return io("cannot write staging.txt");
        }
    }
    // README section 3: delete staging\ first, then rename staging.tmp\ onto it.
    if (!withRetry([&] { return removeDir(finalDir); })) {
        removeDir(tmp);
        return io("cannot remove the previous staged update");
    }
    if (!withRetry([&] { return QDir().rename(tmp, finalDir); })) {
        removeDir(tmp);
        return io("cannot rename staging.tmp to staging");
    }
    return StagedUpdate{m.version, QFileInfo(finalDir).absoluteFilePath()};
}

common::Result<std::optional<StagedUpdate>> readStaged(const QString& updateDir) {
    const QString staged = QDir(updateDir).filePath(QLatin1String(kStagingDir));
    if (!QFileInfo(staged).isDir()) return std::optional<StagedUpdate>{};
    QFile f(staged + QLatin1Char('/') + QLatin1String(kStagingDescriptor));
    if (!f.open(QIODevice::ReadOnly)) return io("staging without staging.txt");
    const QByteArray head = f.read(256);
    const QList<QByteArray> lines = head.split('\n');
    Version v;
    if (lines.size() < 2 || lines.at(0).trimmed() != "mithnah-staging 1" || !lines.at(1).startsWith("version ") ||
        !parseVersion(lines.at(1).mid(8).trimmed().toStdString(), &v)) {
        return io("malformed staging.txt");
    }
    return std::optional<StagedUpdate>{StagedUpdate{v, QFileInfo(staged).absoluteFilePath()}};
}

std::vector<Version> readBadVersions(const QString& updateDir) {
    std::vector<Version> out;
    QFile f(QDir(updateDir).filePath(QLatin1String(kBadVersionsFile)));
    if (f.size() > 64 * 1024 || !f.open(QIODevice::ReadOnly)) return out;
    for (const QByteArray& line : f.readAll().split('\n')) {
        Version v;
        if (parseVersion(line.trimmed().toStdString(), &v)) out.push_back(v);
    }
    return out;
}

std::optional<ApplyResult> readApplyResult(const QString& updateDir) {
    QFile f(QDir(updateDir).filePath(QLatin1String(kLastResultFile)));
    if (!f.open(QIODevice::ReadOnly)) return std::nullopt;
    QList<QByteArray> lines = f.read(4096).split('\n');
    for (QByteArray& line : lines) line = line.trimmed();
    if (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    auto value = [&lines](int i, const char* key) {
        const QByteArray prefix = QByteArray(key) + ' ';
        return lines.at(i).startsWith(prefix) ? QString::fromLatin1(lines.at(i).mid(prefix.size())) : QString();
    };
    if (lines.size() < 4 || lines.size() > 5 || lines.at(0) != "mithnah-update-result 1") return std::nullopt;
    static const struct {
        const char* name;
        ApplyResult::Kind kind;
    } kKinds[] = {{"confirmed", ApplyResult::Kind::Confirmed},
                  {"rolled-back", ApplyResult::Kind::RolledBack},
                  {"rejected", ApplyResult::Kind::Rejected},
                  {"base-mismatch", ApplyResult::Kind::BaseMismatch},
                  {"postponed", ApplyResult::Kind::Postponed}};
    ApplyResult r;
    r.version = value(2, "version");
    r.reason = value(3, "reason");
    if (r.version.isEmpty() || r.reason.isEmpty()) return std::nullopt;
    if (lines.size() == 5) {
        bool ok = false;
        r.count = value(4, "count").toInt(&ok);
        if (!ok || r.count < 0) return std::nullopt;
    }
    const QString kind = value(1, "result");
    for (const auto& k : kKinds) {
        if (kind != QLatin1String(k.name)) continue;
        r.kind = k.kind;
        return r;
    }
    return std::nullopt;
}

}  // namespace mithnah::update
