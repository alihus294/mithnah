// The one top-level window: frameless, fullscreen, RTL. It stacks, bottom to top: the wall (a feature supplies it; a placeholder until
// then), overlays (OverlayManager), the floating menu, the toast host. It owns the keyboard path (KeyRouter), idle tracking (IdleMonitor,
// cursor hide) and the close guard.
//
// Close guard (work order 4-1): a close request that comes from the user or the OS (Alt+F4, the task manager's "close window", the menu's
// quit) never closes. It opens the quit dialog (QuitDialog: confirm, or PIN when one is set). Only quitNow() ends the process: the
// dialog calls it after a granted PIN, and the launcher's quit request (Phase 7, MITHNAH_QUIT_EVENT: no PIN, exit 0) and its update/restart
// exit codes (75/76) call it directly. A Windows logoff/shutdown (QGuiApplication::isSavingSession) is not blocked.
//
// Two screens (ruling 902, shell/screens.h): when Windows extends the desktop to a projector this window goes to the worshippers' screen with the wall, a dua and
// the counter, and a second one (shell/desk_window.h) on the operator's screen takes everything else. The screens are read before the first show; a change
// counts after it has stood still for two seconds. With one screen, or two that show the same, there is this window alone, as always.
#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "security/secrets_store.h"
#include "shell/desk_now.h"
#include "shell/error_presenter.h"
#include "shell/floating_menu.h"
#include "shell/front.h"
#include "shell/idle_monitor.h"
#include "shell/key_router.h"
#include "shell/overlay_manager.h"
#include "shell/screens.h"
#include "shell/toast_host.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

class DeskWindow;

class MainWindow : public QWidget {
    Q_OBJECT
public:
    MainWindow(theme::ThemeController* theme, security::SecretsStore* secrets, QWidget* parent = nullptr);
    ~MainWindow() override;

    OverlayManager* overlays() { return overlays_; }
    ToastHost* toasts() { return toasts_; }
    ErrorPresenter* errors() { return &errors_; }
    KeyRouter* keys() { return router_; }
    IdleMonitor* idle() { return idle_; }
    FloatingMenu* menu() { return menu_; }
    QWidget* wall() const { return wall_; }

    /// Replaces the base layer (the window owns it and deletes the previous one).
    void setWall(QWidget* wall);

    /// Fullscreen (the real run) or a plain frameless window of `size` (tests, CI). The first time full screen on Windows it also takes the front
    /// (shell/front.h) and returns how; nothing otherwise.
    std::optional<front::Report> showWall(bool fullscreen, const QSize& size);

    /// ---- two screens (ruling 902) ----
    /// The operator's window while there are two screens; null otherwise.
    DeskWindow* desk() const;
    /// Where the list of screens comes from: Windows in the full screen run; a list of their own in tests, set before showWall().
    void setScreenSource(std::function<std::vector<screens::Screen>()> source) { screenSource_ = std::move(source); }
    /// The source may say something else now (Windows' signals call it): it counts once it has stood still for screens::Settling::kSettleMs.
    void screensNoted();
    /// Where the operator's choice «تبديل الشاشتين» is kept: `read` is asked once, and only when there are two screens; `save` keeps a new one.
    struct ScreenChoice {
        std::function<bool()> read;
        std::function<common::Status(bool swapped)> save;
    };
    void setScreenChoice(ScreenChoice choice) { screenChoice_ = std::move(choice); }
    /// How many screens Windows shows its desktop on now, before anything has settled; 1 where nobody says.
    int desktopScreens() const { return screenSource_ ? static_cast<int>(screenSource_().size()) : 1; }
    /// The operator has a window of his own.
    bool twoScreens() const { return screens_.desk.has_value(); }
    /// A second screen came a moment ago: its taskbar does not keep the front (front::AfterScreens).
    bool watchesNewBar() const { return afterScreens_.waiting(); }
    /// Where the worshippers' window stands on the desktop.
    QPoint wallCorner() const { return {screens_.wall.x, screens_.wall.y}; }
    bool screensSwapped() const { return swapped_.value_or(false); }
    /// The two windows change places at once. Nothing happens while there is one. A failure says that the choice could not be kept for the next start: the
    /// screens are turned round all the same, for the worshippers are waiting before them.
    common::Status swapScreens();

