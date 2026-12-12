#include "launcher/core/update_applier.h"

#include <algorithm>
#include <set>
#include <utility>

namespace mithnah::launcher {

namespace {
constexpr const char kTreeFile[] = ".mithnah-tree";
}  // namespace

UpdateApplier::UpdateApplier(FileSystem& fs, std::string root, std::string dataDir, std::function<void(const std::string&)> log)
    : fs_(fs), root_(std::move(root)), dataDir_(std::move(dataDir)), log_(std::move(log)) {}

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
    if (Status s = fs_.removeTree(staging()); !s) return s.error();
    if (Status s = fs_.writeFileAtomic(lastResultPath(), serializeLastResult({"rejected", version, reason})); !s) return s.error();
    if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
    return LaunchMode::Normal;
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
        switch (j.value().phase) {
        case Phase::Build: return runBuild(j.value());
        case Phase::Swap: return runSwap(j.value(), false);
        case Phase::Trial: return runTrialStart(j.value());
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
    return LaunchMode::Normal;
}

Result<LaunchMode> UpdateApplier::runBuild(Journal j) {
    Result<std::string> text = fs_.readFile(staging() + "/staging.txt");
    if (!text) {
        if (!fs_.exists(staging() + "/staging.txt")) {  // staging gone (a cut inside reject): nothing to apply
            if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
            cleanLeftovers();
            return LaunchMode::Normal;
        }
        return text.error();
    }
    Result<TreeManifest> parsed = parseManifest(text.value(), ManifestKind::Staging);
    if (!parsed) return reject(j.version, kErrMalformed);
    const TreeManifest& m = parsed.value();
    if (!fs_.exists(app())) return Error{kErrNoRollbackSource, "app/ missing in build phase"};
    const std::string current = treeVersion(app());
    {
        Result<std::string> bad = fs_.readFile(badVersionsPath());
        const std::vector<std::string> list = bad ? parseBadVersions(bad.value()) : std::vector<std::string>();
        if (std::find(list.begin(), list.end(), m.version) != list.end()) return reject(m.version, kErrBadVersion);
    }
    if (current == m.version) {
        if (!alreadyConfirmed(m.version)) return reject(m.version, kErrSameVersion);
        if (Status s = fs_.removeTree(staging()); !s) return s.error();
        if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
        return LaunchMode::Normal;
    }

    j.phase = Phase::Build;
    j.version = m.version;
    j.previous = current;
    j.attempts += 1;
    j.reason = "-";
    if (j.attempts > kMaxBuildAttempts) return reject(m.version, kErrBuildIo);
    if (Status s = writeJournal(j); !s) return s.error();

    if (Status s = fs_.removeTree(appNew()); !s) return s.error();
    if (Status s = fs_.makeDirectories(appNew()); !s) return s.error();
    for (const ManifestEntry& e : m.files) {
        std::string source;
        for (const std::string& candidate : {staging() + "/files/" + e.path, app() + "/" + e.path}) {
            if (!fs_.exists(candidate) || fs_.isDirectory(candidate)) continue;
            unsigned long long size = 0;
            Result<std::string> h = fs_.sha512File(candidate, &size);
            if (h && size == e.size && h.value() == e.sha512) {
                source = candidate;
                break;
            }
        }
        if (source.empty()) return reject(m.version, kErrHashMismatch);
        const std::string target = appNew() + "/" + e.path;
        if (Status s = fs_.makeDirectories(parentOf(target)); !s) return s.error();
        if (Status s = fs_.copyFile(source, target); !s) return s.error();
    }
    if (Status s = verifyTree(appNew(), m); !s) return Error{kErrBuildIo, s.error().message};
    TreeManifest tree = m;
    tree.base.clear();
    if (Status s = fs_.writeFileAtomic(appNew() + "/" + kTreeFile, serializeTree(tree)); !s) return s.error();
    if (Status s = takeSnapshot(); !s) return s.error();

    j.phase = Phase::Swap;
    j.attempts = 1;
    if (Status s = writeJournal(j); !s) return s.error();
    return runSwap(j, true);
}

Result<LaunchMode> UpdateApplier::runSwap(Journal j, bool appNewJustVerified) {
    if (fs_.exists(appNew())) {
        if (!appNewJustVerified && fs_.exists(app())) {
            // An earlier swap did not get past its first rename (blocked, or a cut). Bounded, and the old version may have run since
            // then, so the snapshot must be taken again: a rollback restores the data as it was right before the new version ran.
            if (j.attempts >= kMaxSwapAttempts) return reject(j.version, kErrBuildIo);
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
            if (!fs_.exists(app()) && fs_.exists(appOld()))
                if (Status s = fs_.rename(appOld(), app()); !s) return s.error();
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
        // Neither app.new/ nor app/: only possible if something outside the launcher deleted trees. Take back app.old/.
        if (!fs_.exists(appOld())) return Error{kErrNoRollbackSource, "no tree in swap phase"};
        if (Status s = fs_.rename(appOld(), app()); !s) return s.error();
        return reject(j.version, kErrBuildIo);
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
        if (Status s = writeJournal(r); !s) return s;
    }
    return runRollback(r);
}

// Every step is idempotent or marks itself done, so a cut anywhere just runs them all again.
Status UpdateApplier::runRollback(Journal j) {
    log("event=update.rollback version=" + j.version + " reason=" + j.reason);
    if (fs_.exists(appOld())) {
        if (fs_.exists(app())) {
            if (Status s = fs_.removeTree(appFailed()); !s) return s;
            if (Status s = fs_.rename(app(), appFailed()); !s) return s;
        }
        if (Status s = fs_.rename(appOld(), app()); !s) return s;
    } else if (fs_.exists(app())) {
        // app.old/ gone: either the swap back already happened (app/ is the old version) or there never was a source.
        if (treeVersion(app()) == j.version) j.reason = kErrNoRollbackSource;
    } else {
        // Only app.failed/ is left (something outside the launcher removed app.old/): running the failed version beats running nothing.
        if (!fs_.exists(appFailed())) return Status::failure(kErrNoRollbackSource, "no tree to roll back to");
        if (Status s = fs_.rename(appFailed(), app()); !s) return s;
        j.reason = kErrNoRollbackSource;
    }
    if (fs_.isDirectory(snapshot())) {
        Result<std::vector<std::string>> files = fs_.listFiles(snapshot(), false);
        if (!files) return files.error();
        if (!files.value().empty())
            if (Status s = fs_.makeDirectories(dataDir_); !s) return s;
        for (const std::string& f : files.value())
            if (Status s = fs_.copyFileReplace(snapshot() + "/" + f, dataDir_ + "/" + f); !s) return s;
        // Used up, in one atomic step. If a later step is blocked, the old version may run before the rollback is resumed, and a second
        // restore would overwrite what the operator changed meanwhile. snapshot.tmp/ is never read, only cleaned up.
        if (Status s = fs_.removeTree(snapshotTmp()); !s) return s;
        if (Status s = fs_.rename(snapshot(), snapshotTmp()); !s) return s;
    }
    {
        Result<std::string> bad = fs_.readFile(badVersionsPath());
        std::vector<std::string> list = bad ? parseBadVersions(bad.value()) : std::vector<std::string>();
        if (std::find(list.begin(), list.end(), j.version) == list.end()) {
            list.push_back(j.version);
            if (Status s = fs_.writeFileAtomic(badVersionsPath(), serializeBadVersions(list)); !s) return s;
        }
    }
    if (Status s = fs_.removeTree(staging()); !s) return s;
    if (Status s = fs_.writeFileAtomic(lastResultPath(), serializeLastResult({"rolled-back", j.version, j.reason})); !s) return s;
    if (Status s = fs_.removeTree(journalPath()); !s) return s;
    cleanLeftovers();
    return Status::success();
}

}  // namespace mithnah::launcher
