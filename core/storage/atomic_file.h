// Durable files (work order 3-0): the storage primitive under config.json, secrets.json, session.json and custom-content.json.
//
// Files next to `<p>` (same directory, so every rename stays on one volume):
//   <p>               the main file; changed ONLY by one atomic replace of a complete, flushed temp file
//   <p>.tmp           the temp file of a write in progress (a leftover after a power cut is ignored and overwritten)
//   <p>.last-good     the previous intact version (refreshed before each write, only from bytes read back and judged Intact)
//   <p>.last-good.tmp its temp file
//   <p>.last-good.stale  the mark of an out-of-date last-good, see below (and .tmp, its temp file)
//   <p>.corrupt-<N>   a main file judged Corrupt, copied aside (N = 1, 2, ...; the same bytes are never copied twice). Never deleted. A
//                     Corrupt last-good too, when no copy is intact: the store starts over, and its saves would replace it.
//
// writeDurable(p, bytes):
//   1. read <p>; Intact and different from <p>.last-good -> write <p>.last-good.tmp, flush, close, replace onto <p>.last-good, syncDir
//      Corrupt -> copy aside (fail if the copy cannot be written), last-good untouched; KeepUntouched -> fail kErrReadOnly,
//      nothing written; missing -> skip. When main is not Intact and <p>.last-good is KeepUntouched -> fail kErrReadOnly too.
//      A last-good that cannot be refreshed, or cannot be read beside a missing or corrupt main, fails the save unless the caller says
//      otherwise (StuckLastGood).
//   2. write <p>.tmp, flush, close, replace onto <p>, syncDir
// A power cut at any point leaves <p> as the complete old or the complete new bytes (tests/unit/storage proves it step by step).
// On success the new bytes are durable. Transient OS errors are retried with backoff (RetryPolicy).
//
// readDurable(p): <p> if Intact (or KeepUntouched, flagged read-only); else <p>.last-good if Intact; a Corrupt main is copied aside.
// Phase 4-6 ruling 4 (storage B1): last-good stands in for <p> ONLY when <p> is missing (kErrNotFound) or its content is invalid
// (Corrupt). Any other read error on <p> (transient past the retries, kErrIo, kErrNoSpace: e.g. Win32 8 NOT_ENOUGH_MEMORY, 1450
// NO_SYSTEM_RESOURCES, 4 TOO_MANY_OPEN_FILES, 170 BUSY, 21 NOT_READY) is returned as that error and never copies aside: a stale read
// followed by a save would lose the newer data. A caller that must keep showing something (config: the wall keeps its prayer
// times) opts in with ReadOptions::serveDegraded and gets an intact last-good flagged `degraded`: for display only.
//
// writeDurable never replaces a main file it could not read for a reason other than "missing" or "corrupt": it returns that read
// error and writes nothing (no last-good refresh, no temp file). Writes resume once <p> reads OK or is proven absent/corrupt.
//
// Durability (ruling 5): atomicity (old or new bytes, never a mix) holds on both platforms. A save that returned success survives a
// power cut on POSIX (fsync of file and directory). On Windows survival right after a save is best effort: the temp file is flushed
// (FlushFileBuffers) before the rename, MoveFileExW is asked to write through, and the directory handle is flushed if Windows allows
// it (failure ignored). Accepted loss on a power cut right after a save: that last change, never the file.
//
// Contract for the stores: the directory must exist (else kErrNotFound); always pass a validator (a null one judges every byte
// sequence Intact, so garbage could become last-good); the validator runs under the file's lock and must not call back into
// DurableFiles.
//
// Phase 7 (review A, B1): a last-good copy that exists but cannot be read right now is never taken for "no intact copy". With a
// corrupt or missing main, readDurable returns last-good's own read error, so a store stays closed and retries instead of restoring
// an older backup over settings that are still on the disk.
//
// The stale mark (phase 7 ruling 75), only for a caller that has a better third copy (config: the daily backups). A save that passes over
// last-good (SkipAndMark, LeaveAndMark) marks it; readDurable with ReadOptions::staleLastGood then does not serve it. Order on the disk,
// every step durable before the next:
//   main intact, last-good stuck:         mark "stale"; main. Cut in between: main is still the old one, and last-good is marked although it
//                                         is only one version behind. The next save that can replace it takes the mark away.
//   main missing or corrupt, last-good    mark "pending"; main; mark "stale". Last-good may be the newest copy until main is written, so
//   unreadable:                           "pending" counts only beside an intact main: that proves main was written, and the next read makes
//                                         it "stale". Beside a main that is still missing or corrupt it is ignored.
//   last-good replaced:                   last-good; mark removed; main. Cut before the removal: last-good equals main, the next read
//                                         removes the mark.
// A mark that cannot be written costs no save: writeDurable reports it (`markIssue`), and every later save tries again.
//
// Calls are synchronous and, per file, serialised: one DurableFiles object (built once in main() and passed by reference) holds one
// lock per canonical path, so two writes of the same file never interleave, from any thread. Different files proceed independently.
#pragma once

