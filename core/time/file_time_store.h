// The time source's two values on disk (7-INT commit 1): `<data dir>/time.json`, through core/storage like every other store.
//   {"schema":1,"lastSeenUtcMs":N|null,"correctionMs":N}
//
// When it writes:
//   - the last-seen stamp moves forward in memory only; the app calls flush() once an hour and on quit (app/integration TimeHub). A power
//     cut loses at most the last hour, which only makes the dead-battery check that much weaker;
//   - a correction confirmed at the wall, and a stamp set back (confirmProposal, acknowledgeClock), are written at once: losing them
//     would bring a wrong time or a false warning back at the next start.
// All retry pauses of one call are at most kMaxPauseMs (it runs on the UI thread).
//
// load() never blocks the app: missing or damaged file = nothing known; written by a newer app = used as "nothing known" and never
// replaced; unreadable right now = loadPending(), call load() again later. Until it was read nothing is written over it, so a confirmed
// correction cannot be lost to an antivirus lock.
//
// A stuck last-good copy never stops a save (phase 7 ruling 77, as in ConfigStore): it is passed over, logged (event=time_store.last_good)
// and tried again by the next save. When the main file is missing or damaged and last-good cannot be read, last-good may hold a confirmed
// correction: stamps wait for it (loadPending() stays true), a correction confirmed now replaces it and is written at once.
#pragma once

#include <QByteArray>
#include <QString>

#include "storage/atomic_file.h"
#include "time/time_source.h"

namespace mithnah::time {

class FileTimeStore final : public TimeStore {
public:
    static constexpr int kMaxPauseMs = 250;

    FileTimeStore(storage::DurableFiles& files, QString path);

    /// Errors: the storage read error when the file cannot be read now (loadPending() stays true).
    common::Status load();
    bool loadPending() const { return loadPending_; }
    /// Writes the last-seen stamp if it moved since the last write.
    common::Status flush();
    bool dirty() const { return dirty_; }

    std::optional<common::UtcMs> lastSeen() const override { return lastSeen_; }
    common::Status setLastSeen(common::UtcMs t) override;
    std::int64_t correctionMs() const override { return correctionMs_; }
    common::Status setCorrectionMs(std::int64_t ms) override;

    static storage::Verdict judge(const QByteArray& bytes);

private:
    common::Status write();

    storage::DurableFiles& files_;
    QString path_;
    std::optional<common::UtcMs> lastSeen_;
    std::int64_t correctionMs_ = 0;
    bool loadPending_ = true;
    bool onlyLastGoodUnread_ = false;  ///< the last load() failed only because of last-good: the main file is missing or damaged
    QString lastGoodIssue_;            ///< as last logged
    bool readOnly_ = false;
    bool dirty_ = false;
};

}  // namespace mithnah::time
