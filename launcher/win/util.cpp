#include "launcher/win/util.h"

#include <cstdio>

namespace mithnah::launcher::win {

std::wstring widen(const std::string& s) {
    if (s.empty()) return std::wstring();
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string narrow(const std::wstring& s) {
    if (s.empty()) return std::string();
    const int n = WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}

std::wstring toWin(const std::string& path) {
    std::wstring w = widen(path);
    for (wchar_t& c : w)
        if (c == L'/') c = L'\\';
    return w;
}

std::string fromWin(const std::wstring& path) {
    std::string s = narrow(path);
    for (char& c : s)
        if (c == '\\') c = '/';
    return s;
}

std::wstring exeDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, &path[0], static_cast<DWORD>(path.size()));
        if (n == 0) return std::wstring();
        if (n < path.size()) {
            path.resize(n);
            break;
        }
        path.resize(path.size() * 2);
    }
    const std::wstring::size_type slash = path.find_last_of(L'\\');
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring envVar(const wchar_t* name) {
    const DWORD n = GetEnvironmentVariableW(name, nullptr, 0);
    if (n == 0) return std::wstring();
    std::wstring v(n, L'\0');
    const DWORD got = GetEnvironmentVariableW(name, &v[0], n);
    v.resize(got < n ? got : 0);
    return v;
}

namespace {
typedef BOOL(WINAPI* QueryUnbiasedFn)(PULONGLONG);
typedef ULONGLONG(WINAPI* TickCount64Fn)();
}  // namespace

std::int64_t monotonicMs() {
    static QueryUnbiasedFn unbiased = reinterpret_cast<QueryUnbiasedFn>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "QueryUnbiasedInterruptTime")));
    static TickCount64Fn tick64 =
        reinterpret_cast<TickCount64Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetTickCount64")));
    ULONGLONG t = 0;
    if (unbiased && unbiased(&t)) return static_cast<std::int64_t>(t / 10000);  // 100 ns units
    if (tick64) return static_cast<std::int64_t>(tick64());
    return static_cast<std::int64_t>(GetTickCount());
}

std::int64_t utcMs() {
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER t;
    t.LowPart = now.dwLowDateTime;
    t.HighPart = now.dwHighDateTime;
    return static_cast<std::int64_t>(t.QuadPart / 10000) - 11644473600000LL;  // 100 ns since 1601 -> ms since 1970
}

std::int64_t uptimeMs() { return static_cast<std::int64_t>(GetTickCount64()); }

namespace {
typedef VOID(WINAPI* PreciseTimeFn)(LPFILETIME);
}  // namespace

std::int64_t msSinceProcessStart() {
    FILETIME created, exited, kernel, user, now;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return -1;
    // The creation time of a process is taken from a precise clock on current Windows, while GetSystemTimeAsFileTime is the coarse one (it lags
    // up to one timer tick, 15.6 ms, behind): read at the first statement of wWinMain it can be BEHIND the creation time, which used to give -1
    // and a missing main_entry_ms line (CI 49087838707, s9 and a warm run of the start gate). So: the precise clock where the system has it
    // (Windows 8+; the floor is Windows 7, hence the lookup), and a small lag of the coarse clock counts as 0 ms, never as "unknown".
    static PreciseTimeFn precise =
        reinterpret_cast<PreciseTimeFn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "GetSystemTimePreciseAsFileTime")));
    if (precise) precise(&now);
    else GetSystemTimeAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = created.dwLowDateTime;
    a.HighPart = created.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    if (b.QuadPart >= a.QuadPart) return static_cast<std::int64_t>((b.QuadPart - a.QuadPart) / 10000);
    return a.QuadPart - b.QuadPart <= 1000000ULL ? 0 : -1;   // up to 100 ms behind: clock granularity; further: the PC clock was set back
}

void Log::open(const std::wstring& path) { path_ = path; }

void Log::line(const std::string& text) {
    if (path_.empty()) return;
    WIN32_FILE_ATTRIBUTE_DATA info;
    if (GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &info) && info.nFileSizeLow > 512 * 1024)
        MoveFileExW(path_.c_str(), (path_ + L".1").c_str(), MOVEFILE_REPLACE_EXISTING);
    HANDLE h = CreateFileW(path_.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME st;
    GetLocalTime(&st);
    char stamp[48];
    std::snprintf(stamp, sizeof stamp, "%04u-%02u-%02uT%02u:%02u:%02u.%03u ", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                  st.wMilliseconds);
    const std::string out = stamp + text + "\r\n";
    DWORD written = 0;
    WriteFile(h, out.data(), static_cast<DWORD>(out.size()), &written, nullptr);
    CloseHandle(h);
}

}  // namespace mithnah::launcher::win
