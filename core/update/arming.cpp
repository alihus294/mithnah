#include "update/arming.h"

#include <QDir>
#include <QFile>
#include <QSaveFile>

#include "update/staging.h"
#include "update/update_errors.h"

namespace mithnah::update {
namespace {

QString markerPath(const QString& updateDir) { return QDir(updateDir).filePath(QLatin1String(kArmedFile)); }

}  // namespace

QByteArray renderArmedMarker(const std::string& version, common::UtcMs utc, std::int64_t uptimeMs) {
    return "mithnah-armed 1\nversion " + QByteArray::fromStdString(version) + "\nutc_ms " + QByteArray::number(static_cast<qlonglong>(utc.ms)) +
           "\nuptime_ms " + QByteArray::number(static_cast<qlonglong>(uptimeMs)) + "\n";
}

common::Result<void> armStagedUpdate(const QString& updateDir, const common::Clock& osClock, std::int64_t uptimeMs,
                                     const std::optional<Version>& installed) {
    // An older marker never survives a failed call.
    if (auto removed = disarmStagedUpdate(updateDir); !removed) return removed;
    const auto staged = installed ? readStagedFor(updateDir, *installed) : readStaged(updateDir);
    if (!staged) return staged.error();
    if (!staged.value()) return common::Error{errors::kNoPackage, "nothing is staged"};
    QSaveFile f(markerPath(updateDir));
    const QByteArray text = renderArmedMarker(versionToString(staged.value()->version), osClock.nowUtc(), uptimeMs);
    if (!f.open(QIODevice::WriteOnly) || f.write(text) != text.size() || !f.commit())
        return common::Error{errors::kIo, "cannot write the armed marker: " + f.errorString().toStdString()};
    return {};
}

common::Result<void> disarmStagedUpdate(const QString& updateDir) {
    const QString path = markerPath(updateDir);
    if (QFile::exists(path) && !QFile::remove(path)) return common::Error{errors::kIo, "cannot delete the armed marker"};
    return {};
}

}  // namespace mithnah::update
