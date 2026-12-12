#include "launcher/core/update_applier.h"

#include <algorithm>
#include <set>
#include <utility>

namespace mithnah::launcher {

namespace {
constexpr const char kTreeFile[] = ".mithnah-tree";
}  // namespace

UpdateApplier::UpdateApplier(FileSystem& fs, std::string root, std::string dataDir, std::function<void(const std::string&)> log,
                             std::function<ArmClock()> clock)
    : fs_(fs), root_(std::move(root)), dataDir_(std::move(dataDir)), log_(std::move(log)), clock_(std::move(clock)) {}

void UpdateApplier::log(const std::string& line) const {
    if (log_) log_(line);
}

std::string UpdateApplier::parentOf(const std::string& path) const {
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

Status UpdateApplier::writeJournal(const Journal& j) {
    if (Status s = fs_.makeDirectories(updateDir()); !s) return s;
    log(std::string("event=journal phase=") + phaseName(j.phase) + " version=" + j.version + " attempts=" + std::to_string(j.attempts));
    return fs_.writeFileAtomic(journalPath(), serializeJournal(j));
}

Result<TreeManifest> UpdateApplier::readTree(const std::string& dir) {
    Result<std::string> text = fs_.readFile(dir + "/" + kTreeFile);
    if (!text) return text.error();
    return parseManifest(text.value(), ManifestKind::Tree);
}

std::string UpdateApplier::treeVersion(const std::string& dir) {
    Result<TreeManifest> m = readTree(dir);
    return m ? m.value().version : std::string("unknown");
}

// Exactly the manifest's files (plus the tree file), each with the right size and hash.
Status UpdateApplier::verifyTree(const std::string& dir, const TreeManifest& m) {
    Result<std::vector<std::string>> listed = fs_.listFiles(dir, true);
    if (!listed) return listed.error();
    std::set<std::string> want;
    for (const ManifestEntry& e : m.files) want.insert(e.path);
    std::set<std::string> have;
    for (const std::string& f : listed.value())
        if (f != kTreeFile) have.insert(f);
    if (have != want) return Status::failure(kErrHashMismatch, "file set of " + dir + " differs from its manifest");
    for (const ManifestEntry& e : m.files) {
        unsigned long long size = 0;
        Result<std::string> h = fs_.sha512File(dir + "/" + e.path, &size);
        if (!h) return h.error();
        if (size != e.size || h.value() != e.sha512) return Status::failure(kErrHashMismatch, "hash of " + dir + "/" + e.path);
    }
    return Status::success();
}

Status UpdateApplier::takeSnapshot() {
    if (Status s = fs_.removeTree(snapshotTmp()); !s) return s;
    if (Status s = fs_.makeDirectories(snapshotTmp()); !s) return s;
    if (fs_.isDirectory(dataDir_)) {
        Result<std::vector<std::string>> files = fs_.listFiles(dataDir_, false);
        if (!files) return files.error();
        for (const std::string& f : files.value())
            if (Status s = fs_.copyFile(dataDir_ + "/" + f, snapshotTmp() + "/" + f); !s) return s;
    }
    if (Status s = fs_.removeTree(snapshot()); !s) return s;
    return fs_.rename(snapshotTmp(), snapshot());
}

// Leftovers that are never needed when there is no journal (a cut after the journal was deleted, or before the first one was written).
// Best effort: every step that reuses one of these names deletes it first, so a leftover that cannot be deleted now is harmless and
// must not keep the app from starting.
void UpdateApplier::cleanLeftovers() {
    for (const std::string& p : {appNew(), appFailed(), snapshotTmp(), snapshot()})
        if (fs_.exists(p))
            if (Status s = fs_.removeTree(p); !s) log("event=cleanup.failed path=" + p);
}

// README section 3b: may the staged `version` be applied now? Logs why not. `marker`: which arming it was.
bool UpdateApplier::armedFor(const std::string& version, std::string* marker) {
    std::string why = "missing";
    if (fs_.exists(armedPath())) {
        Result<std::string> text = fs_.readFile(armedPath());
        Result<ArmedMarker> armed = text ? parseArmedMarker(text.value()) : Result<ArmedMarker>(text.error());
        if (!text) why = "unreadable";
        else if (!armed) why = "malformed";
        else if (!clock_) why = "no_clock";
        else why = armedRefusal(armed.value(), version, clock_());
        if (armed) *marker = markerId(armed.value());
    }
    log("event=update.staged version=" + version + " armed=" + (why.empty() ? "1" : "0 reason=" + why));
    return why.empty();
}

// Best effort: a marker that cannot be deleted expires by itself.
void UpdateApplier::disarm() {
    if (fs_.exists(armedPath()))
        if (Status s = fs_.removeTree(armedPath()); !s) log("event=cleanup.failed path=" + armedPath());
}

// Not now: the update stays staged, nothing is counted against it, and the app arms it again at its next quiet moment.
LaunchMode UpdateApplier::postpone(const std::string& version, const std::string& why) {
    log("event=update.postponed version=" + version + " reason=" + why);
    disarm();
    return LaunchMode::Normal;
}

// app.new/ is a whole second tree, and the snapshot, the journal and the app itself need room next to it: twice the size of the new tree.
bool UpdateApplier::roomToBuild(const TreeManifest& m) {
    std::uint64_t need = 0;
    for (const ManifestEntry& e : m.files) need += 2 * e.size;
    Result<std::uint64_t> have = fs_.freeBytes(root_);
    log("event=update.space need=" + std::to_string(need) + " free=" + (have ? std::to_string(have.value()) : "unknown"));
    return have && have.value() >= need;
}

// Version named by staging/staging.txt; "" if there is no readable descriptor.
std::string UpdateApplier::stagedVersion() {
    Result<std::string> text = fs_.readFile(staging() + "/staging.txt");
    if (!text) return std::string();
    Result<TreeManifest> m = parseManifest(text.value(), ManifestKind::Staging);
    return m ? m.value().version : std::string();
}

// No file: an empty list. A file that is there but cannot be read is an error, never an empty list: the caller must not write over it, nor
// apply an update it may name.
Result<std::vector<std::string>> UpdateApplier::readBadVersions() {
    Result<std::string> text = fs_.readFile(badVersionsPath());
    if (text) return parseBadVersions(text.value());
    if (!fs_.exists(badVersionsPath())) return std::vector<std::string>();
    log("event=bad_versions.unreadable detail=" + text.error().message);
    return text.error();
}

Status UpdateApplier::markBad(const std::string& version) {
    Result<std::vector<std::string>> bad = readBadVersions();
    if (!bad) return bad.error();
    std::vector<std::string> list = bad.value();
    if (std::find(list.begin(), list.end(), version) != list.end()) return Status::success();
    list.push_back(version);
    return fs_.writeFileAtomic(badVersionsPath(), serializeBadVersions(list));
}

bool UpdateApplier::onlyOldTreeLeft() { return !fs_.exists(app()) && fs_.exists(appOld()); }

bool UpdateApplier::mustStartOldTree() {
    if (!fs_.exists(appOld())) return false;
    if (!fs_.exists(app())) return true;
    // app/ is there, but is it the version that failed? Only then is app.old/ the right one, and only then is it known to be complete.
    if (!failedVersion_.empty()) {
        const std::string current = treeVersion(app());
        return current == failedVersion_ || current == "unknown";
    }
    Result<std::string> text = fs_.readFile(journalPath());
    if (!text) return false;
    Result<Journal> j = parseJournal(text.value());
    return j && j.value().phase == Phase::Rollback && !foreignJournal(j.value());
}

// Does a trial or rollback journal speak of another install than the one at app/? Then it outlived a reinstall (the installer could not
// delete update/), and rolling "back" would replace the fresh install by whatever is in app.old/, and its settings by the old snapshot.
bool UpdateApplier::foreignJournal(const Journal& j) {
    if (!fs_.exists(app())) return false;
    const std::string current = treeVersion(app());
    if (current == j.version || current == "unknown") return false;
    if (j.phase != Phase::Rollback) return true;
    // The one other tree a rollback can meet is the previous version it has just put back itself: then app.old/ is gone, and the settings
    // are back, because that comes first. Anything else was installed.
    return !(current == j.previous && j.restored && !fs_.exists(appOld()));
}

// last-result.txt already says this very version was confirmed: a staging/ for it is what is left of that update, not a new request.
bool UpdateApplier::alreadyConfirmed(const std::string& version) {
    Result<std::string> text = fs_.readFile(lastResultPath());
    if (!text) return false;
    Result<LastResult> r = parseLastResult(text.value());
    return r && r.value().result == "confirmed" && r.value().version == version;
}

Result<LaunchMode> UpdateApplier::reject(const std::string& version, const std::string& reason) {
    log("event=update.rejected version=" + version + " reason=" + reason);
    cleanLeftovers();  // first: on a full disk this frees the room last-result.txt needs
    disarm();
    if (Status s = fs_.removeTree(staging()); !s) return s.error();
    if (Status s = fs_.writeFileAtomic(lastResultPath(), serializeLastResult({"rejected", version, reason})); !s) return s.error();
    if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
    return LaunchMode::Normal;
}

Result<LaunchMode> UpdateApplier::rejectBad(const std::string& version, const std::string& reason) {
    if (Status s = markBad(version); !s) return s.error();
    return reject(version, reason);
}

Result<LaunchMode> UpdateApplier::prepareLaunch() {
    if (fs_.exists(journalPath())) {
        Result<std::string> text = fs_.readFile(journalPath());
        if (!text) return text.error();
        Result<Journal> j = parseJournal(text.value());
        if (!j) {
            log("event=journal.unreadable action=repair");
            return repairWithoutJournal();
        }
        const Phase phase = j.value().phase;
        if ((phase == Phase::Trial || phase == Phase::Rollback) && foreignJournal(j.value())) {
            log(std::string("event=journal.foreign phase=") + phaseName(phase) + " version=" + j.value().version + " app=" + treeVersion(app()));
            return repairWithoutJournal();
        }
        switch (phase) {
        case Phase::Build: return runBuild(j.value());
        case Phase::Swap: return runSwap(j.value(), false);
        case Phase::Trial: {
            // This launcher saw it fail, but could not even write that down: go on with the rollback instead of trying it again.
            if (failedVersion_ == j.value().version) {
                if (Status s = rollback(failedReason_); !s) return s.error();
                return LaunchMode::Normal;
            }
            return runTrialStart(j.value());
        }
        case Phase::Rollback: {
            if (Status s = runRollback(j.value()); !s) return s.error();
            return LaunchMode::Normal;
        }
        }
    }
    if (!fs_.exists(app())) return repairWithoutJournal();
    cleanLeftovers();
    if (fs_.exists(staging() + "/staging.txt")) {
        Journal j;
        j.phase = Phase::Build;
        j.version = "unknown";  // replaced in runBuild once staging.txt is parsed
        return runBuild(j);
    }
    if (fs_.exists(staging()))  // a staging folder without its descriptor is not an update: drop it
        if (Status s = fs_.removeTree(staging()); !s) log("event=cleanup.failed path=" + staging());
    disarm();
    return LaunchMode::Normal;
}

// No trustworthy journal: put a complete tree back at app/ without guessing further, and drop everything else.
Result<LaunchMode> UpdateApplier::repairWithoutJournal() {
    if (!fs_.exists(app())) {
        if (fs_.exists(appOld())) {
            if (Status s = fs_.rename(appOld(), app()); !s) return s.error();
        } else if (fs_.exists(appNew())) {
            Result<TreeManifest> m = readTree(appNew());
            if (!m || !verifyTree(appNew(), m.value())) return Error{kErrNoRollbackSource, "no complete tree to start"};
            if (Status s = fs_.rename(appNew(), app()); !s) return s.error();
        } else {
            return Error{kErrNoRollbackSource, "no app tree"};
        }
    }
    if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
    cleanLeftovers();
    disarm();
    return LaunchMode::Normal;
}

Result<LaunchMode> UpdateApplier::runBuild(Journal j) {
    Result<std::string> text = fs_.readFile(staging() + "/staging.txt");
    if (!text) {
        if (!fs_.exists(staging() + "/staging.txt")) {  // staging gone (a cut inside reject): nothing to apply
            if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
            cleanLeftovers();
            disarm();
            return LaunchMode::Normal;
        }
        return text.error();
    }
    Result<TreeManifest> parsed = parseManifest(text.value(), ManifestKind::Staging);
    if (!parsed) return reject(j.version, kErrMalformed);
    const TreeManifest& m = parsed.value();
    if (!fs_.exists(app())) return Error{kErrNoRollbackSource, "app/ missing in build phase"};
    cleanLeftovers();  // of a build that was cut or failed; it starts over
    Result<std::vector<std::string>> bad = readBadVersions();
    if (!bad) return postpone(m.version, "bad_versions_unreadable");
    if (j.version != m.version) {  // the app staged another version since: it gets its own attempts
        j.attempts = 0;
        j.marker.clear();
    }
    if (j.attempts >= kMaxBuildAttempts) return rejectBad(m.version, kErrBuildIo);
    const std::string current = treeVersion(app());
    if (std::find(bad.value().begin(), bad.value().end(), m.version) != bad.value().end()) return reject(m.version, kErrBadVersion);
    if (current == m.version) {
        if (!alreadyConfirmed(m.version)) return reject(m.version, kErrSameVersion);
        if (Status s = fs_.removeTree(staging()); !s) return s.error();
        if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
        disarm();
        return LaunchMode::Normal;
    }
    if (!isNewerVersion(m.version, current)) return reject(m.version, kErrNotNewer);

    // Everything above only throws a useless staging/ away. From here on the wall stays dark for a while: only with the app's permission.
    // Without it the update stays staged (with the attempts counted so far, if a build was cut) until the app arms it.
    std::string marker;
    if (!armedFor(m.version, &marker)) return postpone(m.version, "not_armed");
    if (!roomToBuild(m)) return postpone(m.version, "disk_space");

    // An attempt is one arming by the app, not one try of the launcher: the quick retries after an error (Supervisor) belong to the same
    // quiet moment and usually fail for the same passing reason.
    if (j.marker != marker) j.attempts += 1;
    j.marker = marker;
    j.phase = Phase::Build;
    j.version = m.version;
    j.previous = current;
    j.reason = "-";
    if (Status s = writeJournal(j); !s) return s.error();

    if (Status s = fs_.removeTree(appNew()); !s) return s.error();
    if (Status s = fs_.makeDirectories(appNew()); !s) return s.error();
    for (const ManifestEntry& e : m.files) {
        std::string source;
        Status readable = Status::success();
        for (const std::string& candidate : {staging() + "/files/" + e.path, app() + "/" + e.path}) {
            if (!fs_.exists(candidate) || fs_.isDirectory(candidate)) continue;
            unsigned long long size = 0;
            Result<std::string> h = fs_.sha512File(candidate, &size);
            if (!h) {
                readable = h.error();
            } else if (size == e.size && h.value() == e.sha512) {
                source = candidate;
                break;
            }
        }
        if (source.empty() && !readable) return readable.error();  // nobody knows what is in it: a failed attempt, not a bad package
        if (source.empty()) return rejectBad(m.version, kErrHashMismatch);
        const std::string target = appNew() + "/" + e.path;
        if (Status s = fs_.makeDirectories(parentOf(target)); !s) return s.error();
        if (Status s = fs_.copyFile(source, target); !s) return s.error();
    }
    if (Status s = verifyTree(appNew(), m); !s) {
        if (s.error().code == kErrHashMismatch) return rejectBad(m.version, kErrHashMismatch);
        return Error{kErrBuildIo, s.error().message};
    }
    TreeManifest tree = m;
    tree.base.clear();
    if (Status s = fs_.writeFileAtomic(appNew() + "/" + kTreeFile, serializeTree(tree)); !s) return s.error();
    if (Status s = takeSnapshot(); !s) return s.error();

    j.phase = Phase::Swap;
    j.attempts = 1;
    j.marker.clear();
    if (Status s = writeJournal(j); !s) return s.error();
    return runSwap(j, true);
}

Result<LaunchMode> UpdateApplier::runSwap(Journal j, bool appNewJustVerified) {
    if (!appNewJustVerified && onlyOldTreeLeft()) {
        // A cut (or a blocked rename) between the two renames. Undo the first one: that always gives a startable app/, and whether the
        // swap may go on now is decided below like for any other start.
        if (Status s = fs_.rename(appOld(), app()); !s) return s.error();
        if (!fs_.exists(appNew())) return reject(j.version, kErrBuildIo);  // something outside the launcher deleted app.new/
    }
    if (fs_.exists(appNew())) {
        if (!appNewJustVerified && fs_.exists(app())) {
            // An earlier swap did not get through. Bounded, and the old version may have run since then, so the snapshot must be taken
            // again: a rollback restores the data as it was right before the new version ran.
            if (!isNewerVersion(j.version, treeVersion(app()))) return reject(j.version, kErrNotNewer);
            if (j.attempts >= kMaxSwapAttempts) return reject(j.version, kErrBuildIo);
            if (stagedVersion() != j.version) {
                // The app withdrew the update or staged another one meanwhile: app.new/ is obsolete, start over with what is there.
                log("event=swap.obsolete version=" + j.version);
                if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
                cleanLeftovers();
                Journal fresh;
                fresh.version = "unknown";
                return runBuild(fresh);
            }
            if (!readBadVersions()) return postpone(j.version, "bad_versions_unreadable");
            std::string marker;
            if (!armedFor(j.version, &marker)) return postpone(j.version, "not_armed");
            j.attempts += 1;
            if (Status s = writeJournal(j); !s) return s.error();
            if (Status s = takeSnapshot(); !s) return s.error();
        }
        bool valid = appNewJustVerified;
        if (!valid) {
            Result<TreeManifest> m = readTree(appNew());
            valid = m && m.value().version == j.version && verifyTree(appNew(), m.value());
        }
        if (!valid) {
            // app.new/ did not survive (torn by a cut after it was verified): put the old tree back if it was moved, build again.
            log("event=swap.app_new_invalid action=rebuild");
            if (Status s = fs_.removeTree(appNew()); !s) return s.error();
            j.phase = Phase::Build;
            j.attempts = 0;
            if (Status s = writeJournal(j); !s) return s.error();
            return runBuild(j);
        }
        if (fs_.exists(app())) {
            // app/ is complete here, so app.old/ (the version before it) may go; a partly deleted app.old/ is never used again.
            if (Status s = fs_.removeTree(appOld()); !s) return s.error();
            if (Status s = fs_.rename(app(), appOld()); !s) return s.error();
        }
        if (Status s = fs_.rename(appNew(), app()); !s) {
            log("event=swap.rename_failed action=undo");
            if (!fs_.exists(app()) && fs_.exists(appOld())) (void)fs_.rename(appOld(), app());
            return s.error();
        }
    } else if (!fs_.exists(app())) {
        return Error{kErrNoRollbackSource, "no tree in swap phase"};
    }
    j.phase = Phase::Trial;
    j.attempts = 0;
    if (Status s = writeJournal(j); !s) return s.error();
    return runTrialStart(j);
}

Result<LaunchMode> UpdateApplier::runTrialStart(Journal j) {
    if (j.attempts >= kMaxTrialStarts) {
        if (Status s = rollback("trial.attempts"); !s) return s.error();
        return LaunchMode::Normal;
    }
    j.attempts += 1;
    if (Status s = writeJournal(j); !s) return s.error();
    disarm();  // used up
    // The swap is done, so staging/ is used up. Dropped here, while the app is not running: once it runs, staging/ belongs to it.
    if (fs_.exists(staging()))
        if (Status s = fs_.removeTree(staging()); !s) log("event=cleanup.failed path=" + staging());
    return LaunchMode::Trial;
}

Status UpdateApplier::confirm() {
    Result<std::string> text = fs_.readFile(journalPath());
    if (!text) return text.error();
    Result<Journal> j = parseJournal(text.value());
    if (!j || j.value().phase != Phase::Trial) return Status::failure(kErrJournal, "confirm outside a trial");
    log("event=update.confirmed version=" + j.value().version);
    // last-result.txt is only a notice. If it cannot be written even at the second try (full disk) the confirmation goes on: a healthy
    // version must not be tried again, and in the end rolled back, over a notice.
    const std::string notice = serializeLastResult({"confirmed", j.value().version, "-"});
    if (!fs_.writeFileAtomic(lastResultPath(), notice))
        if (Status s = fs_.writeFileAtomic(lastResultPath(), notice); !s) log("event=last_result.failed code=" + s.error().code);
    // Deleting the journal is the commit point. The snapshot goes after it: until then a cut means another trial, which may need it.
    if (Status s = fs_.removeTree(journalPath()); !s) return s;
    cleanLeftovers();
    return Status::success();
}

Status UpdateApplier::rollback(const std::string& reason) {
    Result<std::string> text = fs_.readFile(journalPath());
    if (!text) return text.error();
    Result<Journal> j = parseJournal(text.value());
    if (!j) return j.error();
    Journal r = j.value();
    if (r.phase != Phase::Rollback) {
        r.phase = Phase::Rollback;
        r.reason = reason;
        if (Status s = writeJournal(r); !s) {
            failedVersion_ = r.version;
            failedReason_ = reason;
            return s;
        }
    }
    failedVersion_.clear();
    return runRollback(r);
}

// Puts the data folder back as it was before the new version ran, once per rollback. If a later step is blocked, the old version may run
// before the rollback is resumed, and a second restore would overwrite what the operator changed meanwhile.
//   Cut while copying: no app ran since, so all of it is copied again. Cut between the last copy and the record: the same.
//   Cut after the record: never copied again.
Status UpdateApplier::restoreSnapshot(Journal* j) {
    if (j->restored) return Status::success();
    if (fs_.isDirectory(snapshot())) {
        Result<std::vector<std::string>> files = fs_.listFiles(snapshot(), false);
        if (!files) return files.error();
        if (!files.value().empty())
            if (Status s = fs_.makeDirectories(dataDir_); !s) return s;
        for (const std::string& f : files.value())
            if (Status s = fs_.copyFileReplace(snapshot() + "/" + f, dataDir_ + "/" + f); !s) return s;
    }
    j->restored = true;
    Status recorded = writeJournal(*j);
    if (!recorded && fs_.isDirectory(snapshot())) {
        // The journal cannot say it, so the snapshot must: away with it in one atomic step (snapshot.tmp/ is never read). The rollback
        // still waits for its record, because the renames that follow rely on it (foreignJournal()).
        if (fs_.removeTree(snapshotTmp())) (void)fs_.rename(snapshot(), snapshotTmp());
    }
    return recorded;
}

// The trees, last: app/ -> app.failed/, app.old/ -> app/. Either rename may be blocked for as long as something holds a file in there.
Status UpdateApplier::putOldTreeBack() {
    if (fs_.exists(appOld())) {
        if (fs_.exists(app())) {
            if (Status s = fs_.removeTree(appFailed()); !s) return s;
            if (Status s = fs_.rename(app(), appFailed()); !s) return s;
        }
        return fs_.rename(appOld(), app());
    }
    if (fs_.exists(app())) return Status::success();  // done already, or there never was an old tree
    // Only app.failed/ is left (something outside the launcher removed app.old/): running the failed version beats running nothing.
    if (!fs_.exists(appFailed())) return Status::failure(kErrNoRollbackSource, "no tree to roll back to");
    return fs_.rename(appFailed(), app());
}

// Every step is idempotent or marks itself done, so a cut anywhere just runs them all again. The order matters when a rename is blocked:
// the caller then starts the old version from app.old/ (mustStartOldTree()), and it must find its own data, not what the failed version
// made of it. So the data comes first, and nothing is renamed before it is back.
Status UpdateApplier::runRollback(Journal j) {
    log("event=update.rollback version=" + j.version + " reason=" + j.reason);
    if (!fs_.exists(appOld()) && (!fs_.exists(app()) || treeVersion(app()) == j.version)) j.reason = kErrNoRollbackSource;
    if (Status s = restoreSnapshot(&j); !s) return s;

    // None of these keeps the old version from coming back; the first error is reported at the end and leaves the journal in place.
    Status result = Status::success();
    auto note = [&result](Status s) {
        if (result && !s) result = std::move(s);
    };
    note(markBad(j.version));
    // Only what is left of the failed update: while this rollback was blocked, the old version may have run and staged the next one.
    if (fs_.exists(staging())) {
        const std::string staged = stagedVersion();
        if (staged.empty() || staged == j.version) note(fs_.removeTree(staging()));
    }
    note(fs_.writeFileAtomic(lastResultPath(), serializeLastResult({"rolled-back", j.version, j.reason})));
    note(putOldTreeBack());
    if (!result) return result;
    if (Status s = fs_.removeTree(journalPath()); !s) return s;
    cleanLeftovers();
    disarm();
    return Status::success();
}

}  // namespace mithnah::launcher
