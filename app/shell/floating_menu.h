// The floating menu: the word "القائمة" in the bottom corner (the end side in RTL) that opens a list of everything the F-keys do, so a
// caretaker who never learned a shortcut can still reach settings, the library, the tracker, pairing, help and quit with the mouse or a
// finger. It is a mark and a word on the wall, with nothing behind them (ruling 887). Entries whose overlay has no factory are not
// shown; "quit" always is. The open list is an ordinary overlay (level kMenu), so Esc and click-outside close it and any other overlay
// opening closes it too.
#pragma once

#include <QColor>
#include <QRect>
#include <QRectF>
#include <QSize>
#include <QWidget>

#include <functional>

#include "shell/overlay.h"
#include "shell/overlay_manager.h"
#include "theme/theme_controller.h"
#include "theme/tokens.h"

class QPainter;

namespace mithnah::shell {

/// Where the «القائمة» pill sits in a window of this size, in whole pixels: 280 x 96 design px, theme::space::k5 from the left and bottom edges (the end side
/// in RTL is the left). The ONE source of that rectangle (M-G2 B15): FloatingMenu::relayout places the widget with it and the wall's layout keeps clear of it
/// through the same call, so there is no second copy of the numbers. Pure: it depends on the window's size and nothing else (no text scale). The shell never
/// includes the wall; the wall includes this.
QRect menuPillRect(QSize window);
/// The same on the operator's window, where it is a button like the others: as high as they are, in line with them.
QRect deskMenuRect(QSize window);

/// Paints the label into `rect` (menuPillRect, or the widget's own rectangle): three lines, the mark of a menu, and the word after them (ruling 896), on whatever
/// is behind them, in the middle of the rectangle's width, on the baseline the wall's bottom line stands on. FloatingMenu::paintEvent and the tests call this one function.
void paintMenuLabel(QPainter* p, const QRectF& rect, const QColor& color, double textScale);

struct MenuEntry {
    QString overlayId;     ///< the overlay to toggle; ids::kQuit opens the quit guard
    QString label;
    QString keyName;       ///< "F3": shown next to the label (empty: none)
    bool danger = false;
};

/// The entries in menu order (before filtering by registered factories).
QVector<MenuEntry> defaultMenuEntries();

class MenuPanel : public Overlay {
    Q_OBJECT
public:
    MenuPanel(OverlayManager* overlays, theme::ThemeController* theme, QVector<MenuEntry> entries, QWidget* parent);
    const QVector<MenuEntry>& entries() const { return entries_; }
    /// What a click on row `index` does (tests call it): closes the panel, then opens the entry's overlay (one that stands open stays).
    void activate(int index);
    /// An entry above the others that does something at once instead of opening a screen. The choice of the keyboard stays on the first of the others.
    void setFirst(const QString& label, std::function<void()> press);
    /// The row the keyboard stands on (Up/Down move it, Enter opens it); 0 at first. Painted as a frame, so the choice is visible.
    int selected() const { return selected_; }
    void select(int index);

    /// Ruling 168: the menu works from the keyboard (F2 opens it, the arrows move, Enter opens the entry), so pairing, the firewall button and quit
    /// never need a mouse. One key map: the handlers and the help screen read the same table.
    const KeyMap* keyMap() const override { return &keys_; }
    bool onAction(const QString& action) override;

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QRect panelRect() const;
    QRect rowRect(int index) const;

    OverlayManager* overlays_;
    theme::ThemeController* theme_;
    QVector<MenuEntry> entries_;
    std::function<void()> first_;
    int selected_ = 0;
    KeyMap keys_;
};

class FloatingMenu : public QWidget {
    Q_OBJECT
public:
    FloatingMenu(OverlayManager* overlays, theme::ThemeController* theme, QWidget* parent);
    /// Registers the "menu" overlay factory (entries filtered at open time) and closes the menu when another overlay opens.
    void attach();
    /// The button of the projector (shell/projector.h): `label` is asked each time the menu opens.
    void setFirst(std::function<QString()> label, std::function<void()> press);
    void relayout();
    /// The operator's window when there are two screens, the main one otherwise (ruling 902): the worshippers' screen then has no word on it that is pressed.
    void moveTo(QWidget* window, bool onDesk);
    /// The label's colour: the wall sets the one that reads on its plate; until then, and on the operator's window, the theme's secondary text.
    void setLabelColor(const QColor& color);
    QColor labelColor() const;
    /// F2: opens the menu when nothing else is open (on two screens: nothing else on the operator's), closes it when it is the open one (a panel in front keeps the key to itself).
    void toggleFromKeyboard();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    OverlayManager* overlays_;
    theme::ThemeController* theme_;
    QColor labelColor_;
    bool onDesk_ = false;
    std::function<QString()> firstLabel_;
    std::function<void()> firstPress_;
};

}  // namespace mithnah::shell
