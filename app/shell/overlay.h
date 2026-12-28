// An overlay: a full-window layer above the wall (settings, library, slideshow, tracker, help, pairing, onboarding, a PIN prompt,
// a confirmation). The OverlayManager stacks them; the KeyRouter gives the keyboard to the top one only. Inner dialogs (the PIN prompt
// inside settings, "delete?" inside the library) are overlays of their own, so "Esc closes exactly one layer" holds without special cases
// (old defect 10: Esc fired the modal's handler AND the document handler).
//
// Rules for authors:
//  - Keys: implement keyMap() (dispatch is automatic: handleKey -> onAction) or override handleKey(). The router offers a key to the top
//    overlay only when no text field has focus and no focused control owns navigation keys, so never read keys from widgets yourself.
//  - Controls meant for the mouse only (close button, chrome of a slideshow) must have focusPolicy Qt::NoFocus: a focused button owns Space
//    and the arrows (old defect 3: a global handler blocked Space on buttons) and would stop the presenter keys from reaching the overlay.
//  - Esc: the manager calls requestClose(); return true to close (default). Emit closeRequested() from an on-screen close button.
//  - State-bound overlays (slideshow, tracker) command AppState from requestClose() and are closed by the feature when the state says so.
//  - Paint your own background; the layer covers the whole window.
#pragma once

#include <QElapsedTimer>
#include <QString>
#include <QWidget>

#include "shell/key_map.h"

namespace mithnah::shell {

/// Stacking levels (design tokens of the old app's z-index list, same order). Higher is on top; equal levels stack by opening order.
namespace level {
inline constexpr int kMenu = 70;
inline constexpr int kTour = 82;
inline constexpr int kOnboarding = 84;
inline constexpr int kSlideshow = 90;
inline constexpr int kLibrary = 94;
inline constexpr int kSettings = 95;
inline constexpr int kTracker = 96;
inline constexpr int kModal = 100;      ///< inline confirmations and PIN prompts of other overlays
inline constexpr int kHelp = 105;
inline constexpr int kCritical = 110;   ///< quit confirmation / PIN
}  // namespace level

/// Well-known overlay ids (the F-key bindings and the floating menu refer to them; the features register factories under them).
namespace ids {
inline constexpr char kSettings[] = "settings";
inline constexpr char kLibrary[] = "library";
inline constexpr char kFavourites[] = "favourites";
inline constexpr char kTracker[] = "tracker";
inline constexpr char kHelp[] = "help";
inline constexpr char kPairing[] = "pairing";
inline constexpr char kSlideshow[] = "slideshow";
inline constexpr char kOnboarding[] = "onboarding";
inline constexpr char kMenu[] = "menu";
inline constexpr char kQuit[] = "quit";
inline constexpr char kPinHelp[] = "pin-help";   ///< the way back from a forgotten PIN (app/settings/pin_help_overlay.h; UX-D10)
}  // namespace ids

class Overlay : public QWidget {
    Q_OBJECT
public:
    Overlay(const QString& id, int level, QWidget* parent = nullptr);

    const QString& overlayId() const { return id_; }
    int level() const { return level_; }

    /// Overlays with the same non-empty group replace each other (settings, library, help, pairing are one "panel" group).
    virtual QString exclusiveGroup() const { return QString(); }
    /// A modal overlay swallows the global F-keys while it is on top.
    virtual bool isModal() const { return false; }
    /// The keys of this overlay (also read by the help generator); nullptr when it has none.
    virtual const KeyMap* keyMap() const { return nullptr; }
    /// A key offered by the router. The default dispatches keyMap() to onAction(). True = consumed.
    virtual bool handleKey(QKeyEvent* event);
    virtual bool onAction(const QString& action) { Q_UNUSED(action); return false; }
    /// Esc, a global toggle or a replacing overlay asks this overlay to close. True = go ahead.
    virtual bool requestClose() { return true; }
    /// The manager calls these around the overlay's life on screen.
    virtual void aboutToOpen() {}
    virtual void aboutToClose() {}
    /// Idle close (ruling 146): how long without a key or mouse input before the manager closes this overlay through requestClose().
    /// -1 = the default of its kind (OverlayManager::IdlePolicy: panels, dialogs and help 10 minutes; slideshow and tracker 3 hours; the floating
    /// menu and onboarding never); 0 = never; > 0 = that many ms.
    virtual qint64 idleCloseAfterMs() const { return -1; }
    /// The hook "do not idle-close me now": return true while the screen holds work that closing would lose (U2: the custom-content editor with
    /// unsaved typed text) or while something outside the manager's sight is running for it (a Windows consent prompt). The manager asks again
    /// a minute later; the overlay stays as it is. Cheap and side-effect free: it is called from a timer.
    virtual bool idleCloseBlocked() const { return false; }

    /// The manager says so when the screen has opened: was a mouse button down, that is, did a press on another screen open it?
    void noteOpened(bool byPress) {
        openedByPress_ = byPress;
        sinceOpened_.start();
    }
    /// The second press of the double click that opened this screen lands on it, as a press or as a double click. Before the worshippers it must show and press nothing (ruling 901).
    bool pressBelongsToOpening() const { return openedByPress_ && sinceOpened_.elapsed() < kOpenedByPressHoldMs; }
    static constexpr int kOpenedByPressHoldMs = 1000;

    /// True while a projector that came or went takes this screen from one window to the other: Qt shows it anew, and what its showEvent sets for a screen that
    /// opens (the text selected, the digits cleared) must not touch what the person has typed.
    bool movingWindow() const { return moving_; }

signals:
    /// The overlay wants to be closed (its own close button): the manager closes it through requestClose().
    void closeRequested();

private:
    friend class OverlayManager;
    bool moving_ = false;
    QElapsedTimer sinceOpened_;
    bool openedByPress_ = false;
    QString id_;
    int level_;
};

}  // namespace mithnah::shell
