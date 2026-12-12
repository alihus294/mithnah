#include "shell/platform.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#endif

namespace mithnah::shell::platform {

namespace {
// No allocation: the Windows filter uses this one directly.
int formatInto(char* buf, std::size_t cap, const CrashInfo& i) {
    return std::snprintf(buf, cap, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ CRIT  mithnah.crash event=crash code=0x%08lx address=0x%08llx\n", i.year, i.month,
                         i.day, i.hour, i.minute, i.second, i.millisecond, i.code, static_cast<unsigned long long>(i.address));
}
}  // namespace

std::string formatCrashLine(const CrashInfo& info) {
    char buf[160];
    const int n = formatInto(buf, sizeof(buf), info);
    return n > 0 ? std::string(buf) : std::string();
}

#ifdef _WIN32

namespace {

// The path is copied into static storage when it is set: the filter runs in a process that may be out of memory or have a damaged heap, so
// it allocates nothing and calls only kernel32 (CreateFileW, WriteFile, GetFileSize, GetSystemTime).
wchar_t g_crashLogPath[MAX_PATH + 1] = {0};
constexpr DWORD kCrashLogCapBytes = 64 * 1024;   // a crash loop must not fill the disk: one line each, stop at 64 KB

void writeCrashLine(const EXCEPTION_POINTERS* ep) {
    if (g_crashLogPath[0] == 0) return;
    SYSTEMTIME t;
    GetSystemTime(&t);
    CrashInfo info;
    info.year = t.wYear;
    info.month = t.wMonth;
    info.day = t.wDay;
    info.hour = t.wHour;
    info.minute = t.wMinute;
    info.second = t.wSecond;
    info.millisecond = t.wMilliseconds;
    if (ep && ep->ExceptionRecord) {
        info.code = ep->ExceptionRecord->ExceptionCode;
        info.address = reinterpret_cast<std::uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
    }
    char line[160];
    const int n = formatInto(line, sizeof(line), info);
    if (n <= 0) return;
    HANDLE h = CreateFileW(g_crashLogPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    const DWORD size = GetFileSize(h, nullptr);
    if (size != INVALID_FILE_SIZE && size < kCrashLogCapBytes) {
        DWORD written = 0;
        WriteFile(h, line, static_cast<DWORD>(n), &written, nullptr);
    }
    CloseHandle(h);
}

// Returning EXECUTE_HANDLER from the top-level filter ends the process with the exception code, without Windows Error Reporting UI.
LONG WINAPI quietCrash(EXCEPTION_POINTERS* ep) {
    writeCrashLine(ep);
    return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace

void setCrashLogFile(const std::string& utf8Path) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8Path.c_str(), -1, g_crashLogPath, MAX_PATH);
    if (n <= 0) g_crashLogPath[0] = 0;
}

PolicyReport applyProcessPolicy() {
    PolicyReport r;
    const UINT before = SetErrorMode(0);
    SetErrorMode(before | SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    r.errorModeSet = true;
    SetUnhandledExceptionFilter(&quietCrash);
    r.crashFilterSet = true;
    return r;
}

bool keepDisplayOn(bool on) {
    const EXECUTION_STATE flags = on ? (ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED) : ES_CONTINUOUS;
    return SetThreadExecutionState(flags) != 0;
}

#else

PolicyReport applyProcessPolicy() { return PolicyReport(); }
bool keepDisplayOn(bool) { return false; }
void setCrashLogFile(const std::string&) {}

#endif

}  // namespace mithnah::shell::platform
