// launcher.exe (work order 6A, launcher/README.md): single instance, instant splash, then the portable Supervisor drives everything.
// Win32 only, no Qt. Flags starting with --launcher- are the launcher's own; everything else is forwarded to app\mithnah.exe as typed, except an app
// --data-dir, which is refused (exit code 2, README section 5): the launcher must snapshot the folder the app uses.
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "launcher/client/events.h"
#include "launcher/core/data_dir.h"
#include "launcher/core/splash_words.h"
#include "launcher/core/supervisor.h"
#include "launcher/core/update_applier.h"
#include "launcher/win/splash.h"
#include "launcher/win/util.h"
#include "launcher/win/win32_file_system.h"
#include "launcher/win/win32_host.h"

using namespace mithnah::launcher;
using namespace mithnah::launcher::win;

namespace {

struct Options {
    std::wstring forwarded;
    std::wstring splashTiming;
    std::wstring dataDir;
    bool dataDirGiven = false;     // --launcher-data-dir in any form, also empty or without '=': then it must pass the rule
    bool forwardsDataDir = false;  // an app --data-dir among the forwarded arguments
    bool splashOnly = false;
    bool noRestart = false;
    long long hangMs = -1, graceMs = -1, trialMs = -1, backoffPercent = -1;
};

// The command line after the program name, split into tokens with their raw text (Windows quoting: "" groups, \" escapes).
std::vector<std::wstring> rawTokens(const wchar_t* p) {
    if (*p == L'"') {
        ++p;
        while (*p && *p != L'"') ++p;
        if (*p) ++p;
    } else {
        while (*p && *p != L' ' && *p != L'\t') ++p;
    }
    std::vector<std::wstring> out;
    for (;;) {
        while (*p == L' ' || *p == L'\t') ++p;
        if (!*p) break;
        const wchar_t* start = p;
        bool quoted = false;
        while (*p && (quoted || (*p != L' ' && *p != L'\t'))) {
            if (*p == L'\\' && p[1] == L'"') {
                p += 2;
                continue;
            }
            if (*p == L'"') quoted = !quoted;
            ++p;
        }
        out.emplace_back(start, p);
    }
    return out;
}

std::wstring unquote(const std::wstring& s) {
    std::wstring out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == L'\\' && i + 1 < s.size() && s[i + 1] == L'"') {
            out += L'"';
            ++i;
        } else if (s[i] != L'"') {
            out += s[i];
        }
    }
    return out;
}

static_assert(sizeof(wchar_t) == sizeof(char16_t), "Win32 wide strings are UTF-16");
std::u16string u16(const std::wstring& w) { return std::u16string(w.begin(), w.end()); }
std::wstring wide(const std::u16string& u) { return std::wstring(u.begin(), u.end()); }

bool flagValue(const std::wstring& token, const wchar_t* name, std::wstring* value) {
    const std::wstring prefix = std::wstring(name) + L"=";
    if (token.compare(0, prefix.size(), prefix) != 0) return false;
    *value = token.substr(prefix.size());
    return true;
}

Options parse() {
    Options o;
    for (const std::wstring& raw : rawTokens(GetCommandLineW())) {
        const std::wstring t = unquote(raw);
        if (t.compare(0, 11, L"--launcher-") != 0) {
            if (isAppDataDirArgument(u16(t))) o.forwardsDataDir = true;
            if (!o.forwarded.empty()) o.forwarded += L" ";
            o.forwarded += raw;
            continue;
        }
        std::wstring v;
        if (t == L"--launcher-splash-only") o.splashOnly = true;
        else if (t == L"--launcher-no-restart") o.noRestart = true;
        else if (flagValue(t, L"--launcher-splash-timing", &v)) o.splashTiming = v;
        else if (flagValue(t, L"--launcher-data-dir", &v) || t == L"--launcher-data-dir") {
            o.dataDir = v;  // the last one wins, and is checked
            o.dataDirGiven = true;
        }
        else if (flagValue(t, L"--launcher-hang-ms", &v)) o.hangMs = _wtoi64(v.c_str());
        else if (flagValue(t, L"--launcher-grace-ms", &v)) o.graceMs = _wtoi64(v.c_str());
        else if (flagValue(t, L"--launcher-trial-ms", &v)) o.trialMs = _wtoi64(v.c_str());
        else if (flagValue(t, L"--launcher-backoff-scale", &v)) o.backoffPercent = _wtoi64(v.c_str());
        // unknown --launcher- flags are ignored (never forwarded: the app would refuse them)
    }
    return o;
}

