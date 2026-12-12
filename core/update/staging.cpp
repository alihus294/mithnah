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
    const QList<QByteArray> lines = f.readAll().split('\n');
    if (lines.isEmpty() || lines.at(0).trimmed() != "mithnah-bad-versions 1") return out;
    for (int i = 1; i < lines.size(); ++i) {
        Version v;
        if (parseVersion(lines.at(i).trimmed().toStdString(), &v)) out.push_back(v);
    }
    return out;
}

}  // namespace mithnah::update
