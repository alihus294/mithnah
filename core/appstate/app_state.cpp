#include "appstate/app_state.h"

#include <QRandomGenerator>

namespace mithnah::appstate {

const char* topicName(Topic topic) {
    switch (topic) {
        case Topic::Dashboard: return "dashboard";
        case Topic::Slideshow: return "slideshow";
        case Topic::Tracker: return "tracker";
    }
    return "dashboard";
}

AppState::AppState(const slideshow::Paginator& paginator, const common::Clock& clock, QString epoch, QObject* parent)
    : QObject(parent), epoch_(epoch.isEmpty() ? makeEpoch() : std::move(epoch)), clock_(clock), slideshow_(paginator) {}

QString AppState::makeEpoch() {
    QString hex;
    for (int i = 0; i < 2; ++i) {
        hex += QStringLiteral("%1").arg(QRandomGenerator::system()->generate(), 8, 16, QLatin1Char('0'));
    }
    return hex.toLower();
}

AppSnapshot AppState::snapshot() const {
    AppSnapshot s;
    s.epoch = epoch_;
    s.rev = rev_;
    s.topicRevs = topicRevs_;
    s.slideshow = slideshow_.snapshot();
    s.tracker = tracker_.snapshot();
    return s;
}

CommandResult AppState::noChange() const {
    CommandResult r;
    r.outcome = Outcome::NoChange;
    r.rev = rev_;
    return r;
}

CommandResult AppState::precondition(Outcome outcome) const {
    CommandResult r;
    r.outcome = outcome;
    r.rev = rev_;
    return r;
}

CommandResult AppState::rejected(const std::string& code) const {
    CommandResult r;
    r.outcome = Outcome::Rejected;
    r.rev = rev_;
    r.errorCode = code;
    return r;
}

std::optional<CommandResult> AppState::conflict(Topic topic, std::optional<qint64> ifRev) const {
    const qint64 last = topicRevs_[static_cast<int>(topic)];
    if (!ifRev || last <= *ifRev) return std::nullopt;
    CommandResult r;
    r.outcome = Outcome::Conflict;
    r.rev = rev_;
    r.currentRev = last;
    return r;
}

CommandResult AppState::commit(Topic topic, bool changedState) {
    if (!changedState) return noChange();
    ++rev_;
    topicRevs_[static_cast<int>(topic)] = rev_;
    CommandResult r;
    r.outcome = Outcome::Applied;
    r.rev = rev_;
    emit changed(static_cast<int>(topic), rev_);
    return r;
}

// --- slideshow ---------------------------------------------------------------------------------------------------------------------

CommandResult AppState::openDeck(content::Deck deck, int startPage) {
    common::Result<bool> r = slideshow_.open(std::move(deck), startPage);
    if (!r.ok()) return rejected(r.error().code);
    return commit(Topic::Slideshow, r.value());
}

CommandResult AppState::slideshowNav(std::optional<qint64> ifRev, bool (slideshow::Slideshow::*nav)()) {
    if (!slideshow_.active()) return precondition(Outcome::NoDeck);
    if (auto c = conflict(Topic::Slideshow, ifRev)) return *c;
    return commit(Topic::Slideshow, (slideshow_.*nav)());
}

CommandResult AppState::slideshowNext(std::optional<qint64> ifRev) { return slideshowNav(ifRev, &slideshow::Slideshow::next); }
CommandResult AppState::slideshowPrev(std::optional<qint64> ifRev) { return slideshowNav(ifRev, &slideshow::Slideshow::prev); }
CommandResult AppState::slideshowFirst(std::optional<qint64> ifRev) { return slideshowNav(ifRev, &slideshow::Slideshow::first); }
CommandResult AppState::slideshowLast(std::optional<qint64> ifRev) { return slideshowNav(ifRev, &slideshow::Slideshow::last); }

CommandResult AppState::slideshowGoto(int page, std::optional<qint64> ifRev) {
    if (!slideshow_.active()) return precondition(Outcome::NoDeck);
    if (auto c = conflict(Topic::Slideshow, ifRev)) return *c;
    return commit(Topic::Slideshow, slideshow_.goTo(page));
}

CommandResult AppState::slideshowBlank(std::optional<bool> on, std::optional<qint64> ifRev) {
    if (!slideshow_.active()) return precondition(Outcome::NoDeck);
    if (auto c = conflict(Topic::Slideshow, ifRev)) return *c;
    return commit(Topic::Slideshow, slideshow_.blank(on));
}

CommandResult AppState::slideshowClose(std::optional<qint64> ifRev) {
    if (!slideshow_.active()) return precondition(Outcome::NoDeck);
    if (auto c = conflict(Topic::Slideshow, ifRev)) return *c;
    return commit(Topic::Slideshow, slideshow_.close());
}

CommandResult AppState::repaginateSlideshow(bool sizeChanged) {
    if (!slideshow_.active()) return precondition(Outcome::NoDeck);
    const bool recut = slideshow_.repaginate();
    return commit(Topic::Slideshow, recut || sizeChanged);
}

// --- tracker -----------------------------------------------------------------------------------------------------------------------

CommandResult AppState::trackerOpen(std::optional<int> rakahs) {
    if (rakahs && !tracker::validRakahs(*rakahs)) return rejected(appstate_errors::kBadRakahs);
    if (schedule_.timeUnset || (timeUnset_ && timeUnset_())) return commit(Topic::Tracker, tracker_.openUnchosen(rakahs));
    std::optional<tracker::Prayer> prayer;
    if (!tracker_.isOpen()) prayer = tracker::autoSelectPrayer(schedule_, clock_.nowUtc());
    return commit(Topic::Tracker, tracker_.open(prayer, rakahs));
}

CommandResult AppState::trackerClose(std::optional<qint64> ifRev) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    if (auto c = conflict(Topic::Tracker, ifRev)) return *c;
    return commit(Topic::Tracker, tracker_.close());
}

