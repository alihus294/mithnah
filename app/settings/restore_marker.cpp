#include "settings/restore_marker.h"

#include <QFileInfo>

#include "settings/settings_model.h"
#include "settings/strings_ar.h"

namespace mithnah::settings {

QString restoreMarkerPath(const QString& dataDir) { return dataDir + QStringLiteral("/restore-incomplete.marker"); }

bool restoreMarkerPresent(storage::FileOps& ops, const QString& dataDir) { return ops.exists(restoreMarkerPath(dataDir)); }
bool restoreMarkerPresent(const QString& dataDir) { return restoreMarkerPresent(storage::platformFileOps(), dataDir); }

QString restoreIncompleteNotice() { return str(Str::RestoreIncomplete); }

common::Status writeFileAtomically(storage::FileOps& ops, const QString& path, const QByteArray& bytes) {
    const QString tmp = path + QStringLiteral(".tmp");
    auto step = [&](const common::Status& s) {
        if (!s.ok()) ops.remove(tmp);   // best effort: the old file is what counts
        return s;
    };
    auto file = ops.createTruncate(tmp);
    if (!file.ok()) return common::Status::failure(file.error().code, file.error().message);
    auto& f = *file.value();
    if (const common::Status s = step(f.write(bytes)); !s.ok()) return s;
    if (const common::Status s = step(f.flush()); !s.ok()) return s;
    if (const common::Status s = step(f.close()); !s.ok()) return s;
    if (const common::Status s = step(ops.replace(tmp, path)); !s.ok()) return s;
    const QString dir = QFileInfo(path).absolutePath();
    return ops.syncDir(dir);   // the rename is in; a failed directory sync is reported, the new file is already in place
}

common::Status writeRestoreMarker(storage::FileOps& ops, const QString& dataDir) {
    const common::Status s = writeFileAtomically(ops, restoreMarkerPath(dataDir), QByteArray("restore-incomplete\n"));
    if (!s.ok() && !restoreMarkerPresent(ops, dataDir)) return common::Status::failure(codes::kImportMarker, "cannot write the restore marker");
    return common::Status();   // a failed folder sync after the rename: the marker is there, which is all that matters
}

bool removeRestoreMarker(storage::FileOps& ops, const QString& dataDir) {
    const QString path = restoreMarkerPath(dataDir);
    if (!ops.exists(path)) return true;
    ops.remove(path);
    return !ops.exists(path);
}

}  // namespace mithnah::settings
