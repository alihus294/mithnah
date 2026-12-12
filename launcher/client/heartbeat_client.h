// App side of the launcher contract (launcher/README.md section 4), header-only, for Phase 7 to call from app/main.cpp:
//   LauncherClient c;            // reads MITHNAH_* from the environment; every call is a no-op without a launcher
//   c.beat();                    // from a main-thread timer, at least every 10 s (5 s recommended)
//   c.healthy();                 // once, after the first frame is painted and startup checks passed
//   if (c.quitRequested()) ...   // poll (or wait on quitEvent()): the installer wants the app to exit 0 without the PIN prompt
//   LauncherClient::uptimeMs()   // for mithnah::update::armStagedUpdate() (README section 3b), right before exit code 75
// Exit codes: 0 quit, 75 apply the staged update now, 76 restart (LauncherClient::kExit*).
// Plain Win32 (kernel32 only), no Qt; on other platforms everything compiles to no-ops.
#pragma once

#ifdef _WIN32
#include <windows.h>

#include <initializer_list>
#endif

#include <cstdint>

namespace mithnah::launcher {

class LauncherClient {
public:
    static constexpr int kExitQuit = 0;
    static constexpr int kExitApplyUpdate = 75;
    static constexpr int kExitRestart = 76;

#ifdef _WIN32
    LauncherClient() {
        heartbeat_ = open(L"MITHNAH_HEARTBEAT_EVENT");
        healthy_ = open(L"MITHNAH_HEALTHY_EVENT");
        quit_ = open(L"MITHNAH_QUIT_EVENT", SYNCHRONIZE);
    }
    ~LauncherClient() {
        for (HANDLE h : {heartbeat_, healthy_, quit_})
            if (h) CloseHandle(h);
    }
    LauncherClient(const LauncherClient&) = delete;
    LauncherClient& operator=(const LauncherClient&) = delete;

    /// Milliseconds since Windows started, the second clock of the armed marker. The launcher compares it with its own GetTickCount64().
    static std::int64_t uptimeMs() { return static_cast<std::int64_t>(GetTickCount64()); }
    bool underLauncher() const { return heartbeat_ != nullptr; }
    void beat() const {
        if (heartbeat_) SetEvent(heartbeat_);
    }
    void healthy() const {
        if (healthy_) SetEvent(healthy_);
    }
    bool quitRequested() const { return quit_ && WaitForSingleObject(quit_, 0) == WAIT_OBJECT_0; }
    HANDLE quitEvent() const { return quit_; }

private:
    static HANDLE open(const wchar_t* var, DWORD access = EVENT_MODIFY_STATE) {
        wchar_t name[256];
        const DWORD n = GetEnvironmentVariableW(var, name, 256);
        if (n == 0 || n >= 256) return nullptr;
        return OpenEventW(access, FALSE, name);
    }
    HANDLE heartbeat_ = nullptr;
    HANDLE healthy_ = nullptr;
    HANDLE quit_ = nullptr;
#else
    static std::int64_t uptimeMs() { return 0; }
    bool underLauncher() const { return false; }
    void beat() const {}
    void healthy() const {}
    bool quitRequested() const { return false; }
#endif
};

}  // namespace mithnah::launcher
