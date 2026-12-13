#include "integration/instance_guard.h"

#include <QCryptographicHash>
#include <QDir>
#include <QLockFile>
#include <QThread>

#include <string>
#include <vector>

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
        if (owner_) UnmapViewOfFile(owner_);
        for (HANDLE h : {mutex_, show_, quit_, block_})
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
        publish();
        return true;
    }
    void askToShow() override {
        AllowSetForegroundWindow(ASFW_ANY);   // Windows lets only the foreground process hand the foreground on
        post(QStringLiteral(".show"));
    }
    void askToQuit() override { post(QStringLiteral(".quit")); }
    bool endHolder() override {
        Owner owner;
        if (!readOwner(&owner) || owner.processId == 0 || owner.processId == GetCurrentProcessId()) return false;
        // From here on everything is asked of this one handle: the number cannot come to mean another process.
        // (The full query right, which includes the limited one: OpenProcessToken may want it on Windows 7.)
        const HANDLE h = OpenProcess(PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION | SYNCHRONIZE, FALSE, owner.processId);
        if (!h) return false;
        bool ended = false;
        if (startTime(h) == owner.startTime && owner.startTime != 0 && sameUser(h) && sameInstallation(exeOf(GetCurrentProcess()), exeOf(h)))
            ended = TerminateProcess(h, 1) && WaitForSingleObject(h, InstanceGuard::kEndWaitMs) == WAIT_OBJECT_0;
        CloseHandle(h);
        return ended;
    }
    void sleepMs(int ms) override { Sleep(static_cast<DWORD>(ms)); }
    void listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) override {
        watch(show_, context, std::move(onShow));
        watch(quit_, context, std::move(onQuit));
    }

private:
    /// The shared block "<name>.owner". `version` first: a later layout must not be misread.
    struct Owner {
        DWORD version = 0;
        DWORD processId = 0;
        ULONGLONG startTime = 0;
    };
    static constexpr DWORD kOwnerVersion = 1;

    void publish() {
        block_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(Owner), wide(name_ + QStringLiteral(".owner")).c_str());
        if (!block_) return;
        owner_ = static_cast<Owner*>(MapViewOfFile(block_, FILE_MAP_WRITE, 0, 0, sizeof(Owner)));
        if (!owner_) return;
        owner_->version = 0;
        owner_->processId = GetCurrentProcessId();
        owner_->startTime = startTime(GetCurrentProcess());
        MemoryBarrier();
        owner_->version = kOwnerVersion;
    }
    bool readOwner(Owner* out) const {
        const HANDLE block = OpenFileMappingW(FILE_MAP_READ, FALSE, wide(name_ + QStringLiteral(".owner")).c_str());
        if (!block) return false;
        const auto* view = static_cast<const Owner*>(MapViewOfFile(block, FILE_MAP_READ, 0, 0, sizeof(Owner)));
        if (view) {
            *out = *view;
            UnmapViewOfFile(view);
        }
        CloseHandle(block);
        return view != nullptr && out->version == kOwnerVersion;
    }
    static ULONGLONG startTime(HANDLE process) {
        FILETIME created, exited, kernel, user;
        if (!GetProcessTimes(process, &created, &exited, &kernel, &user)) return 0;
        return (static_cast<ULONGLONG>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
    }
    static QString exeOf(HANDLE process) {
        std::wstring path(32768, L'\0');
        DWORD size = static_cast<DWORD>(path.size());
        if (!QueryFullProcessImageNameW(process, 0, &path[0], &size)) return QString();
        return QString::fromWCharArray(path.data(), static_cast<int>(size));
    }
    /// The user of a process as a TOKEN_USER in its buffer; empty when it cannot be read.
    static std::vector<BYTE> userOf(HANDLE process) {
        HANDLE token = nullptr;
        if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return {};
        DWORD size = 0;
        GetTokenInformation(token, TokenUser, nullptr, 0, &size);
        std::vector<BYTE> buffer(size);
        const bool ok = size >= sizeof(TOKEN_USER) && GetTokenInformation(token, TokenUser, buffer.data(), size, &size);
        CloseHandle(token);
        return ok ? buffer : std::vector<BYTE>();
    }
    static bool sameUser(HANDLE process) {
        std::vector<BYTE> mine = userOf(GetCurrentProcess());
        std::vector<BYTE> theirs = userOf(process);
        if (mine.empty() || theirs.empty()) return false;
        return EqualSid(reinterpret_cast<TOKEN_USER*>(mine.data())->User.Sid, reinterpret_cast<TOKEN_USER*>(theirs.data())->User.Sid) != FALSE;
    }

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
    HANDLE block_ = nullptr;
    Owner* owner_ = nullptr;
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
    bool endHolder() override { return false; }
    void sleepMs(int ms) override { QThread::msleep(static_cast<unsigned long>(ms)); }
    void listen(QObject*, std::function<void()>, std::function<void()>) override {}

private:
    QLockFile lock_;
};

#endif

}  // namespace

std::unique_ptr<InstanceChannel> systemInstanceChannel(const QString& dataDir) { return std::make_unique<SystemChannel>(instanceName(dataDir)); }

bool sameInstallation(const QString& ownExe, const QString& otherExe) {
    const auto parts = [](QString path) { return path.replace(QLatin1Char('\\'), QLatin1Char('/')).toLower().split(QLatin1Char('/')); };
    const QStringList own = parts(ownExe);
    const QStringList other = parts(otherExe);
    if (own.size() < 4 || own.size() != other.size()) return false;   // C:/<installation>/app/mithnah.exe at least
    if (own == other) return true;
    const QStringList folders{QStringLiteral("app"), QStringLiteral("app.old")};
    const int n = own.size();
    return own.mid(0, n - 2) == other.mid(0, n - 2) && folders.contains(own.at(n - 2)) && folders.contains(other.at(n - 2)) &&
           own.at(n - 1) == QLatin1String("mithnah.exe") && other.at(n - 1) == own.at(n - 1);
}

bool InstanceGuard::claimWithin(int ms) {
    for (int waited = 0; waited < ms; waited += kPollMs) {
        channel_->sleepMs(kPollMs);
        if (channel_->tryClaim()) return true;
    }
    return false;
}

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
    holder_ = claimWithin(kTakeOverMs);
    if (holder_) return Outcome::TookOver;
    const bool ended = channel_->endHolder();
    // Also when nothing was ended: it may have gone by itself in the last moment.
    holder_ = channel_->tryClaim() || (ended && claimWithin(1000));
    return !holder_ ? Outcome::Beside : ended ? Outcome::Replaced : Outcome::TookOver;
}

void InstanceGuard::listen(QObject* context, std::function<void()> onShow, std::function<void()> onQuit) {
    if (holder_) channel_->listen(context, std::move(onShow), std::move(onQuit));
}

}  // namespace mithnah::integration
