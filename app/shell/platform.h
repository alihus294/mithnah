// Process-level Windows behaviour of a wall display, in one place and nowhere else (Qt-free; no-ops on other platforms so the rest of the
// shell compiles and tests everywhere). Unverified until the Windows CI job has run it: it only calls kernel32 functions that exist on
// Windows 7 SP1 (SetErrorMode, SetUnhandledExceptionFilter, SetThreadExecutionState).
#pragma once

namespace mithnah::shell::platform {

struct PolicyReport {
    bool errorModeSet = false;        ///< SetErrorMode(FAILCRITICALERRORS | NOGPFAULTERRORBOX | NOOPENFILEERRORBOX)
    bool crashFilterSet = false;      ///< unhandled exception: terminate quietly (the launcher restarts), no Windows Error Reporting dialog
};

/// "No crash dialogs": a wall display nobody is standing next to must not hang on "mithnah.exe has stopped working". Call once, early.
PolicyReport applyProcessPolicy();

/// "No display sleep": ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED for the calling thread (the main thread) while `on`.
/// Returns whether the call was made and accepted (false on other platforms).
bool keepDisplayOn(bool on);

}  // namespace mithnah::shell::platform
