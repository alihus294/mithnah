#include "shell/overlay_manager.h"

#include <QApplication>
#include <QEvent>

#include <algorithm>

namespace mithnah::shell {

OverlayManager::OverlayManager(QWidget* host, QObject* parent) : QObject(parent), host_(host) {
    steady_.start();
    lastInputMs_ = nowMs();
    idleTimer_.setSingleShot(true);
    idleTimer_.setTimerType(Qt::CoarseTimer);
    connect(&idleTimer_, &QTimer::timeout, this, [this] { idleCheck(); });
    qApp->installEventFilter(this);   // one filter, a time stamp per input event: no timer work per event
}

// ---- idle close (ruling 146) ----

qint64 OverlayManager::nowMs() const { return clock_ ? clock_() : steady_.elapsed(); }

void OverlayManager::setIdlePolicy(const IdlePolicy& policy) {
    policy_ = policy;
    scheduleIdle();
}
void OverlayManager::setIdleClock(std::function<qint64()> nowMs) {
    clock_ = std::move(nowMs);
    lastInputMs_ = this->nowMs();
}
void OverlayManager::setIdleBlocker(std::function<bool()> blocked) { blocker_ = std::move(blocked); }
void OverlayManager::noteActivity() {
    lastInputMs_ = nowMs();
    emit activityNoted();
}

bool OverlayManager::eventFilter(QObject*, QEvent* event) {
    switch (event->type()) {
        case QEvent::MouseMove: case QEvent::MouseButtonPress: case QEvent::MouseButtonRelease: case QEvent::MouseButtonDblClick: case QEvent::Wheel:
        case QEvent::KeyPress: case QEvent::KeyRelease: case QEvent::TouchBegin: case QEvent::TouchUpdate: case QEvent::TabletMove: case QEvent::TabletPress:
            lastInputMs_ = nowMs();
            break;
        default: break;
    }
    return false;
}

qint64 OverlayManager::idleTimeoutFor(const Overlay* o) const {
    if (!o) return 0;
    const qint64 own = o->idleCloseAfterMs();
    if (own >= 0) return own;
    const QString id = o->overlayId();
    if (id == QLatin1String(ids::kMenu) || id == QLatin1String(ids::kOnboarding)) return 0;   // the menu fades by itself; the first-run flow is not a panel
    if (forTheWorshippers(id)) return policy_.wallContentMs;
    return policy_.panelMs;
}

qint64 OverlayManager::deadlineOf(const Entry& e) const {
    const qint64 t = idleTimeoutFor(e.overlay.data());
    if (t <= 0) return -1;
    return std::max(std::max(lastInputMs_, e.openedAtMs) + t, e.retryAtMs);
}

void OverlayManager::scheduleIdle() {
    qint64 next = -1;
    for (const Entry& e : stack_) {
        if (!e.overlay) continue;
        const qint64 d = deadlineOf(e);
        if (d >= 0 && (next < 0 || d < next)) next = d;
    }
    if (next < 0) {
        idleTimer_.stop();
        return;
    }
    const qint64 wait = std::clamp<qint64>(next - nowMs(), 1, 2000000000);
    idleTimer_.start(static_cast<int>(wait));
}

void OverlayManager::idleCheck() {
    const qint64 now = nowMs();
    std::vector<QPointer<Overlay>> due;   // top first: a dialog goes before the panel it sits on
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it) {
        if (!it->overlay) continue;
        const qint64 d = deadlineOf(*it);
        if (d >= 0 && now >= d) due.push_back(it->overlay);
    }
    const bool globallyBlocked = !due.empty() && blocker_ && blocker_();
    for (const QPointer<Overlay>& o : due) {
        if (!o) continue;
        const QString id = o->overlayId();
        auto retryLater = [&] {
            auto it = findEntry(id);
            if (it != stack_.end()) it->retryAtMs = now + std::min<qint64>(policy_.retryMs, std::max<qint64>(1, idleTimeoutFor(o.data())));
        };
        if (globallyBlocked || o->idleCloseBlocked()) {
            retryLater();
            continue;
        }
        if (!o->requestClose()) {   // a refusal (an unsaved question, say) is asked again later
            retryLater();
            continue;
        }
        if (isOpen(id)) remove(o.data());
        emit idleClosed(id);
    }
    scheduleIdle();
}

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
    Overlay* overlay = f->second(hostFor(id));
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
    QWidget* host = hostFor(overlay->overlayId());
    overlay->setParent(host);
    overlay->setGeometry(host->rect());
    connect(overlay, &Overlay::closeRequested, this, [this, id = overlay->overlayId()] { close(id); });
    stack_.push_back({overlay, nextSeq_++, nowMs(), 0});
    overlay->aboutToOpen();
    sortAndRaise();
    overlay->show();
    giveFocusToTop();
    scheduleIdle();
    overlay->noteOpened(QGuiApplication::mouseButtons() != Qt::NoButton);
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
    const QWidget* window = overlay->parentWidget();
    overlay->aboutToClose();
    stack_.erase(std::remove_if(stack_.begin(), stack_.end(), [&](const Entry& e) { return !e.overlay || e.overlay.data() == overlay; }), stack_.end());
    overlay->hide();
    overlay->disconnect(this);
    overlay->deleteLater();
    // Closed by a press (a row of the library that changes the dua under it): the second press of a double click falls on what was underneath (ruling 901).
    if (QGuiApplication::mouseButtons() != Qt::NoButton) {
        const auto under = std::find_if(stack_.rbegin(), stack_.rend(), [window](const Entry& e) { return e.overlay && e.overlay->parentWidget() == window; });
        if (under != stack_.rend()) under->overlay->noteOpened(true);
    }
    giveFocusToTop();
    scheduleIdle();
    emit closed(id);
}

