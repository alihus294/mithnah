// One wall per data folder. Two processes over one config.json would undo each other's changes, and a second full-screen window hides the
// first one's warnings. The launcher has its own lock for launchers; this one covers a direct start of mithnah.exe and an app that outlived
// its launcher.
//
// What a second start does:
//   started by hand        asks the first to come to the front and exits with code 0.
//   started by a launcher  takes over: asks the first to quit and waits at most kTakeOverMs for it. The launcher's child is the one that is
//                          supervised and updated; had it exited (0 = "the operator quit"), the launcher would exit as well and leave an
//                          unsupervised app, possibly a hung one, as the only wall.
// Neither depends on the first one answering. A hung first instance is asked through a kernel object and never waited for without a limit;
// after a take-over that got no answer the new wall runs in front of it, and the old one quits by itself should it ever wake up.
//
// Windows: a named mutex and two named events in the session's namespace, named by a hash of the data folder, so test runs with their own
// --data-dir never meet. They vanish with the process, also when it is killed. Elsewhere (tests): a QLockFile in the temp folder, no messages.
#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <memory>

namespace mithnah::integration {

/// The operating system's part, so the policy below is tested without Windows.
class InstanceChannel {
public:
    virtual ~InstanceChannel() = default;
    /// Takes the lock if nobody holds it. Never blocks.
    virtual bool tryClaim() = 0;
    /// Leave a message for the holder; both return at once, also when it is hung.
    virtual void askToShow() = 0;
    virtual void askToQuit() = 0;
    virtual void sleepMs(int ms) = 0;
    /// Delivers the messages of later starts on the main thread. Only for the holder of the lock.
    virtual void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) = 0;
};

std::unique_ptr<InstanceChannel> systemInstanceChannel(const QString& dataDir);

class InstanceGuard {
public:
    static constexpr int kTakeOverMs = 3000;
    static constexpr int kPollMs = 100;

    enum class Outcome {
        First,     ///< nobody else: run
        TookOver,  ///< the other one quit: run
        Beside,    ///< the other one does not answer: run in front of it
        Leave,     ///< the other one was asked to come to the front: exit with code 0
    };

    explicit InstanceGuard(std::unique_ptr<InstanceChannel> channel) : channel_(std::move(channel)) {}

    Outcome claim(bool underLauncher);
    /// After First or TookOver: what a later start wants. (After Beside the messages still belong to the other instance.)
    void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit);

private:
    std::unique_ptr<InstanceChannel> channel_;
    bool holder_ = false;
};

}  // namespace mithnah::integration
