#include "shell/idle_monitor.h"

#include <QCoreApplication>
#include <QEvent>

namespace mithnah::shell {

IdleWatch::IdleWatch(int timeoutMs, QObject* parent) : QObject(parent), timeoutMs_(timeoutMs) {
    timer_.setSingleShot(true);
    timer_.setTimerType(Qt::CoarseTimer);
    timer_.setInterval(timeoutMs);
    connect(&timer_, &QTimer::timeout, this, [this] {
        if (held_) {
            timer_.start();
            return;
        }
        if (!idle_) {
            idle_ = true;
            emit becameIdle();
        }
    });
    timer_.start();
}

void IdleWatch::touch() {
    if (idle_) {
        idle_ = false;
        emit becameActive();
    }
    timer_.start();
}

void IdleWatch::setHeld(bool held) {
    held_ = held;
    if (held_ && idle_) touch();
}

void IdleMonitor::install() {
    sinceLastTouch_.start();
    qApp->installEventFilter(this);
}

IdleWatch* IdleMonitor::watch(int timeoutMs) {
    auto* w = new IdleWatch(timeoutMs, this);
    watches_.push_back(w);
    return w;
}

IdleWatch* IdleMonitor::watchPointer(int timeoutMs) {
    auto* w = new IdleWatch(timeoutMs, this);
    pointerWatches_.push_back(w);
    return w;
}

void IdleMonitor::noteActivity() { note(false); }

void IdleMonitor::note(bool byKey) {
    for (IdleWatch* w : watches_) w->touch();
    if (!byKey)
        for (IdleWatch* w : pointerWatches_) w->touch();
    sinceLastTouch_.restart();
}

bool IdleMonitor::eventFilter(QObject*, QEvent* event) {
    switch (event->type()) {
        case QEvent::MouseMove: case QEvent::MouseButtonPress: case QEvent::Wheel: case QEvent::KeyPress: case QEvent::TouchBegin:
        case QEvent::TouchUpdate: case QEvent::TabletMove: case QEvent::TabletPress: {
            // a mouse move arrives dozens of times a second: a restart every 200 ms is plenty for timeouts of seconds
            if (sinceLastTouch_.elapsed() >= 200 || event->type() != QEvent::MouseMove) note(event->type() == QEvent::KeyPress);
            break;
        }
        default: break;
    }
    return false;
}

}  // namespace mithnah::shell
