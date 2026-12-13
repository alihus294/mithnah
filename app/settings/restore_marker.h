// The restore marker (phase 7 ruling 110). A backup restore writes three files (the own items, the favourites, the settings) and no
// power-cut-proof journal covers the three together. So the restore writes this small file BEFORE its first write and removes it AFTER its
// last; the marker found when the app starts means the last restore was cut off: the wall says so, and running the restore again completes
// it (the backup file itself is never touched).
//
// The file is `<data dir>/restore-incomplete.marker`. It is also left in place when a restore failed and the earlier writes could not be put
// back, or when the removal after the last write failed: the safe side is one more "run it again", never a silent half-state.
//
// For the wall (owner of the notice line: app/integration, owner of the wall's text: app/wall): at start, and again when the settings screen
// closes, ask restoreMarkerPresent(dataDir) and show restoreIncompleteNotice() as a notice line while it is true.
//
// Every file call goes through storage::FileOps (ruling 119), so a test can cut the power after any step.
#pragma once

#include <QByteArray>
#include <QString>

#include "common/result.h"
#include "storage/file_ops.h"

namespace mithnah::settings {

/// Where the marker lives.
QString restoreMarkerPath(const QString& dataDir);
/// True when the last restore did not finish (the marker file exists). The overload without `ops` looks at the real file system.
bool restoreMarkerPresent(storage::FileOps& ops, const QString& dataDir);
bool restoreMarkerPresent(const QString& dataDir);
/// The short Arabic sentence for the wall: the restore did not finish, run it again from the settings.
QString restoreIncompleteNotice();

/// Writes the marker durably. Fails when it cannot: the restore must not start then.
common::Status writeRestoreMarker(storage::FileOps& ops, const QString& dataDir);
/// Removes the marker; false when it is still there afterwards (then the wall keeps asking for a second run, which is safe).
bool removeRestoreMarker(storage::FileOps& ops, const QString& dataDir);

/// Replaces `path` with `bytes` the atomic, synced way (ruling 119): a temp file beside it is written, flushed and closed, renamed over
/// `path`, and the folder is synced. On any failure the old `path` is untouched (the temp file is removed, best effort) and the status
/// carries the failing step's error. One try, no retry: the person sees the error and tries again.
common::Status writeFileAtomically(storage::FileOps& ops, const QString& path, const QByteArray& bytes);

}  // namespace mithnah::settings
