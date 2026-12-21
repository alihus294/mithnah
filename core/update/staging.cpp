#include "update/staging.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QThread>

#include <algorithm>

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

namespace {

/// The folders under staging.tmp\ and staging.tmp\ itself, inner ones first: the names of the files in them reach the disk.
common::Status syncFolders(const QString& tmp, const Manifest& m, storage::FileOps& files) {
    QStringList dirs{tmp + QLatin1Char('/') + QLatin1String(kStagedFilesDir), tmp};
    for (const ManifestFile& f : m.files) {
        if (f.source != FileSource::Package) continue;
        for (int slash = f.path.lastIndexOf(QLatin1Char('/')); slash > 0; slash = f.path.lastIndexOf(QLatin1Char('/'), slash - 1))
            dirs << dirs.first() + QLatin1Char('/') + f.path.left(slash);
    }
    dirs.removeDuplicates();
    std::sort(dirs.begin(), dirs.end(), [](const QString& a, const QString& b) { return a.size() > b.size(); });
    for (const QString& d : dirs)
        if (common::Status s = files.syncDir(d); !s) return s;
    return common::Status::success();
}

common::Status writeDescriptor(const QString& path, const QByteArray& text, storage::FileOps& files) {
    auto f = files.createTruncate(path);
    if (!f) return f.error();
    common::Status s = f.value()->write(text);
    if (s) s = f.value()->flush();
    if (s) s = f.value()->close();
    return s;
}

}  // namespace

common::Result<void> clearStaging(const QString& updateDir) {
    const QDir dir(updateDir);
    if (!removeDir(dir.filePath(QLatin1String(kStagingTmpDir)))) return io("cannot remove staging.tmp");
    if (!removeDir(dir.filePath(QLatin1String(kStagingDir)))) return io("cannot remove staging");
    return {};
}

common::Result<StagedUpdate> stagePackage(const QString& mupPath, const VerifyContext& ctx, const QString& updateDir, storage::FileOps& files,
                                          const std::optional<Version>& expected) {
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
    auto verified = verifyAndExtract(mupPath, full, filesDir, files);
    if (!verified) {
        removeDir(tmp);
        return verified.error();
    }
    const Manifest& m = verified.value().manifest;
    if (expected && compareVersions(m.version, *expected) != 0) {
        removeDir(tmp);
        return common::Error{errors::kNotConfirmed, "package is " + versionToString(m.version) + ", confirmed was " + versionToString(*expected)};
    }
    // Everything is on the disk before staging\ exists under its name (ruling 99). Otherwise a power cut soon afterwards can leave a staging\ that
    // looks complete and holds zeros.
    common::Status durable = writeDescriptor(tmp + QLatin1Char('/') + QLatin1String(kStagingDescriptor), renderStagingDescriptor(m), files);
    if (durable) durable = syncFolders(tmp, m, files);
    if (!durable) {
        removeDir(tmp);
        return io("cannot write staging.tmp to the disk: " + durable.error().message);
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
    (void)files.syncDir(dir.absolutePath());  // if the rename does not survive a power cut, nothing is staged: the app stages again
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

StagedCheck checkStaged(const QString& mupPath, const VerifyContext& ctx, const QString& updateDir) {
    StagedCheck out;
    VerifyContext full = ctx;
    for (const Version& v : readBadVersions(updateDir)) full.badVersions.push_back(v);
    const auto verified = verifyManifestOnly(mupPath, full);
    if (!verified) {
        out.why = "package " + verified.error().code;
        return out;
    }
    const Manifest& m = verified.value().manifest;
    const QDir staged(QDir(updateDir).filePath(QLatin1String(kStagingDir)));
    QFile descriptor(staged.filePath(QLatin1String(kStagingDescriptor)));
    const QByteArray want = renderStagingDescriptor(m);
    if (!descriptor.open(QIODevice::ReadOnly) || descriptor.read(want.size() + 1) != want) {
        out.why = "descriptor";
        return out;
    }
    // staging\ itself: the descriptor and files\, nothing else
    const QStringList top = staged.entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const QString& name : top) {
        if (name == QLatin1String(kStagingDescriptor) || name == QLatin1String(kStagedFilesDir)) continue;
        out.why = "files";
        return out;
    }
    // files\: exactly the manifest's "package" files
    const QString filesDir = staged.filePath(QLatin1String(kStagedFilesDir));
    QStringList wanted;
    for (const ManifestFile& f : m.files)
        if (f.source == FileSource::Package) wanted << f.path;
    QStringList found;
    QDirIterator it(filesDir, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) found << QDir(filesDir).relativeFilePath(it.next());
    wanted.sort();
    found.sort();
    if (found != wanted) {
        out.why = "files";
        return out;
    }
    for (const ManifestFile& f : m.files) {
        if (f.source != FileSource::Package) continue;
        if (ctx.cancel && ctx.cancel->load()) {
            out.why = "cancelled";
            return out;
        }
        const auto d = digestFile(filesDir + QLatin1Char('/') + f.path, ctx.cancel);
        if (!d || d.value().size != f.size || !equalDigests(d.value().sha512, f.sha512)) {
            out.why = "hash " + f.path.toStdString();
            return out;
        }
    }
    out.intact = true;
    return out;
}

common::Result<std::optional<StagedUpdate>> readStagedFor(const QString& updateDir, const Version& installed, std::string* refused) {
    auto staged = readStaged(updateDir);
    if (!staged.ok() || !staged.value()) return staged;
    const Version& v = staged.value()->version;
    const char* why = nullptr;
    if (compareVersions(v, installed) <= 0) why = "not_newer";
    for (const Version& bad : readBadVersions(updateDir))
        if (!why && compareVersions(v, bad) == 0) why = "bad_version";
    if (!why) return staged;
    if (refused) *refused = why;
    return std::optional<StagedUpdate>{};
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
