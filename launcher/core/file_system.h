// The file-system seam of the launcher core. Paths are UTF-8 with '/' separators; the Win32 shell converts them to wide '\' paths.
// Every mutating call is one fault-injection point in the tests (tests/unit/launcher/fake_file_system.h).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/common/result.h"

namespace mithnah::launcher {

class FileSystem {
public:
    virtual ~FileSystem() = default;

    virtual bool exists(const std::string& path) = 0;
    virtual bool isDirectory(const std::string& path) = 0;
    /// Regular files under `dir`, relative to it, '/' separators. recursive=false lists only the top level (files, not folders).
    virtual common::Result<std::vector<std::string>> listFiles(const std::string& dir, bool recursive) = 0;
    /// Whole file (small files: manifests, journal, data-folder files).
    virtual common::Result<std::string> readFile(const std::string& path) = 0;
    /// SHA-512 of the file's bytes as 128 lowercase hex, and its size.
    virtual common::Result<std::string> sha512File(const std::string& path, unsigned long long* size) = 0;
    /// Bytes this user may still write on the volume that holds the directory `path`.
    virtual common::Result<std::uint64_t> freeBytes(const std::string& path) = 0;

    // ---- mutating ----
    /// Creates `path` and missing parents. OK if it exists.
    virtual common::Status makeDirectories(const std::string& path) = 0;
    /// Deletes a file or a whole directory tree. OK if absent. NOT atomic: a cut may leave part of the tree.
    virtual common::Status removeTree(const std::string& path) = 0;
    /// Atomic rename of a file or directory; fails if `to` exists. The shell retries sharing violations a bounded number of times.
    virtual common::Status rename(const std::string& from, const std::string& to) = 0;
    /// Copies the bytes of `from` to `to` (created or overwritten; parents must exist) and flushes it to disk. NOT atomic: a cut may
    /// leave a torn `to`.
    virtual common::Status copyFile(const std::string& from, const std::string& to) = 0;
    /// Atomically replaces (or creates) `to` with a flushed copy of `from` (temp file + flush + replace).
    virtual common::Status copyFileReplace(const std::string& from, const std::string& to) = 0;
    /// Atomically replaces (or creates) `path` with `data` (temp file + flush + replace).
    virtual common::Status writeFileAtomic(const std::string& path, const std::string& data) = 0;
};

}  // namespace mithnah::launcher
