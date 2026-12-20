// Fake app\mithnah.exe for the launcher integration test (run_scenarios.py). Speaks the launcher contract through the real
// launcher/client/heartbeat_client.h. Behaviour comes from fakeapp.ini next to the exe (so each staged "version" behaves differently):
//   version=<v>          written to the run log
//   mode=healthy         beat every 200 ms, healthy after 300 ms, exit with `exit` after `run_ms` (or when the quit event is set)
//   mode=crash           exit 3 after 300 ms, never healthy
//   mode=hang            beat twice, then stop beating and sleep (the launcher must kill it)
//   mode=nohealthy       beat forever, never report healthy
//   bad_first=<n>        the first n starts of this version use mode=crash ... (`bad_mode`, default crash), later starts use `mode`
//   arm=1                when a healthy run ends and an update is staged: write update\armed for it and exit 75 (README section 3b)
//   arm=stale-first      the same, but the marker of the first start is written as if 11 minutes old
//   config_write=<text>  write <text> to %MITHNAH_DATA_DIR%\config.json at start (a migrating version)
// Every start appends "start version=<v> mode=<m> launcher=<0|1> tree=<folder of the exe> args=<tail>" to %MITHNAH_DATA_DIR%\fakeapp\runs.log.
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <string>

#include "launcher/client/heartbeat_client.h"

namespace {

std::wstring exeDir() {
    wchar_t buf[MAX_PATH];
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf, n);
    return p.substr(0, p.find_last_of(L'\\'));
}

std::string ini(const std::string& text, const std::string& key, const std::string& fallback) {
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) nl = text.size();
        std::string line = text.substr(pos, nl - pos);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.compare(0, key.size() + 1, key + "=") == 0) return line.substr(key.size() + 1);
        pos = nl + 1;
    }
    return fallback;
}

std::string readAll(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return std::string();
    std::string out;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(h, buf, sizeof buf, &got, nullptr) && got) out.append(buf, got);
    CloseHandle(h);
    return out;
}

void write(const std::wstring& path, const std::string& text, bool append) {
    HANDLE h = CreateFileW(path.c_str(), append ? FILE_APPEND_DATA : GENERIC_WRITE, FILE_SHARE_READ, nullptr, append ? OPEN_ALWAYS : CREATE_ALWAYS,
                           0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD put = 0;
    WriteFile(h, text.data(), static_cast<DWORD>(text.size()), &put, nullptr);
    CloseHandle(h);
}

int startsOf(const std::string& log, const std::string& version) {
    int n = 0;
    const std::string needle = "start version=" + version + " ";
    for (std::size_t p = log.find(needle); p != std::string::npos; p = log.find(needle, p + 1)) ++n;
    return n;
}

// What mithnah::update::armStagedUpdate() does in the real app. Returns false if nothing is staged.
bool arm(const std::wstring& root, bool stale) {
    const std::string staging = readAll(root + L"\\update\\staging\\staging.txt");
    const std::size_t v = staging.find("version ");
    if (v == std::string::npos) return false;
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const long long utc = static_cast<long long>((static_cast<unsigned long long>(ft.dwHighDateTime) << 32 | ft.dwLowDateTime) / 10000) -
                          11644473600000LL - (stale ? 660000 : 0);
    write(root + L"\\update\\armed", "mithnah-armed 1\n" + staging.substr(v, staging.find('\n', v) - v) + "\nutc_ms " + std::to_string(utc) +
                                         "\nuptime_ms " + std::to_string(mithnah::launcher::LauncherClient::uptimeMs()) + "\n", false);
    return true;
}

std::string narrow(const std::wstring& w) {
    std::string s;
    for (wchar_t c : w) s += c < 128 ? static_cast<char>(c) : '?';
    return s;
}

std::wstring args() {
    const wchar_t* p = GetCommandLineW();
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != L' ') ++p;
    }
    while (*p == L' ') ++p;
    return p;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    mithnah::launcher::LauncherClient launcher;
    const std::string cfg = readAll(exeDir() + L"\\fakeapp.ini");
    const std::string version = ini(cfg, "version", "?");
    std::string mode = ini(cfg, "mode", "healthy");
    wchar_t dataBuf[MAX_PATH] = {};
    GetEnvironmentVariableW(L"MITHNAH_DATA_DIR", dataBuf, MAX_PATH);
    const std::wstring data = dataBuf;
    // In a subfolder: the launcher's config snapshot covers top-level data files only, so this log survives a rollback.
    const std::wstring runLog = data + L"\\fakeapp\\runs.log";
    CreateDirectoryW(data.c_str(), nullptr);
    CreateDirectoryW((data + L"\\fakeapp").c_str(), nullptr);

    const int badFirst = std::atoi(ini(cfg, "bad_first", "0").c_str());
    if (badFirst > 0) {
        if (startsOf(readAll(runLog), version) < badFirst) mode = ini(cfg, "bad_mode", "crash");
    }
    const std::wstring dir = exeDir();
    const std::string armMode = ini(cfg, "arm", "0");
    const bool firstStart = startsOf(readAll(runLog), version) == 0;
    write(runLog, "start version=" + version + " mode=" + mode + " launcher=" + (launcher.underLauncher() ? "1" : "0") + " tree=" +
                      narrow(dir.substr(dir.find_last_of(L'\\') + 1)) + " args=" + narrow(args()) + "\n", true);
    const std::string configWrite = ini(cfg, "config_write", "");
    if (!configWrite.empty()) write(data + L"\\config.json", configWrite, false);

    const DWORD runMs = static_cast<DWORD>(std::atoi(ini(cfg, "run_ms", "1500").c_str()));
    const int exitCode = std::atoi(ini(cfg, "exit", "0").c_str());
    const DWORD start = GetTickCount();
    if (mode == "crash") {
        Sleep(300);
        return 3;
    }
    for (int i = 0;; ++i) {
        const DWORD elapsed = GetTickCount() - start;
        if (mode == "hang" && i >= 2) {
            Sleep(INFINITE);
        }
        launcher.beat();
        if (mode == "healthy" && elapsed >= 300) launcher.healthy();
        if (launcher.quitRequested()) {
            write(runLog, "quit-event version=" + version + "\n", true);
            return 0;
        }
        if (mode == "healthy" && elapsed >= runMs) {
            if (armMode != "0" && arm(dir.substr(0, dir.find_last_of(L'\\')), armMode == "stale-first" && firstStart)) return mithnah::launcher::kExitApplyUpdate;
            return exitCode;
        }
        Sleep(200);
    }
}
