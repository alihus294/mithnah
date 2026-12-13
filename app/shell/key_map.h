// A key map: the ONE table that says which key does what. The router and every overlay dispatch through it, and the help screen (4-4) is
// generated from the same tables (global bindings in KeyRouter, per-overlay maps via Overlay::keyMap()), so help can never contradict the
// code (old defect: the help rows said the opposite of the slideshow handler).
//
// Matching: the key code and the modifiers (keypad and Shift ignored for letter keys, so "b" and "B" are one binding).
#pragma once

#include <QKeyEvent>
#include <QString>
#include <QVector>

namespace mithnah::shell {

struct KeyBinding {
    int key = 0;                                  ///< Qt::Key_*
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    QString action;                               ///< stable id: "next", "prev", "blank", "toggle:settings" ...
    QString descriptionAr;                        ///< what the help screen says
};

class KeyMap {
public:
    void add(const KeyBinding& binding) { bindings_.push_back(binding); }
    /// Several keys, one action (Left, PageDown and Space all mean "next").
    void add(std::initializer_list<int> keys, const QString& action, const QString& descriptionAr, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        for (int k : keys) bindings_.push_back({k, modifiers, action, descriptionAr});
    }
    /// The action of the first binding that matches, or an empty string.
    QString actionFor(const QKeyEvent* event) const;
    const QVector<KeyBinding>& bindings() const { return bindings_; }
    bool isEmpty() const { return bindings_.isEmpty(); }

    static bool matches(const KeyBinding& binding, const QKeyEvent* event);
    /// Short Latin name for the help table: "F3", "Esc", "Space", "PgDn", "Home" ... (Qt's QKeySequence text, English).
    static QString keyName(const KeyBinding& binding);
    /// What an operator who reads no Latin letters is shown (ruling 154): the Arabic name of the key, and the Latin cap in brackets only where
    /// one is printed on the keyboard: «زر الإدخال (Enter)», «السهم الأيسر» (the arrows carry a symbol, not a word), «F3», «زر التحكم (Ctrl) + D».
    /// One table for every key that has a binding anywhere in the app (key_map.cpp); a key without a row falls back to its Latin cap.
    static QString keyNameAr(const KeyBinding& binding);

private:
    QVector<KeyBinding> bindings_;
};

}  // namespace mithnah::shell
