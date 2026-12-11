// session.json (DIRECTOR-VERDICT "Crash-resume"): which deck and page are open, so a restart after a crash or power cut reopens
// them if the last update is less than kResumeMaxAgeMs old.
//
// File (schema 1, written through core/storage writeDurable):
//   {"schema":1,"deckId":"<id>"|null,"page":N,"updatedAtUtcMs":N}      deckId null = no deck open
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
    SessionStore(storage::DurableFiles& files, QString path, const common::Clock& clock);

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

    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status writeNow();

    storage::DurableFiles& files_;
    QString path_;
    const common::Clock& clock_;
    QString deckId_;
    int page_ = 0;
    bool pending_ = false;
    std::optional<std::int64_t> lastWriteUtcMs_;
};

}  // namespace mithnah::session
