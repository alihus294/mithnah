// Phase 1 launcher stub (Win32 only, no Qt). Starts app\mithnah.exe next to this exe, forwards the command-line arguments,
// waits, and returns the app's exit code. Single-instance guard included because the final launcher needs it anyway.
// Phase 6 replaces the body with the supervisor (heartbeat, restart with backoff, update apply, rollback).
#include <windows.h>

#include <string>

namespace {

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

// Arguments after the program name, exactly as the user typed them.
std::wstring forwardedArguments() {
    const wchar_t* p = GetCommandLineW();
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    while (*p == L' ' || *p == L'\t') ++p;
    return p;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const HANDLE guard = CreateMutexW(nullptr, TRUE, L"Local\\MithnahLauncher");
    if (guard && GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // already running: nothing to do

    const std::wstring appDir = exeDirectory() + L"\\app";
    const std::wstring appExe = appDir + L"\\mithnah.exe";
    std::wstring cmd = L"\"" + appExe + L"\"";
    const std::wstring args = forwardedArguments();
    if (!args.empty()) cmd += L" " + args;

    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(appExe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, appDir.c_str(), &si, &pi)) return 3;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return static_cast<int>(code);
}
