// Fault injection at every step of update apply, confirm and rollback (work order 6A check 1, launcher/README.md section 6).
// For every mutating file-system operation of a whole update (index k) and every fault kind (cut before / cut after / torn / fail once)
// the update runs with that fault, then the launcher "reboots" and recovers. Cuts are also injected a second time, during the recovery.
// The oracle is independent of the launcher code: after EVERY operation, app/ or app.old/ must hold, byte for byte, the files of a
// known version plus its exact tree manifest; at the end the install must have converged to the expected version, data folder and
// markers.
#include <QtTest>

#include <map>
#include <string>
#include <vector>

#include "fake_file_system.h"
#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"
#include "launcher/core/update_applier.h"

using namespace mithnah::launcher;
using test::FakeFileSystem;
using Fault = FakeFileSystem::Fault;

namespace {

const std::string kRoot = "/inst";
const std::string kData = "/data";

struct Version {
    std::string name;
    std::map<std::string, std::string> files;
};

std::string sha(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.finishHex();
}

TreeManifest manifestOf(const Version& v) {
    TreeManifest m;
    m.version = v.name;
    for (const auto& f : v.files) m.files.push_back({sha(f.second), f.second.size(), f.first});
    return m;
}

const Version kV0{"0.9.0", {{"mithnah.exe", "exe-0.9"}, {"lib/a.dll", "a0"}}};
const Version kV1{"1.0.0",
                  {{"mithnah.exe", "exe-1.0-xxxxxxxx"},
                   {"Qt5Core.dll", "qtcore-1-yyyyyyyyyyyy"},
                   {"platforms/qwindows.dll", "plat-1"},
                   {"content/pack.bin", std::string(300, 'p')},
                   {"same.txt", "same"}}};
const Version kV2{"1.1.0",
                  {{"mithnah.exe", "exe-1.1-zzzzzzzzzzzzzz"},
                   {"Qt5Core.dll", "qtcore-1-yyyyyyyyyyyy"},
                   {"platforms/qwindows.dll", "plat-2-wwww"},
                   {"new/deep/file.txt", "new file"},
                   {"same.txt", "same"}}};

void putTree(FakeFileSystem& fs, const std::string& dir, const Version& v) {
    fs.dirs.insert(dir);
    for (const auto& f : v.files) fs.files[dir + "/" + f.first] = f.second;
    fs.files[dir + "/.mithnah-tree"] = serializeTree(manifestOf(v));
}

enum class StagingKind { Full, Delta };

void putStaging(FakeFileSystem& fs, const Version& v, StagingKind kind, const std::string& base = "1.0.0") {
    TreeManifest m = manifestOf(v);
    std::string text = serializeTree(m);
    text.replace(0, std::string("mithnah-tree 1").size(), "mithnah-staging 1");
    if (kind == StagingKind::Delta) {
        const std::size_t afterVersion = text.find('\n', text.find("version ")) + 1;
        text.insert(afterVersion, "base " + base + "\n");
    }
    const std::string st = kRoot + "/update/staging";
    fs.files[st + "/staging.txt"] = text;
    for (const auto& f : v.files) {
        auto old = kV1.files.find(f.first);
        if (kind == StagingKind::Delta && old != kV1.files.end() && old->second == f.second) continue;  // unchanged: not shipped
        fs.files[st + "/files/" + f.first] = f.second;
    }
}

void putInstall(FakeFileSystem& fs, StagingKind kind) {
    putTree(fs, kRoot + "/app", kV1);
    putTree(fs, kRoot + "/app.old", kV0);
    fs.dirs.insert(kRoot + "/update");
    putStaging(fs, kV2, kind);
    fs.files[kData + "/config.json"] = "cfg-original";
    fs.files[kData + "/secrets.json"] = "secrets-original";
    fs.files[kData + "/logs/launcher.log"] = "not snapshotted";
}

// "" if `dir` is not exactly one known version (payload files + its exact tree manifest).
std::string versionAt(const FakeFileSystem& fs, const std::string& dir) {
    std::map<std::string, std::string> have;
    const std::string prefix = dir + "/";
    for (auto it = fs.files.lower_bound(prefix); it != fs.files.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
        have[it->first.substr(prefix.size())] = it->second;
    for (const Version* v : {&kV0, &kV1, &kV2}) {
        std::map<std::string, std::string> want = v->files;
        want[".mithnah-tree"] = serializeTree(manifestOf(*v));
        if (have == want) return v->name;
    }
    return std::string();
}

enum class Outcome { Healthy, FailsTrial };

// One launcher start: recover/apply, then the app either reports healthy or fails its trial (after changing the config, as a
// migrating new version would). Returns false if the process died (power cut).
bool boot(FakeFileSystem& fs, Outcome outcome) {
    UpdateApplier a(fs, kRoot, kData);
    Result<LaunchMode> m = a.prepareLaunch();
    if (fs.dead) return false;
    if (!m) return true;  // e.g. an injected rename failure: app/ is started anyway if present, the next start resumes
    if (m.value() == LaunchMode::Trial) {
        if (outcome == Outcome::Healthy) {
            (void)a.confirm();
        } else {
            fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
            fs.files[kData + "/new-format.json"] = "created by 1.1.0";
            (void)a.rollback("trial.crash");
        }
    }
    return !fs.dead;
}

bool settled(const FakeFileSystem& fs) {
    return !fs.files.count(kRoot + "/update/journal.txt") && !fs.files.count(kRoot + "/update/staging/staging.txt");
}

// Reboots (no faults) until the install has settled. Returns the number of boots.
int recover(FakeFileSystem& fs, Outcome outcome) {
    int boots = 0;
    while (!settled(fs) && boots < 8) {
        fs.revive();
        boot(fs, outcome);
        ++boots;
    }
    return boots;
}

struct Checker {
    std::vector<std::string> failures;
    std::string context;

    void invariant(const FakeFileSystem& fs, const std::string& op) {
        if (versionAt(fs, kRoot + "/app").empty() && versionAt(fs, kRoot + "/app.old").empty())
            note("invariant broken after '" + op + "': neither app/ nor app.old/ is a complete known tree");
    }
    void note(const std::string& what) {
        if (failures.size() < 20) failures.push_back(context + ": " + what);
    }
    void finalState(FakeFileSystem& fs, Outcome outcome) {
        if (!settled(fs)) note("did not settle (journal or staging left)");
        // One more clean start must be a normal start of the expected version.
        fs.revive();
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        if (!m || m.value() != LaunchMode::Normal) note("final start is not a normal start");
        const std::string lastResult = fs.files.count(kRoot + "/update/last-result.txt") ? fs.files[kRoot + "/update/last-result.txt"] : "";
        for (const char* gone : {"/app.new", "/app.failed", "/update/snapshot", "/update/snapshot.tmp", "/update/staging"})
            if (fs.exists(kRoot + gone)) note(std::string("left over: ") + gone);
        if (outcome == Outcome::Healthy) {
            if (versionAt(fs, kRoot + "/app") != "1.1.0") note("app/ is not 1.1.0 after a healthy update");
            if (versionAt(fs, kRoot + "/app.old") != "1.0.0") note("app.old/ is not 1.0.0");
            if (fs.files[kData + "/config.json"] != "cfg-original") note("config changed by a healthy update");
            if (lastResult != serializeLastResult({"confirmed", "1.1.0", "-"})) note("last-result is not confirmed: " + lastResult);
        } else {
            if (versionAt(fs, kRoot + "/app") != "1.0.0") note("app/ is not 1.0.0 after rollback");
            if (fs.files[kData + "/config.json"] != "cfg-original") note("config not restored by rollback");
            if (fs.files[kData + "/secrets.json"] != "secrets-original") note("secrets not restored by rollback");
            const std::vector<std::string> bad = parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]);
            if (bad != std::vector<std::string>{"1.1.0"}) note("bad-versions.txt does not hold exactly 1.1.0");
            if (lastResult.find("result rolled-back\nversion 1.1.0\n") == std::string::npos) note("last-result is not rolled-back");
        }
        if (fs.files[kData + "/logs/launcher.log"] != "not snapshotted") note("data subfolder touched");
    }
};

