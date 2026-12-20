// Supervisor: the launcher's main loop (launcher/README.md sections 4 and 8). Starts the app, watches heartbeat and health, restarts
// after a crash or hang with backoff, applies updates when the app asks (exit 75) and drives the update trial (confirm / rollback).
// Portable: process, events, clock and splash go through Host and Ui, so the policy is tested on Linux with a scripted fake host.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "launcher/client/exit_codes.h"  // kExitQuit, kExitApplyUpdate, kExitRestart (README section 4)
#include "launcher/core/update_applier.h"

namespace mithnah::launcher {

enum class HostEvent {
    Exited,         ///< the app process ended; exitCode set
    Heartbeat,      ///< the heartbeat event was set
    Healthy,        ///< the healthy event was set
    Timeout,        ///< `until` was reached
    StopRequested,  ///< the installer set Local\MithnahLauncher.Stop (it stays set; not reported again after requestQuit())
};

struct HostWait {
    HostEvent event = HostEvent::Timeout;
    int exitCode = 0;
};

/// Which tree startApp() runs.
enum class AppTree {
    Current,     ///< app/
    OldInPlace,  ///< app.old/, while a rollback cannot put it back at app/ (README section 6): better than a dark wall
};

class Host {
public:
    virtual ~Host() = default;
    /// Monotonic milliseconds that do not advance while the machine sleeps (Win32: QueryUnbiasedInterruptTime).
    virtual std::int64_t nowMs() = 0;
    /// Starts mithnah.exe of `tree` with the forwarded arguments and fresh heartbeat/healthy/quit events.
    virtual common::Status startApp(AppTree tree) = 0;
    /// Waits for the next event of the running app, or until `untilMs`.
    virtual HostWait waitApp(std::int64_t untilMs) = 0;
    /// Asks the app to quit (sets its quit event).
    virtual void requestQuit() = 0;
    /// Terminates the app and waits for it to end.
    virtual void killApp() = 0;
    /// Sleeps until `untilMs` (pumping the splash). Returns false if a stop was requested meanwhile.
    virtual bool sleepUntil(std::int64_t untilMs) = 0;
    /// Closes every handle into app/ (read-ahead) before an update step may rename it.
    virtual void releaseTree() = 0;
};

class Ui {
public:
    virtual ~Ui() = default;
    /// Never while the app runs. `failures`: so many in a row, for the words on it (splash_words.h). Called again while the splash is up, only the words
    /// may change (it must not come in front of a technician's window). The first call after hideSplash() is what puts it in front of every window.
    virtual void showSplash(int failures) = 0;
    /// The app is on the wall: healthy, or beating for a while. Never for a run that ended before that, or the splash would cover a technician's window
    /// again at every try of a crash loop (ruling 849).
    virtual void hideSplash() = 0;
};

struct SupervisorConfig {
    std::int64_t hangMs = 60000;         ///< no heartbeat for this long after the first one -> hang
    std::int64_t startupGraceMs = 120000;  ///< no first heartbeat for this long after start -> hang
    std::int64_t trialMs = 60000;        ///< update trial: healthy must come within this
    std::int64_t stableMs = 600000;      ///< a run this long resets the backoff
    std::int64_t oversleepMs = 5000;     ///< a wait that returns this late past its deadline means suspend/starvation, not a hang
    int maxOversleeps = 3;               ///< fresh windows granted for that: per trial run, and in a row without a heartbeat in between
    std::int64_t quitGraceMs = 5000;     ///< stop request: time the app gets to quit before it is terminated
    std::vector<std::int64_t> backoffMs = {1000, 2000, 5000, 10000, 30000, 60000, 120000, 300000};
    int prepareTries = 4;                ///< failed prepareLaunch() calls in a row after which app/ is started anyway
    std::int64_t oldTreeRetryMs = 1000;  ///< only app.old/ left because its rename is blocked: try again this often ...
    std::int64_t oldTreeAfterMs = 10000; ///< ... and start the app from app.old/ once the wall was dark this long
    std::int64_t recordsWaitMs = 2000;   ///< the old version is back and only a record of the rollback is blocked: wait this long in all
    std::int64_t splashAfterBeatMs = 15000;  ///< the splash goes this long after the first heartbeat of a run that does not get healthy
    std::int64_t confirmRetryMs = 60000; ///< the confirmation of a healthy version could not be written: try again this often
    bool noRestart = false;              ///< run once and return the app's exit code
};

class Supervisor {
public:
    Supervisor(UpdateApplier& applier, Host& host, Ui& ui, SupervisorConfig config,
               std::function<void(const std::string&)> log = {});

    /// Runs until the operator quits the app (returns 0), a stop is requested (0), or, with noRestart, the first run ends (its code).
    int run();

    /// Backoff before restart number `consecutiveFailures` (0-based), from the table; the last entry repeats.
    std::int64_t backoffFor(int consecutiveFailures) const;

private:
    enum class RunEnd { Quit, ApplyUpdate, Restart, Crash, Stop };
    struct RunResult {
        RunEnd end = RunEnd::Crash;
        int exitCode = 0;
        std::string reason;  ///< crash | hang | no_heartbeat | no_healthy
        std::int64_t ranMs = 0;
    };

    RunResult watch(bool trial);
    bool rollBack(const std::string& reason, std::int64_t* darkSince);
    void log(const std::string& line) const;

    UpdateApplier& applier_;
    Host& host_;
    Ui& ui_;
    SupervisorConfig config_;
    std::function<void(const std::string&)> log_;
};

}  // namespace mithnah::launcher
