#include "shell/key_map.h"

#include <QKeySequence>

namespace mithnah::shell {

bool KeyMap::matches(const KeyBinding& b, const QKeyEvent* e) {
    if (e->key() != b.key) return false;
    Qt::KeyboardModifiers mods = e->modifiers() & ~Qt::KeypadModifier;
    if (b.key >= Qt::Key_A && b.key <= Qt::Key_Z) mods &= ~Qt::ShiftModifier;
    return mods == b.modifiers;
}

QString KeyMap::actionFor(const QKeyEvent* event) const {
    for (const KeyBinding& b : bindings_)
        if (matches(b, event)) return b.action;
    return QString();
}

QString KeyMap::keyName(const KeyBinding& b) {
    switch (b.key) {
        case Qt::Key_Left: return QStringLiteral("Left");
        case Qt::Key_Right: return QStringLiteral("Right");
        case Qt::Key_PageDown: return QStringLiteral("PgDn");
        case Qt::Key_PageUp: return QStringLiteral("PgUp");
        case Qt::Key_Space: return QStringLiteral("Space");
        case Qt::Key_Escape: return QStringLiteral("Esc");
        default: break;
    }
    return QKeySequence(b.key | static_cast<int>(b.modifiers)).toString(QKeySequence::PortableText);
}

}  // namespace mithnah::shell
