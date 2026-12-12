// FileSystem on the real Win32 API (wide-character calls, so Arabic folder names work). Durability: every copied or written file is
// flushed (FlushFileBuffers) before it counts, replaces and renames use MOVEFILE_WRITE_THROUGH. Sharing violations (antivirus, the
// indexer, a handle that is just closing) are retried a bounded number of times, then reported as an error.
#pragma once

#include <windows.h>

#include "launcher/core/file_system.h"

namespace mithnah::launcher::win {

class Win32FileSystem : public FileSystem {
public:
    bool exists(const std::string& path) override;
    bool isDirectory(const std::string& path) override;
    common::Result<std::vector<std::string>> listFiles(const std::string& dir, bool recursive) override;
    common::Result<std::string> readFile(const std::string& path) override;
    common::Result<std::string> sha512File(const std::string& path, unsigned long long* size) override;
    common::Result<std::uint64_t> freeBytes(const std::string& path) override;
    common::Status makeDirectories(const std::string& path) override;
    common::Status removeTree(const std::string& path) override;
    common::Status rename(const std::string& from, const std::string& to) override;
    common::Status copyFile(const std::string& from, const std::string& to) override;
    common::Status copyFileReplace(const std::string& from, const std::string& to) override;
    common::Status writeFileAtomic(const std::string& path, const std::string& data) override;

    /// Retry policy for sharing violations (tests of the shell may shorten it).
    int retries = 20;
    DWORD retryDelayMs = 250;
};

}  // namespace mithnah::launcher::win