// A data-folder flag the launcher cannot honour (rulings 229, 230, 411): no splash, no app, no snapshot, and no fallback to the default
// folder (a test run would then use the runner's real %APPDATA%\Mithnah). One log line, without the value, then exit code 2.
int refuse(const char* reason) {
    const std::wstring root = exeDirectory();
    CreateDirectoryW((root + L"\\update").c_str(), nullptr);
    Log log;
    log.open(root + L"\\update\\launcher.log");
    log.line(refusedLine(reason));
    return 2;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    const std::int64_t mainEntryMs = msSinceProcessStart();  // first: the start gate measures from here to the first paint
    // Before the single-instance lock: a refusal touches only update\launcher.log, so a bad flag exits 2 even while a wall is running.
    Options opt = parse();
    if (opt.dataDirGiven && !isAcceptableDataDir(u16(opt.dataDir))) return refuse(kRefuseDataDir);
    if (opt.forwardsDataDir) return refuse(kRefuseAppDataDir);
    const HANDLE guard = CreateMutexW(nullptr, TRUE, L"Local\\MithnahLauncher");
    if (guard && GetLastError() == ERROR_ALREADY_EXISTS) return 0;  // already running: nothing to do

    // Inherited by the app: a missing DLL or a crash ends the process at once instead of waiting behind a system dialog nobody answers.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    // Applying an update can keep this thread busy for longer than 5 s: no white "not responding" veil over the splash.
    DisableProcessWindowsGhosting();

    if (opt.splashTiming.empty()) opt.splashTiming = envVar(L"MITHNAH_SPLASH_TIMING");

    // 1. The splash, before anything that can take time.
    Splash splash;
    splash.setTimingFile(opt.splashTiming, mainEntryMs);
    if (splash.create(instance)) splash.show();
    if (opt.splashOnly) {
        Splash::pump();
        return splash.painted() ? 0 : 2;
    }

    // Our own working directory never stays inside app\ (it must remain renamable).
    const std::wstring root = exeDirectory();
    SetCurrentDirectoryW(root.c_str());
    std::wstring dataDir = opt.dataDir;
    const char* dataDirSource = "flag";
    if (!opt.dataDirGiven) {
        const DataDirChoice choice = defaultDataDir(u16(envVar(L"APPDATA")), u16(root));
        dataDir = wide(choice.dir);
        dataDirSource = choice.source;
    }

    const HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, L"Local\\MithnahLauncher.Stop");
    if (stop) ResetEvent(stop);

    Log log;
    CreateDirectoryW((root + L"\\update").c_str(), nullptr);
    log.open(root + L"\\update\\launcher.log");
    log.line(startLine(splash.paintedMs()));
    // The source only: this line and the refusal never log the folder (it holds the user name). Detail messages of the supervisor and the
    // applier (an I/O error naming a file, for instance) still may.
    log.line(dataDirLine(dataDirSource));
    auto logFn = [&log](const std::string& line) { log.line(line); };

    Win32FileSystem fs;
    UpdateApplier applier(fs, fromWin(root), fromWin(dataDir), logFn, [] { return ArmClock{utcMs(), uptimeMs()}; });
    Win32Host host(root, opt.forwarded, dataDir, stop);

    class SplashUi : public Ui {
    public:
        SplashUi(Splash& s, Host& host) : s_(s), host_(host) {}
        void showSplash(int failures) override {
            s_.setText(words_.next(failures, host_.nowMs()));
            s_.show();
        }
        void hideSplash() override {
            s_.hide();
            words_.appIsOnTheWall();
        }

    private:
        Splash& s_;
        Host& host_;
        SplashWords words_;
    } ui(splash, host);

    SupervisorConfig config;
    config.noRestart = opt.noRestart;
    if (opt.hangMs > 0) config.hangMs = opt.hangMs;
    if (opt.graceMs > 0) config.startupGraceMs = opt.graceMs;
    if (opt.trialMs > 0) config.trialMs = opt.trialMs;
    if (opt.backoffPercent > 0)
        for (std::int64_t& b : config.backoffMs) b = b * opt.backoffPercent / 100;

    Supervisor supervisor(applier, host, ui, config, logFn);
    const int code = supervisor.run();
    log.line(exitLine(code));
    if (stop) CloseHandle(stop);
    if (guard) CloseHandle(guard);
    return code;
}
