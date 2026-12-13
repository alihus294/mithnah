// Small Win32 helpers of the launcher shell: UTF-8 <-> UTF-16, the core's '/' paths <-> Win32 paths, the monotonic clock, the log.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

namespace mithnah::launcher::win {

std::wstring widen(const std::string& utf8);
std::string narrow(const std::wstring& wide);
/// Core path ("C:/x/app/a.dll", UTF-8) -> Win32 path (L"C:\\x\\app\\a.dll").
std::wstring toWin(const std::string& path);
/// Win32 path -> core path.
std::string fromWin(const std::wstring& path);

/// Folder of launcher.exe (Win32 form, no trailing backslash).
std::wstring exeDirectory();
/// Value of an environment variable, or empty.
std::wstring envVar(const wchar_t* name);

/// Monotonic milliseconds that exclude time spent suspended (QueryUnbiasedInterruptTime, Windows 7+; looked up at run time with a
/// GetTickCount64 fallback so an old header never blocks the build).
std::int64_t monotonicMs();
/// The two clocks of the armed marker (README section 3b): the PC clock as ms since 1970 UTC, and GetTickCount64().
std::int64_t utcMs();
std::int64_t uptimeMs();
/// Milliseconds since this process was created (GetProcessTimes), for the splash timing hook; -1 if unknown (the PC clock was set back
/// by more than 100 ms in between; a coarse-clock lag shorter than that is 0). Needs nothing but kernel32, so it may be the first statement of wWinMain.
std::int64_t msSinceProcessStart();

/// Append-only launcher log (key=value lines), rotated at 512 KiB to <file>.1. Main thread only.
class Log {
public:
    void open(const std::wstring& path);
    void line(const std::string& text);

private:
    std::wstring path_;
};

}  // namespace mithnah::launcher::win
