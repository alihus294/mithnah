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

/// What Windows says of the displays; false when it does not.
bool displayPaths(UINT32 which, std::vector<DISPLAYCONFIG_PATH_INFO>* path, std::vector<DISPLAYCONFIG_MODE_INFO>* mode) {
    for (int tries = 0; tries < 3; ++tries) {   // the list may grow between the two calls
        UINT32 paths = 0, modes = 0;
        if (GetDisplayConfigBufferSizes(which, &paths, &modes) != ERROR_SUCCESS) return false;
        path->resize(paths);
        mode->resize(modes);
        const LONG r = QueryDisplayConfig(which, &paths, path->data(), &modes, mode->data(), nullptr);
        if (r == ERROR_INSUFFICIENT_BUFFER) continue;
        path->resize(paths);
        mode->resize(modes);
        return r == ERROR_SUCCESS;
    }
    return false;
}

int connectedDisplays() {
    std::vector<DISPLAYCONFIG_PATH_INFO> path;
    std::vector<DISPLAYCONFIG_MODE_INFO> mode;
    if (!displayPaths(QDC_ALL_PATHS, &path, &mode)) return -1;
    std::set<std::tuple<LONG, DWORD, UINT32>> targets;   // each display stands in many paths
    for (const DISPLAYCONFIG_PATH_INFO& p : path)
        if (p.targetInfo.targetAvailable) targets.insert({p.targetInfo.adapterId.HighPart, p.targetInfo.adapterId.LowPart, p.targetInfo.id});
    return static_cast<int>(targets.size());
}

bool extendDesktop() {
    return SetDisplayConfig(0, nullptr, 0, nullptr, SDC_APPLY | SDC_TOPOLOGY_EXTEND) == ERROR_SUCCESS;   // the last extended places, or the best ones for a new projector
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

std::optional<QPoint> laptopCorner() {
    std::vector<DISPLAYCONFIG_PATH_INFO> path;
    std::vector<DISPLAYCONFIG_MODE_INFO> mode;
    if (!displayPaths(QDC_ONLY_ACTIVE_PATHS, &path, &mode)) return std::nullopt;
    for (const DISPLAYCONFIG_PATH_INFO& p : path) {
        const auto by = p.targetInfo.outputTechnology;
        if (by != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL && by != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS && by != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED &&
            by != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_UDI_EMBEDDED)
            continue;
        const UINT32 at = p.sourceInfo.modeInfoIdx;
        if (at >= mode.size() || mode[at].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) return std::nullopt;
        return QPoint(mode[at].sourceMode.position.x, mode[at].sourceMode.position.y);
    }
    return std::nullopt;
}

ProjectorBackend windowsProjector() { return {&connectedDisplays, &extendDesktop, &laptopCorner, &openDisplaySwitch}; }
#else
std::optional<QPoint> laptopCorner() { return std::nullopt; }

ProjectorBackend windowsProjector() {
    return {[] { return 1; }, [] { return false; }, &laptopCorner, [] { return false; }};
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
        if (window_->desktopScreens() < 2) {   // the cable has just gone, and the window follows in a moment: nothing to turn round
            say(strings::projectorMissing(), true);
            return;
        }
        const common::Status kept = window_->swapScreens();
        if (kept.ok()) say(strings::projectorSwapped());
        else if (saveFailed_) saveFailed_(kept.error());
        return;
    }
    if (window_->desktopScreens() < 2) {
        const int connected = backend_.connected ? backend_.connected() : -1;
        if (connected >= 0 && connected < 2) {
            say(strings::projectorMissing(), true);
            return;
        }
        if (!asking_) {
            asking_ = true;
            // Not here: Windows tells every window of the change and waits for each, this one too, and the wall's clock goes on meanwhile.
            QThreadPool::globalInstance()->start([self = QPointer<ProjectorSetup>(this), extend = backend_.extend] {
                const bool ok = extend && extend();
                QMetaObject::invokeMethod(qApp, [self, ok] {
                    if (self) self->extended(ok);
                }, Qt::QueuedConnection);
            });
        }
    }   // else Windows has just done it by itself, and the window parts within two seconds
    working_ = true;
    say(strings::projectorWorking());
    giveUp_.start(kGiveUpMs);
}

void ProjectorSetup::extended(bool ok) {
    asking_ = false;
    if (!working_) return;
    if (ok) giveUp_.start(kGiveUpMs);   // from now: the window has not heard of it yet
    else finish(false);
}

void ProjectorSetup::finish(bool ok) {
    if (!working_) return;
    if (!ok && (asking_ || window_->desktopScreens() > 1)) {   // Windows is slow, or did it and still moves things about: the window follows by itself
        giveUp_.start(kGiveUpMs);
        return;
    }
    working_ = false;
    giveUp_.stop();
    if (ok) {
        // The laptop's own panel is the operator's (screens::arrange); the worshippers' window stands there only after a «تبديل» of another day.
        const std::optional<QPoint> laptop = backend_.laptop ? backend_.laptop() : std::nullopt;
        if (laptop && *laptop == window_->wallCorner()) {
            const common::Status kept = window_->swapScreens();
            if (!kept.ok() && saveFailed_) {
                saveFailed_(kept.error());
                return;
            }
        }
        say(laptop ? strings::projectorDone() : strings::projectorDoneLook());
        return;
    }
    const int connected = backend_.connected ? backend_.connected() : -1;
    if (connected >= 0 && connected < 2) say(strings::projectorMissing(), true);   // pulled out meanwhile
    else say(backend_.openChooser && backend_.openChooser() ? strings::projectorFailed() : strings::projectorByHand(), true);
}

}  // namespace mithnah::shell
