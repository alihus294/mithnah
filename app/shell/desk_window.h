// The operator's window while Windows extends the desktop to a projector (ruling 902): on the laptop's screen, everything the worshippers must not see. The
// opened menu, every panel and question and the messages move here (OverlayManager::setDesk, ToastHost::moveTo, FloatingMenu::moveTo); the wall, a dua and
// the counter stay in the main window, on the worshippers' screen.
//
// It is a window of its own, owned by the main one, so that on Windows the two go to the front together. It is made at the first projector and hidden, not deleted,
// when there is none: a card that is open while the projector goes watches this window for its activation (settings/time_confirm.cpp).
// Keys are the router's business here too, and closing it asks to quit, as the main window does.
#pragma once

#include <QWidget>

#include <functional>

#include "theme/theme_controller.h"

namespace mithnah::shell {

class DeskWindow : public QWidget {
    Q_OBJECT
public:
    /// `mayClose`: the application is ending, nothing is asked any more.
    DeskWindow(theme::ThemeController* theme, std::function<bool()> mayClose, QWidget* mainWindow);

signals:
    void resized();
    /// Windows made it the active window, or another one.
    void activeChanged(bool active);
    /// Alt+F4 and the like: the main window opens the quit dialog.
    void closeAsked();

protected:
    bool event(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent*) override;

private:
    theme::ThemeController* theme_;
    std::function<bool()> mayClose_;
};

}  // namespace mithnah::shell
