// UpdateApplier: applies a staged update to the install folder, confirms or rolls it back, and finishes any of those steps that a
// power cut interrupted (launcher/README.md sections 1, 3, 5, 6). Synchronous; every OS effect goes through FileSystem.
//
// Invariant (tests/unit/launcher/test_launcher_fault_injection.cpp checks it after every single FileSystem operation):
//   app/ or app.old/ is always a complete tree matching a known manifest.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "launcher/core/file_system.h"
#include "launcher/core/formats.h"

namespace mithnah::launcher {

enum class LaunchMode {
    Normal,  ///< app/ is ready and not under trial
    Trial,   ///< app/ is a new version that must report healthy (journal phase trial, attempt counted)
};

class UpdateApplier {
public:
    /// `root` = install folder (holds app/ and update/); `dataDir` = data folder snapshotted for config rollback.
    /// `clock` reads the two clocks the armed marker is checked against; without one no staged update is ever applied (fail closed).
    UpdateApplier(FileSystem& fs, std::string root, std::string dataDir, std::function<void(const std::string&)> log = {},
                  std::function<ArmClock()> clock = {});

    /// Run before every start of the app (the app is not running): finishes an interrupted step, applies a staged update if the app
    /// armed it (README section 3b; otherwise it stays staged and the marker is deleted), counts a trial start. An error means a step
    /// could not be finished now; the journal still says where to resume, so the caller retries. app/ is complete whenever it exists
    /// (renames are atomic), so after a few retries the caller may start it.
    Result<LaunchMode> prepareLaunch();

    /// The new version reported healthy: record "confirmed", clear the journal, drop the snapshot. The only step that runs while the
    /// app is running, so it never touches staging/ (the app may already be writing the next update there). After an error: call it again
    /// later. The version counts as confirmed meanwhile, also for a later launcher unless not even a rename worked.
    Status confirm();
    /// The trial failed (`reason`, a README section 7 code): restore app.old/ and the data snapshot, mark the version bad.
    Status rollback(const std::string& reason);

    /// After a failed prepareLaunch() or rollback(): app/ is gone, or it is a version that failed its trial or whose trial start cannot be
    /// recorded (or it may be: app/ or the journal cannot be read), and app.old/ could not take its place. app.old/ is complete in that state
    /// (the invariant above), so the caller starts the app from there rather than leave the wall dark; the next prepareLaunch() goes on.
    bool mustStartOldTree();
    /// Right before app.old/ is started in place: if the new version ran in a trial that is still open, its changes to the data folder are
    /// undone first, once. Best effort.
    void giveOldTreeItsData();
    /// After a failed prepareLaunch(): the previous version is back at app/ with its data, and only a record of the rollback (README section 7)
    /// could not be written. Waiting gains the wall nothing.
    bool onlyRecordsLeft() const { return onlyRecordsLeft_; }
    /// app/ is gone and app.old/ is there (one way to get to mustStartOldTree()).
    bool onlyOldTreeLeft();

    static constexpr int kMaxBuildAttempts = 3;  ///< each one armed separately by the app
    static constexpr int kMaxSwapAttempts = 8;  ///< more than build: a blocked rename is usually a handle that closes soon
    static constexpr int kMaxTrialStarts = 3;

