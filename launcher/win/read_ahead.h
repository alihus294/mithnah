// Sequential read-ahead of app\ (README section 10, ruling 2): a worker thread reads the files the app loads first (mithnah.exe, the
// top-level DLLs, platforms\) in 1 MiB chunks so the Windows loader then finds them in the file cache instead of seeking on a slow
// disk, then reads the rest at background priority. Handles are opened with full sharing and closed after each file; cancel() + join
// happen before any update step renames app\.
#pragma once

#include <windows.h>

#include <atomic>
#include <string>
#include <vector>

namespace mithnah::launcher::win {

class ReadAhead {
public:
    ~ReadAhead();
    void start(const std::wstring& appDir);
    /// Waits (pumping window messages) until the first group is read or `timeoutMs` passed. True if the first group is done.
    bool waitFirstGroup(DWORD timeoutMs);
    void cancelAndJoin();
    unsigned long long bytesRead() const { return bytes_.load(); }

private:
    static unsigned __stdcall threadMain(void* self);
    void run();

    std::wstring appDir_;
    HANDLE thread_ = nullptr;
    HANDLE firstDone_ = nullptr;
    std::atomic<bool> cancel_{false};
    std::atomic<unsigned long long> bytes_{0};
};

}  // namespace mithnah::launcher::win
