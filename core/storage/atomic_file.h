// Durable files (work order 3-0): the storage primitive under config.json, secrets.json, session.json and custom-content.json.
//
// Files next to `<p>` (same directory, so every rename stays on one volume):
//   <p>               the main file; changed ONLY by one atomic replace of a complete, flushed temp file
//   <p>.tmp           the temp file of a write in progress (a leftover after a power cut is ignored and overwritten)
//   <p>.last-good     the previous intact version (refreshed before each write, only from bytes read back and judged Intact)
//   <p>.last-good.tmp its temp file
//   <p>.corrupt-<N>   a main file judged Corrupt, copied aside (N = 1, 2, ...; the same bytes are never copied twice). Never deleted.
//
// writeDurable(p, bytes):
//   1. read <p>; Intact and different from <p>.last-good -> write <p>.last-good.tmp, flush, close, replace onto <p>.last-good, syncDir
//      Corrupt -> copy aside (fail if the copy cannot be written), last-good untouched; KeepUntouched -> fail kErrReadOnly,
//      nothing written; missing -> skip. When main is not Intact and <p>.last-good is KeepUntouched -> fail kErrReadOnly too.
//   2. write <p>.tmp, flush, close, replace onto <p>, syncDir
// A power cut at any point leaves <p> as the complete old or the complete new bytes (tests/unit/storage proves it step by step).
// On success the new bytes are durable. Transient OS errors are retried with backoff (RetryPolicy).
//
// readDurable(p): <p> if Intact (or KeepUntouched, flagged read-only); else <p>.last-good if Intact; a Corrupt main is copied aside.
// A TRANSIENT error on <p> that outlasts the retries is returned as kErrTransient: it never falls back to last-good and never copies
// aside (a stale read followed by a save would lose the newer data).
//
// Contract for the stores: the directory must exist (else kErrNotFound); always pass a validator (a null one judges every byte
// sequence Intact, so garbage could become last-good); the validator runs under the file's lock and must not call back into
// DurableFiles.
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

/// Retry of transient errors: `attempts` tries in total, pauses initialDelayMs, x2 each time, capped at maxDelayMs.
/// Default: 5 tries, 50 + 100 + 200 + 400 ms = 750 ms at most before kErrTransient is reported.
struct RetryPolicy {
    int attempts = 5;
    int initialDelayMs = 50;
    int maxDelayMs = 1000;
};

enum class Copy { Main, LastGood };

struct DurableRead {
    QByteArray bytes;
    Copy source = Copy::Main;
    /// The returned copy was judged KeepUntouched: writeDurable() on this path fails with kErrReadOnly.
    bool readOnly = false;
    /// Why the main file was not used (empty when source == Main): kErrCorrupt, kErrNotFound, kErrIo ...
    QString mainIssue;
    /// Where the corrupt main was copied aside (empty if it was not corrupt, or the copy could not be made).
    QString corruptAside;
};

class DurableFiles {
public:
    explicit DurableFiles(FileOps& ops, RetryPolicy retry = RetryPolicy());
    DurableFiles(const DurableFiles&) = delete;
    DurableFiles& operator=(const DurableFiles&) = delete;

    /// Reads `path` (see the file comment). Errors: kErrNotFound (neither copy exists), kErrCorrupt (no intact copy),
    /// kErrTransient, kErrIo. A null validator judges every byte sequence Intact.
    common::Result<DurableRead> readDurable(const QString& path, const Validator& validator = Validator());
    /// Replaces `path` with `bytes` durably (see the file comment). `bytes` must be judged Intact by `validator`
    /// (kErrInvalidPayload otherwise). Errors: kErrReadOnly, kErrInvalidPayload, kErrTransient, kErrNoSpace, kErrIo, kErrNotFound
    /// (the directory does not exist).
    common::Status writeDurable(const QString& path, const QByteArray& bytes, const Validator& validator = Validator());

    static QString tempPath(const QString& path) { return path + QStringLiteral(".tmp"); }
    static QString lastGoodPath(const QString& path) { return path + QStringLiteral(".last-good"); }
    static QString corruptAsidePath(const QString& path, int n) {
        return path + QStringLiteral(".corrupt-") + QString::number(n);
    }
    /// At most this many distinct aside copies per file; beyond it a corrupt main is reported but not copied again (and a write
    /// then replaces it without a copy: 50 different corrupt versions means a failing disk, and saves must keep working).
    static constexpr int kMaxCorruptAsides = 50;

private:
    QMutex* lockFor(const QString& path);
    common::Result<QByteArray> readWithRetry(const QString& path);
    common::Status writeFileWithRetry(const QString& path, const QByteArray& bytes);
    common::Status replaceWithRetry(const QString& from, const QString& to);
    common::Status putAtomically(const QString& tmp, const QString& target, const QByteArray& bytes);
    /// The aside path (existing copy with the same bytes, or a new one); empty when kMaxCorruptAsides copies exist; error when
    /// the copy could not be written.
    common::Result<QString> copyAside(const QString& path, const QByteArray& corruptBytes);
    template <typename F>
    auto retry(F&& step) -> decltype(step());

    FileOps& ops_;
    RetryPolicy retry_;
    QMutex mapMutex_;
    QHash<QString, std::shared_ptr<QMutex>> locks_;
};

}  // namespace mithnah::storage
