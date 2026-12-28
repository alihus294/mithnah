#include "shell/desk_window.h"

#include <QCloseEvent>
#include <QKeyEvent>
#include <QPainter>

namespace mithnah::shell {

DeskWindow::DeskWindow(theme::ThemeController* theme, std::function<bool()> mayClose, QWidget* mainWindow)
    : QWidget(mainWindow, Qt::Window | Qt::FramelessWindowHint), theme_(theme), mayClose_(std::move(mayClose)) {
    setWindowTitle(QStringLiteral("Mithnah"));
    setLayoutDirection(Qt::RightToLeft);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setAttribute(Qt::WA_ShowWithoutActivating);   // a projector that is plugged in takes the keyboard from nobody
    setAutoFillBackground(false);
    connect(theme_, &theme::ThemeController::changed, this, [this] { update(); });
}

bool DeskWindow::event(QEvent* event) {
    const bool handled = QWidget::event(event);
    if (event->type() == QEvent::WindowActivate || event->type() == QEvent::WindowDeactivate) emit activeChanged(event->type() == QEvent::WindowActivate);
    return handled;
}

void DeskWindow::closeEvent(QCloseEvent* event) {
    if (mayClose_ && mayClose_()) {
        event->accept();
        return;
    }
    event->ignore();
    emit closeAsked();
}

void DeskWindow::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    emit resized();
}

void DeskWindow::keyPressEvent(QKeyEvent* event) { event->ignore(); }   // as MainWindow: what the router left is nobody's

void DeskWindow::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), theme_->palette().bgBase);
}

}  // namespace mithnah::shell