#include <QByteArray>
#include <QHash>
#include <QMutex>
#include <QString>

#include <functional>
#include <memory>
#include <optional>

#include "common/result.h"
#include "storage/file_ops.h"

namespace mithnah::storage {

/// The caller's judgement of a file's bytes. The storage module does not parse anything; each store supplies its own check.
enum class Verdict {
    Intact,         ///< structurally complete and usable
    Corrupt,        ///< damaged: fall back to last-good, copy it aside
    KeepUntouched,  ///< intact but must never be replaced, e.g. written by a newer app version (DIRECTOR-VERDICT: future schema)
};
using Validator = std::function<Verdict(const QByteArray&)>;

/// A total of retry pauses shared by several storage calls: one user action (a config save is up to four durable calls of several
/// steps each) may not add up the backoff of every step. Lives on the caller's stack for the duration of that action.
struct PauseBudget {
    int remainingMs = 0;
};

/// Retry of transient errors: `attempts` tries in total, pauses initialDelayMs, x2 each time, capped at maxDelayMs.
/// Default: 5 tries, 50 + 100 + 200 + 400 ms = 750 ms at most before kErrTransient is reported.
struct RetryPolicy {
    int attempts = 5;
    int initialDelayMs = 50;
    int maxDelayMs = 1000;
    /// When set, every pause is taken out of this budget (the last one is shortened to what is left); at zero a transient error is
    /// reported at once. Must outlive the calls made with this policy.
    PauseBudget* budget = nullptr;
    /// One try, no pause: for calls on the UI thread that must return at once (PIN gates, ruling 7). The caller schedules the retry.
    static RetryPolicy noWait() { return RetryPolicy{1, 0, 0, nullptr}; }
};

/// Per-call options of readDurable.
struct ReadOptions {
    /// Ruling 4: when the main file cannot be read for a reason other than "missing" or "corrupt", return an intact last-good
    /// flagged DurableRead::degraded instead of the error. Display only: writeDurable keeps refusing until main reads again.
    bool serveDegraded = false;
    /// Overrides the object's RetryPolicy for this call (empty: the object's policy).
    std::optional<RetryPolicy> retry;
    /// When set: receives why the main file was not used (as DurableRead::mainIssue, empty when it was), also when the call fails.
    /// kErrNotFound or kErrCorrupt there with another error returned means: last-good exists but cannot be read.
    QString* mainIssue = nullptr;
    /// When set: a last-good marked stale is not served. Set to true when one was passed over; the call then fails with kErrLastGoodStale
    /// (main missing or corrupt) or with main's own error. Beside an intact main the mark is brought up to date (see the file comment).
    bool* staleLastGood = nullptr;
};

/// writeDurable: what a save does about a last-good copy it cannot bring up to date (cannot be read, or cannot be replaced).
enum class StuckLastGood {
    /// The save fails. For a store whose safety rests on last-good holding the current state (secrets.json), and whenever the caller
    /// has not read the file: beside a missing or corrupt main, last-good may be the newest intact copy.
    Refuse,
    /// Phase 7 ruling 60: main is written all the same and `lastGoodIssue` says why last-good was passed over. Every save tries it again.
    /// Only for a caller that holds the newest state in memory. Main itself stays atomic (old or new bytes), but until last-good can be
    /// replaced there is no up-to-date second copy here: the caller keeps one elsewhere, or tells the operator.
    Skip,
    /// Skip, and last-good is marked stale (ruling 75). For a caller that has another copy to fall back to and reads with
    /// ReadOptions::staleLastGood.
    SkipAndMark,
    /// SkipAndMark, and a last-good that cannot be read is not replaced either: the caller has given up on it for this run (ruling 13).
    LeaveAndMark,
};

enum class Copy { Main, LastGood };

struct DurableRead {
    QByteArray bytes;
    Copy source = Copy::Main;
    /// The returned copy was judged KeepUntouched: writeDurable() on this path fails with kErrReadOnly.
    bool readOnly = false;
    /// Why the main file was not used (empty when source == Main): kErrCorrupt, kErrNotFound, kErrIo ...
    QString mainIssue;
    /// Only with ReadOptions::serveDegraded: the main file could not be read (mainIssue says why: kErrIo, kErrTransient, ...) and
    /// these are the last-good bytes, for display only. writeDurable on this path fails with the same error until main reads again.
    bool degraded = false;
    /// Where the corrupt main was copied aside (empty if it was not corrupt, or the copy could not be made).
    QString corruptAside;
};

class DurableFiles {
public:
    explicit DurableFiles(FileOps& ops, RetryPolicy retry = RetryPolicy());
    DurableFiles(const DurableFiles&) = delete;
    DurableFiles& operator=(const DurableFiles&) = delete;

