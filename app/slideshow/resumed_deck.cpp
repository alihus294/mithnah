#include "slideshow/resumed_deck.h"

#include <QCoreApplication>
#include <QEvent>

#include <algorithm>
#include <limits>

namespace mithnah::slideshow {

ResumedDeck::ResumedDeck(const common::Clock& clock, std::function<void()> giveBack, QObject* parent)
    : QObject(parent), clock_(clock), giveBack_(std::move(giveBack)) {
    timer_.setSingleShot(true);
    connect(&timer_, &QTimer::timeout, this, [this] { giveBackIfDue(); });
}

ResumedDeck::~ResumedDeck() {
    if (pending_ && QCoreApplication::instance()) QCoreApplication::instance()->removeEventFilter(this);
}

void ResumedDeck::begin(const QString& deckId) {
    deckId_ = deckId;
    startMs_ = clock_.monotonicMs();
    const bool was = pending_;
    pending_ = true;
    timer_.start(static_cast<int>(std::min<std::int64_t>(kResumedGiveBackMs, std::numeric_limits<int>::max())));
    if (!was && QCoreApplication::instance()) QCoreApplication::instance()->installEventFilter(this);
    emit changed();
}

void ResumedDeck::settle() {
    if (!pending_) return;
    pending_ = false;
    timer_.stop();
    if (QCoreApplication::instance()) QCoreApplication::instance()->removeEventFilter(this);
    emit changed();
}

std::int64_t ResumedDeck::msLeft() const {
    if (!pending_) return -1;
    return std::max<std::int64_t>(0, kResumedGiveBackMs - (clock_.monotonicMs() - startMs_));
}

bool ResumedDeck::giveBackIfDue() {
    if (!pending_) return false;
    const std::int64_t left = msLeft();
    if (left > 0) {   // the timer ran early, or the clock is a test's: wait for the rest
        timer_.start(static_cast<int>(std::min<std::int64_t>(left, std::numeric_limits<int>::max())));
        return false;
    }
    settle();
    givingBack_ = true;
    if (giveBack_) giveBack_();
    givingBack_ = false;
    return true;
}

bool ResumedDeck::eventFilter(QObject*, QEvent* event) {
    switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::TouchBegin:
            settle();   // the first key or click, wherever it lands: somebody is there
            break;
        default: break;
    }
    return false;   // never swallows anything
}

}  // namespace mithnah::slideshow
