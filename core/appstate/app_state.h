// AppState: the ONE place the wall and the phone remote read shared state from and send commands to (work order 4-0; DIRECTOR-VERDICT
// "Single source of truth"; remote/protocol/README.md sections 2 and 4). It owns the slideshow and the tracker, numbers every change
// and tells observers; the wall binds to it and the server pushes the same changes to phones, so both always agree. The dashboard
// topic (prayer times, Hijri, config, clock warning) is built elsewhere: whoever builds it calls dashboardChanged().
//
// Revisions (protocol README 2, open item 11): ONE counter per epoch. It starts at 0 and goes up by exactly one for every APPLIED
// change of any topic; a no-op changes nothing, emits nothing and does not move the counter. "Per topic" means each topic remembers the
// rev of its own last change (topicRev), which is what `ifRev` is compared with ("the command's topic changed after ifRev"):
// stale <=> topicRev(topic) > ifRev, and the conflict carries that topicRev as currentRev. The epoch is a random 16-hex id per run
// (injectable for tests); a restart means a new epoch.
//
// Commands return a CommandResult the server maps one to one onto protocol replies (checked in this order, protocol 3.3 steps 10-13):
//   NoDeck / TrackerClosed   precondition of the command (slideshow navigation, blank, close need an open deck; tracker steps need an open tracker)
//   Conflict                 ifRev given and the topic changed after it; currentRev says when
//   Rejected                 bad argument (errorCode)
//   NoChange                 accepted, nothing to do (NEXT on the last page, BLANK to the value it has, ...): no rev bump, no signal
//   Applied                  state changed: rev is the new revision, `changed` was emitted
// The wall's keys use the same methods without ifRev, so validation and numbering are identical for every source.
//
// Everything runs on the main thread (CONVENTIONS 6). Observers connect to `changed` with a direct connection and read the new state
// through slideshow()/tracker()/snapshot(); the signal carries only the topic and the new rev, never copies of pages.
#pragma once

#include <QByteArray>
#include <QObject>
#include <QString>

#include <array>
#include <functional>
#include <optional>
#include <string>
#include <utility>

#include "common/clock.h"
#include "content/deck.h"
#include "slideshow/slideshow.h"
#include "tracker/prayer_select.h"
#include "tracker/tracker.h"

namespace mithnah::appstate {

/// The three topics of the protocol, in this order.
enum class Topic { Dashboard = 0, Slideshow = 1, Tracker = 2 };
/// "dashboard", "slideshow", "tracker".
const char* topicName(Topic topic);

enum class Outcome { Applied, NoChange, NoDeck, TrackerClosed, Conflict, Rejected };

struct CommandResult {
    Outcome outcome = Outcome::NoChange;
    qint64 rev = 0;          ///< Applied: the change's rev. Otherwise the current rev of the epoch (what an `ack` may carry).
    qint64 currentRev = 0;   ///< Conflict: the rev of the topic's last change (protocol error.currentRev).
    std::string errorCode;   ///< Rejected: stable "area.reason" (slideshow::errors, appstate_errors)

    bool applied() const { return outcome == Outcome::Applied; }
    /// Accepted: the command was valid, whether or not it changed anything (an `ack`).
    bool accepted() const { return outcome == Outcome::Applied || outcome == Outcome::NoChange; }
};

namespace appstate_errors {
inline constexpr const char kBadRakahs[] = "tracker.bad_rakahs";   ///< not 2, 3 or 4
}

/// All three topics as of one rev (state.snapshot). The dashboard is not stored here: its rev is dashboardRev.
struct AppSnapshot {
    QString epoch;
    qint64 rev = 0;
    std::array<qint64, 3> topicRevs{{0, 0, 0}};
    slideshow::SlideshowSnapshot slideshow;
    tracker::TrackerSnapshot tracker;
};

class AppState : public QObject {
    Q_OBJECT
public:
    /// `paginator` and `clock` outlive the object. The clock is read only to choose the tracker's first prayer. An empty `epoch`
    /// gets a random one (makeEpoch()).
    AppState(const slideshow::Paginator& paginator, const common::Clock& clock, QString epoch = QString(), QObject* parent = nullptr);

    /// 16 lowercase hex digits from the system CSPRNG (the protocol's Epoch).
    static QString makeEpoch();

    const QString& epoch() const { return epoch_; }
    qint64 rev() const { return rev_; }
    qint64 topicRev(Topic topic) const { return topicRevs_[static_cast<int>(topic)]; }
    AppSnapshot snapshot() const;

    const slideshow::Slideshow& slideshow() const { return slideshow_; }
    const tracker::Tracker& tracker() const { return tracker_; }

