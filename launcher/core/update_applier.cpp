#include "launcher/core/update_applier.h"

#include <algorithm>
#include <set>
#include <utility>

#include "launcher/client/events.h"

namespace mithnah::launcher {

namespace {
constexpr const char kTreeFile[] = ".mithnah-tree";
constexpr const char kUnknown[] = "unknown";
constexpr const char kTrialFile[] = ".mithnah-trial";  // in a snapshot: the version whose trial it was taken for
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
    log(eventLine(event::Journal) + " phase=" + phaseName(j.phase) + " version=" + j.version + " attempts=" + std::to_string(j.attempts));
    return fs_.writeFileAtomic(journalPath(), serializeJournal(j));
}

Result<TreeManifest> UpdateApplier::readTree(const std::string& dir) {
    Result<std::string> text = fs_.readFile(dir + "/" + kTreeFile);
    if (!text) return text.error();
    return parseManifest(text.value(), ManifestKind::Tree);
}

// The version that dir/.mithnah-tree names; "unknown" if there is no such file or it holds no manifest. A file that is there but cannot be
// read is an error, never "unknown": what is decided on the version (is this the failed one? is the update newer?) waits until it can be.
Result<std::string> UpdateApplier::treeVersion(const std::string& dir) {
    Result<std::string> text = fs_.readFile(dir + "/" + kTreeFile);
    if (!text) {
        if (!fs_.exists(dir + "/" + kTreeFile)) return std::string(kUnknown);
        log(eventLine(event::TreeUnreadable) + " dir=" + dir + " detail=" + text.error().message);
        return text.error();
    }
    Result<TreeManifest> m = parseManifest(text.value(), ManifestKind::Tree);
    return m ? m.value().version : std::string(kUnknown);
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

// Was this snapshot (whatever it is called now) taken for the trial of `version`? One that cannot be deleted must say nothing about the next
// version. Without its trial file it is a partly deleted leftover. If that file cannot be read, it counts: too careful is the safe side.
bool UpdateApplier::snapshotIsOf(const std::string& dir, const std::string& version) {
    const std::string path = dir + "/" + kTrialFile;
    if (!fs_.exists(path)) return false;
    const Result<std::string> text = fs_.readFile(path);
    return !text || text.value() == version || !isValidVersion(text.value());
}

// snapshot/ -> one of its other names, in place of what an earlier trial may have left there.
bool UpdateApplier::renameSnapshot(const std::string& name) {
    return (!fs_.exists(name) || fs_.removeTree(name)) && fs_.rename(snapshot(), name);
}

Status UpdateApplier::takeSnapshot(const std::string& version) {
    // What these two say (below) is about an earlier trial. If it was one of another version, they may stay.
    for (const std::string& p : {snapshotRestored(), snapshotConfirmed()}) {
        if (!fs_.exists(p)) continue;
        if (Status s = fs_.removeTree(p); !s) {
            log(eventLine(event::CleanupFailed) + " path=" + p);
            if (snapshotIsOf(p, version)) return s;
        }
    }
    if (Status s = fs_.removeTree(snapshotTmp()); !s) return s;
    if (Status s = fs_.makeDirectories(snapshotTmp()); !s) return s;
    if (fs_.isDirectory(dataDir_)) {
        Result<std::vector<std::string>> files = fs_.listFiles(dataDir_, false);
        if (!files) return files.error();
        for (const std::string& f : files.value())
            if (Status s = fs_.copyFile(dataDir_ + "/" + f, snapshotTmp() + "/" + f); !s) return s;
    }
    if (Status s = fs_.writeFileAtomic(snapshotTmp() + "/" + kTrialFile, version); !s) return s;
    if (Status s = fs_.removeTree(snapshot()); !s) return s;
    if (Status s = fs_.rename(snapshotTmp(), snapshot()); !s) return s;
    dataBackFor_.clear();
    // Last: until the new snapshot is there, this one says that a trial is open (trialMayBeOpen()).
    if (fs_.exists(snapshotReturned())) (void)fs_.removeTree(snapshotReturned());
    return Status::success();
}

// Leftovers that are never needed when there is no journal (a cut after the journal was deleted, or before the first one was written).
// Best effort: every step that reuses one of these names deletes it first, so a leftover that cannot be deleted now is harmless and
// must not keep the app from starting. app.new/ after the snapshots: "a snapshot but no app.new/" is what trialMayBeOpen() looks for.
// snapshot.confirmed/ last, and only if the two that look like an open trial are gone: until then it is what says that the trial was won.
void UpdateApplier::cleanLeftovers() {
    for (const std::string& p : {snapshot(), snapshotTmp(), snapshotReturned(), snapshotRestored(), appFailed(), appNew(), snapshotConfirmed()}) {
        if (p == snapshotRestored() && failureUnlisted_) continue;
        if (!fs_.exists(p) || (p == snapshotConfirmed() && (fs_.exists(snapshot()) || fs_.exists(snapshotReturned())))) continue;
        if (Status s = fs_.removeTree(p); !s) log(eventLine(event::CleanupFailed) + " path=" + p);
    }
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
    log(eventLine(event::UpdateStaged) + " version=" + version + " armed=" + (why.empty() ? "1" : "0 reason=" + why));
    return why.empty();
}

// Best effort: a marker that cannot be deleted expires by itself.
void UpdateApplier::disarm() {
    if (fs_.exists(armedPath()))
        if (Status s = fs_.removeTree(armedPath()); !s) log(eventLine(event::CleanupFailed) + " path=" + armedPath());
}

// Not now: the update stays staged, nothing is counted against it, and the app arms it again at its next quiet moment.
LaunchMode UpdateApplier::postpone(const std::string& version, const std::string& why) {
    log(eventLine(event::UpdatePostponed) + " version=" + version + " reason=" + why);
    disarm();
    return LaunchMode::Normal;
}

// app.new/ is a whole second tree, and the snapshot, the journal and the app itself need room next to it: twice the size of the new tree.
bool UpdateApplier::roomToBuild(const TreeManifest& m) {
    std::uint64_t need = 0;
    for (const ManifestEntry& e : m.files) need += 2 * e.size;
    Result<std::uint64_t> have = fs_.freeBytes(root_);
    log(eventLine(event::UpdateSpace) + " need=" + std::to_string(need) + " free=" + (have ? std::to_string(have.value()) : "unknown"));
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
    log(eventLine(event::BadVersionsUnreadable) + " detail=" + text.error().message);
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

bool UpdateApplier::listedBad(const std::string& version) {
    Result<std::vector<std::string>> bad = readBadVersions();
    return bad && std::find(bad.value().begin(), bad.value().end(), version) != bad.value().end();
}

// Was the version on trial healthy, although its journal is still there? See confirm() for who wrote that down where.
bool UpdateApplier::confirmedAlready(const Journal& trial) {
    return trial.reason == kConfirmed || (!confirmedVersion_.empty() && confirmedVersion_ == trial.version) ||
           snapshotIsOf(snapshotConfirmed(), trial.version);
}

// Did the version on trial fail, although the journal still says "trial"? See rollback() for who wrote that down where.
bool UpdateApplier::failedAlready(const std::string& version) {
    return (!failedVersion_.empty() && failedVersion_ == version) || snapshotIsOf(snapshotRestored(), version) || listedBad(version);
}

// There is no journal, or none of any use: is app/ (`current`) a version whose trial is not over? The swap leaves exactly this picture: a
// snapshot taken for the version at app/, which is newer than the one in app.old/, and no app.new/. confirm() leaves none of it.
bool UpdateApplier::trialMayBeOpen(const Result<std::string>& current) {
    if (!fs_.exists(appOld()) || (current && current.value() == kUnknown)) return false;
    const Result<std::string> old = treeVersion(appOld());
    // If app/ cannot say which version it is, a snapshot may be of it unless its version is too old to have replaced app.old/.
    auto isOf = [&](const std::string& dir) {
        if (current) return snapshotIsOf(dir, current.value());
        const std::string path = dir + "/" + kTrialFile;
        const Result<std::string> trial = fs_.readFile(path);
        return trial && old && isValidVersion(trial.value()) ? isNewerVersion(trial.value(), old.value()) : fs_.exists(path);
    };
    if (!confirmedVersion_.empty() || isOf(snapshotConfirmed())) return false;
    if (current ? failedAlready(current.value()) : isOf(snapshotRestored())) return true;
    if ((!isOf(snapshot()) && !isOf(snapshotReturned())) || fs_.exists(appNew())) return false;
    if (current && alreadyConfirmed(current.value())) return false;  // confirm() could write nothing but the notice
    return !current || !old || isNewerVersion(current.value(), old.value());
}

// The journal of a rollback was lost after the trees were back, and with it the only note that the failed version is still to be listed, except
// for snapshot.restored/. It goes once the version is on the list.
void UpdateApplier::listFailureOnRecord() {
    failureUnlisted_ = false;
    if (!fs_.exists(snapshotRestored())) return;
    const Result<std::string> version = fs_.readFile(snapshotRestored() + "/" + kTrialFile);
    if (!version || !isValidVersion(version.value())) return;
    failureUnlisted_ = !markBad(version.value());
    if (failureUnlisted_) log(eventLine(event::BadVersionsFailed) + " version=" + version.value());
}

// The journal of that trial, as far as the folders can tell. At least one start was made: the swap ends with it.
Journal UpdateApplier::journalFromFolders(const std::string& current) {
    Journal j;
    j.phase = Phase::Trial;
    j.version = current;
    if (const Result<std::string> old = treeVersion(appOld())) j.previous = old.value();
    j.attempts = 1;
    if (failedAlready(current)) {
        j.phase = Phase::Rollback;
        j.reason = failedVersion_ == current ? failedReason_ : kErrTrialUnrecorded;
        j.restored = !snapshotIsOf(snapshot(), current);
    }
    return j;
}

// app/ cannot say which version it is, so it may also be a fresh install and app.old/ what its installer could not delete. Reads the whole
// tree, once. An error while reading proves nothing against it.
bool UpdateApplier::oldTreeIsComplete() {
    if (oldTreeChecked_ == OldTree::NotChecked) {
        const bool listed = fs_.exists(appOld() + "/" + kTreeFile);
        const Result<TreeManifest> m = readTree(appOld());
        const Status whole = m ? verifyTree(appOld(), m.value()) : Status(m.error());
        const bool damaged = !listed || (!whole && (whole.error().code == kErrHashMismatch || whole.error().code == kErrMalformed));
        oldTreeChecked_ = damaged ? OldTree::Damaged : OldTree::Complete;
        log(eventLine(event::OldTreeChecked) + " complete=" + (damaged ? "0" : "1"));
    }
    return oldTreeChecked_ == OldTree::Complete;
}

bool UpdateApplier::mustStartOldTree() {
    if (!fs_.exists(appOld())) return false;
    if (!fs_.exists(app())) return true;
    // app/ is there, but is it a version that failed, or one whose trial cannot be recorded? Only then is app.old/ the right one, and only
    // then is it known to be complete.
    const Result<std::string> current = treeVersion(app());
    if (current) oldTreeChecked_ = OldTree::NotChecked;
    if (!failedVersion_.empty()) return !current || current.value() == failedVersion_ || current.value() == kUnknown;
    auto appIs = [&](const std::string& v) { return current ? current.value() == v || current.value() == kUnknown : oldTreeIsComplete(); };
    const Result<std::string> text = fs_.readFile(journalPath());
    const Result<Journal> j = text ? parseJournal(text.value()) : Result<Journal>(text.error());
    if (!j) return trialMayBeOpen(current);  // missing, damaged or unreadable
    const std::string& version = j.value().version;
    switch (j.value().phase) {
    case Phase::Build: return false;
    case Phase::Swap: return !fs_.exists(appNew()) && appIs(version);  // swapped in, but its first trial could not be recorded
    case Phase::Trial: return appIs(version) && !confirmedAlready(j.value());
    case Phase::Rollback: return appIs(version);
    }
    return false;
}

// Does a trial or rollback journal speak of another install than the one at app/? Then it outlived a reinstall (the installer could not
// delete update/), and rolling "back" would replace the fresh install by whatever is in app.old/, and its settings by the old snapshot.
Result<bool> UpdateApplier::foreignJournal(const Journal& j) {
    if (!fs_.exists(app())) return false;
    const Result<std::string> current = treeVersion(app());
    if (!current) return current.error();
    if (current.value() == j.version || current.value() == kUnknown) return false;
    if (j.phase != Phase::Rollback) return true;
    // The one other tree a rollback can meet is the previous version it has just put back itself: then app.old/ is gone, and the settings
    // are back, because that comes first. Anything else was installed.
    return !(current.value() == j.previous && j.restored && !fs_.exists(appOld()));
}

// last-result.txt already says this very version was confirmed: a staging/ for it is what is left of that update, not a new request.
bool UpdateApplier::alreadyConfirmed(const std::string& version) {
    Result<std::string> text = fs_.readFile(lastResultPath());
    if (!text) return false;
    Result<LastResult> r = parseLastResult(text.value());
    return r && r.value().result == "confirmed" && r.value().version == version;
}

// `goes`: how many failed goes at this version it stands for, for the app's back-off; 0 = a refusal that says nothing about the next try.
Result<LaunchMode> UpdateApplier::reject(const std::string& version, const std::string& reason, int goes, const std::string& result) {
    log(eventLine(event::UpdateRejected) + " version=" + version + " result=" + result + " reason=" + reason);
    cleanLeftovers();  // first: on a full disk this frees the room last-result.txt needs
    disarm();
    if (Status s = fs_.removeTree(staging()); !s) return s.error();
    LastResult notice{result, version, reason};
    if (goes > 0) {
        const Result<LastResult> before = lastDiscard();
        notice.count = goes + (before && before.value().version == version ? before.value().count : 0);
        if (Status s = fs_.writeFileAtomic(discardsPath(), serializeLastResult(notice)); !s) log(eventLine(event::DiscardsFailed) + " code=" + s.error().code);
    }
    if (Status s = fs_.writeFileAtomic(lastResultPath(), serializeLastResult(notice)); !s) return s.error();
    if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
    return LaunchMode::Normal;
}

// The last discarded package, with how many of this version there were in a row. The launcher's own copy: the app deletes last-result.txt.
Result<LastResult> UpdateApplier::lastDiscard() {
    Result<std::string> text = fs_.readFile(discardsPath());
    if (!text) return text.error();
    return parseLastResult(text.value());
}

// The series is over: the version was healthy, or (`next`) another one is being applied. Best effort, it only counts for the app's back-off.
void UpdateApplier::endDiscards(const std::string& next) {
    if (!fs_.exists(discardsPath())) return;
    const Result<LastResult> last = lastDiscard();
    if (last && last.value().version == next) return;
    if (Status s = fs_.removeTree(discardsPath()); !s) log(eventLine(event::CleanupFailed) + " path=" + discardsPath());
}

// The installed files are not the ones the delta was made for: this package cannot be used here, but the version is fine. The app takes the
// full package instead, which replaces the damaged files as well.
Result<LaunchMode> UpdateApplier::rejectBase(const std::string& version) { return reject(version, kErrBaseMismatch, 0, "base-mismatch"); }

Result<LaunchMode> UpdateApplier::prepareLaunch() {
    onlyRecordsLeft_ = false;
    if (fs_.exists(journalPath())) {
        Result<std::string> text = fs_.readFile(journalPath());
        if (!text) return text.error();
        Result<Journal> j = parseJournal(text.value());
        if (!j) {
            log(eventLine(event::JournalUnreadable) + " action=repair");
            listFailureOnRecord();
            if (fs_.exists(app())) {
                const Result<std::string> current = treeVersion(app());
                if (trialMayBeOpen(current)) return resumeWithoutJournal(current);
            }
            return repairWithoutJournal();
        }
        const Phase phase = j.value().phase;
        if (phase == Phase::Trial || phase == Phase::Rollback) {
            const Result<bool> foreign = foreignJournal(j.value());
            if (!foreign) return foreign.error();  // nothing is touched before it is known whose journal this is
            if (foreign.value()) {
                log(eventLine(event::JournalForeign) + " phase=" + phaseName(phase) + " version=" + j.value().version);
                listFailureOnRecord();
                return repairWithoutJournal();
            }
        }
        switch (phase) {
        case Phase::Build: return runBuild(j.value());
        case Phase::Swap: return runSwap(j.value(), false);
        case Phase::Trial: {
            const std::string& version = j.value().version;
            if (confirmedAlready(j.value())) return finishConfirm(j.value());
            // It was seen to fail, but that could not be written into the journal: go on with the rollback instead of trying it again.
            if (failedAlready(version)) {
                if (Status s = rollback(failedVersion_ == version ? failedReason_ : kErrTrialUnrecorded); !s) return s.error();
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
    listFailureOnRecord();
    if (!fs_.exists(app())) return repairWithoutJournal();
    if (fs_.exists(snapshot()) || fs_.exists(snapshotReturned()) || fs_.exists(snapshotRestored())) {  // no update is open: there should be none
        const Result<std::string> current = treeVersion(app());
        if (trialMayBeOpen(current)) return resumeWithoutJournal(current);
    }
    cleanLeftovers();
    if (fs_.exists(staging() + "/staging.txt")) {
        Journal j;
        j.phase = Phase::Build;
        j.version = "unknown";  // replaced in runBuild once staging.txt is parsed
        return runBuild(j);
    }
    if (fs_.exists(staging()))  // a staging folder without its descriptor is not an update: drop it
        if (Status s = fs_.removeTree(staging()); !s) log(eventLine(event::CleanupFailed) + " path=" + staging());
    disarm();
    return LaunchMode::Normal;
}

// The journal was lost during a trial or a rollback. Both go on as if it were there: a healthy version loses nothing but another start, and one
// that crashes is rolled back instead of being started again and again beside a complete app.old/.
Result<LaunchMode> UpdateApplier::resumeWithoutJournal(const Result<std::string>& current) {
    if (!current) return current.error();
    const Journal j = journalFromFolders(current.value());
    log(eventLine(event::JournalLost) + " action=resume phase=" + phaseName(j.phase) + " version=" + j.version);
    if (j.phase == Phase::Trial) return runTrialStart(j);
    if (Status s = writeJournal(j); !s) return s.error();
    if (Status s = runRollback(j); !s) return s.error();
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

// Where the bytes of `e` come from: staging/files/ (the package's own content) or app/ (a delta leaves unchanged files out). The error says
// what went wrong: kErrHashMismatch a staged file is not what it was when the app checked and staged it, kErrIncomplete a full package lost one
// since (both the disk's fault, not the package's), kErrBaseMismatch the installed files do not fit, anything else says nothing about them.
Status UpdateApplier::findSource(const TreeManifest& m, const ManifestEntry& e, std::string* source) {
    const std::string staged = staging() + "/files/" + e.path;
    Status readable = Status::success();
    bool stagedIsWrong = false;
    for (const std::string& candidate : {staged, app() + "/" + e.path}) {
        if (!fs_.exists(candidate) || fs_.isDirectory(candidate)) continue;
        unsigned long long size = 0;
        Result<std::string> h = fs_.sha512File(candidate, &size);
        if (!h) {
            readable = h.error();
        } else if (size == e.size && h.value() == e.sha512) {
            *source = candidate;
            return Status::success();
        } else if (candidate == staged) {
            stagedIsWrong = true;
        }
    }
    if (!readable) return readable;  // nobody knows what is in it: a failed attempt, not a bad package
    // staging.txt does not say which files a delta left out. One that is neither in staging/ nor right in app/ is taken for such a file.
    if (stagedIsWrong) return Status::failure(kErrHashMismatch, e.path);
    return Status::failure(m.base.empty() ? kErrIncomplete : kErrBaseMismatch, e.path);
}

// For a delta that failed three times: can every file it left out still be had from app/?
bool UpdateApplier::baseIsUsable(const TreeManifest& m) {
    std::string source;
    for (const ManifestEntry& e : m.files)
        if (!fs_.exists(staging() + "/files/" + e.path) && !findSource(m, e, &source)) return false;
    return true;
}

Status UpdateApplier::buildNewTree(const TreeManifest& m) {
    if (Status s = fs_.removeTree(appNew()); !s) return s;
    if (Status s = fs_.makeDirectories(appNew()); !s) return s;
    for (const ManifestEntry& e : m.files) {
        std::string source;
        if (Status s = findSource(m, e, &source); !s) return s;
        const std::string target = appNew() + "/" + e.path;
        if (Status s = fs_.makeDirectories(parentOf(target)); !s) return s;
        if (Status s = fs_.copyFile(source, target); !s) return s;
    }
    // Every source was right, so a difference here is damage done to the copy (bad sector, antivirus): never the package's fault.
    if (Status s = verifyTree(appNew(), m); !s) return Status::failure(kErrBuildIo, s.error().message);
    TreeManifest tree = m;
    tree.base.clear();
    if (Status s = fs_.writeFileAtomic(appNew() + "/" + kTreeFile, serializeTree(tree)); !s) return s;
    return takeSnapshot(m.version);
}

// The attempt ended with an ordinary error. Saying so in the journal is what tells it from a power cut at the next start of the launcher.
// Best effort: unsaid, it passes for a cut then, which is not counted against the version but ends in the app's back-off just the same.
Error UpdateApplier::buildFailed(Journal j, const Error& error) {
    log(eventLine(event::BuildFailed) + " version=" + j.version + " attempts=" + std::to_string(j.attempts) + " detail=" + error.message);
    (void)fs_.removeTree(appNew());  // first: on a full disk this frees the room the journal needs
    j.reason = kErrBuildIo;
    (void)writeJournal(j);
    return error;
}

// An earlier launcher began this build and neither finished it nor saw it fail: the power was cut (or the launcher was ended). Not the
// package's fault, so it is not counted towards "bad"; but the arming is used up, so there is one dark build per arming at most. Best effort
// throughout: the app must start now, and whatever could not be written is found and written by the next start.
LaunchMode UpdateApplier::buildWasCut(Journal j) {
    j.interrupted += 1;
    j.attempts = std::max(0, j.attempts - 1);
    j.reason = kBuildInterrupted;
    const std::string notice = serializeLastResult({"postponed", j.version, kBuildInterrupted, j.interrupted});
    if (Status s = fs_.writeFileAtomic(lastResultPath(), notice); !s) log(eventLine(event::LastResultFailed) + " code=" + s.error().code);
    (void)writeJournal(j);
    return postpone(j.version, kBuildInterrupted);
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
    if (!parsed) return reject(j.version, kErrMalformed, 1);
    const TreeManifest& m = parsed.value();
    if (!fs_.exists(app())) return Error{kErrNoRollbackSource, "app/ missing in build phase"};
    cleanLeftovers();  // of a build that was cut or failed; it starts over
    if (j.version != m.version) {  // the app staged another version since: it gets its own attempts
        j = Journal();
        j.version = m.version;
    }
    // Looked at before the marker: after a power cut the marker is no longer valid, whatever it says.
    if (!j.marker.empty() && j.reason == "-" && j.marker != buildMarker_) return buildWasCut(j);
    std::string marker;
    const bool armed = armedFor(m.version, &marker);
    const bool sameArming = armed && marker == j.marker;
    if (sameArming && j.reason == kBuildInterrupted) return postpone(m.version, kBuildInterrupted);  // its marker could not be deleted
    Result<std::vector<std::string>> bad = readBadVersions();
    if (!bad) return postpone(m.version, "bad_versions_unreadable");
    // Three armings were spent. While the third is still valid it gets its quick retries like the first two.
    if (j.attempts >= kMaxBuildAttempts && !sameArming) {
        if (!m.base.empty() && !baseIsUsable(m)) return rejectBase(m.version);
        return reject(m.version, kErrBuildIo, j.attempts);
    }
    if (std::find(bad.value().begin(), bad.value().end(), m.version) != bad.value().end()) return reject(m.version, kErrBadVersion);
    const Result<std::string> current = treeVersion(app());
    if (!current) {  // is the update newer? Nobody knows now: tried again while it is armed, left alone otherwise
        if (armed) return current.error();
        return postpone(m.version, "app_tree_unreadable");
    }
    if (current.value() == m.version) {
        if (!alreadyConfirmed(m.version)) return reject(m.version, kErrSameVersion);
        if (Status s = fs_.removeTree(staging()); !s) return s.error();
        if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
        disarm();
        return LaunchMode::Normal;
    }
    if (!isNewerVersion(m.version, current.value())) return reject(m.version, kErrNotNewer);

    // Everything above only throws a useless staging/ away. From here on the wall stays dark for a while: only with the app's permission.
    // Without it the update stays staged (with the attempts counted so far) until the app arms it.
    if (!armed) return postpone(m.version, "not_armed");
    if (!roomToBuild(m)) return postpone(m.version, "disk_space");

    // An attempt is one arming by the app, not one try of the launcher: the quick retries after an error (Supervisor) belong to the same
    // quiet moment and usually fail for the same passing reason.
    if (!sameArming) j.attempts += 1;
    j.marker = marker;
    j.phase = Phase::Build;
    j.version = m.version;
    j.previous = current.value();
    j.reason = "-";  // until it ends
    buildMarker_ = marker;
    if (Status s = writeJournal(j); !s) return s.error();
    endDiscards(m.version);

    if (Status s = buildNewTree(m); !s) {
        if (s.error().code == kErrBaseMismatch) return rejectBase(m.version);
        // The package was right when it was staged: the app stages it again.
        for (const char* damaged : {kErrHashMismatch, kErrIncomplete})
            if (s.error().code == damaged) return reject(m.version, damaged, 1);
        return buildFailed(j, s.error());
    }
    Journal swap = j;
    swap.phase = Phase::Swap;
    swap.attempts = 1;
    swap.marker.clear();
    swap.interrupted = 0;
    if (Status s = writeJournal(swap); !s) return buildFailed(j, s.error());
    return runSwap(swap, true);
}

Result<LaunchMode> UpdateApplier::runSwap(Journal j, bool appNewJustVerified) {
    if (!appNewJustVerified && onlyOldTreeLeft()) {
        // A cut (or a blocked rename) between the two renames. Undo the first one: that always gives a startable app/, and whether the
        // swap may go on now is decided below like for any other start.
        if (Status s = fs_.rename(appOld(), app()); !s) return s.error();
        if (!fs_.exists(appNew())) return reject(j.version, kErrBuildIo, 1);  // something outside the launcher deleted app.new/
    }
    if (fs_.exists(appNew())) {
        if (!appNewJustVerified && fs_.exists(app())) {
            // An earlier swap did not get through. Bounded, and the old version may have run since then, so the snapshot must be taken
            // again: a rollback restores the data as it was right before the new version ran.
            const Result<std::string> current = treeVersion(app());
            if (!current) {
                std::string marker;
                if (armedFor(j.version, &marker)) return current.error();
                return postpone(j.version, "app_tree_unreadable");
            }
            if (!isNewerVersion(j.version, current.value())) return reject(j.version, kErrNotNewer);
            if (j.attempts >= kMaxSwapAttempts) return reject(j.version, kErrBuildIo, 1);
            if (stagedVersion() != j.version) {
                // The app withdrew the update or staged another one meanwhile: app.new/ is obsolete, start over with what is there.
                log(eventLine(event::SwapObsolete) + " version=" + j.version);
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
            if (Status s = takeSnapshot(j.version); !s) return s.error();
        }
        bool valid = appNewJustVerified;
        if (!valid) {
            Result<TreeManifest> m = readTree(appNew());
            valid = m && m.value().version == j.version && verifyTree(appNew(), m.value());
        }
        if (!valid) {
            // app.new/ did not survive (torn by a cut after it was verified): one failed attempt, build again.
            log(eventLine(event::SwapAppNewInvalid) + " action=rebuild");
            if (Status s = fs_.removeTree(appNew()); !s) return s.error();
            j.phase = Phase::Build;
            j.attempts = 1;
            j.reason = kErrBuildIo;
            if (Status s = writeJournal(j); !s) return s.error();
            return runBuild(j);
        }
        if (fs_.exists(app())) {
            // app/ is complete here, so app.old/ (the version before it) may go; a partly deleted app.old/ is never used again.
            if (Status s = fs_.removeTree(appOld()); !s) return s.error();
            if (Status s = fs_.rename(app(), appOld()); !s) return s.error();
        }
        if (Status s = fs_.rename(appNew(), app()); !s) {
            log(eventLine(event::SwapRenameFailed) + " action=undo");
            if (!fs_.exists(app()) && fs_.exists(appOld())) (void)fs_.rename(appOld(), app());
            return s.error();
        }
    } else if (!fs_.exists(app())) {
        return Error{kErrNoRollbackSource, "no tree in swap phase"};
    } else {
        // Both renames were done and then the power was cut - or the installer was here, or something else deleted app.new/.
        const Result<std::string> current = treeVersion(app());
        if (!current) return current.error();
        if (current.value() != j.version && current.value() != kUnknown) {
            log(eventLine(event::JournalForeign) + " phase=swap version=" + j.version + " app=" + current.value());
            return repairWithoutJournal();
        }
    }
    j.phase = Phase::Trial;
    j.attempts = 0;
    Result<LaunchMode> started = runTrialStart(j);
    if (!started) undoSwap();
    return started;
}

// The first trial start could not be recorded, so it does not happen (runTrialStart()). Nothing ran since the swap: back to the state before
// the renames, which the journal still describes, and the old version runs from app/ as usual. If a rename fails, mustStartOldTree().
void UpdateApplier::undoSwap() {
    if (!fs_.exists(appOld()) || !fs_.exists(app())) return;
    log(eventLine(event::SwapUndone));
    if (fs_.rename(app(), appNew())) (void)fs_.rename(appOld(), app());
}

// The new version is never started unless this start is on disk first. If it ran unrecorded and then crashed or took the PC down, the next
// launcher could not know, and would start it again and again on a dark wall while app.old/ is complete. Not starting it costs a healthy
// version nothing but time: it is not marked bad, and its trial goes on at the first start at which the journal can be written.
Result<LaunchMode> UpdateApplier::runTrialStart(Journal j) {
    if (j.attempts >= kMaxTrialStarts) {
        if (Status s = rollback("trial.attempts"); !s) return s.error();
        return LaunchMode::Normal;
    }
    // The old version ran since the last try (giveOldTreeItsData()): a rollback must bring back what the operator saved then.
    if (dataBackFor_ == j.version || !fs_.isDirectory(snapshot()))
        if (Status s = takeSnapshot(j.version); !s) return s.error();
    j.attempts += 1;
    if (Status s = writeJournal(j); !s) return s.error();
    trial_ = j;
    disarm();  // used up
    // The swap is done, so staging/ is used up. Dropped here, while the app is not running: once it runs, staging/ belongs to it.
    if (fs_.exists(staging()))
        if (Status s = fs_.removeTree(staging()); !s) log(eventLine(event::CleanupFailed) + " path=" + staging());
    return LaunchMode::Trial;
}

Status UpdateApplier::copySnapshotBack() {
    Result<std::vector<std::string>> files = fs_.listFiles(snapshot(), false);
    if (!files) return files.error();
    if (!files.value().empty())
        if (Status s = fs_.makeDirectories(dataDir_); !s) return s;
    for (const std::string& f : files.value())
        if (f != kTrialFile)
            if (Status s = fs_.copyFileReplace(snapshot() + "/" + f, dataDir_ + "/" + f); !s) return s;
    return Status::success();
}

void UpdateApplier::giveOldTreeItsData() {
    // app.new/ is there: the swap never got through, so the new version did not run, and the old one may have run and saved since the snapshot.
    if (!fs_.isDirectory(snapshot()) || fs_.exists(appNew())) return;
    Result<std::string> text = fs_.readFile(journalPath());
    Result<Journal> j = text ? parseJournal(text.value()) : Result<Journal>(text.error());
    // Only a trial that is neither lost nor won, or a rollback that did not get as far as the data. No usable journal:
    // mustStartOldTree() took the folders for an open trial, and so does this.
    const bool swappedOnly = j && j.value().phase == Phase::Swap && !fs_.exists(appNew());  // its trial has not begun: nothing to undo
    const bool lost = j && j.value().phase == Phase::Rollback && !j.value().restored;
    if (j && j.value().phase != Phase::Trial && !swappedOnly && !lost) return;
    std::string version = j ? j.value().version : trial_.version;
    if (version.empty())
        if (const Result<std::string> current = treeVersion(app())) version = current.value();
    if (version.empty()) version = kUnknown;  // never "": that is what failedVersion_ says when nothing failed
    if (dataBackFor_ == version) return;
    if (Status s = swappedOnly ? Status::success() : copySnapshotBack(); !s) {
        log(eventLine(event::RestoreFailed) + " code=" + s.error().code);
        return;
    }
    dataBackFor_ = version;
    // For a launcher that starts later: no snapshot/ means take a new one before the trial goes on (what the old version saves from now on).
    const std::string done = lost || failedAlready(dataBackFor_) ? snapshotRestored() : snapshotReturned();
    (void)renameSnapshot(done);
}

// The trial that confirm() and rollback() speak of. The journal says it; if its text is of no use just now, this launcher remembers.
Result<Journal> UpdateApplier::openTrial() {
    Result<std::string> text = fs_.readFile(journalPath());
    Result<Journal> j = text ? parseJournal(text.value()) : Result<Journal>(text.error());
    if (!j && trial_.phase == Phase::Trial) return trial_;
    return j;
}

Status UpdateApplier::confirm() {
    Result<Journal> j = openTrial();
    if (!j || j.value().phase != Phase::Trial) return Status::failure(kErrJournal, "confirm outside a trial");
    const std::string version = j.value().version;
    if (confirmedVersion_ != version) {  // else: called again because the journal could not be deleted
        log(eventLine(event::UpdateConfirmed) + " version=" + version);
        // last-result.txt is only a notice. If it cannot be written even at the second try (full disk) the confirmation goes on: a healthy
        // version must not be tried again, and in the end rolled back, over a notice.
        const std::string notice = serializeLastResult({"confirmed", version, "-"});
        if (!fs_.writeFileAtomic(lastResultPath(), notice))
            if (Status s = fs_.writeFileAtomic(lastResultPath(), notice); !s) log(eventLine(event::LastResultFailed) + " code=" + s.error().code);
    }
    return closeConfirmed(j.value());
}

// Is snapshot/ called snapshot.confirmed/, now if not before?
bool UpdateApplier::snapshotSaysConfirmed(const std::string& version) {
    if (snapshotIsOf(snapshotConfirmed(), version)) return true;
    return snapshotIsOf(snapshot(), version) && renameSnapshot(snapshotConfirmed());
}

// The version of `trial` is known to be healthy: that is put on disk, the commit point, and then everything that is left of the trial goes. Two
// ways to say it: snapshot/ gets another name (one atomic step that needs no room), or the journal says it. Until then a cut means another
// trial, which may need the snapshot. The journal goes last: without it, a snapshot that cannot be deleted would look like an open trial
// (trialMayBeOpen()) at every later start, unless it is called snapshot.confirmed/.
Status UpdateApplier::closeConfirmed(Journal trial) {
    confirmedVersion_ = trial.version;
    if (!snapshotSaysConfirmed(trial.version)) {
        if (trial.reason != kConfirmed) {
            trial.reason = kConfirmed;
            // Neither way works: a deleted journal is the best there is. The snapshot usually goes with it, and if not, the trial is repeated.
            if (!writeJournal(trial))
                if (Status s = fs_.removeTree(journalPath()); !s) return s;
        }
        for (const std::string& p : {snapshot(), snapshotReturned()})
            if (fs_.exists(p))
                if (Status s = fs_.removeTree(p); !s) return s;
    }
    if (Status s = fs_.removeTree(journalPath()); !s) return s;
    confirmedVersion_.clear();
    trial_ = Journal();
    endDiscards("");
    cleanLeftovers();
    return Status::success();
}

// The version was confirmed, but its journal is still there. It runs as any other version; a journal that still cannot be deleted only
// keeps the next update waiting.
Result<LaunchMode> UpdateApplier::finishConfirm(const Journal& trial) {
    if (Status s = closeConfirmed(trial); !s) {
        log(eventLine(event::ConfirmUnfinished) + " version=" + trial.version + " code=" + s.error().code);
        disarm();
        return LaunchMode::Normal;
    }
    return prepareLaunch();  // now without a journal
}

// Once the failure is on disk, nothing starts this version again. The journal is the place for it. If it cannot be written, two others can
// say it, each of them alone: bad-versions.txt names the version, or snapshot/ is called snapshot.restored/ (a rename needs no free room).
Status UpdateApplier::rollback(const std::string& reason) {
    Result<Journal> j = openTrial();
    if (!j) return j.error();
    Journal r = j.value();
    if (r.phase != Phase::Rollback) {
        r.phase = Phase::Rollback;
        r.reason = reason;
        if (Status s = writeJournal(r); !s) {
            failedVersion_ = r.version;
            failedReason_ = reason;
            (void)markBad(r.version);
            (void)restoreSnapshot(&r);  // the old version is going to run from app.old/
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
    if (dataBackFor_ != j->version && fs_.isDirectory(snapshot())) {
        if (Status s = copySnapshotBack(); !s) return s;
        dataBackFor_ = j->version;
    }
    j->restored = true;
    Status recorded = writeJournal(*j);
    // Said a second time, in one atomic step, for the day the journal cannot be written or is damaged: no snapshot/, nothing to restore. The
    // rollback still waits for its record, because the renames that follow rely on it (foreignJournal()).
    if (fs_.isDirectory(snapshot())) (void)renameSnapshot(snapshotRestored());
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
    log(eventLine(event::UpdateRollback) + " version=" + j.version + " reason=" + j.reason);
    if (!fs_.exists(appOld())) {
        const Result<std::string> current = treeVersion(app());
        if (!fs_.exists(app()) || (current && current.value() == j.version)) j.reason = kErrNoRollbackSource;
    }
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
    const Status trees = putOldTreeBack();
    note(trees);
    if (result) result = fs_.removeTree(journalPath());
    onlyRecordsLeft_ = trees.ok() && !result;
    if (!result) return result;
    failedVersion_.clear();
    trial_ = Journal();
    cleanLeftovers();
    disarm();
    return Status::success();
}

}  // namespace mithnah::launcher