const char* faultName(Fault f) {
    switch (f) {
    case Fault::CutBefore: return "cut-before";
    case Fault::CutAfter: return "cut-after";
    case Fault::Torn: return "torn";
    case Fault::FailOnce: return "fail-once";
    case Fault::None: return "none";
    }
    return "?";
}

}  // namespace

class TestLauncherFaultInjection : public QObject {
    Q_OBJECT

private slots:
    void cleanRunsConverge_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<int>("outcome");
        QTest::newRow("full/healthy") << int(StagingKind::Full) << int(Outcome::Healthy);
        QTest::newRow("delta/healthy") << int(StagingKind::Delta) << int(Outcome::Healthy);
        QTest::newRow("full/rollback") << int(StagingKind::Full) << int(Outcome::FailsTrial);
        QTest::newRow("delta/rollback") << int(StagingKind::Delta) << int(Outcome::FailsTrial);
    }
    void cleanRunsConverge() {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        Checker c;
        c.context = "clean";
        FakeFileSystem fs;
        putInstall(fs, StagingKind(kind));
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        QVERIFY(boot(fs, Outcome(outcome)));
        c.finalState(fs, Outcome(outcome));
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
        qInfo("clean run: %d mutating file-system operations", fs.ops);
    }

    // One fault at every operation index, every kind; then reboots until settled.
    void singleFaultEverywhere_data() { cleanRunsConverge_data(); }
    void singleFaultEverywhere() {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        Checker c;
        int total = 0;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind(kind));
            boot(probe, Outcome(outcome));
            total = probe.ops;
        }
        int runs = 0;
        for (int k = 0; k <= total; ++k) {
            for (Fault f : {Fault::CutBefore, Fault::CutAfter, Fault::Torn, Fault::FailOnce}) {
                FakeFileSystem fs;
                putInstall(fs, StagingKind(kind));
                fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
                fs.faultAt = k;
                fs.fault = f;
                c.context = std::string(faultName(f)) + "@" + std::to_string(k);
                boot(fs, Outcome(outcome));
                if (k < static_cast<int>(fs.opLog.size())) c.context += " (" + fs.opLog[k] + ")";
                recover(fs, Outcome(outcome));
                c.finalState(fs, Outcome(outcome));
                ++runs;
            }
        }
        qInfo("single faults: %d operations x 4 kinds = %d runs", total + 1, runs);
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // A power cut during the update, then a second power cut at every operation of the recovery.
    void doubleCutEverywhere_data() { cleanRunsConverge_data(); }
    void doubleCutEverywhere() {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        Checker c;
        int total = 0;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind(kind));
            boot(probe, Outcome(outcome));
            total = probe.ops;
        }
        long runs = 0;
        for (int k1 = 0; k1 < total; ++k1) {
            for (Fault f1 : {Fault::CutBefore, Fault::CutAfter, Fault::Torn}) {
                FakeFileSystem first;
                putInstall(first, StagingKind(kind));
                first.faultAt = k1;
                first.fault = f1;
                boot(first, Outcome(outcome));
                first.revive();
                // How many operations does a clean recovery from here take?
                FakeFileSystem probe = first;
                probe.ops = 0;
                probe.opLog.clear();
                boot(probe, Outcome(outcome));
                const int recoveryOps = probe.ops;
                for (int k2 = 0; k2 < recoveryOps; ++k2) {
                    for (Fault f2 : {Fault::CutBefore, Fault::CutAfter, Fault::Torn}) {
                        FakeFileSystem fs = first;
                        fs.ops = 0;
                        fs.opLog.clear();
                        fs.afterOp = [&c, &fs](const std::string& op) { c.invariant(fs, op); };
                        fs.faultAt = k2;
                        fs.fault = f2;
                        c.context = std::string(faultName(f1)) + "@" + std::to_string(k1) + " then " + faultName(f2) + "@" +
                                    std::to_string(k2);
                        boot(fs, Outcome(outcome));
                        recover(fs, Outcome(outcome));
                        c.finalState(fs, Outcome(outcome));
                        ++runs;
                    }
                }
            }
        }
        qInfo("double cuts: %ld runs", runs);
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // Recovery in phase swap re-verifies app.new/ from disk instead of trusting that it was verified before the cut: a file damaged
    // after the cut (bad sector, antivirus quarantine, lost write) means build again, never swap a damaged tree in.
    void swapRecoveryReverifiesAppNew() {
        int cutAt = -1;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind::Delta);
            boot(probe, Outcome::Healthy);
            for (std::size_t i = 0; i < probe.opLog.size(); ++i)
                if (probe.opLog[i] == "mv " + kRoot + "/app " + kRoot + "/app.old") cutAt = static_cast<int>(i);
        }
        QVERIFY(cutAt > 0);
        for (bool cutBetweenRenames : {false, true}) {
            Checker c;
            c.context = cutBetweenRenames ? "reverify(after first rename)" : "reverify(before renames)";
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Delta);
            fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
            fs.faultAt = cutAt;
            fs.fault = cutBetweenRenames ? Fault::CutAfter : Fault::CutBefore;
            boot(fs, Outcome::Healthy);
            QVERIFY(fs.dead);
            QVERIFY(fs.files.count(kRoot + "/app.new/mithnah.exe"));
            fs.files[kRoot + "/app.new/mithnah.exe"] = "damaged after the cut";
            recover(fs, Outcome::Healthy);
            c.finalState(fs, Outcome::Healthy);
            QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
        }
    }

    // A trial that never reports healthy is rolled back after 3 starts, even with a power cut inside every trial window.
    void trialStartsAreCounted() {
        Checker c;
        c.context = "trial-attempts";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        int trials = 0;
        for (int i = 0; i < 5; ++i) {
            UpdateApplier a(fs, kRoot, kData);
            Result<LaunchMode> m = a.prepareLaunch();
            QVERIFY(m.ok());
            if (m.value() == LaunchMode::Trial) ++trials;  // ... and the machine loses power before healthy
        }
        QCOMPARE(trials, 3);
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(fs.files[kRoot + "/update/last-result.txt"].find("reason trial.attempts") != std::string::npos);
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    void refusals_data() {
        QTest::addColumn<QString>("mutation");
        QTest::addColumn<QString>("reason");
        QTest::newRow("malformed header") << "header" << kErrMalformed;
        QTest::newRow("path traversal") << "traversal" << kErrMalformed;
        QTest::newRow("bad version listed") << "bad" << kErrBadVersion;
        QTest::newRow("same version") << "same" << kErrSameVersion;
        QTest::newRow("hash mismatch everywhere") << "hash" << kErrHashMismatch;
        QTest::newRow("delta file missing") << "missing" << kErrHashMismatch;
    }
    void refusals() {
        QFETCH(QString, mutation);
        QFETCH(QString, reason);
        Checker c;
        c.context = mutation.toStdString();
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Delta);
        const std::string st = kRoot + "/update/staging";
        std::string& desc = fs.files[st + "/staging.txt"];
        if (mutation == "header") desc.replace(0, 17, "mithnah-staging 2");
        if (mutation == "traversal") desc += "file " + sha("x") + " 1 ../../evil.exe\n";
        if (mutation == "bad") fs.files[kRoot + "/update/bad-versions.txt"] = serializeBadVersions({"1.1.0"});
        if (mutation == "same") fs.files[kRoot + "/app/.mithnah-tree"] = serializeTree(manifestOf(Version{"1.1.0", kV1.files}));
        if (mutation == "hash") fs.files[st + "/files/mithnah.exe"] = "tampered";
        if (mutation == "missing") fs.files.erase(st + "/files/new/deep/file.txt");
        const auto before = fs.files;
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"],
                 serializeLastResult({"rejected", (mutation == "header" || mutation == "traversal") ? "unknown" : "1.1.0", reason.toStdString()}));
        QVERIFY(!fs.exists(st));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
        QVERIFY(!fs.exists(kRoot + "/app.new"));
        // app/ and the data folder are untouched; nothing was written outside the install folder.
        for (const auto& f : before)
            if (f.first.compare(0, (kRoot + "/app/").size(), kRoot + "/app/") == 0 || f.first.compare(0, kData.size(), kData) == 0)
                QCOMPARE(fs.files[f.first], f.second);
        for (const auto& f : fs.files) QVERIFY2(f.first.compare(0, kRoot.size(), kRoot) == 0 || f.first.compare(0, kData.size(), kData) == 0, f.first.c_str());
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // A delta whose base differs from the installed version is still applied when every hash matches (hashes are authoritative).
    void deltaBaseIsInformational() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Delta);
        std::string& desc = fs.files[kRoot + "/update/staging/staging.txt"];
        desc.replace(desc.find("base 1.0.0"), 10, "base 0.5.0");
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
    }

    // A persistent I/O error while building: three attempts, then the update is refused and app/ stays as it was.
    void persistentBuildErrorIsRefusedAfterThreeAttempts() {
        Checker c;
        c.context = "build-io";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        fs.failPrefix = "cp " + kRoot + "/update/staging/files/platforms";
        int errors = 0;
        for (int i = 0; i < 4; ++i) {
            UpdateApplier a(fs, kRoot, kData);
            Result<LaunchMode> m = a.prepareLaunch();
            if (!m) ++errors;
            else QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        }
        QCOMPARE(errors, 3);
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(fs.files[kRoot + "/update/last-result.txt"].find("reason build.io") != std::string::npos);
        QVERIFY(!fs.exists(kRoot + "/app.new"));
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // A rename that keeps failing (antivirus holding app/): app/ stays complete and startable; once it works the swap finishes.
    void blockedRenameKeepsAppStartable() {
        Checker c;
        c.context = "blocked-rename";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
        for (int i = 0; i < 3; ++i) {
            UpdateApplier a(fs, kRoot, kData);
            QVERIFY(!a.prepareLaunch().ok());
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        fs.failPrefix = "mv " + kRoot + "/app.new " + kRoot + "/app";  // now the second rename fails: undone at once
        {
            UpdateApplier a(fs, kRoot, kData);
            QVERIFY(!a.prepareLaunch().ok());
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        fs.failPrefix.clear();
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // While a blocked swap is retried the old version keeps running and the operator keeps changing settings: a later rollback must
    // restore the data as it was right before the new version first ran, not as it was when the update was built.
    void snapshotIsRetakenWhenTheOldVersionRanInBetween() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
        {
            UpdateApplier a(fs, kRoot, kData);
            QVERIFY(!a.prepareLaunch().ok());
        }
        fs.files[kData + "/config.json"] = "cfg-changed-meanwhile";
        fs.failPrefix.clear();
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        QVERIFY(a.rollback("trial.crash").ok());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-meanwhile"));
    }

    // A rollback that is blocked after the data was restored: the old version runs meanwhile, so the resumed rollback must not put the
    // snapshot over the operator's newer settings a second time.
    void resumedRollbackRestoresTheSnapshotOnce_data() {
        QTest::addColumn<QString>("blocked");
        QTest::newRow("bad-versions.txt") << "write /inst/update/bad-versions.txt";
        QTest::newRow("last-result.txt") << "write /inst/update/last-result.txt";
        QTest::newRow("journal") << "rm /inst/update/journal.txt";
    }
    void resumedRollbackRestoresTheSnapshotOnce() {
        QFETCH(QString, blocked);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData);
        QVERIFY(a.prepareLaunch().ok());
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        fs.failPrefix = blocked.toStdString();
        QVERIFY(!a.rollback("trial.crash").ok());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        fs.files[kData + "/config.json"] = "cfg-changed-after-rollback";
        fs.failPrefix.clear();
        UpdateApplier b(fs, kRoot, kData);
        QVERIFY(b.prepareLaunch().ok());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-after-rollback"));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(settled(fs));
        QVERIFY(!fs.exists(kRoot + "/update/snapshot") && !fs.exists(kRoot + "/update/snapshot.tmp"));
    }

    // A swap that stays blocked is given up after a bounded number of tries (every start would otherwise re-verify and wait again).
    void blockedSwapIsGivenUp() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
        int errors = 0;
        for (int i = 0; i < 20; ++i) {
            UpdateApplier a(fs, kRoot, kData);
            if (!a.prepareLaunch().ok()) ++errors;
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        QCOMPARE(errors, UpdateApplier::kMaxSwapAttempts);
        QVERIFY(settled(fs));
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"], serializeLastResult({"rejected", "1.1.0", kErrBuildIo}));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));  // not the version's fault: it may be staged again
    }

    // The app may stage the next update any time after it reported healthy: confirming the trial never touches staging/.
    void confirmLeavesANewerStagedUpdateAlone() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QVERIFY(!fs.exists(kRoot + "/update/staging"));  // consumed before the new version starts
        fs.files[kRoot + "/update/staging/staging.txt"] = "the next update";
        QVERIFY(a.confirm().ok());
        QCOMPARE(fs.files[kRoot + "/update/staging/staging.txt"], std::string("the next update"));
    }

    // A power cut inside confirm() starts the trial again; if that start fails, the rollback must still have the whole snapshot.
    void cutInsideConfirmKeepsTheSnapshot() {
        for (int k = 0; k < 8; ++k) {
            for (Fault f : {Fault::CutBefore, Fault::CutAfter, Fault::Torn}) {
                FakeFileSystem fs;
                putInstall(fs, StagingKind::Full);
                UpdateApplier a(fs, kRoot, kData);
                QVERIFY(a.prepareLaunch().ok());
                fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
                fs.faultAt = fs.ops + k;
                fs.fault = f;
                (void)a.confirm();
                if (!fs.files.count(kRoot + "/update/journal.txt")) continue;  // confirmed
                fs.revive();
                UpdateApplier b(fs, kRoot, kData);
                Result<LaunchMode> m = b.prepareLaunch();
                QVERIFY(m.ok());
                QCOMPARE(int(m.value()), int(LaunchMode::Trial));
                QVERIFY(b.rollback("trial.crash").ok());
                QVERIFY2(fs.files[kData + "/config.json"] == "cfg-original",
                         qPrintable(QStringLiteral("%1@%2: config not restored").arg(QLatin1String(faultName(f))).arg(k)));
            }
        }
    }

    // Leftovers that cannot be deleted (a handle still open) never stop an idle start.
    void undeletableLeftoversDoNotBlockAnIdleStart() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        putTree(fs, kRoot + "/app.failed", kV2);
        fs.failPrefix = "rm " + kRoot + "/app.failed";
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
    }

    // An unreadable journal (disk damage): app/ comes back from app.old/ if it is missing, everything else is dropped.
    void corruptJournalIsRepairedConservatively() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app.old", kV1);
        putTree(fs, kRoot + "/app.new", kV2);
        fs.files[kRoot + "/update/journal.txt"] = "mithnah-journal 1\nphase sw";
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(!fs.exists(kRoot + "/app.new"));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
    }

    // Nothing staged: a normal start touches nothing.
    void idleStartWritesNothing() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        UpdateApplier a(fs, kRoot, kData);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        QCOMPARE(fs.ops, 0);
    }
};

QTEST_GUILESS_MAIN(TestLauncherFaultInjection)
#include "test_launcher_fault_injection.moc"
