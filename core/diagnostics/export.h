// Diagnostics export (work order 3D, DIRECTOR-VERDICT "save diagnostics to USB exports logs and config without secrets. No telemetry").
//
// The result is one plain folder on the destination (a USB stick, a folder): nothing is zipped, nothing is sent anywhere, the operator
// hands the stick to support. Inside `mithnah-diagnostics-<YYYYMMDD>-<HHMMSS>[-N]/` (named from the OS wall clock, ASCII, no ':'):
//   logs/*.log    every rotated log file, line by line through log::redact() (they were redacted when written; this is the second belt)
//   config.json   the main config file re-serialised WITHOUT any sensitive key (log::isSensitiveKey) and with string values redacted.
//                 If the file is not valid JSON, config-unreadable.txt holds its text (first 256 KB) through redact() instead.
//   system.txt    app version and revision, Qt runtime, OS name and CPU architecture, export time, destination free space, file counts
//   README.txt    one paragraph, Arabic and English, saying what the folder is
// ALLOWLIST: only the files named above are ever read. secrets.json, session.json, custom content, backups, `*.last-good`, `*.tmp`,
// `*.corrupt-N` and the logo are never opened, whatever sits next to the config file.
// Files are written with plain buffered writes (flushed and closed), not through core/storage: a durable-file layout on the stick
// would add .tmp and .last-good siblings that mean nothing there. A failed export removes its partial folder.
// Error codes: diagnostics.destination_unavailable (the destination folder does not exist or cannot hold a new folder),
// diagnostics.write_failed (a file could not be written; the disk is full or the stick was removed).
#pragma once

#include <QString>
#include <QStringList>

#include "common/clock.h"
#include "common/result.h"

namespace mithnah::diagnostics {

struct DiagnosticsRequest {
    QString destinationDir;   ///< must exist (the USB root the operator picked)
    QString logDir;           ///< folder holding the rotated *.log files (may be missing or empty)
    QString configPath;       ///< the main config file (may be missing)
    QString appVersion;
    QString appRevision;
};

struct DiagnosticsResult {
    QString folder;           ///< absolute path of the folder that was created
    QStringList files;        ///< relative paths written, in order
    QStringList notes;        ///< English lines about what was left out or replaced (also written to system.txt)
};

common::Result<DiagnosticsResult> exportDiagnostics(const DiagnosticsRequest& request, const common::Clock& osClock);

/// The config text as it is exported: sensitive keys removed at any depth, string values redacted. `*ok` is false (and the result
/// empty) when `json` is not a JSON object.
QByteArray sanitiseConfigJson(const QByteArray& json, bool* ok);

}  // namespace mithnah::diagnostics
