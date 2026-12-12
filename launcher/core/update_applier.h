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
    /// app is running, so it never touches staging/ (the app may already be writing the next update there).
    Status confirm();
    /// The trial failed (`reason`, a README section 7 code): restore app.old/ and the data snapshot, mark the version bad.
    Status rollback(const std::string& reason);

    /// After a failed prepareLaunch() or rollback(): app/ is gone, or still the version that failed its trial, and app.old/ could not take
    /// its place. app.old/ is complete in that state (the invariant above), so the caller starts the app from there rather than leave the
    /// wall dark; the next prepareLaunch() finishes the renames.
    bool mustStartOldTree();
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
    std::string badVersionsPath() const { return root_ + "/update/bad-versions.txt"; }
    std::string lastResultPath() const { return root_ + "/update/last-result.txt"; }
    std::string armedPath() const { return root_ + "/update/armed"; }

private:
    Result<LaunchMode> runBuild(Journal j);
    Result<LaunchMode> runSwap(Journal j, bool appNewJustVerified);
    Result<LaunchMode> runTrialStart(Journal j);
    Status runRollback(Journal j);
    Status putOldTreeBack();
    Result<LaunchMode> reject(const std::string& version, const std::string& reason);
    Result<LaunchMode> repairWithoutJournal();
    void cleanLeftovers();
    Result<LaunchMode> rejectBad(const std::string& version, const std::string& reason);
    LaunchMode postpone(const std::string& version, const std::string& why);
    bool foreignJournal(const Journal& j);
    bool armedFor(const std::string& version, std::string* marker);
    bool roomToBuild(const TreeManifest& m);
    void disarm();
    std::string stagedVersion();
    Result<std::vector<std::string>> readBadVersions();
    Status markBad(const std::string& version);
    Status restoreSnapshot(Journal* j);
    bool alreadyConfirmed(const std::string& version);

    Status writeJournal(const Journal& j);
    Status takeSnapshot();
    Status verifyTree(const std::string& dir, const TreeManifest& m);
    Result<TreeManifest> readTree(const std::string& dir);
    std::string treeVersion(const std::string& dir);
    std::string parentOf(const std::string& path) const;
    void log(const std::string& line) const;

    FileSystem& fs_;
    std::string root_;
    std::string dataDir_;
    std::function<void(const std::string&)> log_;
    std::function<ArmClock()> clock_;
    // Set while a failed trial could not be recorded (the journal cannot be written, e.g. the disk is full): the version and why.
    std::string failedVersion_;
    std::string failedReason_;
};

}  // namespace mithnah::launcher
