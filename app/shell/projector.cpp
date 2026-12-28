#include "shell/projector.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QPointer>
#include <QProcess>
#include <QThreadPool>

#include <set>
#include <tuple>
#include <vector>

#include "shell/error_presenter.h"
#include "shell/main_window.h"
#include "shell/strings_ar.h"
#include "shell/toast_host.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace mithnah::shell {

#ifdef Q_OS_WIN
namespace {

int connectedDisplays() {
    for (int tries = 0; tries < 3; ++tries) {   // the list may grow between the two calls
        UINT32 paths = 0, modes = 0;
        if (GetDisplayConfigBufferSizes(QDC_ALL_PATHS, &paths, &modes) != ERROR_SUCCESS) return -1;
        std::vector<DISPLAYCONFIG_PATH_INFO> path(paths);
        std::vector<DISPLAYCONFIG_MODE_INFO> mode(modes);
        const LONG r = QueryDisplayConfig(QDC_ALL_PATHS, &paths, path.data(), &modes, mode.data(), nullptr);
        if (r == ERROR_INSUFFICIENT_BUFFER) continue;
        if (r != ERROR_SUCCESS) return -1;
        std::set<std::tuple<LONG, DWORD, UINT32>> targets;   // each display stands in many paths
        for (UINT32 i = 0; i < paths; ++i)
            if (path[i].targetInfo.targetAvailable) targets.insert({path[i].targetInfo.adapterId.HighPart, path[i].targetInfo.adapterId.LowPart, path[i].targetInfo.id});
        return static_cast<int>(targets.size());
    }
    return -1;
}

bool extendDesktop() {
    if (SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_TOPOLOGY_EXTEND) == ERROR_SUCCESS) return true;
    // a projector Windows has never seen extended may have nothing stored to go back to
    return SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_TOPOLOGY_EXTEND | SDC_PATH_PERSIST_IF_REQUIRED) == ERROR_SUCCESS;
}

// A 32-bit program sees SysWOW64 in the place of System32 on a 64-bit Windows, and DisplaySwitch.exe is not in it: Sysnative is the way to the real folder.
bool openDisplaySwitch() {
    wchar_t buf[MAX_PATH + 1] = {};
    const UINT n = GetSystemWindowsDirectoryW(buf, MAX_PATH);
    if (n == 0 || n > MAX_PATH) return false;
    const QString windows = QString::fromWCharArray(buf, static_cast<int>(n));
    for (const char* folder : {"/Sysnative/", "/System32/"}) {
        const QString path = windows + QLatin1String(folder) + QStringLiteral("DisplaySwitch.exe");
        if (QFileInfo::exists(path)) return QProcess::startDetached(QDir::toNativeSeparators(path), QStringList{});
    }
    return false;
}

}  // namespace

ProjectorBackend windowsProjector() { return {&connectedDisplays, &extendDesktop, &openDisplaySwitch}; }
#else
ProjectorBackend windowsProjector() {
    return {[] { return 1; }, [] { return false; }, [] { return false; }};
}
#endif

ProjectorSetup::ProjectorSetup(MainWindow* window, ProjectorBackend backend, std::function<void(const common::Error&)> saveFailed, QObject* parent)
    : QObject(parent), window_(window), backend_(std::move(backend)), saveFailed_(std::move(saveFailed)) {
    giveUp_.setSingleShot(true);
    connect(&giveUp_, &QTimer::timeout, this, [this] { finish(false); });
    connect(window_, &MainWindow::screensChanged, this, [this] {
        if (working_ && window_->twoScreens()) finish(true);
    });
}

QString ProjectorSetup::label() const { return window_->desktopScreens() > 1 ? strings::projectorSwap() : strings::projectorSetUp(); }

void ProjectorSetup::say(const QString& text, bool error) {
    ToastSpec t;
    t.key = QStringLiteral("projector");   // one after the other in the same place
    t.kind = error ? ToastSpec::Kind::Error : ToastSpec::Kind::Info;
    t.title = text;
    t.durationMs = ErrorPresenter::readingTimeMs(text, QString(), QString());
    window_->toasts()->post(t);
}

void ProjectorSetup::press() {
    if (working_ || (lastPress_.isValid() && lastPress_.elapsed() < kPressHoldMs)) return;
    lastPress_.start();
    if (window_->twoScreens()) {
        const common::Status kept = window_->swapScreens();
        if (kept.ok()) say(strings::projectorSwapped());
        else if (saveFailed_) saveFailed_(kept.error());
        return;
    }
    if (window_->desktopScreens() > 1) return;   // Windows has just done it: the window parts within two seconds
    const int connected = backend_.connected ? backend_.connected() : -1;
    if (connected >= 0 && connected < 2) {
        say(strings::projectorMissing(), true);
        return;
    }
    working_ = true;
    window_->forgetSwap();   // the usual order: the worshippers' screen is the one Windows does not call the first
    say(strings::projectorWorking());
    giveUp_.start(kGiveUpMs);
    // Not here: Windows tells every window of the change and waits for each, this one too, and the wall's clock goes on meanwhile.
    QThreadPool::globalInstance()->start([self = QPointer<ProjectorSetup>(this), extend = backend_.extend] {
        const bool ok = extend && extend();
        QMetaObject::invokeMethod(qApp, [self, ok] {
            if (self) self->extended(ok);
        }, Qt::QueuedConnection);
    });
}

void ProjectorSetup::extended(bool ok) {
    if (!working_) return;
    if (!ok && window_->desktopScreens() < 2) finish(false);
}

void ProjectorSetup::finish(bool ok) {
    if (!working_) return;
    if (!ok && window_->desktopScreens() > 1) {   // Windows did it and still moves things about: the window follows by itself
        giveUp_.start(kGiveUpMs);
        return;
    }
    working_ = false;
    giveUp_.stop();
    if (ok) {
        say(strings::projectorDone());
        return;
    }
    say(backend_.openChooser && backend_.openChooser() ? strings::projectorFailed() : strings::projectorByHand(), true);
}

}  // namespace mithnah::shell
