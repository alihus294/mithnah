// Process-level Windows behaviour of a wall display, in one place and nowhere else (Qt-free; no-ops on other platforms so the rest of the
// shell compiles and tests everywhere). Unverified until the Windows CI job has run it: it only calls kernel32 functions that exist on
// Windows 7 SP1 (SetErrorMode, SetUnhandledExceptionFilter, SetThreadExecutionState).
#pragma once

#include <cstdint>
#include <string>

namespace mithnah::shell::platform {

struct PolicyReport {
    bool errorModeSet = false;        ///< SetErrorMode(FAILCRITICALERRORS | NOGPFAULTERRORBOX | NOOPENFILEERRORBOX)
    bool crashFilterSet = false;      ///< unhandled exception: terminate quietly (the launcher restarts), no Windows Error Reporting dialog
};

/// "No crash dialogs": a wall display nobody is standing next to must not hang on "mithnah.exe has stopped working". Call once, early.
PolicyReport applyProcessPolicy();

/// Where a crash leaves its one line (the integration calls this once the logs folder exists, e.g. "<logs>/mithnah.crash.log"). Until it is
/// set a crash still ends the process quietly and writes nothing. Windows only; the path is copied (UTF-8).
void setCrashLogFile(const std::string& utf8Path);

/// What the unhandled-exception filter writes: one line in the log's own layout, e.g.
///   2026-12-12T10:11:12.345Z CRIT  mithnah.crash event=crash code=0xc0000005 address=0x004015a0
/// The fields are plain numbers (never a message, a path or any user data). Pure, so a test can check it on every platform.
struct CrashInfo {
    int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0, millisecond = 0;   ///< UTC
    unsigned long code = 0;
    std::uint64_t address = 0;
};
std::string formatCrashLine(const CrashInfo& info);

/// "No display sleep": ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED for the calling thread (the main thread) while `on`.
/// Returns whether the call was made and accepted (false on other platforms).
bool keepDisplayOn(bool on);

}  // namespace mithnah::shell::platform
