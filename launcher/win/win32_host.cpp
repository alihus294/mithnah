#include "launcher/win/win32_host.h"

#include <utility>

#include "launcher/core/formats.h"
#include "launcher/win/splash.h"
#include "launcher/win/util.h"

namespace mithnah::launcher::win {

namespace {
constexpr DWORD kReadAheadFirstGroupMaxMs = 3000;
}  // namespace

Win32Host::Win32Host(std::wstring root, std::wstring forwardedArgs, std::wstring dataDir, HANDLE stopEvent)
    : root_(std::move(root)), args_(std::move(forwardedArgs)), dataDir_(std::move(dataDir)), stop_(stopEvent) {}

Win32Host::~Win32Host() {
    readAhead_.cancelAndJoin();
    closeRun();
}

std::int64_t Win32Host::nowMs() { return monotonicMs(); }

void Win32Host::closeRun() {
    for (HANDLE* h : {&process_, &heartbeat_, &healthy_, &quit_}) {
        if (*h) CloseHandle(*h);
        *h = nullptr;
    }
}

DWORD Win32Host::timeoutUntil(std::int64_t untilMs) {
    const std::int64_t left = untilMs - nowMs();
    if (left <= 0) return 0;
    return left > 0x7FFFFFFF ? 0x7FFFFFFF : static_cast<DWORD>(left);
}

common::Status Win32Host::startApp(AppTree tree) {
    closeRun();
    const std::wstring appDir = root_ + (tree == AppTree::OldInPlace ? L"\\app.old" : L"\\app");
    const std::wstring exe = appDir + L"\\mithnah.exe";
    if (GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) return common::Status::failure(kErrIo, "mithnah.exe missing in " + narrow(appDir));

    // Fresh, unique event names per run: a stale signal from a previous run can never count.
    ++runCounter_;
    const std::wstring base = L"Local\\Mithnah." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(runCounter_) + L".";
    const std::wstring hbName = base + L"Heartbeat", okName = base + L"Healthy", quitName = base + L"Quit";
    heartbeat_ = CreateEventW(nullptr, FALSE, FALSE, hbName.c_str());
    healthy_ = CreateEventW(nullptr, TRUE, FALSE, okName.c_str());
    quit_ = CreateEventW(nullptr, TRUE, FALSE, quitName.c_str());
    if (!heartbeat_ || !healthy_ || !quit_) return common::Status::failure(kErrIo, "CreateEvent failed");
    SetEnvironmentVariableW(L"MITHNAH_LAUNCHER", L"1");
    SetEnvironmentVariableW(L"MITHNAH_HEARTBEAT_EVENT", hbName.c_str());
    SetEnvironmentVariableW(L"MITHNAH_HEALTHY_EVENT", okName.c_str());
    SetEnvironmentVariableW(L"MITHNAH_QUIT_EVENT", quitName.c_str());
    SetEnvironmentVariableW(L"MITHNAH_DATA_DIR", dataDir_.c_str());

    readAhead_.start(appDir);
    readAhead_.waitFirstGroup(kReadAheadFirstGroupMaxMs);

    std::wstring cmd = L"\"" + exe + L"\"";
    if (!args_.empty()) cmd += L" " + args_;
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    // Working directory: the install folder, never app\ itself (app\ must stay renamable).
    if (!CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, root_.c_str(), &si, &pi))
        return common::Status::failure(kErrIo, "CreateProcess win32=" + std::to_string(GetLastError()));
    CloseHandle(pi.hThread);
    process_ = pi.hProcess;
    return common::Status::success();
}

HostWait Win32Host::waitApp(std::int64_t untilMs) {
    if (!process_) return {HostEvent::Exited, 1};
    HANDLE handles[4] = {process_, heartbeat_, healthy_, stop_};
    // The stop event stays set, so once it was acted on it must leave the wait set or every wait returns at once.
    const DWORD count = stop_ && !quitting_ ? 4 : 3;
    for (;;) {
        const DWORD r = MsgWaitForMultipleObjects(count, handles, FALSE, timeoutUntil(untilMs), QS_ALLINPUT);
        if (r == WAIT_OBJECT_0) {
            DWORD code = 1;
            GetExitCodeProcess(process_, &code);
            CloseHandle(process_);
            process_ = nullptr;
            readAhead_.cancelAndJoin();
            // Windows is shutting down or logging off and ended the app: not a crash (during an update trial it would be taken for a
            // failed version and rolled back). End quietly; the next logon starts the launcher again.
            if (GetSystemMetrics(SM_SHUTTINGDOWN)) code = kExitQuit;
            return {HostEvent::Exited, static_cast<int>(code)};
        }
        if (r == WAIT_OBJECT_0 + 1) return {HostEvent::Heartbeat, 0};
        if (r == WAIT_OBJECT_0 + 2) {
            ResetEvent(healthy_);  // manual-reset: report once
            return {HostEvent::Healthy, 0};
        }
        if (r == WAIT_OBJECT_0 + 3 && count == 4) return {HostEvent::StopRequested, 0};
        if (r == WAIT_OBJECT_0 + count) {
            Splash::pump();
            continue;
        }
        if (r == WAIT_TIMEOUT) return {HostEvent::Timeout, 0};
        Sleep(10);  // WAIT_FAILED: should not happen; avoid a hot loop
        if (nowMs() >= untilMs) return {HostEvent::Timeout, 0};
    }
}

void Win32Host::requestQuit() {
    quitting_ = true;
    if (quit_) SetEvent(quit_);
}

void Win32Host::killApp() {
    if (!process_) return;
    TerminateProcess(process_, 1);
    WaitForSingleObject(process_, 10000);
    CloseHandle(process_);
    process_ = nullptr;
    readAhead_.cancelAndJoin();
}

bool Win32Host::sleepUntil(std::int64_t untilMs) {
    for (;;) {
        const DWORD t = timeoutUntil(untilMs);
        const DWORD r = stop_ ? MsgWaitForMultipleObjects(1, &stop_, FALSE, t, QS_ALLINPUT) : MsgWaitForMultipleObjects(0, nullptr, FALSE, t, QS_ALLINPUT);
        if (stop_ && r == WAIT_OBJECT_0) return false;
        const DWORD msgIndex = stop_ ? WAIT_OBJECT_0 + 1 : WAIT_OBJECT_0;
        if (r == msgIndex) {
            Splash::pump();
            continue;
        }
        if (r == WAIT_TIMEOUT || nowMs() >= untilMs) return true;
    }
}

void Win32Host::releaseTree() { readAhead_.cancelAndJoin(); }

}  // namespace mithnah::launcher::win
