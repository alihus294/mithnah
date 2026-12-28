// The key router: ONE application-level key filter. Every key press of the app's window passes through route(), in this order:
//
//   1. auto-repeat of Esc and of a global key is swallowed (holding Esc must not close the whole stack);
//   2. Esc, no modifiers: closes exactly ONE layer (OverlayManager::closeTop());
//   3. a global key (F1 help, F3 settings, F4 library, F5 tracker, ...) toggles its overlay, unless the top overlay is modal (swallowed);
//   4. a text field has focus: the key is left to the field. Typing never reaches an overlay's keys (old defect 9: Space, "b" and "." in a
//      search box blanked the wall). Except an auto-repeated Enter that would not type a line break: see 5;
//   5. auto-repeat of Enter and Space is swallowed (ruling 701): a held key activates once, and nothing on the screen that came meanwhile. In a
//      text field a held Space still types, and so does a held Enter in a field of several lines; in a field of one line Enter activates.
//      The arrows, digits and letters repeat;
//   6. a focused control that owns navigation keys (button, list, combo box, slider, tab bar) keeps Space, Enter and the arrows;
//   7. otherwise the top overlay gets the key (its keyMap); with no overlay open the base handler (the wall) does.
// A key nobody consumes goes on to Qt as usual (Tab focus changes). Focus that sits in a layer below the top overlay is ignored, so a
// field of a covered overlay cannot own the keyboard.
//
// The router only looks at key presses sent to the window it was given (and its children), and to the operator's window while there are two screens
// (ruling 902): whichever of the two is active, F3 opens the settings and the presenter's keys turn the page. Global bindings are data (KeyBinding), so the
// help screen is generated from globalBindings() and Overlay::keyMap() and cannot disagree with the code.
#pragma once

#include <QObject>
#include <QVector>

#include <functional>

#include "shell/key_map.h"
#include "shell/overlay_manager.h"

namespace mithnah::shell {

class KeyRouter : public QObject {
    Q_OBJECT
public:
    KeyRouter(OverlayManager* overlays, QWidget* window, QObject* parent = nullptr);

    /// Starts filtering (QApplication-wide filter; keys of other windows are ignored).
    void install();

    /// The operator's window (shell/desk_window.h); null: none.
    void setDesk(QWidget* desk) { desk_ = desk; }

    /// Binds a global key to an action. `binding.action` is the id (for "toggle:<overlayId>" bindings see bindToggle()).
    void bindGlobal(const KeyBinding& binding, std::function<void()> action);
    /// Binds `key` to OverlayManager::toggle(overlayId); a toggle for an id without a factory does nothing.
    void bindToggle(int key, const QString& overlayId, const QString& descriptionAr);
    const QVector<KeyBinding>& globalBindings() const { return globalBindings_; }

    /// Keys nobody above wanted, when no overlay is open (the wall's own keys). Return true to consume.
    void setBaseHandler(std::function<bool(QKeyEvent*)> handler) { base_ = std::move(handler); }

    /// The core routing function (also what tests drive through real key events).
    bool route(QKeyEvent* event, QWidget* focus);

    /// A widget that takes typed characters: line edits, text edits, spin boxes, editable combo boxes (read-only ones do not count).
    static bool isTextInput(const QWidget* widget);
    /// A focused control that keeps Space/Enter/arrows/Home/End/PageUp/PageDown for itself.
    static bool ownsNavigationKeys(const QWidget* widget);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Global {
        KeyBinding binding;
        std::function<void()> action;
    };
    const Global* globalFor(const QKeyEvent* event) const;

    OverlayManager* overlays_;
    QWidget* window_;
    QWidget* desk_ = nullptr;
    std::vector<Global> globals_;
    QVector<KeyBinding> globalBindings_;
    std::function<bool(QKeyEvent*)> base_;
};

}  // namespace mithnah::shell
