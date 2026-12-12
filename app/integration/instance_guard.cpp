#include "integration/instance_guard.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLockFile>
#include <QThread>

#include <string>

#ifdef Q_OS_WIN
#include <windows.h>

#include <QWinEventNotifier>
#endif

namespace mithnah::integration {

namespace {

/// The same folder written differently must give the same name.
QString instanceName(const QString& dataDir) {
    QString path = QDir::cleanPath(QDir(dataDir).absolutePath());
#ifdef Q_OS_WIN
    path = path.toLower();
#endif
    const QByteArray hash = QCryptographicHash::hash(path.toUtf8(), QCryptographicHash::Sha256).toHex().left(24);
    return QStringLiteral("Mithnah-") + QString::fromLatin1(hash);
}

#ifdef Q_OS_WIN

class SystemChannel final : public InstanceChannel {
public:
    explicit SystemChannel(const QString& name) : name_(QStringLiteral("Local\\") + name) {}
    ~SystemChannel() override {
        for (HANDLE h : {mutex_, show_, quit_})
            if (h) CloseHandle(h);
    }

    bool tryClaim() override {
        // The mutex's existence is the lock; nobody ever waits on it.
        const HANDLE h = CreateMutexW(nullptr, FALSE, wide(name_).c_str());
        const DWORD error = GetLastError();
        if (!h) return error != ERROR_ACCESS_DENIED;   // someone else's object of that name; any other failure must not keep the wall dark
        if (error == ERROR_ALREADY_EXISTS) {
            CloseHandle(h);   // an open handle would keep the name alive after the holder is gone
            return false;
        }
        mutex_ = h;
        show_ = CreateEventW(nullptr, FALSE, FALSE, wide(name_ + QStringLiteral(".show")).c_str());
        quit_ = CreateEventW(nullptr, FALSE, FALSE, wide(name_ + QStringLiteral(".quit")).c_str());
        return true;
    }
    void askToShow() override {
        AllowSetForegroundWindow(ASFW_ANY);   // Windows lets only the foreground process hand the foreground on
        post(QStringLiteral(".show"));
    }
    void askToQuit() override { post(QStringLiteral(".quit")); }
    void sleepMs(int ms) override { Sleep(static_cast<DWORD>(ms)); }
    void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) override {
        watch(show_, context, std::move(onShow));
        watch(quit_, context, std::move(onQuit));
    }

private:
    static std::wstring wide(const QString& s) { return s.toStdWString(); }
    void post(const QString& suffix) const {
        const HANDLE h = OpenEventW(EVENT_MODIFY_STATE, FALSE, wide(name_ + suffix).c_str());
        if (!h) return;
        SetEvent(h);
        CloseHandle(h);
    }
    static void watch(HANDLE h, QObject* context, std::function<void()> fn) {
        if (!h) return;
        auto* n = new QWinEventNotifier(h, context);
        QObject::connect(n, &QWinEventNotifier::activated, context, [fn] { fn(); });
    }

    QString name_;
    HANDLE mutex_ = nullptr;
    HANDLE show_ = nullptr;
    HANDLE quit_ = nullptr;
};

#else

class SystemChannel final : public InstanceChannel {
public:
    explicit SystemChannel(const QString& name) : lock_(QDir::tempPath() + QLatin1Char('/') + name + QStringLiteral(".lock")) {
        lock_.setStaleLockTime(0);   // stale only when the holder's process is gone, never by age
    }
    bool tryClaim() override { return lock_.tryLock(0) || lock_.error() != QLockFile::LockFailedError; }
    void askToShow() override {}
    void askToQuit() override {}
    void sleepMs(int ms) override { QThread::msleep(static_cast<unsigned long>(ms)); }
    void listen(QObject*, std::function<void()>, std::function<void()>) override {}

private:
    QLockFile lock_;
};

#endif

}  // namespace

std::unique_ptr<InstanceChannel> systemInstanceChannel(const QString& dataDir) { return std::make_unique<SystemChannel>(instanceName(dataDir)); }

InstanceGuard::Outcome InstanceGuard::claim(bool underLauncher) {
    if (channel_->tryClaim()) {
        holder_ = true;
        return Outcome::First;
    }
    if (!underLauncher) {
        channel_->askToShow();
        return Outcome::Leave;
    }
    channel_->askToQuit();
    for (int waited = 0; waited < kTakeOverMs; waited += kPollMs) {
        channel_->sleepMs(kPollMs);
        if (channel_->tryClaim()) {
            holder_ = true;
            return Outcome::TookOver;
        }
    }
    return Outcome::Beside;
}

void InstanceGuard::listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) {
    if (holder_) channel_->listen(context, std::move(onShow), std::move(onQuit));
}

}  // namespace mithnah::integration
