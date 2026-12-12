#include "shell/platform.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace mithnah::shell::platform {

#ifdef _WIN32

namespace {
// Returning EXECUTE_HANDLER from the top-level filter ends the process with the exception code, without Windows Error Reporting UI.
LONG WINAPI quietCrash(EXCEPTION_POINTERS*) { return EXCEPTION_EXECUTE_HANDLER; }
}  // namespace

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

#endif

}  // namespace mithnah::shell::platform
