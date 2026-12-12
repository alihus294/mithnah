// The floating menu: a small "القائمة" pill in the bottom corner (the end side in RTL) that opens a list of everything the F-keys do, so a
// caretaker who never learned a shortcut can still reach settings, the library, the tracker, pairing, help and quit with the mouse or a
// finger. The pill fades after 12 s without input (IdleWatch) and wakes on any activity. Entries whose overlay has no factory are not
// shown; "quit" always is. The open list is an ordinary overlay (level kMenu), so Esc and click-outside close it and any other overlay
// opening closes it too.
#pragma once

#include <QWidget>

#include "shell/idle_monitor.h"
#include "shell/overlay.h"
#include "shell/overlay_manager.h"
#include "theme/theme_controller.h"

namespace mithnah::shell {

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

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QRect panelRect() const;
    QRect rowRect(int index) const;

    OverlayManager* overlays_;
    theme::ThemeController* theme_;
    QVector<MenuEntry> entries_;
};

class FloatingMenu : public QWidget {
    Q_OBJECT
public:
    FloatingMenu(OverlayManager* overlays, theme::ThemeController* theme, IdleMonitor* idle, QWidget* parent);
    /// Registers the "menu" overlay factory (entries filtered at open time) and closes the menu when another overlay opens.
    void attach();
    void relayout();
    bool faded() const { return faded_; }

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
