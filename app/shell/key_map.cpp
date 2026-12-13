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

namespace {

/// The Latin cap inside Arabic text: isolated, so the brackets and the letters keep their order in a right-to-left line.
QString cap(const QString& latin) { return QString(QChar(0x2066)) + latin + QChar(0x2069); }

QString withCap(const QString& arabic, const QString& latin) { return arabic + QStringLiteral(" (") + cap(latin) + QLatin1Char(')'); }

QString arabicKey(int key) {
    switch (key) {
        case Qt::Key_Left: return QStringLiteral("السهم الأيسر");
        case Qt::Key_Right: return QStringLiteral("السهم الأيمن");
        case Qt::Key_Up: return QStringLiteral("السهم الأعلى");
        case Qt::Key_Down: return QStringLiteral("السهم الأسفل");
        case Qt::Key_Return: case Qt::Key_Enter: return withCap(QStringLiteral("زر الإدخال"), QStringLiteral("Enter"));
        case Qt::Key_Escape: return withCap(QStringLiteral("زر الخروج"), QStringLiteral("Esc"));
        case Qt::Key_Space: return withCap(QStringLiteral("زر المسافة"), QStringLiteral("Space"));
        case Qt::Key_PageUp: return withCap(QStringLiteral("زر الصفحة السابقة"), QStringLiteral("PgUp"));
        case Qt::Key_PageDown: return withCap(QStringLiteral("زر الصفحة التالية"), QStringLiteral("PgDn"));
        case Qt::Key_Home: return withCap(QStringLiteral("زر البداية"), QStringLiteral("Home"));
        case Qt::Key_End: return withCap(QStringLiteral("زر النهاية"), QStringLiteral("End"));
        case Qt::Key_Backspace: return withCap(QStringLiteral("زر المسح"), QStringLiteral("Backspace"));
        case Qt::Key_Delete: return withCap(QStringLiteral("زر الحذف"), QStringLiteral("Delete"));
        case Qt::Key_Tab: return withCap(QStringLiteral("زر التبويب"), QStringLiteral("Tab"));
        case Qt::Key_Plus: return QStringLiteral("زر الزائد (+)");
        case Qt::Key_Minus: return QStringLiteral("زر الناقص (-)");
        case Qt::Key_Equal: return QStringLiteral("زر يساوي (=)");
        case Qt::Key_Period: return QStringLiteral("زر النقطة (.)");
        default: break;
    }
    return QString();
}

}  // namespace

QString KeyMap::keyNameAr(const KeyBinding& b) {
    QString name = arabicKey(b.key);
    if (name.isEmpty()) {
        // F-keys and letters: the cap is the name (an F-key is written the same on every keyboard)
        name = QKeySequence(b.key).toString(QKeySequence::PortableText);   // one Latin run on its own: nothing to isolate
    }
    QString prefix;
    if (b.modifiers & Qt::ControlModifier) prefix += withCap(QStringLiteral("زر التحكم"), QStringLiteral("Ctrl")) + QStringLiteral(" + ");
    if (b.modifiers & Qt::ShiftModifier) prefix += withCap(QStringLiteral("زر التحويل"), QStringLiteral("Shift")) + QStringLiteral(" + ");
    if (b.modifiers & Qt::AltModifier) prefix += withCap(QStringLiteral("زر البديل"), QStringLiteral("Alt")) + QStringLiteral(" + ");
    return prefix + name;
}

}  // namespace mithnah::shell
