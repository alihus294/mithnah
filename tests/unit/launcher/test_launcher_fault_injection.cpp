// Fault injection at every step of update apply, confirm and rollback (work order 6A check 1, launcher/README.md section 6).
// For every mutating file-system operation of a whole update (index k) and every fault kind (cut before / cut after / torn / fail once)
// the update runs with that fault, then the launcher "reboots" and recovers. Cuts are also injected a second time, during the recovery.
// The oracle is independent of the launcher code: after EVERY operation, app/ or app.old/ must hold, byte for byte, the files of a
// known version plus its exact tree manifest; at the end the install must have converged to the expected version, data folder and
// markers.
#include <QtTest>

#include <algorithm>
#include <map>
#include <random>
#include <set>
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
    fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
    fs.files[kData + "/config.json"] = "cfg-original";
    fs.files[kData + "/secrets.json"] = "secrets-original";
    fs.files[kData + "/logs/launcher.log"] = "not snapshotted";
}

// The app arms the staged update at another quiet moment: a new marker, never the same one twice.
void arm(FakeFileSystem& fs, const std::string& version = "1.1.0") {
    static std::int64_t moment = 0;
    const std::int64_t ago = 2000 + (moment++ % 500000);
    fs.files[kRoot + "/update/armed"] = test::armedText(version, ago, ago);
}

// "" if `dir` is not exactly one known version (payload files + its exact tree manifest).
std::string versionAt(const FakeFileSystem& fs, const std::string& dir) {
    std::map<std::string, std::string> have;
    const std::string prefix = dir + "/";
    for (auto it = fs.files.lower_bound(prefix); it != fs.files.end() && it->first.compare(0, prefix.size(), prefix) == 0; ++it)
        have[it->first.substr(prefix.size())] = it->second;
    // Built once: this runs after every simulated operation, and hashing the trees each time took the sanitizer build to QtTest's 5 minutes.
    static const std::map<std::string, std::map<std::string, std::string>> kKnown = [] {
        std::map<std::string, std::map<std::string, std::string>> known;
        for (const Version* v : {&kV0, &kV1, &kV2}) {
            known[v->name] = v->files;
            known[v->name][".mithnah-tree"] = serializeTree(manifestOf(*v));
        }
        return known;
    }();
    for (const auto& known : kKnown)
        if (have == known.second) return known.first;
    return std::string();
}

enum class Outcome { Healthy, FailsTrial };

