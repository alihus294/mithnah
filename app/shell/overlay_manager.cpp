#include "shell/overlay_manager.h"

#include <QApplication>

#include <algorithm>

namespace mithnah::shell {

OverlayManager::OverlayManager(QWidget* host, QObject* parent) : QObject(parent), host_(host) {}

void OverlayManager::registerFactory(const QString& id, Factory factory) { factories_[id] = std::move(factory); }

std::vector<OverlayManager::Entry>::iterator OverlayManager::findEntry(const QString& id) {
    return std::find_if(stack_.begin(), stack_.end(), [&](const Entry& e) { return e.overlay && e.overlay->overlayId() == id; });
}
std::vector<OverlayManager::Entry>::const_iterator OverlayManager::findEntry(const QString& id) const {
    return std::find_if(stack_.begin(), stack_.end(), [&](const Entry& e) { return e.overlay && e.overlay->overlayId() == id; });
}

bool OverlayManager::isOpen(const QString& id) const { return findEntry(id) != stack_.end(); }
Overlay* OverlayManager::find(const QString& id) const {
    auto it = findEntry(id);
    return it == stack_.end() ? nullptr : it->overlay.data();
}
Overlay* OverlayManager::top() const {
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it)
        if (it->overlay) return it->overlay.data();
    return nullptr;
}
int OverlayManager::count() const {
    int n = 0;
    for (const Entry& e : stack_)
        if (e.overlay) ++n;
    return n;
}
QStringList OverlayManager::openIds() const {
    QStringList out;
    for (const Entry& e : stack_)
        if (e.overlay) out << e.overlay->overlayId();
    return out;
}

Overlay* OverlayManager::open(const QString& id) {
    if (Overlay* existing = find(id)) return existing;
    auto f = factories_.find(id);
    if (f == factories_.end()) return nullptr;
    Overlay* overlay = f->second(host_);
    return overlay ? open(overlay) : nullptr;
}

Overlay* OverlayManager::open(Overlay* overlay) {
    if (!overlay) return nullptr;
    if (Overlay* existing = find(overlay->overlayId())) {
        if (existing != overlay) overlay->deleteLater();
        return existing;
    }
    const QString group = overlay->exclusiveGroup();
    if (!group.isEmpty()) {
        // Replace the open overlays of the same group; one that refuses keeps the newcomer out.
        std::vector<QPointer<Overlay>> same;
        for (const Entry& e : stack_)
            if (e.overlay && e.overlay->exclusiveGroup() == group) same.push_back(e.overlay);
        for (const QPointer<Overlay>& o : same) {
            if (!o) continue;
            if (!o->requestClose()) {
                overlay->deleteLater();
                return nullptr;
            }
            remove(o.data());
        }
    }
    overlay->setParent(host_);
    overlay->setGeometry(host_->rect());
    connect(overlay, &Overlay::closeRequested, this, [this, id = overlay->overlayId()] { close(id); });
    stack_.push_back({overlay, nextSeq_++});
    overlay->aboutToOpen();
    sortAndRaise();
    overlay->show();
    giveFocusToTop();
    emit opened(overlay->overlayId());
    return overlay;
}

bool OverlayManager::toggle(const QString& id) {
    if (isOpen(id)) return !close(id);
    return open(id) != nullptr;
}

bool OverlayManager::close(const QString& id) {
    Overlay* o = find(id);
    if (!o) return true;
    if (!o->requestClose()) return false;
    // requestClose() may already have removed it (a state-bound overlay whose feature reacted at once)
    if (isOpen(id)) remove(o);
    return true;
}

bool OverlayManager::closeTop() {
    Overlay* o = top();
    if (!o) return false;
    const QString id = o->overlayId();
    if (!o->requestClose()) return false;
    if (isOpen(id)) remove(o);
    return true;
}

void OverlayManager::forceClose(const QString& id) {
    if (Overlay* o = find(id)) remove(o);
}

void OverlayManager::remove(Overlay* overlay) {
    const QString id = overlay->overlayId();
    overlay->aboutToClose();
    stack_.erase(std::remove_if(stack_.begin(), stack_.end(), [&](const Entry& e) { return !e.overlay || e.overlay.data() == overlay; }), stack_.end());
    overlay->hide();
    overlay->disconnect(this);
    overlay->deleteLater();
    giveFocusToTop();
    emit closed(id);
}

void OverlayManager::sortAndRaise() {
    std::stable_sort(stack_.begin(), stack_.end(), [](const Entry& a, const Entry& b) {
        const int la = a.overlay ? a.overlay->level() : 0, lb = b.overlay ? b.overlay->level() : 0;
        return la != lb ? la < lb : a.seq < b.seq;
    });
    for (const Entry& e : stack_)
        if (e.overlay) e.overlay->raise();
}

void OverlayManager::giveFocusToTop() {
    Overlay* t = top();
    QWidget* focus = QApplication::focusWidget();
    if (!t) {
        // nothing open: focus goes back to the window itself, so no widget of a deleted overlay keeps the keyboard
        if (focus && host_ && !host_->isAncestorOf(focus)) return;
        host_->setFocus(Qt::OtherFocusReason);
        return;
    }
    if (focus && (t == focus || t->isAncestorOf(focus))) return;  // the overlay already placed focus on one of its controls
    t->setFocus(Qt::OtherFocusReason);
}

void OverlayManager::relayout() {
    for (const Entry& e : stack_)
        if (e.overlay) e.overlay->setGeometry(host_->rect());
}

}  // namespace mithnah::shell