    /// What the operator's window says while the screen `overlayId` (ids::kSlideshow, ids::kTracker) is before the worshippers; an empty id: the wall.
    void setDeskSource(const QString& overlayId, DeskSource source);
    /// Something a source reads has changed. Cheap: it is asked once, from the event loop, and only while there is an operator's window.
    void refreshDesk();

    /// What a close request does: opens the quit dialog.
    void requestQuit();
    /// Ends the application with `exitCode` without asking anything (a granted PIN, the launcher's quit event, update/restart codes).
    void quitNow(int exitCode = 0);
    bool quitting() const { return allowClose_; }
    /// What "end the process" means (default: QCoreApplication::exit). Tests replace it: exit() outside an event loop would make every
    /// later event loop of the test process return at once.
    void setExitFunction(std::function<void(int)> fn) { exit_ = std::move(fn); }

    /// Where the quit dialog reads the support contact from as it opens (UX-D1: it tells the person whom to call when the file of the PIN cannot be used). The
    /// app runtime sets it to the config's contact; none set: «none registered». Used by that one factory, never kept by the dialog past its own life.
    void setQuitSupportContactSource(std::function<QString()> source) { quitSupportContact_ = std::move(source); }

    /// The cursor is hidden after 10 s without the mouse or a touch and shown again by them, not by a key.
    bool cursorHidden() const { return cursorHidden_; }

signals:
    /// Emitted once, from the event loop right after the first paint of the window finished.
    void firstPaint();
    /// quitNow() was called (before the event loop exits): flush what must be flushed.
    void quitRequested(int exitCode);
    /// Two windows became one, one became two, or they went to other screens.
    void screensChanged();
    /// For the log: a window nobody can see had the front of the running wall and the wall asked for it back, or a window that is shown keeps it; and
    /// the screens the wall went to while there are two.
    void frontNoted(const QString& line);

protected:
    bool event(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void relayoutAll();
    void registerDefaultBindings();
    void lookAtFront();
    void watchNewBar();
    void watchWindowsScreens();
    screens::Arrangement wantedScreens();
    void screensSettled();
    void applyScreens(const screens::Arrangement& next);
    void openDesk(const screens::Rect& place);
    void closeDesk();
    void showOnDesk();
    void changedOnScreens();
    void placeWindow(QWidget* window, const screens::Rect& place);
    void relayActivation(QWidget* window);

    theme::ThemeController* theme_;
    security::SecretsStore* secrets_;
    OverlayManager* overlays_;
    ToastHost* toasts_;
    ErrorPresenter errors_;
    KeyRouter* router_;
    IdleMonitor* idle_;
    FloatingMenu* menu_;
    QWidget* wall_ = nullptr;
    bool allowClose_ = false;
    bool firstPaintSeen_ = false;
    bool cursorHidden_ = false;
    bool frontAsked_ = false;
    front::Watch frontWatch_;
    front::SlowStart slowStart_;
    front::AfterScreens afterScreens_;
    std::uintptr_t silentWindow_ = 0;   // did not answer the start's request for the front
    QTimer frontTimer_;            // runs while the wall is not the active window, and for a while after a second screen came
    QElapsedTimer frontClock_;
    DeskWindow* desk_ = nullptr;   ///< made at the first projector, hidden when there is none
    bool fullscreen_ = false;
    bool relaying_ = false;
    std::map<QString, DeskSource> deskSources_;
    bool deskRefreshDue_ = false;
    std::function<std::vector<screens::Screen>()> screenSource_;
    screens::Arrangement screens_;
    ScreenChoice screenChoice_;
    std::optional<bool> swapped_;   ///< none: not read yet
    screens::Settling settling_;
    QTimer settleTimer_;
    QElapsedTimer screenClock_;
    std::function<void(int)> exit_;
    std::function<QString()> quitSupportContact_;
};

}  // namespace mithnah::shell
