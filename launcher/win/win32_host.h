// Host on Win32: starts app\mithnah.exe (or app.old\mithnah.exe while a rollback is blocked) with the README section 4 environment (named heartbeat / healthy / quit events, data folder),
// waits on the process, the events and the installer's stop event while pumping the splash's messages, and measures time with the
// suspend-excluding monotonic clock.
#pragma once

#include <windows.h>

#include <string>

#include "launcher/core/supervisor.h"
#include "launcher/win/read_ahead.h"

namespace mithnah::launcher::win {

class Win32Host : public Host {
public:
    /// `root`: install folder; `forwardedArgs`: the raw command-line tail passed to the app; `stopEvent`: Local\MithnahLauncher.Stop.
    Win32Host(std::wstring root, std::wstring forwardedArgs, std::wstring dataDir, HANDLE stopEvent);
    ~Win32Host() override;

    std::int64_t nowMs() override;
    common::Status startApp(AppTree tree) override;
    HostWait waitApp(std::int64_t untilMs) override;
    void requestQuit() override;
    void killApp() override;
    bool sleepUntil(std::int64_t untilMs) override;
    void releaseTree() override;

private:
    void closeRun();
    DWORD timeoutUntil(std::int64_t untilMs);

    std::wstring root_;
    std::wstring args_;
    std::wstring dataDir_;
    HANDLE stop_;
    ReadAhead readAhead_;
    unsigned runCounter_ = 0;
    HANDLE process_ = nullptr;
    HANDLE heartbeat_ = nullptr;
    HANDLE healthy_ = nullptr;
    HANDLE quit_ = nullptr;
    bool quitting_ = false;  ///< requestQuit() was called: the (manual-reset) stop event is no longer waited on
};

}  // namespace mithnah::launcher::win
