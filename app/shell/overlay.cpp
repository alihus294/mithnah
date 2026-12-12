#include "shell/overlay.h"

namespace mithnah::shell {

Overlay::Overlay(const QString& id, int level, QWidget* parent) : QWidget(parent), id_(id), level_(level) {
    setFocusPolicy(Qt::StrongFocus);
    setAutoFillBackground(false);
    hide();
}

bool Overlay::handleKey(QKeyEvent* event) {
    const KeyMap* map = keyMap();
    if (!map) return false;
    const QString action = map->actionFor(event);
    return !action.isEmpty() && onAction(action);
}

}  // namespace mithnah::shell
