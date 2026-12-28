#include "shell/key_router.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTabBar>
#include <QTextEdit>

namespace mithnah::shell {

namespace {
bool isEnter(int key) { return key == Qt::Key_Return || key == Qt::Key_Enter; }
/// In the text field `w` this Enter is a line break; in a field of one line, or with Ctrl, it activates something.
bool typesALineBreak(const QWidget* w, const QKeyEvent* ev) {
    return !(ev->modifiers() & Qt::ControlModifier) && (qobject_cast<const QTextEdit*>(w) || qobject_cast<const QPlainTextEdit*>(w));
}
}  // namespace

KeyRouter::KeyRouter(OverlayManager* overlays, QWidget* window, QObject* parent) : QObject(parent), overlays_(overlays), window_(window) {}

void KeyRouter::install() { qApp->installEventFilter(this); }

void KeyRouter::bindGlobal(const KeyBinding& binding, std::function<void()> action) {
    globals_.push_back({binding, std::move(action)});
    globalBindings_.push_back(binding);
}

void KeyRouter::bindToggle(int key, const QString& overlayId, const QString& descriptionAr) {
    bindGlobal({key, Qt::NoModifier, QStringLiteral("toggle:") + overlayId, descriptionAr}, [this, overlayId] {
        if (overlays_->hasFactory(overlayId)) overlays_->toggle(overlayId);
    });
}

const KeyRouter::Global* KeyRouter::globalFor(const QKeyEvent* event) const {
    for (const Global& g : globals_)
        if (KeyMap::matches(g.binding, event)) return &g;
    return nullptr;
}

bool KeyRouter::isTextInput(const QWidget* w) {
    if (!w) return false;
    if (auto* le = qobject_cast<const QLineEdit*>(w)) return !le->isReadOnly();
    if (auto* te = qobject_cast<const QTextEdit*>(w)) return !te->isReadOnly();
    if (auto* pe = qobject_cast<const QPlainTextEdit*>(w)) return !pe->isReadOnly();
    if (qobject_cast<const QAbstractSpinBox*>(w)) return true;
    if (auto* cb = qobject_cast<const QComboBox*>(w)) return cb->isEditable();
    return false;
}

bool KeyRouter::ownsNavigationKeys(const QWidget* w) {
    if (!w) return false;
    return qobject_cast<const QAbstractButton*>(w) || qobject_cast<const QAbstractItemView*>(w) || qobject_cast<const QComboBox*>(w) ||
           qobject_cast<const QAbstractSlider*>(w) || qobject_cast<const QTabBar*>(w);
}

bool KeyRouter::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() != QEvent::KeyPress) return false;
    auto* w = qobject_cast<QWidget*>(watched);
    if (!w) return false;
    // A key press is sent to the focus widget (or the window when nothing has focus), and again to each parent that ignores it:
    // route it once, at its first receiver.
    QWidget* focus = QApplication::focusWidget();
    QWidget* target = focus ? focus : QApplication::activeWindow();
    if (!target) target = window_;
    if (w != target) return false;
    const auto in = [target](const QWidget* window) { return target == window || window->isAncestorOf(target); };
    if (window_ && !in(window_) && !(desk_ && in(desk_))) return false;
    return route(static_cast<QKeyEvent*>(event), focus);
}

bool KeyRouter::route(QKeyEvent* ev, QWidget* focus) {
    Overlay* top = overlays_->top();
    const bool isEsc = ev->key() == Qt::Key_Escape && (ev->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier;
    const Global* global = globalFor(ev);

    if (ev->isAutoRepeat() && (isEsc || global)) return true;              // 1
    if (isEsc) {                                                            // 2
        if (top) {
            overlays_->closeTop();
            return true;
        }
        return base_ ? base_(ev) : false;
    }
    if (global) {                                                           // 3
        if (!(top && top->isModal())) global->action();
        return true;
    }
    // A widget in a layer below the top overlay does not own the keyboard.
    if (focus && top && focus != top && !top->isAncestorOf(focus)) focus = nullptr;
    if (focus && isTextInput(focus))                                        // 4
        return ev->isAutoRepeat() && isEnter(ev->key()) && !typesALineBreak(focus, ev);
    if (ev->isAutoRepeat() && (isEnter(ev->key()) || ev->key() == Qt::Key_Space)) return true;   // 5
    if (focus && ownsNavigationKeys(focus)) {                               // 6
        switch (ev->key()) {
            case Qt::Key_Space: case Qt::Key_Return: case Qt::Key_Enter: case Qt::Key_Left: case Qt::Key_Right: case Qt::Key_Up:
            case Qt::Key_Down: case Qt::Key_Home: case Qt::Key_End: case Qt::Key_PageUp: case Qt::Key_PageDown:
                return false;
            default: break;
        }
    }
    if (top) {                                                              // 7
        if (top->handleKey(ev)) return true;
        Overlay* under = overlays_->underMenu();
        return under && under->handleKey(ev);
    }
    return base_ ? base_(ev) : false;
}

}  // namespace mithnah::shell
