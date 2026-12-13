// The atomic, synced file write of the app's own modules (phase 7 ruling 119): the settings' logo and backup export, the library's export of its
// own items, and the restore marker all write the same way, through storage::FileOps, so a test can fail or cut any step and the person never
// finds a half file.
#pragma once

#include <QByteArray>
#include <QString>

#include "common/result.h"
#include "storage/file_ops.h"

namespace mithnah::library {

/// Replaces `path` with `bytes`: a temp file beside it is written, flushed and closed, renamed over `path`, and the folder is synced. On a
/// failure of any of those steps the old `path` is untouched (the temp file is removed, best effort) and the status carries that step's
/// error. A failure of the last step (the folder sync) is NOT reported: the new file is already in place and readable, and Windows ignores
/// that step anyway (storage ruling 5). One try, no retry: the person sees the error and tries again.
common::Status writeFileAtomically(storage::FileOps& ops, const QString& path, const QByteArray& bytes);

}  // namespace mithnah::library
