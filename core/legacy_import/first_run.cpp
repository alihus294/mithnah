#include "legacy_import/first_run.h"

#include <algorithm>
#include <cstring>

#include "legacy_import/errors.h"
#include "storage/atomic_file.h"

namespace mithnah::legacy_import {

common::Result<FirstRunImport> importOnFirstRun(storage::FileOps& ops, const QString& newConfigPath, const QString& legacyConfigPath,
                                                const MappingContext& ctx) {
    using storage::DurableFiles;
    // Any trace of a new config means the new app has run here: its own recovery (last-good, defaults) applies, never a re-import of
    // stale old settings.
    if (ops.exists(newConfigPath) || ops.exists(DurableFiles::lastGoodPath(newConfigPath))
        || ops.exists(DurableFiles::corruptAsidePath(newConfigPath, 1))) {
        return FirstRunImport{FirstRunOutcome::NewConfigExists, std::nullopt};
    }

    const storage::RetryPolicy policy;
    int delay = policy.initialDelayMs;
    common::Result<QByteArray> bytes = ops.readAll(legacyConfigPath);
    for (int attempt = 1; !bytes && std::strcmp(bytes.error().code.c_str(), storage::kErrTransient) == 0 && attempt < policy.attempts;
         ++attempt) {
        ops.pause(delay);
        delay = std::min(delay * 2, policy.maxDelayMs);
        bytes = ops.readAll(legacyConfigPath);
    }
    if (!bytes) {
        const std::string& code = bytes.error().code;
        if (code == storage::kErrNotFound) return FirstRunImport{FirstRunOutcome::NoLegacyFile, std::nullopt};
        if (code == storage::kErrTransient) {
            return common::Error{kErrTransient, "legacy config stayed locked after retries: " + bytes.error().message};
        }
        return common::Error{kErrIo, "legacy config unreadable (" + code + "): " + bytes.error().message};
    }
    common::Result<ImportedConfig> imported = importLegacyConfig(bytes.value(), ctx);
    if (!imported) return imported.error();
    return FirstRunImport{FirstRunOutcome::Imported, std::move(imported).value()};
}

}  // namespace mithnah::legacy_import
