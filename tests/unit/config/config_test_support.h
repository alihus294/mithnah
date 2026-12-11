// Shared helpers of the config tests: an in-memory disk (core/storage MemoryFileOps), a fake clock and a store on top.
#pragma once

#include <QJsonDocument>
#include <QJsonObject>

#include <memory>
#include <string>

#include "common/clock.h"
#include "config/config_store.h"
#include "storage/atomic_file.h"
#include "storage/memory_file_ops.h"

namespace configtest {

inline const QString kDir = QStringLiteral("/data");
inline const QString kConfig = QStringLiteral("/data/config.json");
/// 2026-12-12 09:00 UTC; the OS offset is +3 h (Baghdad), so the wall date is 2026-12-12.
constexpr std::int64_t kT0 = 1797066000000;

/// A rig over a given disk: DurableFiles + ConfigStore, no automatic load.
struct Rig {
    explicit Rig(mithnah::storage::MemoryFileOps& disk, const mithnah::common::FakeClock& clk,
                 mithnah::config::ConfigStoreOptions opts = mithnah::config::ConfigStoreOptions())
        : files(disk), store(files, kDir, clk, withMemoryDirs(std::move(opts))) {}

    static mithnah::config::ConfigStoreOptions withMemoryDirs(mithnah::config::ConfigStoreOptions o) {
        o.ensureDir = [](const QString&) { return true; };  // MemoryFileOps creates directories implicitly
        return o;
    }

    mithnah::storage::DurableFiles files;
    mithnah::config::ConfigStore store;
};

/// The error code of a result that must have failed ("<ok>" when it succeeded, instead of aborting on .error()).
template <typename T>
std::string codeOf(const mithnah::common::Result<T>& r) {
    return r.ok() ? std::string("<ok>") : r.error().code;
}

inline QByteArray bytesOf(const mithnah::config::Config& c) { return mithnah::config::serializeConfig(c); }

inline mithnah::config::Config namedConfig(const QString& mosque) {
    mithnah::config::Config c = mithnah::config::defaultConfig();
    c.mosqueName = mosque;
    c.onboardingCompleted = true;
    return c;
}

}  // namespace configtest
