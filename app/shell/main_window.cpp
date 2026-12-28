#include "shell/main_window.h"

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QPaintEvent>
#include <QScreen>
#include <QTimer>
#include <QWindow>

#include "shell/desk_window.h"
#include "shell/projector.h"
#include "shell/quit_dialog.h"
#include "shell/strings_ar.h"

namespace mithnah::shell {

MainWindow::MainWindow(theme::ThemeController* theme, security::SecretsStore* secrets, QWidget* parent)
    : QWidget(parent, Qt::Window | Qt::FramelessWindowHint),
      theme_(theme),
      secrets_(secrets),
      overlays_(new OverlayManager(this, this)),
      toasts_(new ToastHost(theme, this)),
      errors_(toasts_),
      router_(new KeyRouter(overlays_, this, this)),
      idle_(new IdleMonitor(this)),
      menu_(new FloatingMenu(overlays_, theme, this)) {
    setWindowTitle(QStringLiteral("Mithnah"));
    setLayoutDirection(Qt::RightToLeft);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAutoFillBackground(false);
    setMouseTracking(true);

    overlays_->registerFactory(QString::fromLatin1(ids::kQuit), [this](QWidget* parent) -> Overlay* {
        auto* quit = new QuitDialog(secrets_, theme_, [this] { quitNow(0); }, parent);
        if (quitSupportContact_) quit->setSupportContact(quitSupportContact_());
        quit->setHelpOffered(overlays_->hasFactory(QString::fromLatin1(ids::kPinHelp)));   // the settings module has the card (UX-D10)
        connect(quit, &QuitDialog::helpRequested, this, [this] {
            overlays_->forceClose(QString::fromLatin1(ids::kPinHelp));   // one left open beneath this dialog (Alt+F4 over it) belongs to another prompt
            overlays_->open(QString::fromLatin1(ids::kPinHelp));
        });
        return quit;
    });
    menu_->attach();
    // A toast (a saved setting, a friendly error) must be readable whatever is open: every screen that opens is raised above the host, so the
    // host is raised again after it.
    connect(overlays_, &OverlayManager::opened, toasts_, [t = toasts_](const QString&) { t->raise(); });
    registerDefaultBindings();
    router_->install();
    idle_->install();
    qApp->installEventFilter(this);  // first-paint detection; removes itself

    IdleWatch* cursorWatch = idle_->watchPointer(10000);
    connect(cursorWatch, &IdleWatch::becameIdle, this, [this] {
        cursorHidden_ = true;
        setCursor(Qt::BlankCursor);
    });
    connect(cursorWatch, &IdleWatch::becameActive, this, [this] {
        cursorHidden_ = false;
        unsetCursor();
    });
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
    frontTimer_.setInterval(int(front::Watch::kLookMs));
    connect(&frontTimer_, &QTimer::timeout, this, &MainWindow::lookAtFront);
    settleTimer_.setSingleShot(true);
    connect(&settleTimer_, &QTimer::timeout, this, &MainWindow::screensSettled);
    screenClock_.start();
    toasts_->raise();
    menu_->show();
}

MainWindow::~MainWindow() {
    qApp->removeEventFilter(this);
    if (desk_) disconnect(desk_, nullptr, this, nullptr);   // it goes with the children, after the members its signals reach
}

DeskWindow* MainWindow::desk() const { return screens_.desk ? desk_ : nullptr; }

void MainWindow::registerDefaultBindings() {
    router_->bindToggle(Qt::Key_F1, QString::fromLatin1(ids::kHelp), QStringLiteral("المساعدة"));
    router_->bindToggle(Qt::Key_F3, QString::fromLatin1(ids::kSettings), strings::menuSettings());
    router_->bindToggle(Qt::Key_F4, QString::fromLatin1(ids::kLibrary), strings::menuLibrary());
    // F2 (ruling 168): the floating menu from the keyboard, so pairing, the firewall button and quit never need a mouse. Ignored while another
    // screen is open (the menu would open behind it); the menu's own arrows and Enter are its key map.
    router_->bindGlobal({Qt::Key_F2, Qt::NoModifier, QStringLiteral("toggle:") + QString::fromLatin1(ids::kMenu), strings::menuKeyOpen()}, [this] { menu_->toggleFromKeyboard(); });
    // F5 is ignored while one of the four big screens is open: the tracker would open behind it (or replace the screen the person is working in).
    router_->bindGlobal({Qt::Key_F5, Qt::NoModifier, QStringLiteral("toggle:") + QString::fromLatin1(ids::kTracker), strings::menuTracker()}, [this] {
        for (const char* id : {ids::kSettings, ids::kLibrary, ids::kPairing, ids::kHelp})
            if (overlays_->isOpen(QString::fromLatin1(id))) return;
        const QString tracker = QString::fromLatin1(ids::kTracker);
        if (overlays_->hasFactory(tracker)) overlays_->toggle(tracker);
    });
}

void MainWindow::setWall(QWidget* wall) {
    if (wall_) {
        wall_->hide();
        wall_->deleteLater();
    }
    wall_ = wall;
    if (!wall_) return;
    wall_->setParent(this);
    wall_->setGeometry(rect());
    wall_->lower();
    wall_->show();
    update();
}

std::optional<front::Report> MainWindow::showWall(bool fullscreen, const QSize& size) {
    std::optional<front::Report> taken;
    fullscreen_ = fullscreen;
    if (fullscreen && !screenSource_) watchWindowsScreens();
    const screens::Arrangement wanted = wantedScreens();
    if (wanted.desk) {
        applyScreens(wanted);   // each window on its screen before the front is taken: raised, this one brings the other along
    } else {
        screens_ = wanted;
    }
    if (fullscreen) {
        if (!wanted.desk) showFullScreen();
        // Now, not at the first expose: Qt creates the window at the size of the screen and calls ShowWindow before showFullScreen() returns, and has then
        // asked for the front itself (activateWindow), so what Windows refused is known here. The offscreen platform has no HWND.
        if (!frontAsked_ && QGuiApplication::platformName() == QLatin1String("windows")) {
            frontAsked_ = true;
            taken = front::takeFront(winId(), &silentWindow_);
            frontClock_.start();
            if (taken) slowStart_.begin(*taken, 0);
            frontTimer_.start();   // the first looks find the wall active, or a hidden window that took the front meanwhile
        }
    } else if (!wanted.desk) {
        resize(size);
        show();
    }
    setFocus(Qt::OtherFocusReason);
    return taken;
}

void MainWindow::lookAtFront() {
    const DeskWindow* second = desk();
    if (slowStart_.waiting()) {   // before Watch: it leaves a window that is shown alone for good
        if (const auto report = front::takeFrontAgain(slowStart_, winId(), second ? second->winId() : 0, silentWindow_, frontClock_.elapsed())) {
            if (report->way == front::Way::Attached && desk_ && overlays_->topOnDesk()) desk_->activateWindow();
            emit frontNoted(QString::fromStdString(front::logLine(*report)) + QStringLiteral(" from=slow_start"));
        }
        if (!slowStart_.waiting() && afterScreens_.waiting()) watchNewBar();   // its time counts from here
        return;
    }
    if (afterScreens_.waiting()) {   // before Watch, for the same reason
        if (const auto report = front::takeFrontAfterScreens(afterScreens_, winId(), second ? second->winId() : 0, screenClock_.elapsed())) {
            if (report->way == front::Way::Attached && desk_ && overlays_->topOnDesk()) desk_->activateWindow();   // the operator goes on typing where he was
            emit frontNoted(QString::fromStdString(front::logLine(*report)) + QStringLiteral(" from=screens"));
        }
    }
    const front::Sight sight = front::sight(winId(), second ? second->winId() : 0);
    if (!afterScreens_.waiting() && sight == front::Sight::Wall && (isActiveWindow() || (second && QApplication::activeWindow() == second))) frontTimer_.stop();
    switch (frontWatch_.look(sight, frontClock_.elapsed())) {
    case front::Watch::Do::Nothing: break;
    case front::Watch::Do::Tell: emit frontNoted(QStringLiteral("event=wall.front held_by=shown_window")); break;
    case front::Watch::Do::Take:
        if (const auto report = front::takeFront(winId())) {
            if (desk_ && overlays_->topOnDesk()) desk_->activateWindow();   // the operator goes on typing where he was
            emit frontNoted(QString::fromStdString(front::logLine(*report)) + QStringLiteral(" from=hidden_window"));
        }
        break;
    }
}

void MainWindow::watchNewBar() {
    if (!fullscreen_) return;
    afterScreens_.begin(screenClock_.elapsed());
    if (frontAsked_) frontTimer_.start();   // at the start showWall() starts it
}

bool MainWindow::event(QEvent* event) {
    // The type first: children made in the constructor's own list send events here before frontAsked_ has its value.
    if (event->type() == QEvent::WindowDeactivate && frontAsked_) frontTimer_.start();
    if (event->type() == QEvent::WindowActivate) {
        if (relaying_) return true;
        if (desk_) relayActivation(desk_);
    }
    return QWidget::event(event);
}

/// The time questions hold their buttons back when their window is activated (ruling 735), and each watches the window it was opened in, or this one: with two
/// windows, and after a card has moved from one to the other, the activation of either is told to both. Only the watchers hear it; the window itself does nothing.
void MainWindow::relayActivation(QWidget* window) {
    relaying_ = true;
    QEvent activated(QEvent::WindowActivate);
    QApplication::sendEvent(window, &activated);
    relaying_ = false;
}

// ---- two screens (ruling 902) ----

void MainWindow::watchWindowsScreens() {
    screenSource_ = [] {
        std::vector<screens::Screen> out;
        const QScreen* primary = QGuiApplication::primaryScreen();
        const std::optional<QPoint> laptop = QGuiApplication::screens().size() > 1 ? laptopCorner() : std::nullopt;
        for (const QScreen* s : QGuiApplication::screens()) {
            const QRect g = s->geometry();
            out.push_back({s->name().toStdString(), {g.x(), g.y(), g.width(), g.height()}, s == primary, laptop && *laptop == g.topLeft()});
        }
        return out;
    };
    // Queued: Qt says so in the middle of its own work on the list, and moves the windows of a screen that went by itself.
    const auto noted = [this] { QMetaObject::invokeMethod(this, [this] { screensNoted(); }, Qt::QueuedConnection); };
    const auto watch = [this, noted](QScreen* s) { connect(s, &QScreen::geometryChanged, this, noted); };
    for (QScreen* s : QGuiApplication::screens()) watch(s);
    connect(qGuiApp, &QGuiApplication::screenAdded, this, [this, watch, noted](QScreen* s) {
        watch(s);
        if (twoScreens()) watchNewBar();   // gone and back before the windows moved: they stay, but Windows has made its taskbar anew
        noted();
    });
    connect(qGuiApp, &QGuiApplication::screenRemoved, this, noted);
    connect(qGuiApp, &QGuiApplication::primaryScreenChanged, this, noted);
}

screens::Arrangement MainWindow::wantedScreens() {
    if (!screenSource_) return {};
    const std::vector<screens::Screen> list = screenSource_();
    const screens::Arrangement plain = screens::arrange(list, false);
    if (!plain.desk) return plain;   // one screen: the choice says nothing, and its file is not read before the wall is up
    if (!swapped_) swapped_ = screenChoice_.read && screenChoice_.read();
    return *swapped_ ? screens::arrange(list, true) : plain;
}

common::Status MainWindow::swapScreens() {
    if (!twoScreens()) return common::Status::success();
    swapped_ = !screensSwapped();
    applyScreens(wantedScreens());
    screensNoted();   // what was waited for is measured against the new places
    return screenChoice_.save ? screenChoice_.save(*swapped_) : common::Status::success();
}

void MainWindow::screensNoted() {
    const auto wait = settling_.noted(screens_, wantedScreens(), screenClock_.elapsed());
    if (wait) settleTimer_.start(static_cast<int>(*wait));
    else settleTimer_.stop();
}

void MainWindow::screensSettled() {
    const qint64 now = screenClock_.elapsed();
    if (const auto next = settling_.settled(screens_, wantedScreens(), now)) {
        applyScreens(*next);
        return;
    }
    const qint64 left = settling_.waitMs(now);   // the timer came a little early, or Windows says something else again
    if (left >= 0) settleTimer_.start(static_cast<int>(left) + 1);
}

void MainWindow::applyScreens(const screens::Arrangement& next) {
    if (next == screens_ || next.wall == screens::Rect{}) return;   // no screen at all (Windows says so for a moment): everything stays
    const bool two = next.desk.has_value(), hadTwo = screens_.desk.has_value();
    const bool active = isActiveWindow() || (desk_ && QApplication::activeWindow() == desk_);
    screens_ = next;
    if (two != hadTwo) overlays_->forceClose(QString::fromLatin1(ids::kMenu));   // its first entry says what a press does with the screens as they were
    if (two && !hadTwo) {
        // The operator's panels, the menu and the messages leave this window before it goes to the worshippers' screen: they would be painted there.
        winId();   // the owner of the other window exists first
        openDesk(*next.desk);
        placeWindow(this, next.wall);
    } else {
        // From one screen to one: Qt sees to the window itself, and one that is minimised or behind a program somebody uses stays there.
        if (two || hadTwo || active) placeWindow(this, next.wall);
        if (two) openDesk(*next.desk);
        else if (hadTwo) closeDesk();
    }
    if (two && active && overlays_->topOnDesk()) desk_->activateWindow();   // full screen took the keyboard: the operator goes on typing where he was
    if (two) watchNewBar();
    else afterScreens_.stop();
    if (two || hadTwo) emit frontNoted(QStringLiteral("event=screens windows=%1 wall=%2x%3").arg(two ? 2 : 1).arg(next.wall.width).arg(next.wall.height));
    emit screensChanged();
}

void MainWindow::openDesk(const screens::Rect& place) {
    if (!desk_) {
        desk_ = new DeskWindow(theme_, [this] { return allowClose_ || qGuiApp->isSavingSession(); }, this);
        connect(desk_, &DeskWindow::resized, this, &MainWindow::relayoutAll);
        connect(desk_, &DeskWindow::closeAsked, this, &MainWindow::requestQuit);
        connect(desk_, &DeskWindow::activeChanged, this, [this](bool active) {
            if (relaying_) return;
            if (active) relayActivation(this);
            else if (frontAsked_) frontTimer_.start();
        });
        connect(overlays_, &OverlayManager::opened, desk_, [this] { changedOnScreens(); });
        connect(overlays_, &OverlayManager::closed, desk_, [this] { changedOnScreens(); });
        // the cards of the settings look for the manager under the window they stand in (settings/time_confirm.cpp); from this window it is found through the desk
        overlays_->setParent(desk_);
    }
    placeWindow(desk_, place);
    showOnDesk();
    menu_->moveTo(desk_, true);
    overlays_->setDesk(desk_);
    toasts_->moveTo(desk_, true);
    toasts_->raise();
    router_->setDesk(desk_);
    if (!desk_->focusWidget()) desk_->setFocus(Qt::OtherFocusReason);
}

/// A screen came or went, on either window.
void MainWindow::changedOnScreens() {
    if (QGuiApplication::mouseButtons() != Qt::NoButton) desk_->holdPresses();
    refreshDesk();
}

void MainWindow::setDeskSource(const QString& overlayId, DeskSource source) {
    deskSources_[overlayId] = std::move(source);
    refreshDesk();
}

void MainWindow::refreshDesk() {
    if (!desk() || deskRefreshDue_) return;
    deskRefreshDue_ = true;
    // from the event loop: whoever else hears of the same change (the counter's own list of imams) has then heard of it
    QMetaObject::invokeMethod(this, [this] {
        deskRefreshDue_ = false;
        if (desk()) showOnDesk();
    }, Qt::QueuedConnection);
}

void MainWindow::showOnDesk() {
    const Overlay* o = overlays_->topOnWall();
    const auto it = deskSources_.find(o ? o->overlayId() : QString());
    desk_->setSource(it == deskSources_.end() ? nullptr : &it->second);
}

void MainWindow::closeDesk() {
    const bool active = QApplication::activeWindow() == desk_;
    router_->setDesk(nullptr);
    menu_->moveTo(this, false);
    overlays_->setDesk(nullptr);
    toasts_->moveTo(this, false);
    toasts_->raise();
    if (active) activateWindow();   // before the other one hides: Windows would give the front to any window
    desk_->hide();
}

void MainWindow::placeWindow(QWidget* window, const screens::Rect& place) {
    const QRect at(place.x, place.y, place.width, place.height);
    if (!fullscreen_) {
        window->setGeometry(at);
        window->show();
        return;
    }
    if (window->isVisible() && window->isFullScreen() && window->geometry() == at) return;
    // Full screen is the screen Qt believes the window to be on: said first, and entered anew there. Windows itself moved the window only if its old screen went.
    if (window->isFullScreen()) window->setWindowState(window->windowState() & ~Qt::WindowFullScreen);
    window->setGeometry(at);
    window->winId();   // makes windowHandle()
    for (QScreen* s : QGuiApplication::screens())
        if (s->geometry() == at) window->windowHandle()->setScreen(s);
    window->showFullScreen();
}

void MainWindow::relayoutAll() {
    if (wall_) wall_->setGeometry(rect());
    overlays_->relayout();
    menu_->relayout();
    toasts_->relayout();
}

void MainWindow::resizeEvent(QResizeEvent* e) {
    QWidget::resizeEvent(e);
    relayoutAll();
}

void MainWindow::requestQuit() { overlays_->open(QString::fromLatin1(ids::kQuit)); }

void MainWindow::quitNow(int exitCode) {
    allowClose_ = true;
    emit quitRequested(exitCode);
    if (exit_) exit_(exitCode);
    else QCoreApplication::exit(exitCode);
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // A session end (logoff/shutdown) must not be blocked by a PIN prompt nobody can answer.
    if (allowClose_ || qGuiApp->isSavingSession()) {
        event->accept();
        return;
    }
    event->ignore();
    requestQuit();
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
    // Keys are the router's business. Whatever reaches here was not consumed by anyone: it is ignored on purpose.
    event->ignore();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (!firstPaintSeen_ && event->type() == QEvent::Paint) {
        auto* w = qobject_cast<QWidget*>(watched);
        if (w && (w == this || isAncestorOf(w))) {
            firstPaintSeen_ = true;
            qApp->removeEventFilter(this);
            // the paint event is delivered right after this filter returns: the zero-timer fires once it (and the rest of the flush) is done
            QTimer::singleShot(0, this, [this] { emit firstPaint(); });
        }
    }
    return false;
}

}  // namespace mithnah::shell
