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
Status UpdateApplier::cleanLeftovers() {
    for (const std::string& p : {appNew(), appFailed(), snapshotTmp(), snapshot()})
        if (fs_.exists(p))
            if (Status s = fs_.removeTree(p); !s) return s;
    return Status::success();
}

Result<LaunchMode> UpdateApplier::reject(const std::string& version, const std::string& reason) {
    log("event=update.rejected version=" + version + " reason=" + reason);
    for (const std::string& p : {appNew(), snapshotTmp(), snapshot(), staging()})
        if (Status s = fs_.removeTree(p); !s) return s.error();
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
    if (Status s = cleanLeftovers(); !s) return s.error();
    if (fs_.exists(staging() + "/staging.txt")) {
        Journal j;
        j.phase = Phase::Build;
        j.version = "unknown";  // replaced in runBuild once staging.txt is parsed
        return runBuild(j);
    }
    if (fs_.exists(staging())) {  // a staging folder without its descriptor is not an update: drop it
        if (Status s = fs_.removeTree(staging()); !s) return s.error();
    }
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
    if (Status s = cleanLeftovers(); !s) return s.error();
    return LaunchMode::Normal;
}

Result<LaunchMode> UpdateApplier::runBuild(Journal j) {
    Result<std::string> text = fs_.readFile(staging() + "/staging.txt");
    if (!text) {
        if (!fs_.exists(staging() + "/staging.txt")) {  // staging gone (a cut inside reject): nothing to apply
            if (Status s = fs_.removeTree(journalPath()); !s) return s.error();
            if (Status s = cleanLeftovers(); !s) return s.error();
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
    if (current == m.version) return reject(m.version, kErrSameVersion);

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
    j.attempts = 0;
    if (Status s = writeJournal(j); !s) return s.error();
    return runSwap(j, true);
}

Result<LaunchMode> UpdateApplier::runSwap(Journal j, bool appNewJustVerified) {
    if (fs_.exists(appNew())) {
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
    return LaunchMode::Trial;
}

Status UpdateApplier::confirm() {
    Result<std::string> text = fs_.readFile(journalPath());
    if (!text) return text.error();
    Result<Journal> j = parseJournal(text.value());
    if (!j || j.value().phase != Phase::Trial) return Status::failure(kErrJournal, "confirm outside a trial");
    log("event=update.confirmed version=" + j.value().version);
    if (Status s = fs_.removeTree(staging()); !s) return s;
    if (Status s = fs_.removeTree(snapshot()); !s) return s;
    if (Status s = fs_.writeFileAtomic(lastResultPath(), serializeLastResult({"confirmed", j.value().version, "-"})); !s) return s;
    return fs_.removeTree(journalPath());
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

// Every step is idempotent, so a cut anywhere just runs them all again.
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
    if (Status s = fs_.removeTree(snapshot()); !s) return s;
    if (Status s = fs_.removeTree(appFailed()); !s) return s;
    return fs_.removeTree(journalPath());
}

}  // namespace mithnah::launcher
