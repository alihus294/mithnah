// The one top-level window: frameless, fullscreen, RTL. It stacks, bottom to top: the wall (a feature supplies it; a placeholder until
// then), overlays (OverlayManager), the floating menu, the toast host. It owns the keyboard path (KeyRouter), idle tracking (IdleMonitor,
// cursor hide) and the close guard.
//
// Close guard (work order 4-1): a close request that comes from the user or the OS (Alt+F4, the task manager's "close window", the menu's
// quit) never closes. It opens the quit dialog (QuitDialog: confirm, or PIN when one is set). Only quitNow() ends the process: the
// dialog calls it after a granted PIN, and the launcher's quit request (Phase 7, MITHNAH_QUIT_EVENT: no PIN, exit 0) and its update/restart
// exit codes (75/76) call it directly. A Windows logoff/shutdown (QGuiApplication::isSavingSession) is not blocked.
#pragma once

#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <optional>

#include "security/secrets_store.h"
#include "shell/error_presenter.h"
#include "shell/floating_menu.h"
#include "shell/front.h"
#include "shell/idle_monitor.h"
#include "shell/key_router.h"
#include "shell/overlay_manager.h"
#include "shell/toast_host.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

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
    /// For the log: a window nobody can see had the front of the running wall and the wall asked for it back, or a window that is shown keeps it.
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
    QTimer frontTimer_;            // runs only while the wall is not the active window
    QElapsedTimer frontClock_;
    std::function<void(int)> exit_;
    std::function<QString()> quitSupportContact_;
};

}  // namespace mithnah::shell
