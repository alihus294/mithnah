// First-run import of the old app's prayer-config.json (PHASE3-ORDERS 3C): only when the new config does not exist yet, reading the
// old file through FileOps::readAll and nothing else, so the old file is never modified, renamed, copied aside or locked for write.
//
// The caller (3A's ConfigStore start-up, Phase 5 wiring) passes both paths; this module does not guess the old Electron userData
// folder. On Imported, the caller saves the mapped config through its own store and shows the notices.
#pragma once

#include <QString>

#include <optional>

#include "common/result.h"
#include "legacy_import/config_mapping.h"
#include "storage/file_ops.h"

namespace mithnah::legacy_import {

enum class FirstRunOutcome {
    NewConfigExists,  ///< config.json, its last-good copy or a corrupt-aside copy exists: not a first run, nothing read
    NoLegacyFile,     ///< first run, and the old file does not exist
    Imported,         ///< `imported` holds the mapped config and its notices
};

struct FirstRunImport {
    FirstRunOutcome outcome = FirstRunOutcome::NoLegacyFile;
    std::optional<ImportedConfig> imported;
};

/// Transient read errors are retried (attempts/backoff as storage::RetryPolicy's defaults, through ops.pause) and, when they persist,
/// returned as kErrTransient: the caller must NOT treat that as "no legacy file" (one antivirus lock would skip the import for good).
/// Other errors: kErrIo, and stage 1's kErrTooLarge, kErrCorrupt, kErrFutureSchema (the caller starts from defaults; the old file
/// stays as it is).
common::Result<FirstRunImport> importOnFirstRun(storage::FileOps& ops, const QString& newConfigPath, const QString& legacyConfigPath,
                                                const MappingContext& ctx);

}  // namespace mithnah::legacy_import
