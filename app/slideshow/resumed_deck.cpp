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
    if (filterInstalled_ && QCoreApplication::instance()) QCoreApplication::instance()->removeEventFilter(this);
}

void ResumedDeck::begin(const QString& deckId) {
    deckId_ = deckId;
    startMs_ = clock_.monotonicMs();
    pending_ = true;
    timer_.start(static_cast<int>(std::min<std::int64_t>(giveBackMs_, std::numeric_limits<int>::max())));
    if (!filterInstalled_ && QCoreApplication::instance()) {
        QCoreApplication::instance()->installEventFilter(this);
        filterInstalled_ = true;
    }
    emit changed();
}

void ResumedDeck::setGiveBackMs(std::int64_t ms) {
    giveBackMs_ = ms;
    if (pending_) giveBackIfDue();   // re-arms the timer for what is left
}

void ResumedDeck::dropFilter() {
    if (pending_ || !filterInstalled_) return;
    if (QCoreApplication::instance()) QCoreApplication::instance()->removeEventFilter(this);
    filterInstalled_ = false;
}

void ResumedDeck::settle() {
    if (!pending_) return;
    pending_ = false;
    timer_.stop();
    // Inside the filter itself the filter is not taken off (Qt walks its list while it calls it): it stays, does nothing while nothing is pending, and goes at the
    // next turn of the event loop
    if (inFilter_) QTimer::singleShot(0, this, [this] { dropFilter(); });
    else dropFilter();
    emit changed();
}

std::int64_t ResumedDeck::msLeft() const {
    if (!pending_) return -1;
    return std::max<std::int64_t>(0, giveBackMs_ - (clock_.monotonicMs() - startMs_));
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
    if (!pending_) return false;
    switch (event->type()) {
        case QEvent::KeyPress:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonDblClick:
        case QEvent::TouchBegin:
            inFilter_ = true;
            settle();   // the first key or click, wherever it lands: somebody is there
            inFilter_ = false;
            break;
        default: break;
    }
    return false;   // never swallows anything
}

}  // namespace mithnah::slideshow
