#include "settings/restore_marker.h"

#include "library/atomic_write.h"
#include "settings/settings_model.h"
#include "settings/strings_ar.h"

namespace mithnah::settings {

QString restoreMarkerPath(const QString& dataDir) { return dataDir + QStringLiteral("/restore-incomplete.marker"); }

bool restoreMarkerPresent(storage::FileOps& ops, const QString& dataDir) { return ops.exists(restoreMarkerPath(dataDir)); }
bool restoreMarkerPresent(const QString& dataDir) { return restoreMarkerPresent(storage::platformFileOps(), dataDir); }

QString restoreIncompleteNotice() { return str(Str::RestoreIncomplete); }

common::Status writeRestoreMarker(storage::FileOps& ops, const QString& dataDir) {
    if (!library::writeFileAtomically(ops, restoreMarkerPath(dataDir), QByteArray("restore-incomplete\n")).ok())
        return common::Status::failure(codes::kImportMarker, "cannot write the restore marker");
    return common::Status();
}

bool removeRestoreMarker(storage::FileOps& ops, const QString& dataDir) {
    const QString path = restoreMarkerPath(dataDir);
    if (!ops.exists(path)) return true;
    ops.remove(path);
    ops.syncDir(dataDir);   // best effort: so a cut soon after does not bring the marker back
    return !ops.exists(path);
}

}  // namespace mithnah::settings
