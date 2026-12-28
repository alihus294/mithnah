// The operator's window while Windows extends the desktop to a projector (ruling 902): on the laptop's screen, everything the worshippers must not see. The
// opened menu, every panel and question and the messages move here (OverlayManager::setDesk, ToastHost::moveTo, FloatingMenu::moveTo); the wall, a dua and
// the counter stay in the main window, on the worshippers' screen.
//
// It is a window of its own, owned by the main one, so that on Windows the two go to the front together. It is made at the first projector and hidden, not deleted,
// when there is none: a card that is open while the projector goes watches this window for its activation (settings/time_confirm.cpp).
// With nothing open it says what the worshippers have before them, and has the buttons of that screen, always in sight (desk_now.h); «القائمة» stands in its
// corner as on the wall. Everything on it is for the mouse: no button here owns Space or the arrows, which turn the page.
// Keys are the router's business here too, and closing it asks to quit, as the main window does.
#pragma once

#include <QComboBox>
#include <QElapsedTimer>
#include <QRect>
#include <QWidget>

#include <functional>

#include "shell/desk_now.h"
#include "text/fit.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

class DeskWindow : public QWidget {
    Q_OBJECT
public:
    /// `mayClose`: the application is ending, nothing is asked any more.
    DeskWindow(theme::ThemeController* theme, std::function<bool()> mayClose, QWidget* mainWindow);

    /// What it shows from now on; null: nothing.
    void setSource(const DeskSource* source);
    /// Asks the source again, and paints when it says something else.
    void refresh();
    /// The second press of a double click falls on what the first one has uncovered here: nothing is pressed for a second (as Overlay::pressBelongsToOpening).
    void holdPresses() { held_.start(); }

    // --- what it says (for tests) ---
    const DeskNow& shown() const { return now_; }
    /// Where a button stands; empty: there is none.
    QRect buttonRect(const QString& id) const;
    QComboBox* list() const { return list_; }
    /// The box of the page's text and the size it is drawn at there; `fits` says whether all of it is inside.
    QRect textRect() const;
    text::FitResult textFit() const;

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
    void mousePressEvent(QMouseEvent* event) override;

private:
    QRect rowRect(int row) const;
    QRect slotRect(int row, int index) const;
    QRect cardRect() const;
    void placeList();
    bool held() const;

    theme::ThemeController* theme_;
    std::function<bool()> mayClose_;
    const DeskSource* source_ = nullptr;
    DeskNow now_;
    QComboBox* list_;
    bool filling_ = false;
    QElapsedTimer held_;
};

}  // namespace mithnah::shell
