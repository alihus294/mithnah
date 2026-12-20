// A deck that came back by itself after a restart (UX-B4, ruling 819). It is not somebody's open deck until the first key or click: the person who was
// reciting when the power blinked finds it on its page, but a wall that restarted in the night must not stay hidden behind it. So until that first key or click
// the deck gives the wall back after kResumedGiveBackMs; from then on it is an ordinary open deck and nothing closes it.
//
// The minutes are counted on the monotonic clock (ruling 621: a length of time, never a date), so setting Windows' clock forward or back neither shortens nor
// prolongs them. The place is not touched: the session file keeps the deck and page it holds (the wiring does not clear it for this close).
// Main thread only.
#pragma once

#include <QObject>
#include <QString>
#include <QTimer>

#include <cstdint>
#include <functional>

#include "common/clock.h"

namespace mithnah::slideshow {

inline constexpr std::int64_t kResumedGiveBackMs = 3LL * 60 * 1000;
static_assert(kResumedGiveBackMs % 60000 == 0 && kResumedGiveBackMs / 60000 >= 3 && kResumedGiveBackMs / 60000 <= 10,
              "the line on the resumed deck says «N دقائق» (the plural of three to ten)");

class ResumedDeck : public QObject {
    Q_OBJECT
public:
    /// `giveBack` closes the deck (the wiring commands AppState). `clock.monotonicMs()` counts the time.
    ResumedDeck(const common::Clock& clock, std::function<void()> giveBack, QObject* parent = nullptr);
    ~ResumedDeck() override;

    /// The restart has just reopened `deckId`: from now until the first key or click it can be given back.
    void begin(const QString& deckId);
    /// Somebody is there (or the deck is gone or another one is open): it is an ordinary deck, or nothing, from now on.
    void settle();
    bool pending() const { return pending_; }
    const QString& deckId() const { return deckId_; }
    /// The wait in milliseconds (kResumedGiveBackMs); tests set a short one to let the real timer drive the give-back.
    void setGiveBackMs(std::int64_t ms);
    /// Milliseconds until the wall is given back (0 once due; -1 when nothing is pending).
    std::int64_t msLeft() const;
    /// Gives the wall back if the time is up; otherwise waits for the rest. The timer calls it; tests call it after moving their clock. True when it closed the deck.
    bool giveBackIfDue();
    /// True while the give-back close is under way, so that the session recorder does not clear the place for it.
    bool givingBack() const { return givingBack_; }

signals:
    /// pending() changed: the screen shows or drops its line.
    void changed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    const common::Clock& clock_;
    std::function<void()> giveBack_;
    QTimer timer_;
    QString deckId_;
    std::int64_t startMs_ = 0;
    std::int64_t giveBackMs_ = kResumedGiveBackMs;
    bool pending_ = false;
    bool givingBack_ = false;
    bool filterInstalled_ = false;   ///< on the application; taken off outside the dispatch of an event, never inside the filter
    bool inFilter_ = false;
    void dropFilter();
};

}  // namespace mithnah::slideshow
