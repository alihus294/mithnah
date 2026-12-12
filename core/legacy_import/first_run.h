// First-run import of the old app's prayer-config.json (PHASE3-ORDERS 3C): only when the new config does not exist yet, reading the
// old file through FileOps::readAll and nothing else. importOnFirstRun() never modifies, renames, copies aside or locks the old file.
//
// The caller (3A's ConfigStore start-up, Phase 5 wiring) passes both paths; this module does not guess the old Electron userData
// folder. On Imported, the caller saves the mapped config through its own store and shows the notices, and THEN calls
// removeLegacyPinHash() (phase 4-6 ruling 9, which amends "never modify" for that one field): the old scrypt hash of a 4-8 digit
// PIN would otherwise stay on disk, crackable offline. And removeLegacyCorruptCopies() for the same reason: the old app renamed a config
// it could not read to `<config>.corrupt-<ms>.bak`. And removeLegacyTempFiles(): a crash of the old app left whole configs, hash
// included, as `<config>.<pid>.<hex>.tmp`. The old file is rewritten atomically (temp -> flush -> replace -> directory
// sync); every other field stays, so the old app could still be started on it.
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

enum class LegacyPinScrub {
    Removed,     ///< the file was rewritten atomically without "settingsPinHash"
    NotPresent,  ///< the file has no "settingsPinHash" key: nothing written (idempotent)
};

/// Ruling 9. Call only after the imported config was saved successfully. Reads the old file again (transient locks retried as in
/// importOnFirstRun), removes the top-level "settingsPinHash" key and writes the rest back atomically through `<path>.mithnah-tmp`
/// (NOT through core/storage's writeDurable: that would keep the old bytes, hash included, as a last-good copy). Nothing else is
/// created next to the old file; a failed write removes its temp file and leaves the old file as it was.
/// Errors: kErrTransient (still locked), kErrCorrupt (no longer a JSON object: untouched),
/// kErrIo (missing, unreadable, or the write failed).
common::Result<LegacyPinScrub> removeLegacyPinHash(storage::FileOps& ops, const QString& legacyConfigPath);

struct LegacyCorruptCopies {
    int removed = 0;   ///< copies that could hold the PIN hash, deleted
    int kept = 0;      ///< copies without any trace of it: not touched
    int failed = 0;    ///< copies that could not be read or deleted now: call again at the next start
};

/// Phase 7: deletes the old app's `<legacyConfigPath>.corrupt-<digits>.bak` copies that hold its PIN hash: hex digits as the value of
/// "settingsPinHash" (also cut off in the middle), or the old `salt$scrypt` shape anywhere in the bytes. Copies without one, and every
/// other file, are left alone. Call it like removeLegacyPinHash(), after the imported config was saved; it does not depend on that
/// call's result and is safe to repeat. Errors: kErrTransient / kErrIo when the folder cannot be listed (a missing folder is success
/// with zeros).
common::Result<LegacyCorruptCopies> removeLegacyCorruptCopies(storage::FileOps& ops, const QString& legacyConfigPath);

struct LegacyTempFiles {
    int removed = 0;
    int failed = 0;  ///< could not be deleted now: call again at the next start
};

/// Phase 7 ruling 16: deletes the temp files that interrupted saves of the old app left next to its config. Only regular files named
/// exactly `<legacyConfigPath>.<pid>.<12 lower-case hex digits>.tmp` (old config.js save() and loadSync()), whatever they hold: the old
/// app never read one back and deleted them itself after an hour. Every other file, folder or link is left alone. Call it like
/// removeLegacyCorruptCopies(), with the same errors; safe to repeat.
common::Result<LegacyTempFiles> removeLegacyTempFiles(storage::FileOps& ops, const QString& legacyConfigPath);

}  // namespace mithnah::legacy_import
