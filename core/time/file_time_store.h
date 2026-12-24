// The time source's two values on disk (7-INT commit 1): `<data dir>/time.json`, through core/storage like every other store.
//   {"schema":1,"lastSeenUtcMs":N|null,"correctionMs":N,"utcOffsetMs":N|null,"zoneDiffMs":N|null}
//                                                              optional "unconfirmed":true, see "No silent shift",
//                                                              and "perRun":true, see "After a restart",
//                                                              and "typedAtWall":true: utcOffsetMs is an hour typed at the wall, not a phone's
//                                                              time (SavedTime). Absent: not typed. 1.0.5 and older ignore it, and lose it when
//                                                              they write: a place corrected afterwards moves that hour, as it did there
//                                                              and "windowsStartUtcMs":N with a tied time: SavedTime::windowsStartMs. 1.0.6 and
//                                                              older ignore it, and lose it when they write. Absent or odd: not known
// utcOffsetMs and zoneDiffMs are SavedTime's tiedMs (null: plain) and zoneDiffMs (null: not known). Schema 1 and correctionMs keep their meaning, so
// 1.0.0-1.0.2 read this file and show what they always showed: Windows' wall fields + correctionMs. When such an app writes, both keys are gone and
// the file is an old one again (ruling 597). With only one of the two keys, or when correctionMs is not utcOffsetMs - zoneDiffMs (0 for null), the
// file is not to be believed: it is read as an old one and asked about.
//
// When it writes:
//   - the last-seen stamp moves forward in memory only; the app calls flush() once an hour and on quit (app/integration TimeHub). A power
//     cut loses at most the last hour, which only makes the dead-battery check that much weaker;
//   - a change of Windows' zone against the mosque's goes out at once too (keep()), with the mark that asks at the next start, and so does the first
//     difference that is learned after an update. At a first run a difference waits for flush(): a PC that has saved nothing yet stays untouched. An
//     open question does not wait: it is the first save;
//   - the stamp moved back because the mosque's place was corrected (moveLastSeenBack(), item 69) goes out at once, where a file exists;
//   - a time confirmed at the wall goes out at once, with the stamp of that moment in the same write (confirmTime): losing it would bring a wrong
//     time or a false warning back at the next start.
// All retry pauses of one call are at most kMaxPauseMs (it runs on the UI thread).
//
// No silent shift of the prayer times (phase 7 ruling 97). A correction counts as confirmed only when it comes from an intact main file. In
// every other state correctionUnconfirmed() is true, the time source warns, and only the operator's confirmation ends it (also after
// restarts: the flag is saved with the values):
//   main missing or damaged, last-good good    its correction is used, with the warning: it is one save behind, perhaps the one save that matters
//   ..., last-good marked stale (ruling 75)    its correction is not used (0: what Windows shows). Its last-seen stamp is: an older stamp is
//                                              still a lower bound, and at worst it raises the same warning. It never moves the time.
//   ..., last-good damaged or missing          0
//   ..., last-good unreadable                  0, loadPending()
//   main unreadable                            as above by the state of last-good, loadPending(). When main is read later and its correction is
//                                              another than the one in use meanwhile, the warning stays: the operator may have set the
//                                              Windows clock by what he saw.
//   written by a newer app                     0; never replaced, a confirmation holds for this run
// Both files missing is a first run, without a warning, unless a stale mark or a damaged copy kept aside shows that they were in use. Somebody
// who deletes every time.json* file is not noticed.
//
// After a restart (afterReload() in time_source.h; M-G5 rulings 377 and 378), also for an intact main file and for a file of an older app:
//   "perRun":true        the correction was confirmed while Windows' time was before the build. It is dropped, with the question. After a dead
//                        battery the date before the build is said first; a clock that was only behind may have passed the build meanwhile.
//                        The same happens within the run when somebody sets Windows' clock (endPerRun()), and is written at once.
//   a day or more        the correction is used, with the question, at every start.
//   tied, 2 minutes or more from Windows    used; the first reading asks after a start of Windows (TimeSource::onlyTheAppRestarted()), written at once.
//                        The stamp tells the two starts apart. After a start of the app alone it asks too when windowsStartUtcMs has moved by
//                        2 minutes or more: somebody set Windows' clock while the app was closed (TimeSource::setWhileClosed()).
//   an old file          a correction in it is used as that app used it, with the question, until it is answered.
//
// load() never blocks the app and writes no values: unreadable right now = loadPending(), call load() again later. Until it was read nothing is written over it, so a confirmed
// correction cannot be lost to an antivirus lock.
//
// A stuck last-good copy never stops a save (phase 7 ruling 77, as in ConfigStore): it is passed over, logged (event=time_store.last_good)
// and tried again by the next save. When the main file is missing or damaged and last-good cannot be read, last-good may hold a confirmed
// correction: stamps wait for it (loadPending() stays true), a time confirmed now replaces it and is written at once.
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
    SavedTime saved() const override { return saved_; }
    bool correctionUnconfirmed() const override { return saved_.unconfirmed || loadPending_; }
    bool onlyThisRun() const override { return saved_.perRun || heldInMemory_; }
    void endPerRun() override;
    void keep(const SavedTime& time, bool atOnce) override;
    void moveLastSeenBack(common::UtcMs t) override;
    void jumpJudged() override;
    common::Status confirmTime(const SavedTime& time, common::UtcMs now) override;

    static storage::Verdict judge(const QByteArray& bytes);

private:
    /// `tookMs`: how long the write to the disk took, also a failed one; left alone when it was not tried.
    common::Status write(qint64* tookMs = nullptr);
    void takeLastSeen(const std::optional<common::UtcMs>& seen);

    storage::DurableFiles& files_;
    QString path_;
    std::optional<common::UtcMs> lastSeen_;
    SavedTime saved_;
    bool heldInMemory_ = false;      ///< the time was confirmed over a newer app's file: it is on no disk
    bool loadFailedBefore_ = false;  ///< saved_ has been in use while the file could not be read
    bool jumpedWhilePending_ = false;   ///< a set clock was judged while loadPending() (jumpJudged())
    bool loadPending_ = true;
    bool onDisk_ = false;            ///< time.json exists, or did: not a first run any more
    bool onlyLastGoodUnread_ = false;  ///< the last load() failed only because of last-good: the main file is missing or damaged
    QString lastGoodIssue_;            ///< as last logged
    bool readOnly_ = false;
    bool dirty_ = false;
};

}  // namespace mithnah::time
