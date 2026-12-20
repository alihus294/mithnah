#include "launcher/core/supervisor.h"

#include <algorithm>
#include <utility>

#include "launcher/client/events.h"

namespace mithnah::launcher {

Supervisor::Supervisor(UpdateApplier& applier, Host& host, Ui& ui, SupervisorConfig config, std::function<void(const std::string&)> log)
    : applier_(applier), host_(host), ui_(ui), config_(std::move(config)), log_(std::move(log)) {}

void Supervisor::log(const std::string& line) const {
    if (log_) log_(line);
}

std::int64_t Supervisor::backoffFor(int consecutiveFailures) const {
    if (config_.backoffMs.empty()) return 0;
    const std::size_t i = std::min<std::size_t>(static_cast<std::size_t>(std::max(consecutiveFailures, 0)), config_.backoffMs.size() - 1);
    return config_.backoffMs[i];
}

int Supervisor::run() {
    int failures = 0;
    int prepareFailures = 0;  // in a row; not reset by the fallback start, so a lasting blockage costs the retries only once
    // A rollback is blocked and only app.old/ can run (applier_.mustStartOldTree()): since when, and whether the waiting is over. Kept
    // until a step succeeds, for the same reason.
    std::int64_t darkSince = -1;
    bool oldInPlace = false;
    std::int64_t recordsSince = -1;  // the old version is back, only records are missing (applier_.onlyRecordsLeft()): since when
    // The app asked for the update (75) but no trial came of it: see RunEnd::ApplyUpdate.
    bool applyAsked = false;
    bool applyWasFruitless = false;
    for (;;) {
        ui_.showSplash(failures);
        host_.releaseTree();
        const std::int64_t prepareStart = host_.nowMs();
        AppTree tree = AppTree::Current;
        Result<LaunchMode> mode = applier_.prepareLaunch();
        if (!mode) {
            // An update step is blocked (e.g. a rename by an open handle, a full disk); the journal says where to resume.
            log(eventLine(event::PrepareFailed) + " code=" + mode.error().code + " detail=" + mode.error().message);
            if (config_.noRestart) return 3;
            if (applier_.mustStartOldTree()) {
                if (darkSince < 0) darkSince = prepareStart;
                if (!oldInPlace && host_.nowMs() - darkSince < config_.oldTreeAfterMs) {
                    if (!host_.sleepUntil(host_.nowMs() + config_.oldTreeRetryMs)) return 0;
                    continue;
                }
                oldInPlace = true;
                tree = AppTree::OldInPlace;
                log(eventLine(event::PrepareGaveUp) + " action=start_old_in_place");
                applier_.giveOldTreeItsData();
            } else {
                std::int64_t wait = ++prepareFailures < config_.prepareTries ? backoffFor(prepareFailures - 1) : -1;
                if (wait >= 0 && applier_.onlyRecordsLeft()) {
                    if (recordsSince < 0) recordsSince = prepareStart;
                    wait = std::min(wait, recordsSince + config_.recordsWaitMs - host_.nowMs());
                    if (wait <= 0) wait = -1;
                }
                if (wait >= 0) {
                    if (!host_.sleepUntil(host_.nowMs() + wait)) return 0;
                    continue;
                }
                prepareFailures = config_.prepareTries;
                // Still blocked: the wall must not stay dark. app/ is complete whenever it exists (startApp() fails if it does not),
                // so start it as it is; a later start resumes the step.
                log(eventLine(event::PrepareGaveUp) + " action=start_current");
            }
        } else {
            prepareFailures = 0;
            recordsSince = -1;
            darkSince = -1;
            oldInPlace = false;
        }
        const bool trial = mode && mode.value() == LaunchMode::Trial;
        applyWasFruitless = applyAsked && !trial;
        applyAsked = false;
        if (Status s = host_.startApp(tree); !s) {
            log(eventLine(event::AppStartFailed) + " trial=" + std::string(trial ? "1" : "0") + " code=" + s.error().code);
            if (trial) {
                if (!rollBack("trial.crash", &darkSince)) return 0;
                continue;
            }
            if (config_.noRestart) return 3;
            const std::int64_t delay = backoffFor(failures++);
            ui_.showSplash(failures);
            if (!host_.sleepUntil(host_.nowMs() + delay)) return 0;
            continue;
        }
        log(eventLine(event::AppStarted) + " trial=" + std::string(trial ? "1" : "0"));
        const RunResult r = watch(trial);
        // The app is gone and will be started again: the splash is back before anything else, or a wait below would show the desktop behind the
        // app for up to 300 s (ruling 829). Not after the operator's quit or a stop request: then the launcher ends too. Whether this end counts as a
        // failure is decided below, so the words wait for the next call.
        if (r.end != RunEnd::Quit && r.end != RunEnd::Stop && !config_.noRestart) ui_.showSplash(0);
        switch (r.end) {
        case RunEnd::Quit:
            log(eventLine(event::AppQuit));
            return config_.noRestart ? r.exitCode : 0;
        case RunEnd::Stop:
            log(eventLine(event::Stop));
            return 0;
        case RunEnd::ApplyUpdate:
        case RunEnd::Restart:
            log(eventLine(r.end == RunEnd::ApplyUpdate ? event::AppApplyUpdate : event::AppRestart));
            if (config_.noRestart) return r.exitCode;
            applyAsked = r.end == RunEnd::ApplyUpdate;
            if (applyAsked && (prepareFailures >= config_.prepareTries || applyWasFruitless)) {
                // The update is blocked, or it was not applied the last time either (not armed, refused), and the app may ask for it
                // again as soon as it runs: space the restarts out like crashes.
                if (r.ranMs >= config_.stableMs) failures = 0;
                const std::int64_t delay = backoffFor(failures++);
                ui_.showSplash(failures);
                if (!host_.sleepUntil(host_.nowMs() + delay)) return 0;
                continue;
            }
            failures = 0;
            continue;
        case RunEnd::Crash:
            break;
        }
        log(eventLine(event::AppFailed) + " reason=" + r.reason + " code=" + std::to_string(r.exitCode) + " ran_ms=" + std::to_string(r.ranMs) +
            " trial=" + (trial ? "1" : "0"));
        if (r.reason.compare(0, 6, "trial.") == 0) {
            // The new version failed its trial: back to the previous one at once (no backoff, it is a different program).
            if (!rollBack(r.reason, &darkSince)) return 0;
            if (config_.noRestart) return r.exitCode;
            failures = 0;
            continue;
        }
        if (config_.noRestart) return r.exitCode;
        if (r.ranMs >= config_.stableMs) failures = 0;
        const std::int64_t delay = backoffFor(failures++);
        log(eventLine(event::Backoff) + " ms=" + std::to_string(delay) + " failures=" + std::to_string(failures));
        ui_.showSplash(failures);
        if (!host_.sleepUntil(host_.nowMs() + delay)) return 0;
    }
}

// Returns false if a stop was requested while waiting.
bool Supervisor::rollBack(const std::string& reason, std::int64_t* darkSince) {
    const std::int64_t start = host_.nowMs();
    host_.releaseTree();  // the app may have failed to start with the read-ahead still running: our own handles must not block the rename
    Status s = applier_.rollback(reason);
    if (s) return true;
    log(eventLine(event::RollbackFailed) + " code=" + s.error().code + " detail=" + s.error().message);
    if (config_.noRestart || !applier_.mustStartOldTree()) return true;  // prepareLaunch() resumes it, with its own retries
    *darkSince = start;
    return host_.sleepUntil(host_.nowMs() + config_.oldTreeRetryMs);
}

Supervisor::RunResult Supervisor::watch(bool trial) {
    RunResult result;
    const std::int64_t start = host_.nowMs();
    bool seenBeat = false;
    bool healthy = false;
    // The three windows; an oversleep (below) restarts them.
    std::int64_t graceFrom = start, trialFrom = start, lastBeat = start;
    int trialRestarts = 0;     // in this run
    int silentOversleeps = 0;  // since the last heartbeat
    // The splash goes with the healthy signal, or some time after the first heartbeat: an app that beats is on the wall, healthy or not, and
    // must not stay behind the splash for its whole life. Says nothing about the trial.
    bool splashUp = true;
    std::int64_t splashUntil = -1;  // -1: no heartbeat yet
    auto hideSplash = [&] {
        if (splashUp) ui_.hideSplash();
        splashUp = false;
    };
    std::int64_t confirmAt = -1;  // the confirmation could not be recorded: try again then
    auto confirm = [&] {
        Status s = applier_.confirm();
        log(s ? eventLine(event::TrialConfirmed) : eventLine(event::ConfirmFailed) + " code=" + s.error().code);
        confirmAt = s ? -1 : host_.nowMs() + config_.confirmRetryMs;
    };
    auto failed = [&](const std::string& why) {
        result.end = RunEnd::Crash;
        result.reason = (trial && !healthy) ? "trial." + why : why;
        result.ranMs = host_.nowMs() - start;
        return result;
    };
    for (;;) {
        const std::int64_t heartbeatDeadline = seenBeat ? lastBeat + config_.hangMs : graceFrom + config_.startupGraceMs;
        const bool trialOpen = trial && !healthy;
        const std::int64_t trialDeadline = trialOpen ? trialFrom + config_.trialMs : heartbeatDeadline;
        const std::int64_t until = std::min(heartbeatDeadline, trialDeadline);
        const HostWait w = host_.waitApp(splashUp && splashUntil >= 0 ? std::min(until, splashUntil) : until);
        const std::int64_t now = host_.nowMs();
        if (splashUntil >= 0 && now >= splashUntil && w.event != HostEvent::Exited) hideSplash();
        switch (w.event) {
        case HostEvent::Heartbeat:
            if (!seenBeat) splashUntil = now + config_.splashAfterBeatMs;
            seenBeat = true;
            lastBeat = now;
            silentOversleeps = 0;
            if (confirmAt >= 0 && now >= confirmAt) confirm();
            break;
        case HostEvent::Healthy:
            if (!healthy) {
                healthy = true;
                hideSplash();
                if (trial) confirm();
            }
            break;
        case HostEvent::Exited:
            result.exitCode = w.exitCode;
            result.ranMs = now - start;
            if (w.exitCode == kExitQuit) {
                result.end = RunEnd::Quit;
                return result;
            }
            if (!trialOpen && w.exitCode == kExitApplyUpdate) {
                result.end = RunEnd::ApplyUpdate;
                return result;
            }
            if (!trialOpen && w.exitCode == kExitRestart) {
                result.end = RunEnd::Restart;
                return result;
            }
            return failed("crash");
        case HostEvent::StopRequested: {
            host_.requestQuit();
            const std::int64_t giveUp = host_.nowMs() + config_.quitGraceMs;
            for (;;) {
                const HostWait q = host_.waitApp(giveUp);
                if (q.event == HostEvent::Exited) break;
                // The clock decides, not the event: heartbeats (or a repeated stop) may keep coming until the very end.
                if (q.event == HostEvent::Timeout || host_.nowMs() >= giveUp) {
                    host_.killApp();
                    break;
                }
            }
            result.end = RunEnd::Stop;
            return result;
        }
        case HostEvent::Timeout: {
            if (now < until) break;  // the splash was due, or a spurious early return: wait again
            const bool trialOver = trialOpen && now >= trialDeadline;
            const bool beatOver = now >= heartbeatDeadline;
            if (now - until > config_.oversleepMs && !(trialOver && trialRestarts >= config_.maxOversleeps) &&
                !(beatOver && silentOversleeps >= config_.maxOversleeps)) {
                // We overslept the deadline by far: the machine was suspended or starved, so the app had no chance to beat or to get
                // healthy. Give it fresh windows instead of killing it. EVERY deadline that passed must move, or the next wait returns
                // at once and this branch repeats without end. Counted, so a starved PC cannot keep a hung or broken version forever.
                log(eventLine(event::Oversleep) + " late_ms=" + std::to_string(now - until));
                lastBeat = graceFrom = now;
                if (beatOver) ++silentOversleeps;
                if (trialOver) {
                    ++trialRestarts;
                    trialFrom = now;
                }
                break;
            }
            host_.killApp();
            if (trialOver) return failed("no_healthy");
            return failed(seenBeat ? "hang" : "no_heartbeat");
        }
        }
    }
}

}  // namespace mithnah::launcher
