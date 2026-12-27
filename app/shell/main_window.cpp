#include "shell/main_window.h"

#include <QApplication>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QPaintEvent>
#include <QTimer>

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
    toasts_->raise();
    menu_->show();
}

MainWindow::~MainWindow() {
    qApp->removeEventFilter(this);
}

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
    if (fullscreen) {
        showFullScreen();
        // Now, not at the first expose: Qt creates the window at the size of the screen and calls ShowWindow before showFullScreen() returns, and has then
        // asked for the front itself (activateWindow), so what Windows refused is known here. The offscreen platform has no HWND.
        if (!frontAsked_ && QGuiApplication::platformName() == QLatin1String("windows")) {
            frontAsked_ = true;
            taken = front::takeFront(winId());
            frontClock_.start();
            frontTimer_.start();   // the first looks find the wall active, or a hidden window that took the front meanwhile
        }
    } else {
        resize(size);
        show();
    }
    setFocus(Qt::OtherFocusReason);
    return taken;
}

void MainWindow::lookAtFront() {
    const front::Sight sight = front::sight(winId());
    if (sight == front::Sight::Wall && isActiveWindow()) frontTimer_.stop();
    switch (frontWatch_.look(sight, frontClock_.elapsed())) {
    case front::Watch::Do::Nothing: break;
    case front::Watch::Do::Tell: emit frontNoted(QStringLiteral("event=wall.front held_by=shown_window")); break;
    case front::Watch::Do::Take:
        if (const auto report = front::takeFront(winId())) emit frontNoted(QString::fromStdString(front::logLine(*report)) + QStringLiteral(" from=hidden_window"));
        break;
    }
}

bool MainWindow::event(QEvent* event) {
    // The type first: children made in the constructor's own list send events here before frontAsked_ has its value.
    if (event->type() == QEvent::WindowDeactivate && frontAsked_) frontTimer_.start();
    return QWidget::event(event);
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