void OverlayManager::sortAndRaise() {
    const auto onDesk = [this](const Entry& e) { return desk_ && e.overlay && e.overlay->parentWidget() == desk_; };
    std::stable_sort(stack_.begin(), stack_.end(), [&onDesk](const Entry& a, const Entry& b) {
        if (onDesk(a) != onDesk(b)) return onDesk(b);
        const int la = a.overlay ? a.overlay->level() : 0, lb = b.overlay ? b.overlay->level() : 0;
        return la != lb ? la < lb : a.seq < b.seq;
    });
    for (const Entry& e : stack_)
        if (e.overlay) e.overlay->raise();
}

void OverlayManager::giveFocusToTop() {
    if (desk_) {
        giveFocusOnTwoScreens();
        return;
    }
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

void OverlayManager::giveFocusOnTwoScreens() {
    // Each window remembers its own focus: the one QApplication names may be in the other window, or in none.
    Overlay* onDesk = topOnDesk();
    const auto give = [](QWidget* window, Overlay* t) {
        QWidget* focus = window->focusWidget();
        QWidget* want = t ? static_cast<QWidget*>(t) : window;
        if (focus && (focus == want || (t && t->isAncestorOf(focus)))) return;   // the overlay already placed focus on one of its controls
        want->setFocus(Qt::OtherFocusReason);
    };
    give(host_, topOnWall());
    give(desk_, onDesk);   // before the activation: a window that is activated without a focus gives it to its first control, which may be a «نعم» (ruling 151)
    // The router takes keys from both windows, but only the active one types into a field. Never from another program: then nobody of ours is active.
    // (Not isActiveWindow(): Qt calls a window active when the one that owns it is.)
    if (onDesk && QApplication::activeWindow() && QApplication::activeWindow() != desk_) desk_->activateWindow();
}

void OverlayManager::relayout() {
    for (const Entry& e : stack_)
        if (e.overlay) e.overlay->setGeometry(e.overlay->parentWidget()->rect());
}

// ---- two screens (ruling 902) ----

bool OverlayManager::forTheWorshippers(const QString& id) { return id == QLatin1String(ids::kSlideshow) || id == QLatin1String(ids::kTracker); }

Overlay* OverlayManager::topOnDesk() const {
    if (!desk_) return nullptr;
    Overlay* t = top();
    return t && t->parentWidget() == desk_ ? t : nullptr;
}

Overlay* OverlayManager::topOnWall() const {
    for (auto it = stack_.rbegin(); it != stack_.rend(); ++it)
        if (it->overlay && forTheWorshippers(it->overlay->overlayId())) return it->overlay.data();
    return nullptr;
}

Overlay* OverlayManager::underMenu() const {
    const Overlay* t = topOnDesk();
    return t && t->overlayId() == QLatin1String(ids::kMenu) ? topOnWall() : nullptr;
}

void OverlayManager::setDesk(QWidget* desk) {
    if (desk == desk_) return;
    if (!desk && topOnWall()) forceClose(QString::fromLatin1(ids::kMenu));   // on one screen its list never stands with a dua
    desk_ = desk;
    for (const Entry& e : stack_) {   // from the bottom: the top one places its focus last
        if (!e.overlay) continue;
        Overlay* overlay = e.overlay.data();
        QWidget* host = hostFor(overlay->overlayId());
        if (overlay->parentWidget() == host) continue;
        QPointer<QWidget> focus = overlay->window()->focusWidget();
        if (focus && !overlay->isAncestorOf(focus)) focus.clear();
        overlay->moving_ = true;
        overlay->setParent(host);
        overlay->setGeometry(host->rect());
        overlay->show();
        overlay->moving_ = false;
        if (focus) focus->setFocus(Qt::OtherFocusReason);
    }
    sortAndRaise();
    // Back on one window: it is not the active one yet, so the field that came along has its focus from the window and not from the program.
    const Overlay* t = top();
    const QWidget* kept = host_->focusWidget();
    if (!desk_ && t && kept && t->isAncestorOf(kept)) return;
    giveFocusToTop();
}

}  // namespace mithnah::shell