    // Paths (exposed for tests).
    std::string app() const { return root_ + "/app"; }
    std::string appOld() const { return root_ + "/app.old"; }
    std::string appNew() const { return root_ + "/app.new"; }
    std::string appFailed() const { return root_ + "/app.failed"; }
    std::string updateDir() const { return root_ + "/update"; }
    std::string staging() const { return root_ + "/update/staging"; }
    std::string journalPath() const { return root_ + "/update/journal.txt"; }
    std::string snapshot() const { return root_ + "/update/snapshot"; }
    std::string snapshotTmp() const { return root_ + "/update/snapshot.tmp"; }
    std::string snapshotRestored() const { return root_ + "/update/snapshot.restored"; }    ///< snapshot/, after a failed trial was undone
    std::string snapshotReturned() const { return root_ + "/update/snapshot.returned"; }    ///< snapshot/, after a failed trial was undone
    std::string snapshotConfirmed() const { return root_ + "/update/snapshot.confirmed"; }  ///< snapshot/, after the healthy signal
    std::string badVersionsPath() const { return root_ + "/update/bad-versions.txt"; }
    std::string lastResultPath() const { return root_ + "/update/last-result.txt"; }
    std::string discardsPath() const { return root_ + "/update/discards.txt"; }
    std::string armedPath() const { return root_ + "/update/armed"; }

private:
    Result<LaunchMode> runBuild(Journal j);
    Result<LaunchMode> runSwap(Journal j, bool appNewJustVerified);
    Result<LaunchMode> runTrialStart(Journal j);
    Status runRollback(Journal j);
    Status putOldTreeBack();
    void undoSwap();
    Status findSource(const TreeManifest& m, const ManifestEntry& e, std::string* source);
    bool baseIsUsable(const TreeManifest& m);
    Status buildNewTree(const TreeManifest& m);
    Error buildFailed(Journal j, const Error& error);
    LaunchMode buildWasCut(Journal j);
    Result<LaunchMode> reject(const std::string& version, const std::string& reason, int goes = 0,
                              const std::string& result = "rejected");
    Result<LastResult> lastDiscard();
    void endDiscards(const std::string& next);
    Result<LaunchMode> rejectBase(const std::string& version);
    Result<LaunchMode> finishConfirm(const Journal& trial);
    Result<Journal> openTrial();
    bool listedBad(const std::string& version);
    bool confirmedAlready(const Journal& trial);
    bool snapshotSaysConfirmed(const std::string& version);
    Status closeConfirmed(Journal trial);
    bool failedAlready(const std::string& version);
    bool oldTreeIsComplete();
    bool trialMayBeOpen(const Result<std::string>& current);
    bool renameSnapshot(const std::string& name);
    void listFailureOnRecord();
    bool snapshotIsOf(const std::string& dir, const std::string& version);
    Journal journalFromFolders(const std::string& current);
    Result<LaunchMode> resumeWithoutJournal(const Result<std::string>& current);
    Status copySnapshotBack();
    Result<LaunchMode> repairWithoutJournal();
    void cleanLeftovers();
    LaunchMode postpone(const std::string& version, const std::string& why);
    Result<bool> foreignJournal(const Journal& j);
    bool armedFor(const std::string& version, std::string* marker);
    bool roomToBuild(const TreeManifest& m);
    void disarm();
    std::string stagedVersion();
    Result<std::vector<std::string>> readBadVersions();
    Status markBad(const std::string& version);
    Status restoreSnapshot(Journal* j);
    bool alreadyConfirmed(const std::string& version);

    Status writeJournal(const Journal& j);
    Status takeSnapshot(const std::string& version);
    Status verifyTree(const std::string& dir, const TreeManifest& m);
    Result<TreeManifest> readTree(const std::string& dir);
    Result<std::string> treeVersion(const std::string& dir);
    std::string parentOf(const std::string& path) const;
    void log(const std::string& line) const;

    FileSystem& fs_;
    std::string root_;
    std::string dataDir_;
    std::function<void(const std::string&)> log_;
    std::function<ArmClock()> clock_;
    // What this launcher knows and the disk may not (the journal cannot be written or read, e.g. the disk is full).
    std::string failedVersion_;     // failed its trial ...
    std::string failedReason_;      // ... and why
    std::string confirmedVersion_;  // healthy, but the journal could not be deleted
    std::string dataBackFor_;       // the snapshot of this version's trial was copied back; never again
    std::string buildMarker_;       // the arming whose build this launcher began: an open build of any other was cut
    Journal trial_;                 // the last trial start (phase trial), or nothing (phase build)
    bool onlyRecordsLeft_ = false;
    bool failureUnlisted_ = false;  // snapshot.restored/ names a version that could not be added to bad-versions.txt yet
    enum class OldTree { NotChecked, Complete, Damaged } oldTreeChecked_ = OldTree::NotChecked;
};

}  // namespace mithnah::launcher