// One launcher start: recover/apply, then the app either reports healthy or fails its trial (after changing the config, as a
// migrating new version would). Returns false if the process died (power cut).
bool boot(FakeFileSystem& fs, Outcome outcome) {
    UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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

// Reboots (no faults) until the install has settled; an update that waits is armed again in between. Returns the number of boots.
int recover(FakeFileSystem& fs, Outcome outcome) {
    int boots = 0;
    while (!settled(fs) && boots < 10) {
        fs.revive();
        boot(fs, outcome);
        if (fs.files.count(kRoot + "/update/staging/staging.txt")) arm(fs);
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
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        Result<LaunchMode> m = a.prepareLaunch();
        if (!m || m.value() != LaunchMode::Normal) note("final start is not a normal start");
        const std::string lastResult = fs.files.count(kRoot + "/update/last-result.txt") ? fs.files[kRoot + "/update/last-result.txt"] : "";
        for (const char* gone : {"/app.new", "/app.failed", "/update/snapshot", "/update/snapshot.tmp", "/update/snapshot.restored",
                                 "/update/snapshot.confirmed", "/update/snapshot.returned", "/update/staging", "/update/armed"})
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
        if (fs.exists(kData + "/.mithnah-trial")) note("the launcher's own file was restored into the data folder");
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
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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
        QTest::newRow("older version") << "older" << kErrNotNewer;
        QTest::newRow("older version, not armed") << "older-unarmed" << kErrNotNewer;
        QTest::newRow("1.1.0 after 1.10.0 (numbers, not text)") << "numeric" << kErrNotNewer;
        QTest::newRow("version that has no order") << "unordered" << kErrNotNewer;
        QTest::newRow("two spellings of one directory") << "dircase" << kErrMalformed;
        QTest::newRow("hash mismatch everywhere") << "hash" << kErrHashMismatch;
        QTest::newRow("hash mismatch in staging, wrong in app as well") << "hash-changed" << kErrHashMismatch;
        QTest::newRow("delta file missing") << "missing" << kErrBaseMismatch;
        QTest::newRow("delta, installed file damaged") << "base-damaged" << kErrBaseMismatch;
        QTest::newRow("delta, installed file missing") << "base-missing" << kErrBaseMismatch;
        QTest::newRow("full package lost a staged file") << "full-missing" << kErrIncomplete;
    }
    void refusals() {
        QFETCH(QString, mutation);
        QFETCH(QString, reason);
        Checker c;
        c.context = mutation.toStdString();
        FakeFileSystem fs;
        putInstall(fs, mutation.startsWith("full") ? StagingKind::Full : StagingKind::Delta);
        const std::string st = kRoot + "/update/staging";
        std::string& desc = fs.files[st + "/staging.txt"];
        if (mutation == "header") desc.replace(0, 17, "mithnah-staging 2");
        if (mutation == "traversal") desc += "file " + sha("x") + " 1 ../../evil.exe\n";
        if (mutation == "bad") fs.files[kRoot + "/update/bad-versions.txt"] = serializeBadVersions({"1.1.0"});
        if (mutation == "same") fs.files[kRoot + "/app/.mithnah-tree"] = serializeTree(manifestOf(Version{"1.1.0", kV1.files}));
        if (mutation.startsWith("older")) fs.files[kRoot + "/app/.mithnah-tree"] = serializeTree(manifestOf(Version{"1.2.0", kV1.files}));
        if (mutation == "older-unarmed") fs.files.erase(kRoot + "/update/armed");
        if (mutation == "numeric") fs.files[kRoot + "/app/.mithnah-tree"] = serializeTree(manifestOf(Version{"1.10.0", kV1.files}));
        if (mutation == "unordered") desc.replace(desc.find("version 1.1.0"), 13, "version 1.1.x");
        if (mutation == "dircase") desc += "file " + sha("x") + " 1 Platforms/qother.dll\n";
        if (mutation == "hash") fs.files[st + "/files/mithnah.exe"] = "tampered";
        if (mutation == "hash-changed") fs.files[st + "/files/platforms/qwindows.dll"] = "tampered";
        if (mutation.endsWith("missing")) fs.files.erase(st + "/files/new/deep/file.txt");
        if (mutation == "base-damaged") fs.files[kRoot + "/app/Qt5Core.dll"] = "bad sector";
        if (mutation == "base-missing") {
            putInstall(fs, StagingKind::Delta);
            fs.files.erase(kRoot + "/app/same.txt");
        }
        const auto before = fs.files;
        if (!mutation.startsWith("base-"))  // there app/ is damaged from the beginning
            fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        const bool unparsed = mutation == "header" || mutation == "traversal" || mutation == "dircase";
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"],
                 serializeLastResult({reason == kErrBaseMismatch ? "base-mismatch" : "rejected", unparsed ? "unknown" : mutation == "unordered" ? "1.1.x" : "1.1.0", reason.toStdString(),
                                      unparsed || mutation.startsWith("hash") || mutation == "full-missing" ? 1 : 0}));
        // Nothing found in staging/ bars a version (ruling 99): the app checked it before, so what is wrong now is damage done since.
        const std::string badList = fs.files.count(kRoot + "/update/bad-versions.txt") ? fs.files[kRoot + "/update/bad-versions.txt"] : "";
        QCOMPARE(badList, mutation == "bad" ? serializeBadVersions({"1.1.0"}) : std::string());
        QVERIFY(!fs.exists(kRoot + "/update/armed"));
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
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
    }

    // A persistent I/O error while building. An attempt is one arming by the app, however often the launcher tries within it: after three
    // separate ones the package is thrown away and app/ stays as it was. Not barred (ruling 99); the count tells the app to stop.
    void persistentBuildErrorIsRefusedAfterThreeArmings() {
        Checker c;
        c.context = "build-io";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
        fs.failPrefix = "cp " + kRoot + "/update/staging/files/platforms";
        auto start = [&] { return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch(); };
        for (int window = 1; window <= 2; ++window) {
            fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0", 1000 * window, 1000 * window);
            for (int tries = 0; tries < 10; ++tries) QVERIFY(!start().ok());
            QCOMPARE(parseJournal(fs.files[kRoot + "/update/journal.txt"]).value().attempts, window);
            // The app runs, the marker is used up: the next start is not an attempt.
            fs.files.erase(kRoot + "/update/armed");
            QCOMPARE(int(start().value()), int(LaunchMode::Normal));
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            QVERIFY(fs.files.count(kRoot + "/update/staging/staging.txt"));
        }
        // The third window has as many tries as the others; it ends when the marker is used up.
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0", 3000, 3000);
        for (int tries = 0; tries < 10; ++tries) QVERIFY(!start().ok());
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        fs.files.erase(kRoot + "/update/armed");
        QCOMPARE(int(start().value()), int(LaunchMode::Normal));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(fs.files[kRoot + "/update/last-result.txt"].find("reason build.io") != std::string::npos);
        QVERIFY(!fs.exists(kRoot + "/app.new"));
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"], serializeLastResult({"rejected", "1.1.0", kErrBuildIo, 3}));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        // When the operator asks for it once more and the disk is well again, it is applied.
        fs.failPrefix.clear();
        putStaging(fs, kV2, StagingKind::Full);
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        QCOMPARE(int(start().value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // The attempts belong to one version: two failed armings of 1.1.0 do not count against the 1.2.0 the app staged instead.
    void buildAttemptsAreCountedPerVersion() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.failPrefix = "cp " + kRoot + "/update/staging/files/platforms";
        auto start = [&](const char* version, int second) {
            fs.files[kRoot + "/update/armed"] = test::armedText(version, 1000 * second, 1000 * second);
            return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        };
        QVERIFY(!start("1.1.0", 9).ok());
        QVERIFY(!start("1.1.0", 8).ok());
        fs.files.erase(kRoot + "/update/staging/staging.txt");
        putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
        QVERIFY(!start("1.2.0", 7).ok());
        QVERIFY(!start("1.2.0", 6).ok());
        fs.failPrefix.clear();
        Result<LaunchMode> m = start("1.2.0", 5);
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
    }

    // Ruling 7: without room for twice the new tree nothing is built and nothing is counted; with exactly that much the update is applied.
    void needsRoomForTwiceThePackage_data() {
        QTest::addColumn<int>("kind");
        QTest::addColumn<bool>("failedBefore");
        QTest::newRow("full") << int(StagingKind::Full) << false;
        QTest::newRow("delta: the whole new tree counts") << int(StagingKind::Delta) << false;
        QTest::newRow("full, after a counted failure") << int(StagingKind::Full) << true;
    }
    void needsRoomForTwiceThePackage() {
        QFETCH(int, kind);
        QFETCH(bool, failedBefore);
        std::uint64_t size = 0;
        for (const auto& f : kV2.files) size += f.second.size();
        FakeFileSystem fs;
        putInstall(fs, StagingKind(kind));
        auto start = [&](int second) {
            fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0", 1000 * second, 1000 * second);
            return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        };
        if (failedBefore) {
            fs.failPrefix = "cp ";
            QVERIFY(!start(50).ok());
            fs.failPrefix.clear();
        }
        auto want = fs.files;
        want.erase(kRoot + "/update/armed");
        for (std::uint64_t free : {std::uint64_t(0), 2 * size - 1, FakeFileSystem::kFreeUnknown}) {
            fs.freeSpace = free;
            for (int i = 0; i < 5; ++i) {
                Result<LaunchMode> m = start(40 - i);
                QVERIFY(m.ok());
                QCOMPARE(int(m.value()), int(LaunchMode::Normal));
                QCOMPARE(fs.files, want);  // still staged, no attempt counted, no last-result, the marker used up
            }
        }
        fs.freeSpace = 2 * size;
        QCOMPARE(int(start(1).value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
    }

    // A file that cannot be read is not a file that is wrong: the attempt failed, the package is not marked bad for it.
    void unreadablePackageFileIsNotAMismatch() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.unreadable.insert(kRoot + "/update/staging/files/mithnah.exe");
        QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        fs.unreadable.clear();
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
    }

    // Ruling 59: two windows failed; in the third the first try fails, and the error is gone a second later.
    void thirdWindowHasQuickRetriesToo() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        for (int window = 1; window <= 3; ++window) {
            arm(fs);
            fs.failPrefix = "cp " + kRoot + "/update/staging";
            for (int tries = 0; tries < (window < 3 ? 4 : 3); ++tries) QVERIFY(!a.prepareLaunch().ok());
            fs.failPrefix.clear();
        }
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Trial));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
    }

    // Ruling 58: the copy in app.new/ differs from the manifest although its source matched (antivirus, bad sector). The package is fine: an
    // ordinary failed attempt. Once: the next quick retry applies the update. Every time: three armings, like any build error.
    void damagedBuildIsAnOrdinaryFailedAttempt() {
        for (bool fileGone : {false, true}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            int damage = 1;
            fs.afterOp = [&](const std::string& op) {
                if (damage == 0 || op.compare(0, 3, "cp ") != 0 || op.find("/app.new/same.txt") == std::string::npos) return;
                --damage;
                if (fileGone) fs.files.erase(kRoot + "/app.new/same.txt");
                else fs.files[kRoot + "/app.new/same.txt"] = "damaged";
            };
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
            QVERIFY(!fs.exists(kRoot + "/app.new"));
            QCOMPARE(parseJournal(fs.files[kRoot + "/update/journal.txt"]).value().attempts, 1);
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            FakeFileSystem again = fs;
            QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));

            damage = 1000;
            fs.files = again.files;
            fs.dirs = again.dirs;
            for (int window = 2; window <= 3; ++window) {
                arm(fs);
                QVERIFY(!a.prepareLaunch().ok());
                QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            }
            arm(fs);
            QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Normal));
            QCOMPARE(fs.files[kRoot + "/update/last-result.txt"], serializeLastResult({"rejected", "1.1.0", kErrBuildIo, 3}));
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
    }

    // Ruling 50: after base-mismatch the full package of the same version is applied, over an installed file that is damaged or that nobody can
    // read. Unreadable is known only after three armings, and then it is still the base that is to blame, not the version.
    void fullPackageAfterABaseMismatchRepairsTheInstall_data() {
        QTest::addColumn<bool>("unreadable");
        QTest::newRow("damaged") << false;
        QTest::newRow("cannot be read") << true;
    }
    void fullPackageAfterABaseMismatchRepairsTheInstall() {
        QFETCH(bool, unreadable);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Delta);
        if (unreadable) fs.unreadable.insert(kRoot + "/app/Qt5Core.dll");
        else fs.files[kRoot + "/app/Qt5Core.dll"] = "bad sector";
        auto start = [&] {
            arm(fs);
            return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        };
        if (unreadable)
            for (int window = 1; window <= 3; ++window) QVERIFY(!start().ok());
        QCOMPARE(int(start().value()), int(LaunchMode::Normal));
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"],
                 std::string("mithnah-update-result 1\nresult base-mismatch\nversion 1.1.0\nreason staging.base_mismatch\n"));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        QVERIFY(settled(fs));
        putStaging(fs, kV2, StagingKind::Full);
        QCOMPARE(int(start().value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
    }

    // Rulings 59 and 65. A power cut at any moment of the build: the next start builds nothing, deletes the marker, keeps staging/, starts the
    // app and says so with the count, however often; never "bad". The count survives the app deleting last-result.txt, and a finished build
    // ends it.
    void cutBuildUsesUpTheArmingAndIsNeverCounted_data() {
        QTest::addColumn<bool>("markerStays");
        QTest::newRow("marker deleted") << false;
        QTest::newRow("marker cannot be deleted") << true;
    }
    void cutBuildUsesUpTheArmingAndIsNeverCounted() {
        QFETCH(bool, markerStays);
        const std::string result = kRoot + "/update/last-result.txt", journal = kRoot + "/update/journal.txt";
        std::vector<std::string> ops;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind::Full);
            QVERIFY(UpdateApplier(probe, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            ops = probe.opLog;
        }
        const auto writesJournal = [&](const std::string& op) { return op == "write " + journal; };
        const int begun = static_cast<int>(std::find_if(ops.begin(), ops.end(), writesJournal) - ops.begin());
        const int done = static_cast<int>(std::find_if(ops.begin() + begun + 1, ops.end(), writesJournal) - ops.begin());
        QVERIFY(done - begun > 10);
        for (int k = begun + 1; k <= done; ++k) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            for (int night = 1; night <= 5; ++night) {
                arm(fs);
                fs.ops = 0;
                fs.faultAt = k;
                const std::string& op = ops[static_cast<std::size_t>(k)];
                const bool writes = op.compare(0, 6, "write ") == 0 || op.compare(0, 3, "cp ") == 0;
                fs.fault = night % 2 ? Fault::CutBefore : writes ? Fault::Torn : Fault::CutAfter;
                (void)UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
                QVERIFY(fs.dead);
                fs.revive();
                fs.files.erase(result);  // the app read the last one
                if (markerStays) fs.failOps.insert("rm " + kRoot + "/update/armed");
                fs.opLog.clear();
                for (int start = 0; start < 2; ++start) {
                    Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
                    QVERIFY(m.ok());
                    QCOMPARE(int(m.value()), int(LaunchMode::Normal));
                }
                fs.failOps.clear();
                for (const std::string& op : fs.opLog) QVERIFY2(op.compare(0, 3, "cp ") != 0, "built again without a new arming");
                QCOMPARE(fs.files[result], "mithnah-update-result 1\nresult postponed\nversion 1.1.0\nreason build_interrupted\ncount " +
                                               std::to_string(night) + "\n");
                QCOMPARE(fs.exists(kRoot + "/update/armed"), markerStays);
                QVERIFY(fs.files.count(kRoot + "/update/staging/staging.txt"));
                QVERIFY(!fs.exists(kRoot + "/app.new"));
                QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
                QCOMPARE(parseJournal(fs.files[journal]).value().attempts, 0);
                QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
            }
            arm(fs);
            fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";  // the build is finished, the swap has to wait
            QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            QCOMPARE(parseJournal(fs.files[journal]).value().interrupted, 0);
            fs.failPrefix.clear();
            QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
        }
    }

    // An ordinary error is not a cut, not even for a launcher that starts later with the same marker still there, or long expired.
    void ordinaryBuildErrorIsNotTakenForACut() {
        for (bool expired : {false, true}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            fs.failPrefix = "cp " + kRoot + "/update/staging";
            {
                UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                for (int tries = 0; tries < 4; ++tries) QVERIFY(!a.prepareLaunch().ok());
            }
            fs.failPrefix.clear();
            auto later = [&] { return ArmClock{test::kTestUtcMs + (expired ? 3600000 : 0), expired ? 5000 : test::kTestUptimeMs}; };
            Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, later).prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(expired ? LaunchMode::Normal : LaunchMode::Trial));
            QVERIFY(!fs.files.count(kRoot + "/update/last-result.txt"));
            if (expired) QCOMPARE(parseJournal(fs.files[kRoot + "/update/journal.txt"]).value().attempts, 1);
        }
    }

    // Cuts and ordinary errors mixed: the cuts in between neither count nor wipe out what was counted, and another version starts at zero.
    void cutsBetweenOrdinaryErrors() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        auto start = [&] { return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch(); };
        auto journal = [&] { return parseJournal(fs.files[kRoot + "/update/journal.txt"]).value(); };
        for (int window = 1; window <= 2; ++window) {
            arm(fs);
            fs.failPrefix = "cp ";
            QVERIFY(!start().ok());
            fs.failPrefix.clear();
            arm(fs);
            fs.faultAt = fs.ops + 6;
            fs.fault = Fault::CutBefore;
            (void)start();
            QVERIFY(fs.dead);
            fs.revive();
            QVERIFY(start().ok());
            QCOMPARE(journal().attempts, window);
            QCOMPARE(journal().interrupted, window);
        }
        (void)fs.removeTree(kRoot + "/update/staging");
        putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
        arm(fs, "1.2.0");
        fs.failPrefix = "cp ";
        QVERIFY(!start().ok());
        QCOMPARE(journal().attempts, 1);
        QCOMPARE(journal().interrupted, 0);
    }

    // Ruling 57: app/.mithnah-tree is there but cannot be read. Whatever was under way: an error or a postponement, nothing is decided and
    // nothing but the marker of an update that is not applied is touched; when it can be read again, everything goes on.
    void unreadableTreeFileDecidesNothing_data() {
        QTest::addColumn<QString>("state");
        QTest::addColumn<bool>("error");
        QTest::addColumn<bool>("oldTree");
        QTest::addColumn<QString>("then");
        QTest::newRow("idle") << "idle" << false << false << "1.0.0";
        QTest::newRow("staged, not armed") << "staged" << false << false << "1.0.0";
        QTest::newRow("staged and armed") << "armed" << true << false << "1.1.0";
        QTest::newRow("the same version staged and armed") << "same" << true << false << "1.0.0";
        QTest::newRow("swap waits, armed") << "swap-armed" << true << false << "1.1.0";
        QTest::newRow("swap waits, not armed") << "swap" << false << false << "1.0.0";
        QTest::newRow("swapped, trial not begun") << "swapped" << true << true << "1.1.0";
        QTest::newRow("trial") << "trial" << true << true << "1.1.0";
        QTest::newRow("trial used up") << "trial-spent" << true << true << "1.0.0";
        QTest::newRow("rollback") << "rollback" << true << true << "1.0.0";
        QTest::newRow("2.0.0 installed over a leftover trial") << "fresh-trial" << true << true << "2.0.0";
        QTest::newRow("2.0.0 installed over a leftover rollback") << "fresh-rollback" << true << true << "2.0.0";
        QTest::newRow("2.0.0 installed, app.old/ half deleted") << "fresh-torn" << true << false << "2.0.0";
        QTest::newRow("2.0.0 installed, only a file of app.old/ left") << "fresh-scrap" << true << false << "2.0.0";
    }
    void unreadableTreeFileDecidesNothing() {
        QFETCH(QString, state);
        QFETCH(bool, error);
        QFETCH(bool, oldTree);
        QFETCH(QString, then);
        const std::string treeFile = kRoot + "/app/.mithnah-tree";
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        fs.dirs.insert(kRoot + "/update");
        fs.files[kData + "/config.json"] = "cfg-now";
        Journal j;
        j.version = "1.1.0";
        j.previous = "1.0.0";
        j.attempts = state == "trial-spent" ? 3 : 1;
        if (state == "staged" || state == "armed") putStaging(fs, kV2, StagingKind::Full);
        if (state == "same") putStaging(fs, kV1, StagingKind::Full);
        if (state == "armed") arm(fs);
        if (state == "same") arm(fs, "1.0.0");
        if (state.startsWith("swap")) {
            putStaging(fs, kV2, StagingKind::Full);
            arm(fs);
            fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
            QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            fs.failPrefix.clear();
            if (state == "swapped") {
                (void)fs.rename(kRoot + "/app", kRoot + "/app.old");
                (void)fs.rename(kRoot + "/app.new", kRoot + "/app");
            }
            if (state == "swap") fs.files.erase(kRoot + "/update/armed");
        }
        if (state.startsWith("trial") || state == "rollback" || state.startsWith("fresh")) {
            j.phase = state.endsWith("rollback") ? Phase::Rollback : Phase::Trial;
            fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
            fs.files[kRoot + "/update/snapshot/config.json"] = "cfg-original";
            putTree(fs, kRoot + "/app.old", kV1);
            putTree(fs, kRoot + "/app", state.startsWith("fresh") ? Version{"2.0.0", kV1.files} : kV2);
            if (state == "fresh-torn") fs.files.erase(kRoot + "/app.old/Qt5Core.dll");
            if (state == "fresh-scrap") fs.files.erase(kRoot + "/app.old/.mithnah-tree");
        }
        auto want = fs.files;
        if (!error) want.erase(kRoot + "/update/armed");
        fs.unreadable.insert(treeFile);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        for (int tries = 0; tries < 4; ++tries) {
            Result<LaunchMode> m = a.prepareLaunch();
            QCOMPARE(m.ok(), !error);
            if (m) QCOMPARE(int(m.value()), int(LaunchMode::Normal));
            QCOMPARE(a.mustStartOldTree(), oldTree);
            QCOMPARE(fs.files, want);
        }
        fs.unreadable.clear();
        QVERIFY(a.prepareLaunch().ok());
        QCOMPARE(parseManifest(fs.files[treeFile], ManifestKind::Tree).value().version, then.toStdString());
        if (state.startsWith("fresh")) QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-now"));
    }

    // Ruling 56: the swap went through, but then the first trial start cannot be recorded: undone, the old version runs from app/ as if the
    // swap had been blocked, and the new one gets its trial when the journal can be written. It is not blamed.
    void unrecordedFirstTrialStartUndoesTheSwap() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        Checker c;
        fs.afterOp = [&](const std::string& op) {
            c.invariant(fs, op);
            if (op == "mv " + kRoot + "/app.new " + kRoot + "/app") fs.failOps.insert("write " + kRoot + "/update/journal.txt");
        };
        for (int launcher = 0; launcher < 3; ++launcher) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            for (int tries = 0; tries < 4; ++tries) {
                QVERIFY(!a.prepareLaunch().ok());
                QVERIFY(!a.mustStartOldTree());
                QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
            }
        }
        fs.files[kData + "/config.json"] = "cfg-changed-meanwhile";
        fs.failOps.clear();
        fs.afterOp = nullptr;
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        QVERIFY(a.rollback("trial.crash").ok());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-meanwhile"));
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // The same, and the undo is blocked as well, or the power was cut between the renames and the record: app.old/ is started in place.
    void unrecordedFirstTrialStartWithABlockedUndo() {
        for (bool cut : {false, true}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            fs.afterOp = [&](const std::string& op) {
                if (op != "mv " + kRoot + "/app.new " + kRoot + "/app") return;
                fs.failOps = {"write " + kRoot + "/update/journal.txt", "mv " + kRoot + "/app " + kRoot + "/app.new"};
                fs.dead = cut;
            };
            QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            fs.revive();
            fs.afterOp = nullptr;
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
            QVERIFY(a.mustStartOldTree());
            a.giveOldTreeItsData();
            QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
            fs.files[kData + "/config.json"] = "saved by the operator";
            fs.failOps.clear();
            UpdateApplier later(fs, kRoot, kData, {}, test::armNow);
            QCOMPARE(int(later.prepareLaunch().value()), int(LaunchMode::Trial));
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            QVERIFY(later.rollback("trial.crash").ok());
            QCOMPARE(fs.files[kData + "/config.json"], std::string("saved by the operator"));
        }
    }

    // Ruling 56 after a restart of the PC: a failure this or an earlier launcher saw is known as long as ONE of its three records could be
    // written, and then the version is never started again.
    void seenFailureIsKnownAfterARestart_data() {
        QTest::addColumn<QStringList>("blocked");
        const QString journal = "write /inst/update/journal.txt", list = "write /inst/update/bad-versions.txt",
                      name = "mv /inst/update/snapshot /inst/update/snapshot.restored";
        QTest::newRow("journal") << QStringList{journal};
        QTest::newRow("journal, list") << QStringList{journal, list};
        QTest::newRow("journal, rename") << QStringList{journal, name};
    }
    void seenFailureIsKnownAfterARestart() {
        QFETCH(QStringList, blocked);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(a.prepareLaunch().ok());
            fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
            for (const QString& op : blocked) fs.failOps.insert(op.toStdString());
            QVERIFY(!a.rollback("trial.crash").ok());
        }
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        for (int restart = 0; restart < 3; ++restart) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
            QVERIFY(a.mustStartOldTree());
        }
        fs.failOps.clear();
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.1.0"});
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"], serializeLastResult({"rolled-back", "1.1.0", kErrTrialUnrecorded}));
        QVERIFY(settled(fs));
    }

    // Ruling 56, the other side: the power went in the first trial window of a good version and the journal cannot be written any more. Nobody
    // knows whether it failed, so the old version runs (with its own settings) but nothing is held against the new one. Its trial goes on
    // later, and if it fails after all, what the operator saved in the meantime is what comes back.
    void unrecordableTrialIsPutOffNotLost_data() {
        QTest::addColumn<bool>("healthy");
        QTest::newRow("healthy") << true;
        QTest::newRow("fails later") << false;
    }
    void unrecordableTrialIsPutOffNotLost() {
        QFETCH(bool, healthy);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        fs.failOps.insert("write " + kRoot + "/update/journal.txt");
        for (int restart = 0; restart < 5; ++restart) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            for (int tries = 0; tries < 3; ++tries) {
                QVERIFY(!a.prepareLaunch().ok());
                QVERIFY(a.mustStartOldTree());
            }
            a.giveOldTreeItsData();
            QCOMPARE(fs.files[kData + "/config.json"], std::string(restart ? "saved by the operator" : "cfg-original"));
            fs.files[kData + "/config.json"] = "saved by the operator";
            QVERIFY(!a.prepareLaunch().ok());  // the old version was restarted
            a.giveOldTreeItsData();
            QCOMPARE(fs.files[kData + "/config.json"], std::string("saved by the operator"));
        }
        fs.failOps.clear();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        QVERIFY(healthy ? a.confirm().ok() : a.rollback("trial.crash").ok());
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string(healthy ? "1.1.0" : "1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string(healthy ? "cfg-migrated-by-1.1.0" : "saved by the operator"));
        QVERIFY(settled(fs));
    }

    // A healthy version whose journal cannot be deleted stays, over any number of restarts; it is not on trial any more.
    void blockedConfirmationKeepsTheHealthyVersion_data() {
        QTest::addColumn<bool>("sameLauncher");
        QTest::newRow("restart of the PC") << false;
        QTest::newRow("same launcher, not even the rename worked") << true;
    }
    void blockedConfirmationKeepsTheHealthyVersion() {
        QFETCH(bool, sameLauncher);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        fs.failOps = {"rm " + kRoot + "/update/journal.txt", "write " + kRoot + "/update/journal.txt"};
        if (sameLauncher) fs.failOps.insert("mv " + kRoot + "/update/snapshot " + kRoot + "/update/snapshot.confirmed");
        QVERIFY(!a.confirm().ok());
        fs.files[kData + "/config.json"] = "saved by the operator";
        for (int restart = 0; restart < 6; ++restart) {
            UpdateApplier later(fs, kRoot, kData, {}, test::armNow);
            UpdateApplier& b = sameLauncher ? a : later;
            Result<LaunchMode> m = b.prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(LaunchMode::Normal));
            QVERIFY(!b.mustStartOldTree());
        }
        fs.failOps.clear();
        if (sameLauncher) QVERIFY(a.confirm().ok());
        // The next update is staged already and armed: applied at once.
        putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
        arm(fs, "1.2.0");
        UpdateApplier b(fs, kRoot, kData, {}, test::armNow);
        QCOMPARE(int(b.prepareLaunch().value()), int(LaunchMode::Trial));
        QVERIFY(b.rollback("trial.crash").ok());  // the marks of the last trial mean nothing for this one
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("saved by the operator"));
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.2.0"});
        QVERIFY(settled(fs));
    }

    // The journal cannot be read (or is damaged) when the trial fails, or after a restart: app.old/ is the one to start, and the version that
    // failed does not come back.
    void journalOfNoUseInATrial_data() {
        QTest::addColumn<bool>("damaged");
        QTest::newRow("cannot be read") << false;
        QTest::newRow("damaged, rollback renames blocked") << true;
    }
    void journalOfNoUseInATrial() {
        QFETCH(bool, damaged);
        const std::string journal = kRoot + "/update/journal.txt";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        fs.failOps = {"mv " + kRoot + "/app " + kRoot + "/app.failed"};
        if (!damaged) {
            fs.unreadable.insert(journal);
            fs.failOps.insert("write " + journal);
        }
        QVERIFY(!a.rollback("trial.crash").ok());
        QVERIFY(a.mustStartOldTree());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        if (damaged) fs.files[journal] = std::string(40, '\0');
        for (int restart = 0; restart < 2; ++restart) {
            UpdateApplier b(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!b.prepareLaunch().ok());
            QVERIFY(b.mustStartOldTree());
        }
        fs.files[kData + "/config.json"] = "saved by the operator";
        fs.unreadable.clear();
        fs.failOps.clear();
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("saved by the operator"));
        QVERIFY(settled(fs));
    }

    // Ruling 48, through a rollback that adds a version to a damaged list.
    void rewritingTheBadListKeepsItsValidLines_data() {
        QTest::addColumn<QByteArray>("text");
        QTest::newRow("garbage line") << QByteArray("mithnah-bad-versions 1\n1.0.5\n\x01\x02garbage\n1.0.6\n");
        QTest::newRow("blank lines, CR, spaces") << QByteArray("mithnah-bad-versions 1\r\n\r\n 1.0.5 \r\n\n1.0.6");
        QTest::newRow("header damaged") << QByteArray("mithnah-bad-ver\0\0\0\n1.0.5\n1.0.6\n", 31);
        QTest::newRow("bare CR and a double") << QByteArray("mithnah-bad-versions 1\nx\ry\n1.0.5\n1.0.5\n1.0.6\n");
    }
    void rewritingTheBadListKeepsItsValidLines() {
        QFETCH(QByteArray, text);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.files[kRoot + "/update/bad-versions.txt"] = text.toStdString();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        QVERIFY(a.rollback("trial.crash").ok());
        QCOMPARE(fs.files[kRoot + "/update/bad-versions.txt"], std::string("mithnah-bad-versions 1\n1.0.5\n1.0.6\n1.1.0\n"));
    }

    // N5: bad-versions.txt is there but cannot be read. It may name this very version: nothing is applied on that start, whether the update
    // is to be built or its swap resumed, and the list is never written over.
    void unreadableBadListAppliesNothing_data() {
        QTest::addColumn<bool>("swapPending");
        QTest::addColumn<bool>("spent");
        QTest::newRow("staged") << false << false;
        QTest::newRow("swap to be resumed") << true << false;
        QTest::newRow("three attempts used up") << false << true;
    }
    void unreadableBadListAppliesNothing() {
        QFETCH(bool, swapPending);
        QFETCH(bool, spent);
        const std::string list = kRoot + "/update/bad-versions.txt";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.files[list] = serializeBadVersions({"1.0.5"});
        auto start = [&] { return UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch(); };
        if (swapPending) {
            fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
            QVERIFY(!start().ok());
            fs.failPrefix.clear();
        }
        if (spent) {
            Journal j;
            j.version = "1.1.0";
            j.attempts = UpdateApplier::kMaxBuildAttempts;
            fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
        }
        fs.unreadable.insert(list);
        auto want = fs.files;
        want.erase(kRoot + "/update/armed");
        for (int i = 0; i < 3; ++i) {
            fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
            Result<LaunchMode> m = start();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(LaunchMode::Normal));
            QCOMPARE(fs.files, want);
        }
        fs.unreadable.clear();
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        QCOMPARE(int(start().value()), int(spent ? LaunchMode::Normal : LaunchMode::Trial));
        QCOMPARE(parseBadVersions(fs.files[list]), std::vector<std::string>{"1.0.5"});  // three failed builds bar nothing either
    }

    // N5, ruling 49 in a rollback: the old version is back at once and the caller need not wait, but the rollback stays open until the failed version could be added to the list.
    void unreadableBadListInARollback() {
        const std::string list = kRoot + "/update/bad-versions.txt";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.files[list] = serializeBadVersions({"1.0.5"});
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        fs.unreadable.insert(list);
        QVERIFY(!a.rollback("trial.crash").ok());
        QVERIFY(!a.prepareLaunch().ok());
        QVERIFY(a.onlyRecordsLeft());
        QCOMPARE(fs.files[list], serializeBadVersions({"1.0.5"}));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(!a.mustStartOldTree());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        fs.unreadable.clear();
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Normal));
        QVERIFY(!a.onlyRecordsLeft());
        QCOMPARE(parseBadVersions(fs.files[list]), (std::vector<std::string>{"1.0.5", "1.1.0"}));
        QVERIFY(settled(fs));
    }

    // README section 3b: the staged update is applied only with a marker for this version that both clocks call 0..10 minutes old.
    void armedMarker_data() {
        QTest::addColumn<QByteArray>("marker");
        QTest::addColumn<bool>("applied");
        auto row = [](const char* name, const std::string& text, bool applied) {
            QTest::newRow(name) << QByteArray::fromStdString(text) << applied;
        };
        const std::int64_t limit = 10 * 60 * 1000;
        row("fresh", test::armedText("1.1.0"), true);
        row("same millisecond", test::armedText("1.1.0", 0, 0), true);
        row("exactly 10 minutes", test::armedText("1.1.0", limit, limit), true);
        row("no marker", "", false);
        row("too old", test::armedText("1.1.0", limit + 1, limit + 1), false);
        row("clock set back over it (looks young, uptime says days)", test::armedText("1.1.0", 60000, 80000000), false);
        row("clock set forward meanwhile", test::armedText("1.1.0", 86400000, 1000), false);
        row("clock set back, marker in the future", test::armedText("1.1.0", -1, 1000), false);
        row("dead battery: clock back at the factory date", test::armedText("1.1.0", -500000000000, 1000), false);
        row("PC restarted since (uptime in the future)", test::armedText("1.1.0", 60000, -1), false);
        row("other version", test::armedText("1.2.0"), false);
        row("cut short", test::armedText("1.1.0").substr(0, 40), false);
        row("trailing line", test::armedText("1.1.0") + "x 1\n", false);
        row("unknown format", "mithnah-armed 2" + test::armedText("1.1.0").substr(15), false);
        row("negative time", "mithnah-armed 1\nversion 1.1.0\nutc_ms -5\nuptime_ms 5\n", false);
        row("huge time", "mithnah-armed 1\nversion 1.1.0\nutc_ms 99999999999999999999999\nuptime_ms 5\n", false);
    }
    void armedMarker() {
        QFETCH(QByteArray, marker);
        QFETCH(bool, applied);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        if (marker.isEmpty()) fs.files.erase(kRoot + "/update/armed");
        else fs.files[kRoot + "/update/armed"] = marker.toStdString();
        const auto before = fs.files;
        Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(m.value() == LaunchMode::Trial, applied);
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string(applied ? "1.1.0" : "1.0.0"));
        QVERIFY(!fs.exists(kRoot + "/update/armed"));  // used up, or deleted
        if (applied) return;
        // Not a refusal: everything but the marker is as before, and the update is applied once the app arms it.
        auto want = before;
        want.erase(kRoot + "/update/armed");
        QCOMPARE(fs.files, want);
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
    }

    void noClockMeansNotArmed() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData).prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
    }

    // A marker that cannot be deleted does not keep the app from starting, and a marker with nothing staged is dropped.
    void markerLeftovers() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        fs.failPrefix = "rm " + kRoot + "/update/armed";
        QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        fs.failPrefix.clear();
        QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        QVERIFY(!fs.exists(kRoot + "/update/armed"));
    }

    // A fault anywhere, and the PC comes back only after the marker ran out (power back before fajr): the start never builds or swaps. It
    // gives a complete app/ at once: the old one, or the new one if the swap was already through. Armed again, the update completes.
    void faultThenMarkerExpired_data() { cleanRunsConverge_data(); }
    void faultThenMarkerExpired() {
        QFETCH(int, kind);
        QFETCH(int, outcome);
        Checker c;
        int total = 0, waiting = 0;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind(kind));
            boot(probe, Outcome(outcome));
            total = probe.ops;
        }
        for (int k = 0; k <= total; ++k) {
            for (Fault f : {Fault::CutBefore, Fault::CutAfter, Fault::Torn, Fault::FailOnce}) {
                FakeFileSystem fs;
                putInstall(fs, StagingKind(kind));
                fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
                fs.faultAt = k;
                fs.fault = f;
                c.context = std::string("expired ") + faultName(f) + "@" + std::to_string(k);
                boot(fs, Outcome(outcome));
                fs.revive();
                if (fs.files.count(kRoot + "/update/armed")) fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0", 3600000, 3600000);
                const bool swapped = versionAt(fs, kRoot + "/app") == "1.1.0";
                fs.opLog.clear();
                Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
                if (!m) c.note("start after expiry failed");
                if (versionAt(fs, kRoot + "/app").empty()) c.note("app/ not complete after expiry");
                if (m && !swapped && m.value() != LaunchMode::Normal) c.note("applied without a valid marker");
                if (!swapped)
                    for (const std::string& op : fs.opLog)
                        if (op.compare(0, 3, "cp ") == 0) c.note("copied files without a valid marker: " + op);
                if (fs.files.count(kRoot + "/update/staging/staging.txt")) {
                    ++waiting;
                    arm(fs);  // the app's next quiet moment
                }
                recover(fs, Outcome(outcome));
                c.finalState(fs, Outcome(outcome));
            }
        }
        QVERIFY(waiting > 0);
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // A swap was blocked; before it is armed again the app stages 1.2.0 instead, or withdraws the update: the old app.new/ is dropped.
    void blockedSwapReplacedByAnotherUpdate() {
        for (bool withdrawn : {false, true}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
            QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            fs.failPrefix.clear();
            QVERIFY(fs.exists(kRoot + "/app.new"));
            (void)fs.removeTree(kRoot + "/update/staging");
            if (!withdrawn) {
                putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
                fs.files[kRoot + "/update/armed"] = test::armedText("1.2.0");
            }
            Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(withdrawn ? LaunchMode::Normal : LaunchMode::Trial));
            QCOMPARE(parseManifest(fs.files[kRoot + "/app/.mithnah-tree"], ManifestKind::Tree).value().version,
                     std::string(withdrawn ? "1.0.0" : "1.2.0"));
            QVERIFY(!fs.exists(kRoot + "/app.new"));
        }
    }

    // The installer put 2.0.0 in place but could not delete update/ (an open handle): nothing left there may bring an older version back.
    void leftoversNeverDowngradeAFreshInstall_data() {
        QTest::addColumn<QString>("phase");
        for (const char* p : {"build", "swap", "trial", "rollback", "rollback, settings were back"}) QTest::newRow(p) << p;
    }
    void leftoversNeverDowngradeAFreshInstall() {
        QFETCH(QString, phase);
        const Version fresh{"2.0.0", kV1.files};
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);  // staged and armed 1.1.0
        putTree(fs, kRoot + "/app", fresh);
        putTree(fs, kRoot + "/app.new", kV2);
        fs.files[kRoot + "/update/snapshot/config.json"] = "settings of the version before";
        Journal j;
        j.version = "1.1.0";
        j.previous = "1.0.0";
        j.attempts = phase == "trial" ? UpdateApplier::kMaxTrialStarts : 1;  // the trial would be rolled back at once
        j.phase = phase == "build" ? Phase::Build : phase == "swap" ? Phase::Swap : phase == "trial" ? Phase::Trial : Phase::Rollback;
        j.restored = phase.endsWith("were back");
        fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
        for (int i = 0; i < 3; ++i) {
            Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(LaunchMode::Normal));
            QCOMPARE(fs.files[kRoot + "/app/.mithnah-tree"], serializeTree(manifestOf(fresh)));
            QVERIFY(fs.files[kRoot + "/app/mithnah.exe"] == fresh.files.at("mithnah.exe"));
            QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        }
        QVERIFY(settled(fs));
    }

    // N3 where the installer put the PREVIOUS version (1.0.0) back over a blocked rollback of 1.1.0: our own renames never leave app.old/
    // behind, nor the settings still to be restored, so neither the tree nor the settings are touched.
    void leftoverRollbackAfterReinstallingThePreviousVersion() {
        for (int state = 0; state < 4; ++state) {
            const bool oldTreeLeft = state & 1, restored = state & 2;
            FakeFileSystem fs;
            putTree(fs, kRoot + "/app", kV1);
            if (oldTreeLeft) putTree(fs, kRoot + "/app.old", kV0);
            fs.files[kData + "/config.json"] = "new settings";
            fs.files[kRoot + "/update/snapshot/config.json"] = "old settings";
            Journal j;
            j.phase = Phase::Rollback;
            j.version = "1.1.0";
            j.previous = "1.0.0";
            j.attempts = 1;
            j.reason = "trial.crash";
            j.restored = restored;
            fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.mustStartOldTree());
            QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Normal));
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
            QCOMPARE(fs.files[kData + "/config.json"], std::string("new settings"));
            QVERIFY(settled(fs));
        }
    }

    // A leftover journal that cannot even be deleted: the fresh install is started, never the stale app.old/.
    void undeletableForeignJournalStartsTheFreshInstall() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", Version{"2.0.0", kV1.files});
        putTree(fs, kRoot + "/app.old", kV0);
        Journal j;
        j.phase = Phase::Rollback;
        j.version = "1.1.0";
        j.previous = "1.0.0";
        fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
        fs.failPrefix = "rm " + kRoot + "/update/journal.txt";
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(!a.prepareLaunch().ok());
        QVERIFY(!a.mustStartOldTree());
    }

    // app/ without a tree file (an installer that does not write it) has no known version: an update is applied, not refused.
    void unknownInstalledVersionIsOlder() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.files.erase(kRoot + "/app/.mithnah-tree");
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
    }

    // A rename of a rollback is blocked: the old version is going to run from app.old/, so it must already have its own data and the
    // version must be marked; when the rename works, nothing the operator did meanwhile is lost, not even a newly staged update.
    void blockedRollbackLeavesTheOldVersionItsData_data() {
        QTest::addColumn<QStringList>("blocked");
        const QString first = QStringLiteral("mv /inst/app /inst/app.failed"), second = QStringLiteral("mv /inst/app.old /inst/app");
        QTest::newRow("first rename") << QStringList{first};
        QTest::newRow("second rename") << QStringList{second};
        QTest::newRow("both renames") << QStringList{first, second};
    }
    void blockedRollbackLeavesTheOldVersionItsData() {
        QFETCH(QStringList, blocked);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        for (const QString& op : blocked) fs.failOps.insert(op.toStdString());
        QVERIFY(!a.rollback("trial.crash").ok());
        QVERIFY(a.mustStartOldTree());
        QCOMPARE(versionAt(fs, kRoot + "/app.old"), std::string("1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.1.0"});
        fs.files[kData + "/config.json"] = "cfg-changed-by-the-operator";
        putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
        QVERIFY(!a.prepareLaunch().ok());
        QVERIFY(a.mustStartOldTree());
        fs.failOps.clear();
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        QVERIFY(!a.mustStartOldTree());
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-by-the-operator"));
        QVERIFY(fs.files.count(kRoot + "/update/staging/staging.txt"));
        QVERIFY(!fs.files.count(kRoot + "/update/journal.txt"));
    }

    // Reviewer B's probe: random chains of 1-6 faults over many starts, both outcomes, with the operator editing settings while the old
    // version runs. The tree invariant holds after every operation and every chain settles on the right version.
    void randomFaultChains() {
        std::mt19937 g(12345);
        Checker c;
        int staleSettings = 0;
        const int kRuns = 5000;
        for (int it = 0; it < kRuns; ++it) {
            const bool healthy = g() & 1;
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            fs.afterOp = [&](const std::string& op) { c.invariant(fs, op); };
            std::string config = "cfg-original";
            c.context = "chain " + std::to_string(it) + (healthy ? " healthy" : " failing");
            const int faults = 1 + static_cast<int>(g() % 6);
            for (int b = 0; b < 30; ++b) {
                fs.revive();
                fs.ops = 0;
                fs.opLog.clear();
                if (b < faults) {
                    fs.faultAt = static_cast<int>(g() % 34);
                    fs.fault = Fault(1 + g() % 4);
                    c.context += " " + std::string(faultName(fs.fault)) + "@" + std::to_string(fs.faultAt);
                }
                UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                Result<LaunchMode> m = a.prepareLaunch();
                if (fs.dead) continue;
                if (m && m.value() == LaunchMode::Trial) {
                    fs.files[kData + "/config.json"] = "migrated";
                    if (healthy) (void)a.confirm();
                    else (void)a.rollback("trial.crash");
                    continue;
                }
                const std::string v = versionAt(fs, kRoot + (a.mustStartOldTree() ? "/app.old" : "/app"));
                if (v.empty()) c.note("nothing to start");
                if (!m) {
                    config = v == "1.0.0" ? "user" + std::to_string(b) : config;
                    fs.files[kData + "/config.json"] = v == "1.0.0" ? config : "migrated";
                }
                // The app's next quiet moment.
                if (fs.files.count(kRoot + "/update/staging/staging.txt")) arm(fs);
                else if (m && b >= faults) break;
            }
            const std::string v = versionAt(fs, kRoot + "/app");
            if (!settled(fs)) c.note("did not settle");
            if (v.empty()) c.note("app/ is not complete");
            if (!healthy && v == "1.1.0") c.note("failed version kept");
            if (v == "1.0.0" && fs.files[kData + "/config.json"] != config) ++staleSettings;
        }
        qInfo("random chains: %d runs, settings of a half-finished rollback lost in %d", kRuns, staleSettings);
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // Reviewer B's probe: each distinct operation fails for n starts in a row, then works. Something complete is startable every time.
    void persistentFailures() {
        std::set<std::string> ops;
        for (bool healthy : {true, false}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            boot(fs, healthy ? Outcome::Healthy : Outcome::FailsTrial);
            ops.insert(fs.opLog.begin(), fs.opLog.end());
        }
        Checker c;
        for (bool healthy : {true, false}) {
            for (const std::string& op : ops) {
                for (int n : {1, 2, 4, 9, 14}) {
                    FakeFileSystem fs;
                    putInstall(fs, StagingKind::Full);
                    c.context = std::string(healthy ? "healthy" : "failing") + ", '" + op + "' fails " + std::to_string(n) + " times";
                    bool failedTrial = false;
                    for (int b = 0; b < 30; ++b) {
                        fs.failPrefix = b < n ? op : "";
                        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                        Result<LaunchMode> m = a.prepareLaunch();
                        const std::string v = versionAt(fs, kRoot + (a.mustStartOldTree() ? "/app.old" : "/app"));
                        if (v.empty()) c.note("nothing to start");
                        if (failedTrial && v != "1.0.0") c.note("the failed version would be started again");
                        if (m && m.value() == LaunchMode::Trial) {
                            if (healthy) (void)a.confirm();
                            else (void)a.rollback("trial.crash");
                            failedTrial = !healthy;
                        }
                        if (fs.files.count(kRoot + "/update/staging/staging.txt"))
                            arm(fs);
                    }
                    if (!settled(fs)) c.note("did not settle");
                    const std::string v = versionAt(fs, kRoot + "/app");
                    if (v.empty()) c.note("app/ is not complete");
                    if (!healthy && v != "1.0.0") c.note("failed version kept");
                }
            }
        }
        QVERIFY2(c.failures.empty(), c.failures.empty() ? "" : c.failures.front().c_str());
    }

    // Reviewer B's probe: the journal is damaged after any operation (cut in half, zeroed, one bit flipped): there is always an app/ to start.
    void damagedJournal() {
        int total = 0, runs = 0;
        {
            FakeFileSystem probe;
            putInstall(probe, StagingKind::Full);
            boot(probe, Outcome::FailsTrial);
            total = probe.ops;
        }
        for (int k = 0; k < total; ++k) {
            for (int how = 0; how < 3; ++how) {
                FakeFileSystem fs;
                putInstall(fs, StagingKind::Full);
                fs.faultAt = k;
                fs.fault = Fault::CutAfter;
                boot(fs, Outcome::FailsTrial);
                auto j = fs.files.find(kRoot + "/update/journal.txt");
                if (j == fs.files.end()) continue;
                if (how == 0) j->second = j->second.substr(0, j->second.size() / 2);
                if (how == 1) j->second = std::string(j->second.size(), '\0');
                if (how == 2) j->second[20] ^= 1;
                fs.revive();
                for (int b = 0; b < 6; ++b) {
                    UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                    Result<LaunchMode> m = a.prepareLaunch();
                    QVERIFY2(!versionAt(fs, kRoot + "/app").empty(), qPrintable(QStringLiteral("op %1, damage %2").arg(k).arg(how)));
                    if (m && m.value() == LaunchMode::Trial) (void)a.confirm();
                }
                ++runs;
            }
        }
        QVERIFY(runs > 50);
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
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        fs.failPrefix = "mv " + kRoot + "/app.new " + kRoot + "/app";  // now the second rename fails: undone at once
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        fs.failPrefix.clear();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(!a.prepareLaunch().ok());
        }
        fs.files[kData + "/config.json"] = "cfg-changed-meanwhile";
        fs.failPrefix.clear();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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
        QTest::newRow("snapshot") << "mv /inst/update/snapshot";
        QTest::newRow("first rename") << "mv /inst/app /inst/app.failed";
        QTest::newRow("second rename") << "mv /inst/app.old /inst/app";
        QTest::newRow("every rename") << "mv ";
    }
    void resumedRollbackRestoresTheSnapshotOnce() {
        QFETCH(QString, blocked);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(a.prepareLaunch().ok());
        fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        fs.failPrefix = blocked.toStdString();
        const bool finished = a.rollback("trial.crash").ok();
        QCOMPARE(finished, blocked == "mv /inst/update/snapshot");  // the journal records the restore, the snapshot need not be renamed
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-original"));
        fs.files[kData + "/config.json"] = "cfg-changed-after-rollback";
        for (int i = 0; i < 3; ++i) (void)UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-after-rollback"));
        fs.failPrefix.clear();
        UpdateApplier b(fs, kRoot, kData, {}, test::armNow);
        QVERIFY(b.prepareLaunch().ok());
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg-changed-after-rollback"));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        QVERIFY(settled(fs));
        QVERIFY(!fs.exists(kRoot + "/update/snapshot") && !fs.exists(kRoot + "/update/snapshot.tmp"));
    }

    // N4 at every step: operation k of a rollback fails, and the same operation keeps failing for three more starts. From the moment the
    // settings are back and a start of the old version is allowed, what the operator saves survives to the end.
    void operatorSettingsSurviveEveryFailedStep() {
        FakeFileSystem trial;
        putInstall(trial, StagingKind::Full);
        QVERIFY(UpdateApplier(trial, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        trial.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
        trial.files[kData + "/secrets.json"] = "secrets-migrated-by-1.1.0";
        trial.ops = 0;
        trial.opLog.clear();
        FakeFileSystem probe = trial;
        QVERIFY(UpdateApplier(probe, kRoot, kData, {}, test::armNow).rollback("trial.crash").ok());
        int edited = 0;
        for (int k = 0; k < probe.ops; ++k) {
            const std::string op = probe.opLog[static_cast<std::size_t>(k)];
            for (bool once : {true, false}) {
                FakeFileSystem fs = trial;
                fs.faultAt = k;
                fs.fault = Fault::FailOnce;
                (void)UpdateApplier(fs, kRoot, kData, {}, test::armNow).rollback("trial.crash");
                std::string operatorSaved;
                for (int start = 0; start < 5; ++start) {
                    if (!once) fs.failOps = start < 3 ? std::set<std::string>{op} : std::set<std::string>{};
                    if (fs.files[kData + "/config.json"] == "cfg-original" && fs.files[kData + "/secrets.json"] == "secrets-original") {
                        operatorSaved = "saved by the operator";
                        fs.files[kData + "/config.json"] = operatorSaved;
                        ++edited;
                    }
                    Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
                    if (m && m.value() == LaunchMode::Trial) (void)UpdateApplier(fs, kRoot, kData, {}, test::armNow).rollback("trial.crash");
                    if (!operatorSaved.empty())
                        QVERIFY2(fs.files[kData + "/config.json"] == operatorSaved, (op + (once ? " failed once" : " kept failing")).c_str());
                }
                QVERIFY2(!operatorSaved.empty() && settled(fs), op.c_str());
                QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
            }
        }
        QVERIFY(edited >= 2 * probe.ops);
    }

    // A swap that stays blocked is given up after a bounded number of tries (every start would otherwise re-verify and wait again).
    void blockedSwapIsGivenUp() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.failPrefix = "mv " + kRoot + "/app " + kRoot + "/app.old";
        int errors = 0;
        for (int i = 0; i < 20; ++i) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            if (!a.prepareLaunch().ok()) ++errors;
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
        }
        QCOMPARE(errors, UpdateApplier::kMaxSwapAttempts);
        QVERIFY(settled(fs));
        QCOMPARE(fs.files[kRoot + "/update/last-result.txt"], serializeLastResult({"rejected", "1.1.0", kErrBuildIo, 1}));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));  // not the version's fault: it may be staged again
    }

    // The app may stage the next update any time after it reported healthy: confirming the trial never touches staging/.
    void confirmLeavesANewerStagedUpdateAlone() {
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QVERIFY(!fs.exists(kRoot + "/update/staging"));  // consumed before the new version starts
        fs.files[kRoot + "/update/staging/staging.txt"] = "the next update";
        QVERIFY(a.confirm().ok());
        QCOMPARE(fs.files[kRoot + "/update/staging/staging.txt"], std::string("the next update"));
    }

    // A power cut inside confirm(), before the commit point (snapshot/ renamed), starts the trial again; if that start fails, the rollback must still have the whole snapshot.
    void cutInsideConfirmKeepsTheSnapshot() {
        for (int k = 0; k < 8; ++k) {
            for (Fault f : {Fault::CutBefore, Fault::CutAfter, Fault::Torn}) {
                FakeFileSystem fs;
                putInstall(fs, StagingKind::Full);
                UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                QVERIFY(a.prepareLaunch().ok());
                fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
                fs.faultAt = fs.ops + k;
                fs.fault = f;
                (void)a.confirm();
                const bool confirmed = !fs.files.count(kRoot + "/update/journal.txt") || !fs.exists(kRoot + "/update/snapshot");
                fs.revive();
                UpdateApplier b(fs, kRoot, kData, {}, test::armNow);
                Result<LaunchMode> m = b.prepareLaunch();
                QVERIFY(m.ok());
                if (confirmed) {
                    QCOMPARE(int(m.value()), int(LaunchMode::Normal));
                    QVERIFY(settled(fs));
                    continue;
                }
                QCOMPARE(int(m.value()), int(LaunchMode::Trial));
                QVERIFY(b.rollback("trial.crash").ok());
                QVERIFY2(fs.files[kData + "/config.json"] == "cfg-original",
                         qPrintable(QStringLiteral("%1@%2: config not restored").arg(QLatin1String(faultName(f))).arg(k)));
            }
        }
    }

    // Rulings 89, 99, 102: packages of one version that were damaged after staging are counted in a row, whatever the damage, also when the app
    // deletes last-result.txt. Another version or a healthy one ends the series; a build that a power cut ended has its own.
    void discardsAreCountedInARow() {
        const std::string result = kRoot + "/update/last-result.txt", exe = kRoot + "/update/staging/files/mithnah.exe";
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        auto discard = [&](const std::string& version, bool gone) {
            putStaging(fs, Version{version, kV2.files}, StagingKind::Full);
            if (gone) fs.files.erase(exe);
            else fs.files[exe] = std::string(fs.files[exe].size(), '\0');
            arm(fs, version);
            fs.files.erase(result);
            const Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
            return m.ok() && m.value() == LaunchMode::Normal && !fs.exists(kRoot + "/update/staging") && !fs.exists(kRoot + "/update/journal.txt") &&
                   !fs.exists(kRoot + "/update/bad-versions.txt");
        };
        auto said = [&](const char* version, const char* reason, int count) {
            return fs.files[result] == std::string("mithnah-update-result 1\nresult rejected\nversion ") + version + "\nreason " + reason + "\ncount " +
                                           std::to_string(count) + "\n";
        };
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 1));
        QVERIFY(discard("1.1.0", true) && said("1.1.0", "staging.incomplete", 2));
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 3));
        QVERIFY(discard("1.2.0", true) && said("1.2.0", "staging.incomplete", 1));
        QVERIFY(discard("1.1.0", true) && said("1.1.0", "staging.incomplete", 1));
        // A cut build in between counts for itself only.
        putStaging(fs, kV2, StagingKind::Full);
        arm(fs);
        fs.ops = 0;
        fs.faultAt = 8;
        fs.fault = Fault::CutBefore;
        (void)UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        QVERIFY(fs.dead);
        fs.revive();
        QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        QCOMPARE(fs.files[result], serializeLastResult({"postponed", "1.1.0", kBuildInterrupted, 1}));
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 2));
        // Another version is being applied, and then the old one again: a new series.
        putStaging(fs, Version{"1.2.0", kV2.files}, StagingKind::Full);
        arm(fs, "1.2.0");
        fs.failPrefix = "cp ";
        QVERIFY(!UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        fs.failPrefix.clear();
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 1));
        // The count cannot be written: that holds nothing up.
        fs.failOps = {"write " + kRoot + "/update/discards.txt"};
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 2));
        fs.failOps.clear();
        // A descriptor that cannot be parsed names no version: a series of its own.
        for (int count = 1; count <= 2; ++count) {
            fs.files[kRoot + "/update/staging/staging.txt"] = std::string(200, '\0');
            QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
            QVERIFY(said("unknown", "staging.malformed", count));
        }
        QVERIFY(discard("1.1.0", false) && said("1.1.0", "staging.hash_mismatch", 1));
        // Healthy: nothing is left of it.
        putStaging(fs, kV2, StagingKind::Full);
        arm(fs);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
        QVERIFY(fs.exists(kRoot + "/update/discards.txt"));
        QVERIFY(a.confirm().ok());
        QVERIFY(!fs.exists(kRoot + "/update/discards.txt"));
    }

    // Ruling 100: the journal is missing or damaged after any operation of the update, as far as the power cut that did it let the launcher
    // get. Whatever the new version does, the old one's settings and a lit wall come out of it, and a good version is never barred.
    void lostJournalAtEveryStep_data() {
        QTest::addColumn<QString>("journal");
        QTest::addColumn<int>("outcome");
        for (const char* j : {"gone", "zeroed", "garbage"})
            for (Outcome o : {Outcome::Healthy, Outcome::FailsTrial})
                QTest::newRow(qPrintable(QStringLiteral("%1, %2").arg(QLatin1String(j), QLatin1String(o == Outcome::Healthy ? "good" : "bad")))) << j << int(o);
    }
    void lostJournalAtEveryStep() {
        QFETCH(QString, journal);
        QFETCH(int, outcome);
        const std::string path = kRoot + "/update/journal.txt";
        const bool good = Outcome(outcome) == Outcome::Healthy;
        FakeFileSystem probe;
        putInstall(probe, StagingKind::Full);
        boot(probe, Outcome(outcome));
        int trialsAgain = 0;
        for (int k = 0; k <= probe.ops; ++k) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            fs.faultAt = k;
            fs.fault = Fault::CutBefore;
            boot(fs, Outcome(outcome));
            fs.revive();
            const std::string where = "cut before " + (k < probe.ops ? probe.opLog[static_cast<std::size_t>(k)] : std::string("nothing"));
            const std::string before = fs.files.count(path) ? fs.files[path] : "";
            const bool confirmed = good && (fs.exists(kRoot + "/update/snapshot.confirmed") || fs.exists(kRoot + "/update/last-result.txt"));  // the notice will do
            if (journal == "gone") fs.files.erase(path);
            else fs.files[path] = journal == "zeroed" ? std::string(before.empty() ? 90 : before.size(), '\0') : "mithnah-journal 1\nphase tr";
            const bool onTrial = versionAt(fs, kRoot + "/app") == "1.1.0";
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            const Result<LaunchMode> m = a.prepareLaunch();
            QVERIFY2(m.ok(), where.c_str());
            if (onTrial && good && !confirmed) QVERIFY2(m.value() == LaunchMode::Trial, where.c_str());
            if (confirmed) QVERIFY2(m.value() == LaunchMode::Normal && versionAt(fs, kRoot + "/app") == "1.1.0", where.c_str());
            if (m.value() == LaunchMode::Trial) {
                ++trialsAgain;
                if (good) QVERIFY(a.confirm().ok());
                else QVERIFY(a.rollback("trial.crash").ok());
            }
            recover(fs, Outcome(outcome));
            if (!good) QVERIFY2(versionAt(fs, kRoot + "/app") == "1.0.0" && fs.files[kData + "/config.json"] == "cfg-original", where.c_str());
            else QVERIFY2(!fs.exists(kRoot + "/update/bad-versions.txt"), where.c_str());
            QVERIFY2(settled(fs), where.c_str());
        }
        QVERIFY(trialsAgain > 2);
    }

    // The healthy side of ruling 100: what a confirmed version leaves behind when it cannot be deleted never looks like an open trial, at any
    // number of starts, with the journal gone or damaged again. (Rename and deletion blocked: the journal itself says "confirmed".)
    void confirmedVersionIsNeverPutOnTrialAgain_data() {
        QTest::addColumn<QStringList>("blocked");
        const QString rename = "mv /inst/update/snapshot ", snapshot = "rm /inst/update/snapshot", journal = "rm /inst/update/journal.txt",
                      write = "write /inst/update/journal.txt";
        QTest::newRow("snapshot and all its names cannot be deleted") << QStringList{snapshot};
        QTest::newRow("nor renamed") << QStringList{snapshot, rename};
        QTest::newRow("journal cannot be deleted, snapshot not renamed") << QStringList{journal, rename};
        QTest::newRow("journal cannot be deleted nor written") << QStringList{journal, write};
        QTest::newRow("snapshot not renamed, journal cannot be written") << QStringList{write, rename};
        QTest::newRow("snapshot.returned of this very trial cannot be deleted") << QStringList{"rm /inst/update/snapshot.returned"};
    }
    void confirmedVersionIsNeverPutOnTrialAgain() {
        QFETCH(QStringList, blocked);
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(a.prepareLaunch().ok());
            for (const QString& b : blocked) fs.failPrefixes.insert(b.toStdString());
            if (blocked.contains("rm /inst/update/snapshot.returned")) fs.files[kRoot + "/update/snapshot.returned/.mithnah-trial"] = "1.1.0";
            (void)a.confirm();
        }
        fs.files.erase(kRoot + "/update/last-result.txt");
        fs.files[kData + "/config.json"] = "saved by the operator";
        for (int start = 0; start < 8; ++start) {
            if (start == 6) fs.failPrefixes.clear();
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            const Result<LaunchMode> m = a.prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(LaunchMode::Normal));
            QVERIFY(!a.mustStartOldTree());
        }
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("saved by the operator"));
        QVERIFY(!fs.exists(kRoot + "/update/bad-versions.txt"));
        QVERIFY(settled(fs));
        for (const char* left : {"", ".returned", ".restored", ".confirmed"}) QVERIFY(!fs.exists(kRoot + "/update/snapshot" + left));
    }

    // Ruling 101: a snapshot of an earlier trial that cannot be deleted says nothing about the next version, good or bad, journal there or not.
    void staleSnapshotNamesSayNothingAboutTheNextVersion_data() {
        QTest::addColumn<QString>("name");
        QTest::addColumn<bool>("good");
        QTest::addColumn<bool>("journalLost");
        for (const char* name : {"snapshot.restored", "snapshot.confirmed", "snapshot.returned"})
            for (bool good : {true, false})
                for (bool lost : {true, false})
                    QTest::newRow(qPrintable(QStringLiteral("%1, %2%3").arg(QLatin1String(name), QLatin1String(good ? "good" : "bad"), QLatin1String(lost ? ", journal lost" : ""))))
                        << name << good << lost;
    }
    void staleSnapshotNamesSayNothingAboutTheNextVersion() {
        QFETCH(QString, name);
        QFETCH(bool, good);
        QFETCH(bool, journalLost);
        const std::string stale = kRoot + "/update/" + name.toStdString();
        FakeFileSystem fs;
        putInstall(fs, StagingKind::Full);
        fs.files[stale + "/config.json"] = "ancient";
        fs.files[stale + "/.mithnah-trial"] = "0.9.5";
        fs.failPrefixes = {"rm " + stale};
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            const Result<LaunchMode> m = a.prepareLaunch();
            QVERIFY(m.ok());
            QCOMPARE(int(m.value()), int(LaunchMode::Trial));
            if (!journalLost) {
                fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
                QVERIFY(good ? a.confirm().ok() : a.rollback("trial.crash").ok());
            }
        }
        if (journalLost) {
            fs.files.erase(kRoot + "/update/journal.txt");
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
            fs.files[kData + "/config.json"] = "cfg-migrated-by-1.1.0";
            QVERIFY(good ? a.confirm().ok() : a.rollback("trial.crash").ok());
        }
        for (int start = 0; start < 3; ++start) QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(versionAt(fs, kRoot + "/app"), std::string(good ? "1.1.0" : "1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string(good ? "cfg-migrated-by-1.1.0" : "cfg-original"));
        const std::vector<std::string> bad = parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]);
        QCOMPARE(std::count(bad.begin(), bad.end(), "1.1.0"), good ? 0 : 1);
        QVERIFY(settled(fs));
    }

    // A confirmed version, a snapshot name of an older trial that cannot be deleted, and app/.mithnah-tree cannot be read: not an open trial. Right
    // after a failure whose journal was lost it is one, and the old version runs meanwhile.
    void staleSnapshotNameAndAnUnreadableTree() {
        for (const char* name : {"snapshot", "snapshot.restored", "snapshot.returned"}) {
            for (bool stale : {true, false}) {
                FakeFileSystem fs;
                putTree(fs, kRoot + "/app", kV2);
                putTree(fs, kRoot + "/app.old", kV1);
                fs.files[kRoot + "/update/" + name + "/.mithnah-trial"] = stale ? "0.9.5" : "1.1.0";
                fs.failPrefixes = {"rm " + kRoot + "/update/" + name};
                fs.unreadable.insert(kRoot + "/app/.mithnah-tree");
                UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                QCOMPARE(a.prepareLaunch().ok(), stale);
                QCOMPARE(a.mustStartOldTree(), !stale);
                QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.1.0"));
            }
        }
    }

    // A rollback that went on after its journal was lost, while app.old/ could not say its version, and whose list could not be written: the next
    // start takes the journal for another install's, and still lists the version that failed.
    void failureIsListedAlthoughTheRollbackJournalLooksForeign() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        Journal j;
        j.phase = Phase::Rollback;
        j.version = "1.1.0";
        j.reason = "trial.crash";
        j.restored = true;  // previous: unknown
        fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
        fs.files[kRoot + "/update/snapshot.restored/.mithnah-trial"] = "1.1.0";
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.1.0"});
        QVERIFY(settled(fs) && !fs.exists(kRoot + "/update/snapshot.restored"));
    }

    // The list could not be written in a rollback, so the rollback stayed open; then its journal is lost. snapshot.restored/ still says who failed.
    void failureIsListedAlthoughTheRollbackJournalIsLost() {
        for (bool zeroed : {false, true}) {
            FakeFileSystem fs;
            putInstall(fs, StagingKind::Full);
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(a.prepareLaunch().ok());
            fs.failPrefixes = {"write " + kRoot + "/update/bad-versions.txt"};
            QVERIFY(!a.rollback("trial.crash").ok());
            QCOMPARE(versionAt(fs, kRoot + "/app"), std::string("1.0.0"));
            if (zeroed) fs.files[kRoot + "/update/journal.txt"] = std::string(90, '\0');
            else fs.files.erase(kRoot + "/update/journal.txt");
            for (int start = 0; start < 3; ++start)  // still not: it waits, the wall does not
                QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
            QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
            fs.failPrefixes.clear();
            QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Normal));
            QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.1.0"});
            QVERIFY(settled(fs) && !fs.exists(kRoot + "/update/snapshot.restored"));
        }
    }

    // Leftovers that cannot be deleted (a handle still open) never stop an idle start.
    void undeletableLeftoversDoNotBlockAnIdleStart() {
        FakeFileSystem fs;
        putTree(fs, kRoot + "/app", kV1);
        putTree(fs, kRoot + "/app.failed", kV2);
        fs.failPrefix = "rm " + kRoot + "/app.failed";
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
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
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        QCOMPARE(fs.ops, 0);
    }
};

QTEST_GUILESS_MAIN(TestLauncherFaultInjection)
#include "test_launcher_fault_injection.moc"
