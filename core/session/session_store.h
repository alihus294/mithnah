// session.json (DIRECTOR-VERDICT "Crash-resume"): which deck and page are open, so a restart after a crash or power cut reopens
// them if the last update is less than kResumeMaxAgeMs old.
//
// File (schema 1, written through core/storage writeDurable):
//   {"schema":1,"deckId":"<id>"|null,"page":N,"updatedAtUtcMs":N}      deckId null = no deck open
//   optional "restoreNotice":true                                       see setRestoreNotice(); absent = false, older builds ignore it
//
// The restore notice (phase 7 rulings 37 and 43) shares the file but not the life of the deck: setting it keeps the saved deck, page and
// time as they are (also before resume() has looked at them), and no page turn ever drops it. The first write of a run therefore reads
// the file first; while that read fails for a passing reason (a lock) nothing is written, so the notice cannot get lost.
//
// A stuck last-good copy never stops a save (phase 7 ruling 77, as in ConfigStore): it is passed over, logged (event=session.last_good)
// and tried again by the next save. When the main file is missing or damaged and last-good cannot be read, nobody knows whether a notice was
// pending: the save goes ahead with the notice ON, unless this run knows better. A needless warning is gone as soon as the operator opens the
// settings; a lost one hides wrong prayer times.
//
// Writes are throttled to one per kSessionWriteIntervalMs: record() writes at once when the last write is at least that old,
// otherwise it keeps the newest state pending; the app calls flushIfDue() from a timer (msUntilFlushDue() says when) and flush()
// on a clean exit, so the last page turn inside a throttle window is never lost. Time comes only from the injected Clock.
//
// resume() fails safe: anything doubtful (missing, corrupt with no intact copy, newer schema, older than 30 minutes, timestamp in the
// future after a clock rollback, deck no longer in the library) returns no resume point and a reason for the log.
//
// Main thread only. Holds no secret.
#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>
#include <optional>

#include "common/clock.h"
#include "common/result.h"
#include "storage/atomic_file.h"

namespace mithnah::session {

inline constexpr int kSessionSchema = 1;
inline constexpr std::int64_t kSessionWriteIntervalMs = 2000;
inline constexpr std::int64_t kResumeMaxAgeMs = 30LL * 60 * 1000;
inline constexpr int kDeckIdMaxChars = 200;
/// The retry pauses of one save in total (it runs on the UI thread).
inline constexpr int kMaxSessionPauseMs = 250;

struct ResumePoint {
    QString deckId;
    int page = 0;  ///< already clamped to [0, pageCount - 1]
};

enum class ResumeSkip {
    None,         ///< resume point returned
    NoSession,    ///< no session.json (first run) or no deck was open
    Unreadable,   ///< corrupt with no intact copy, newer schema, or an I/O error
    Stale,        ///< last update >= 30 min ago
    FromFuture,   ///< last update is later than now (the clock went back): age unknown
    DeckMissing,  ///< the deck is no longer in the library (or has no pages)
};

struct ResumeDecision {
    std::optional<ResumePoint> point;
    ResumeSkip skip = ResumeSkip::NoSession;
};

/// Page count of a deck in the current library, or nullopt when it does not exist.
using DeckLookup = std::function<std::optional<int>(const QString& deckId)>;

class SessionStore {
public:
    SessionStore(storage::DurableFiles& files, QString path, const common::Clock& osClock);

    /// The operator is now on `page` of `deckId` (an empty deckId = no deck open). Writes now or leaves it pending (file comment).
    common::Status record(const QString& deckId, int page);
    /// No deck open any more.
    common::Status clear() { return record(QString(), 0); }
    /// Writes the pending state if the throttle window has passed. Call when msUntilFlushDue() reaches 0.
    common::Status flushIfDue();
    /// Writes the pending state now (clean exit).
    common::Status flush();
    bool hasPending() const { return pending_; }
    /// Milliseconds until flushIfDue() will write (0 = now); -1 when nothing is pending.
    std::int64_t msUntilFlushDue() const;

    /// Reads session.json and decides whether to resume. Does not change the file.
    ResumeDecision resume(const DeckLookup& lookup);

    /// "The settings shown came from a backup or are the built-in defaults, and the operator has not looked at them yet": survives
    /// restarts. The first call reads the file (one try, no pause); an unreadable file says false and is read again at the next call.
    bool restoreNotice();
    /// Writes at once, only when the value changes. On failure the value holds for this run and flush() writes it.
    common::Status setRestoreNotice(bool pending);

    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status writeNow();
    /// Takes over what the file holds and this run has not replaced yet. Fails only for a reason that may pass.
    common::Status readSaved();
    /// The last readSaved() failed only because of last-good: the main file is missing or damaged.
    bool onlyLastGoodUnread_ = false;
    QString lastGoodIssue_;  ///< as last logged

    storage::DurableFiles& files_;
    QString path_;
    const common::Clock& osClock_;
    QString deckId_;
    int page_ = 0;
    bool pending_ = false;
    std::optional<std::int64_t> lastWriteMs_;   ///< Clock::monotonicMs()
    bool savedRead_ = false;                ///< readSaved() succeeded
    bool recorded_ = false;                 ///< record() was called: deckId_/page_ are this run's, not the file's
    std::int64_t savedUpdatedAtUtcMs_ = 0;  ///< the file's time stamp, kept while !recorded_
    std::optional<bool> restoreNotice_;     ///< this run's value, else the file's once read
};

}  // namespace mithnah::session
