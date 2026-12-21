// The floating menu: a small "القائمة" pill in the bottom corner (the end side in RTL) that opens a list of everything the F-keys do, so a
// caretaker who never learned a shortcut can still reach settings, the library, the tracker, pairing, help and quit with the mouse or a
// finger. The pill fades after 12 s without input (IdleWatch) and wakes on any activity. Entries whose overlay has no factory are not
// shown; "quit" always is. The open list is an ordinary overlay (level kMenu), so Esc and click-outside close it and any other overlay
// opening closes it too.
#pragma once

#include <QRect>
#include <QRectF>
#include <QSize>
#include <QWidget>

#include "shell/idle_monitor.h"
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

/// The pill's opacity after 12 s without input (D20: 0.45 gave the label 3.73-3.92:1 on its faded fill, 0.70 gives 6.69-7.04:1). The fade is per primitive in
/// paintMenuPill: the opacity is set, then the fill and the text are drawn, so the label sits on the already faded fill.
inline constexpr double kMenuPillFadedOpacity = 0.70;

/// Paints the pill into `rect` (device pixels, the widget's own rectangle when painted by FloatingMenu): the fill, the 2 px hairline and the label, faded or not.
/// FloatingMenu::paintEvent and the tests call this one function.
void paintMenuPill(QPainter* p, const QRectF& rect, const theme::Palette& pal, const theme::Metrics& m, bool faded);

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
    /// What a click on row `index` does (tests call it): closes the panel, then toggles the entry's overlay.
    void activate(int index);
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
    int selected_ = 0;
    KeyMap keys_;
};

class FloatingMenu : public QWidget {
    Q_OBJECT
public:
    FloatingMenu(OverlayManager* overlays, theme::ThemeController* theme, IdleMonitor* idle, QWidget* parent);
    /// Registers the "menu" overlay factory (entries filtered at open time) and closes the menu when another overlay opens.
    void attach();
    void relayout();
    bool faded() const { return faded_; }
    /// F2: opens the menu when nothing else is open, closes it when it is the open one (a panel in front keeps the key to itself).
    void toggleFromKeyboard();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    OverlayManager* overlays_;
    theme::ThemeController* theme_;
    IdleWatch* watch_;
    bool faded_ = false;
};

}  // namespace mithnah::shell