CommandResult AppState::trackerNext(std::optional<qint64> ifRev) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    if (auto c = conflict(Topic::Tracker, ifRev)) return *c;
    return commit(Topic::Tracker, tracker_.next());
}

CommandResult AppState::trackerPrev(std::optional<qint64> ifRev) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    if (auto c = conflict(Topic::Tracker, ifRev)) return *c;
    return commit(Topic::Tracker, tracker_.prev());
}

CommandResult AppState::trackerReset(std::optional<qint64> ifRev) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    if (auto c = conflict(Topic::Tracker, ifRev)) return *c;
    return commit(Topic::Tracker, tracker_.reset());
}

CommandResult AppState::trackerLast(std::optional<qint64> ifRev) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    if (auto c = conflict(Topic::Tracker, ifRev)) return *c;
    return commit(Topic::Tracker, tracker_.last());
}

CommandResult AppState::trackerSetRakahs(int rakahs) {
    if (!tracker::validRakahs(rakahs)) return rejected(appstate_errors::kBadRakahs);
    return commit(Topic::Tracker, tracker_.setRakahs(rakahs));
}

CommandResult AppState::trackerSelectPrayer(tracker::Prayer prayer) { return commit(Topic::Tracker, tracker_.selectPrayer(prayer)); }

CommandResult AppState::trackerSetDisplayOnly(bool on) {
    if (!tracker_.isOpen()) return precondition(Outcome::TrackerClosed);
    return commit(Topic::Tracker, tracker_.setDisplayOnly(on));
}

// --- dashboard ---------------------------------------------------------------------------------------------------------------------

CommandResult AppState::dashboardChanged(const QByteArray& fingerprint) {
    if (dashboardFingerprint_ && *dashboardFingerprint_ == fingerprint) return noChange();
    dashboardFingerprint_ = fingerprint;
    return commit(Topic::Dashboard, true);
}

}  // namespace mithnah::appstate
