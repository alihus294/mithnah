#include "launcher/win/read_ahead.h"

#include <process.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>

#include "launcher/win/splash.h"

namespace mithnah::launcher::win {

namespace {

constexpr DWORD kChunk = 1024 * 1024;

bool endsWithI(const std::wstring& s, const wchar_t* suffix) {
    const std::size_t n = wcslen(suffix);
    if (s.size() < n) return false;
    for (std::size_t i = 0; i < n; ++i)
        if (towlower(s[s.size() - n + i]) != towlower(suffix[i])) return false;
    return true;
}

void collect(const std::wstring& dir, std::vector<std::wstring>* out, int depth) {
    if (depth > 8) return;
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return;
    std::vector<std::wstring> subdirs;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) subdirs.push_back(dir + L"\\" + name);
        } else {
            out->push_back(dir + L"\\" + name);
        }
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    std::sort(subdirs.begin(), subdirs.end());
    for (const std::wstring& d : subdirs) collect(d, out, depth + 1);
}

}  // namespace

ReadAhead::~ReadAhead() { cancelAndJoin(); }

void ReadAhead::start(const std::wstring& appDir) {
    cancelAndJoin();
    appDir_ = appDir;
    cancel_ = false;
    firstDone_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    thread_ = reinterpret_cast<HANDLE>(_beginthreadex(nullptr, 0, &ReadAhead::threadMain, this, 0, nullptr));
    if (!thread_ && firstDone_) SetEvent(firstDone_);
}

bool ReadAhead::waitFirstGroup(DWORD timeoutMs) {
    if (!firstDone_) return true;
    const DWORD start = GetTickCount();
    for (;;) {
        const DWORD elapsed = GetTickCount() - start;
        if (elapsed >= timeoutMs) return false;
        const DWORD r = MsgWaitForMultipleObjects(1, &firstDone_, FALSE, timeoutMs - elapsed, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0) return true;
        if (r == WAIT_OBJECT_0 + 1) {
            Splash::pump();
            continue;
        }
        return false;
    }
}

void ReadAhead::cancelAndJoin() {
    if (thread_) {
        cancel_ = true;
        WaitForSingleObject(thread_, INFINITE);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (firstDone_) {
        CloseHandle(firstDone_);
        firstDone_ = nullptr;
    }
}

unsigned __stdcall ReadAhead::threadMain(void* self) {
    static_cast<ReadAhead*>(self)->run();
    return 0;
}

void ReadAhead::run() {
    std::vector<std::wstring> all;
    collect(appDir_, &all, 0);
    // First group: what the loader maps before the first frame.
    std::vector<std::wstring> first, rest;
    const std::wstring top = appDir_ + L"\\";
    const std::wstring platforms = appDir_ + L"\\platforms\\";
    for (const std::wstring& f : all) {
        const bool topLevel = f.compare(0, top.size(), top) == 0 && f.find(L'\\', top.size()) == std::wstring::npos;
        const bool isFirst = (topLevel && (endsWithI(f, L".dll") || endsWithI(f, L"\\mithnah.exe"))) ||
                             f.compare(0, platforms.size(), platforms) == 0;
        (isFirst ? first : rest).push_back(f);
    }
    std::stable_partition(first.begin(), first.end(), [](const std::wstring& f) { return endsWithI(f, L"\\mithnah.exe"); });
    std::vector<char> buf(kChunk);
    auto readAll = [&](const std::vector<std::wstring>& files) {
        for (const std::wstring& f : files) {
            if (cancel_) return;
            HANDLE h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            DWORD got = 0;
            while (!cancel_ && ReadFile(h, buf.data(), kChunk, &got, nullptr) && got > 0) bytes_ += got;
            CloseHandle(h);
        }
    };
    readAll(first);
    SetEvent(firstDone_);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_BEGIN);  // low CPU and I/O priority (Vista+)
    readAll(rest);
    SetThreadPriority(GetCurrentThread(), THREAD_MODE_BACKGROUND_END);
}

}  // namespace mithnah::launcher::win
