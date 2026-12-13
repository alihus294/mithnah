// One wall per data folder. Two processes over one config.json would undo each other's changes, and a second full-screen window hides the
// first one's warnings. The launcher has its own lock for launchers; this one covers a direct start of mithnah.exe and an app that outlived
// its launcher.
//
// What a second start does:
//   started by hand        asks the first to come to the front and exits with code 0.
//   started by a launcher  takes over: asks the first to quit and waits at most kTakeOverMs for it; if it is still there, ends its process
//                          (ruling 82: never two walls; the stores are atomic, so nothing is lost). The launcher's child is the one that is
//                          supervised and updated; had it exited (0 = "the operator quit"), the launcher would exit as well and leave an
//                          unsupervised app, possibly a hung one, as the only wall.
// Neither depends on the first one answering. A hung first instance is asked through a kernel object and never waited for without a limit.
// Only if even that fails two walls exist: the new one runs in front, without the phone remote and with read-only stores
// (read_only_file_ops.h), until it is started again; the old one quits by itself should it ever wake up.
//
// Whose process may be ended: only the one that published itself as the holder of this data folder, and only when the process behind that
// number, looked at through one open handle, was created at the published moment, belongs to the same user and runs the mithnah.exe of the
// same installation (sameInstallation()). In any doubt nothing is ended. A holder from a version before this one published nothing: it is
// asked, never ended.
//
// Windows: a named mutex and two named events in the session's namespace, named by a hash of the data folder, so test runs with their own
// --data-dir never meet; a small shared memory block holds the holder's process id and start time. They vanish with the process, also when it is killed. Elsewhere (tests): a QLockFile in the temp folder, no messages.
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
    /// Ends the holder's process under the conditions above and waits for its end, at most kEndWaitMs. False: it was not ended.
    virtual bool endHolder() = 0;
    virtual void sleepMs(int ms) = 0;
    /// Delivers the messages of later starts on the main thread. Only for the holder of the lock.
    virtual void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) = 0;
};

std::unique_ptr<InstanceChannel> systemInstanceChannel(const QString& dataDir);

/// Two full Windows paths (one letter case or another, '\\' or '/') name the app of one installation: the same file, or the mithnah.exe in
/// app\ and app.old\ of one folder (launcher/README.md section 6: after a blocked update the launcher runs app.old\ in place).
bool sameInstallation(const QString& ownExe, const QString& otherExe);

class InstanceGuard {
public:
    static constexpr int kTakeOverMs = 3000;
    static constexpr int kPollMs = 100;
    static constexpr int kEndWaitMs = 5000;

    enum class Outcome {
        First,     ///< nobody else: run
        TookOver,  ///< the other one quit: run
        Replaced,  ///< the other one did not answer and its process was ended: run
        Beside,    ///< the other one does not answer and could not be ended: run in front of it, read-only and without the phone remote
        Leave,     ///< the other one was asked to come to the front: exit with code 0
    };

    explicit InstanceGuard(std::unique_ptr<InstanceChannel> channel) : channel_(std::move(channel)) {}

    Outcome claim(bool underLauncher);
    /// After First, TookOver or Replaced: what a later start wants. (After Beside the messages still belong to the other instance.)
    void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit);

private:
    bool claimWithin(int ms);

    std::unique_ptr<InstanceChannel> channel_;
    bool holder_ = false;
};

}  // namespace mithnah::integration