    /// Reads `path` (see the file comment). Errors: kErrNotFound (neither copy exists), kErrCorrupt (no intact copy),
    /// kErrTransient, kErrIo, kErrNoSpace (the main file's read error, ruling 4; or last-good's when main is missing or corrupt).
    /// A null validator judges every byte sequence Intact.
    common::Result<DurableRead> readDurable(const QString& path, const Validator& validator = Validator(),
                                            const ReadOptions& options = ReadOptions());
    /// Replaces `path` with `bytes` durably (see the file comment). `bytes` must be judged Intact by `validator`
    /// (kErrInvalidPayload otherwise). Errors: kErrReadOnly, kErrInvalidPayload, kErrTransient, kErrNoSpace, kErrIo, kErrNotFound
    /// (the directory does not exist), or the main file's own read error (ruling 4: an unreadable main is never replaced).
    /// `retry` overrides the object's RetryPolicy for this call. `lastGoodIssue`: receives why last-good was passed over (an error code;
    /// empty when it is up to date); left alone when the call ends before it looks at last-good. `markIssue` (the ...AndMark modes): why
    /// the stale mark could not be written or removed, else empty.
    common::Status writeDurable(const QString& path, const QByteArray& bytes, const Validator& validator = Validator(),
                                const std::optional<RetryPolicy>& retry = std::nullopt,
                                StuckLastGood stuckLastGood = StuckLastGood::Refuse, QString* lastGoodIssue = nullptr,
                                QString* markIssue = nullptr);
    /// Why the last-good copy of `path` is of no use now: its read error, or kErrLastGoodStale when it is marked; empty when all is well or
    /// there is none. One try.
    /// Whether it could be replaced is only known after a save.
    QString lastGoodProblem(const QString& path);
    /// For a path where neither copy exists: something else shows that it was in use (a stale mark, a corrupt copy kept aside), so the
    /// files were lost. False: most likely a first run.
    bool leftTraces(const QString& path);

    /// Removes <p>.last-good with its temp file and stale mark, then, with `withMain`, <p> and its temp file: each group durable
    /// (syncDir) before the next, so a power cut leaves either both copies, main alone, or neither. Missing files are fine; corrupt
    /// copies kept aside stay. One try per file (no retry pause). For the forgotten-PIN reset of secrets.json (phase 7 ruling 132).
    common::Status removeCopies(const QString& path, bool withMain);

    static QString tempPath(const QString& path) { return path + QStringLiteral(".tmp"); }
    static QString lastGoodPath(const QString& path) { return path + QStringLiteral(".last-good"); }
    static QString staleMarkPath(const QString& path) { return lastGoodPath(path) + QStringLiteral(".stale"); }
    static QString corruptAsidePath(const QString& path, int n) {
        return path + QStringLiteral(".corrupt-") + QString::number(n);
    }
    /// At most this many distinct aside copies per file; beyond it a corrupt main is reported but not copied again (and a write
    /// then replaces it without a copy: 50 different corrupt versions means a failing disk, and saves must keep working).
    static constexpr int kMaxCorruptAsides = 50;

private:
    enum class Mark { None, Pending, Stale, Unknown };  ///< Unknown: it exists and cannot be read now
    Mark readMark(const QString& path);
    common::Status putMark(const QString& path, Mark mark);
    common::Status removeMark(const QString& path);
    /// Beside an intact main (`mainBytes`): removes a mark that no longer applies, turns "pending" into "stale". Best effort.
    void settleMark(const QString& path, const QByteArray& mainBytes);
    QMutex* lockFor(const QString& path);
    common::Result<QByteArray> readWithRetry(const QString& path, const RetryPolicy& policy);
    common::Status writeFileWithRetry(const QString& path, const QByteArray& bytes, const RetryPolicy& policy);
    common::Status putAtomically(const QString& tmp, const QString& target, const QByteArray& bytes, const RetryPolicy& policy);
    /// Makes last-good hold `mainBytes`, the intact main that is about to be replaced.
    common::Status refreshLastGood(const QString& path, const QByteArray& mainBytes, const RetryPolicy& policy, StuckLastGood stuck);
    /// The aside path (existing copy with the same bytes, or a new one); empty when kMaxCorruptAsides copies exist; error when
    /// the copy could not be written.
    common::Result<QString> copyAside(const QString& path, const QByteArray& corruptBytes, const RetryPolicy& policy);
    RetryPolicy sanitized(const std::optional<RetryPolicy>& override) const;
    template <typename F>
    auto retry(const RetryPolicy& policy, F&& step) -> decltype(step());

    FileOps& ops_;
    RetryPolicy retry_;
    QMutex mapMutex_;
    QHash<QString, std::shared_ptr<QMutex>> locks_;
};

}  // namespace mithnah::storage