    // --- slideshow ------------------------------------------------------------------------------------------------------------------
    /// Opens a deck (replacing any open one) at `startPage` (clamped; used by crash-resume). Rejected: slideshow::errors codes.
    CommandResult openDeck(content::Deck deck, int startPage = 0);
    CommandResult slideshowNext(std::optional<qint64> ifRev = std::nullopt);
    CommandResult slideshowPrev(std::optional<qint64> ifRev = std::nullopt);
    CommandResult slideshowFirst(std::optional<qint64> ifRev = std::nullopt);
    CommandResult slideshowLast(std::optional<qint64> ifRev = std::nullopt);
    /// 0-based page, clamped to [0, pageCount-1].
    CommandResult slideshowGoto(int page, std::optional<qint64> ifRev = std::nullopt);
    /// `on` set: explicit; absent: toggle.
    CommandResult slideshowBlank(std::optional<bool> on = std::nullopt, std::optional<qint64> ifRev = std::nullopt);
    CommandResult slideshowClose(std::optional<qint64> ifRev = std::nullopt);
    /// The paginator's settings changed (text size): pages again, keeping the reader's place. NoDeck when closed.
    /// `sizeChanged`: the reading size itself is news (a phone shows it), so the change counts even when the page and its text stay.
    CommandResult repaginateSlideshow(bool sizeChanged = false);

    // --- tracker --------------------------------------------------------------------------------------------------------------------
    /// The prayer times the tracker chooses its first prayer from (the wall refreshes it with the dashboard). Not a change of state.
    void setPrayerSchedule(const tracker::PrayerSchedule& schedule) { schedule_ = schedule; }
    /// Whether the wall has no time at this moment: asked when the tracker opens, because the schedule is as old as the wall's last tick.
    void setTimeUnsetCheck(std::function<bool()> unset) { timeUnset_ = std::move(unset); }
    /// Opens the tracker. From closed it picks the prayer from the schedule and the clock (when it has one; otherwise the last choice
    /// stays; a wall without a time chooses none, ruling 682), then applies `rakahs` if given (Rejected unless 2, 3, 4). Display-only is
    /// always cleared. Already open: the step stays.
    CommandResult trackerOpen(std::optional<int> rakahs = std::nullopt);
    CommandResult trackerClose(std::optional<qint64> ifRev = std::nullopt);
    CommandResult trackerNext(std::optional<qint64> ifRev = std::nullopt);
    CommandResult trackerPrev(std::optional<qint64> ifRev = std::nullopt);
    CommandResult trackerReset(std::optional<qint64> ifRev = std::nullopt);
    /// Wall only (End key): to the tasbih.
    CommandResult trackerLast(std::optional<qint64> ifRev = std::nullopt);
    /// Works while closed (the protocol's tracker.setRakahs).
    CommandResult trackerSetRakahs(int rakahs);
    /// The wall's preset buttons and the protocol's tracker.selectPrayer; both ask first whether the tracker is open and the prayer another one.
    CommandResult trackerSelectPrayer(tracker::Prayer prayer);
    /// Wall only ("عرض فقط"): TrackerClosed while closed.
    CommandResult trackerSetDisplayOnly(bool on);

    // --- dashboard --------------------------------------------------------------------------------------------------------------------
    /// The dashboard content was rebuilt; `fingerprint` identifies it (for example a hash of the published payload without the server
    /// clock). Applied only when it differs from the last one given, so an unchanged minute tick broadcasts nothing.
    CommandResult dashboardChanged(const QByteArray& fingerprint);

signals:
    /// A change was applied: its topic (a Topic as int) and the new rev. Emitted after the state and the revisions are updated.
    void changed(int topic, qint64 rev);

private:
    CommandResult noChange() const;
    CommandResult precondition(Outcome outcome) const;
    /// Conflict when `ifRev` is older than the topic's last change.
    std::optional<CommandResult> conflict(Topic topic, std::optional<qint64> ifRev) const;
    CommandResult commit(Topic topic, bool changed);
    CommandResult rejected(const std::string& code) const;

    CommandResult slideshowNav(std::optional<qint64> ifRev, bool (slideshow::Slideshow::*nav)());

    QString epoch_;
    const common::Clock& clock_;
    slideshow::Slideshow slideshow_;
    tracker::Tracker tracker_;
    tracker::PrayerSchedule schedule_;
    std::function<bool()> timeUnset_;
    qint64 rev_ = 0;
    std::array<qint64, 3> topicRevs_{{0, 0, 0}};
    std::optional<QByteArray> dashboardFingerprint_;
};

}  // namespace mithnah::appstate
