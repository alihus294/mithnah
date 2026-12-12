// The app's end of the launcher contract (launcher/README.md section 4): the heartbeat, "healthy" once, and the launcher's request to quit.
// Without a launcher every part is a no-op and no timer runs.
//
// The heartbeat is a main-thread timer on purpose: a hung event loop stops it, and the launcher restarts the app after 60 s. Do not move it
// to a thread. The first beat comes from the event loop too (it ends the launcher's 120 s start-up grace).
#pragma once

#include <QObject>
#include <QTimer>

#include <functional>
#include <memory>

namespace mithnah::integration {

/// The launcher's events behind an interface, so the link is tested without Windows (the real one: systemLauncherSignals()).
class LauncherSignals {
public:
    virtual ~LauncherSignals() = default;
    virtual bool underLauncher() const = 0;
    virtual void beat() = 0;
    virtual void healthy() = 0;
    virtual bool quitRequested() const = 0;
    /// Calls `onQuit` on the main thread as soon as the quit event is set. The launcher waits only 5 s before it kills the app, so the
    /// 5 s heartbeat tick alone would be too late; that tick still polls quitRequested() as a fallback.
    virtual void watchQuit(QObject* context, std::function<void()> onQuit) = 0;
};

/// launcher/client/heartbeat_client.h; on other platforms "no launcher".
std::unique_ptr<LauncherSignals> systemLauncherSignals();

class LauncherLink : public QObject {
    Q_OBJECT
public:
    static constexpr int kBeatIntervalMs = 5000;

    explicit LauncherLink(std::unique_ptr<LauncherSignals> signalsOfLauncher, QObject* parent = nullptr);

    bool underLauncher() const { return events_->underLauncher(); }
    /// Starts the heartbeat and the quit watch. `beatIntervalMs` is for tests.
    void start(int beatIntervalMs = kBeatIntervalMs);
    /// Confirms an update trial and hides the splash. Only the first call does anything.
    void reportHealthy();
    bool healthyReported() const { return healthyReported_; }

signals:
    /// The installer wants the app gone: quit with exit code 0, without the PIN. Emitted once.
    void quitRequested();

private:
    void tick();
    void onQuit();

    std::unique_ptr<LauncherSignals> events_;
    QTimer timer_;
    bool healthyReported_ = false;
    bool quitSeen_ = false;
};

}  // namespace mithnah::integration
