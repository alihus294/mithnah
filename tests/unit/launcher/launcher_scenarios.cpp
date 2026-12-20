#include "launcher_scenarios.h"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "fake_file_system.h"
#include "launcher/client/events.h"
#include "launcher/client/exit_codes.h"
#include "launcher/core/data_dir.h"
#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"
#include "launcher/core/supervisor.h"

namespace mithnah::launcher::test {

namespace {

const std::string kRoot = "/inst";
const std::string kData = "/data";

// ------------------------------------------------------------------------------------------------------------------------------------------
// The log as launcher.log holds it: the launcher's own Log::line (launcher/win/util.cpp) stamps each line with the local time. Here the stamp
// follows the scripted host's clock from 02:11:04.000 on 2026-12-20 (inside the update window), and moves on by at least a millisecond per line.
class Recorder {
public:
    explicit Recorder(const std::int64_t* clock) : clock_(clock), origin_(*clock) {}
    void add(const std::string& text) {
        last_ = std::max(*clock_ - origin_, last_ + 1);
        const std::int64_t t = kBaseMs + last_;
        const unsigned ms = static_cast<unsigned>(t % 1000), s = static_cast<unsigned>(t / 1000 % 60), m = static_cast<unsigned>(t / 60000 % 60),
                       h = static_cast<unsigned>(t / 3600000 % 24);
        log_ += stampedLine(2026, 12, 20, h, m, s, ms, text);
    }
    const std::string& log() const { return log_; }

private:
    static constexpr std::int64_t kBaseMs = ((2 * 60 + 11) * 60 + 4) * 1000;
    const std::int64_t* clock_;
    std::int64_t origin_;
    std::int64_t last_ = -1;
    std::string log_;
};

// ------------------------------------------------------------------------------------------------------------------------------------------
// The install folder: three known versions (the same shape as the fault-injection test's), a staged update, the data folder.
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

const Version kPrev{"0.9.0", {{"mithnah.exe", "exe-0.9"}, {"lib/a.dll", "a0"}}};
const Version kOld{"1.0.0",
                   {{"mithnah.exe", "exe-1.0-xxxxxxxx"},
                    {"Qt5Core.dll", "qtcore-1-yyyyyyyyyyyy"},
                    {"platforms/qwindows.dll", "plat-1"},
                    {"content/pack.bin", std::string(300, 'p')},
                    {"same.txt", "same"}}};
const Version kNew{"1.0.1",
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

// The staged package of kNew: a delta against kOld (what the rehearsal stages), only the files that changed.
void putStaging(FakeFileSystem& fs) {
    std::string text = serializeTree(manifestOf(kNew));
    text.replace(0, std::string("mithnah-tree 1").size(), "mithnah-staging 1");
    text.insert(text.find('\n', text.find("version ")) + 1, "base " + kOld.name + "\n");
    const std::string st = kRoot + "/update/staging";
    fs.files[st + "/staging.txt"] = text;
    for (const auto& f : kNew.files) {
        auto old = kOld.files.find(f.first);
        if (old != kOld.files.end() && old->second == f.second) continue;
        fs.files[st + "/files/" + f.first] = f.second;
    }
}

// What the app writes right before it exits 75 (README section 3b), a second ago on both clocks.
void arm(FakeFileSystem& fs) { fs.files[kRoot + "/update/armed"] = armedText(kNew.name, 1000, 1000); }

struct World {
    bool previous = false;  ///< app.old/ holds 0.9.0 (a second update; the rehearsal's install has none)
    bool staged = false;    ///< update/staging holds 1.0.1
    bool armed = false;     ///< and the app has said "now"
};

void putInstall(FakeFileSystem& fs, const World& w) {
    putTree(fs, kRoot + "/app", kOld);
    if (w.previous) putTree(fs, kRoot + "/app.old", kPrev);
    fs.dirs.insert(kRoot + "/update");
    if (w.staged) putStaging(fs);
    if (w.armed) arm(fs);
    fs.files[kData + "/config.json"] = "cfg-original";
    fs.files[kData + "/secrets.json"] = "secrets-original";
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// The host: the app's runs are scripted, the clock is fake. One Step is one thing that happens `at` ms after the app was started.
struct Step {
    std::int64_t at;
    HostEvent event;
    int exitCode = 0;
    std::int64_t jumpMs = 0;           // Timeout only: the machine sleeps here and wakes this much later
    std::function<void()> then = {};   // what the app does as it happens (the marker it writes before exit 75)
};

struct Run {
    std::vector<Step> steps;  // without an Exited the app hangs silently until it is killed
    bool startFails = false;
};

class ScriptedHost : public Host {
public:
    std::int64_t clock = 1000000;
    std::deque<Run> runs;
    FakeFileSystem* fs = nullptr;
    int maxSleeps = 40;  // ends a supervisor that only ever retries

    std::int64_t nowMs() override { return clock; }
    common::Status startApp(AppTree tree) override {
        if (runs.empty()) {
            current_ = Run{{{0, HostEvent::Exited, 0}}, false};  // out of script: the operator quits at once
        } else {
            current_ = runs.front();
            runs.pop_front();
        }
        if (current_.startFails) return common::Status::failure("fake.start", "cannot start");
        if (fs && !fs->exists(kRoot + (tree == AppTree::Current ? "/app" : "/app.old") + "/mithnah.exe")) return common::Status::failure("fake.start", "no exe");
        start_ = clock;
        next_ = 0;
        running_ = true;
        return common::Status::success();
    }
    HostWait waitApp(std::int64_t until) override {
        if (!running_) return {HostEvent::Exited, 1};
        if (next_ < current_.steps.size()) {
            const Step& s = current_.steps[next_];
            if (s.event == HostEvent::Timeout && s.jumpMs > 0 && start_ + s.at <= until) {
                ++next_;
                clock = std::max(clock, start_ + s.at) + s.jumpMs;
                return {HostEvent::Timeout, 0};
            }
            if (start_ + s.at <= until) {
                ++next_;
                clock = std::max(clock, start_ + s.at);
                if (s.event == HostEvent::Exited) running_ = false;
                if (s.then) s.then();
                return {s.event, s.exitCode};
            }
        }
        clock = std::max(clock, until);
        return {HostEvent::Timeout, 0};
    }
    void requestQuit() override {
        if (running_) current_.steps.insert(current_.steps.begin() + static_cast<long>(next_), Step{clock - start_ + 300, HostEvent::Exited, 0});
    }
    void killApp() override { running_ = false; }
    bool sleepUntil(std::int64_t until) override {
        clock = std::max(clock, until);
        return ++sleeps_ < maxSleeps;
    }
    void releaseTree() override {}

private:
    Run current_;
    std::int64_t start_ = 0;
    std::size_t next_ = 0;
    bool running_ = false;
    int sleeps_ = 0;
};

class NoUi : public Ui {
public:
    void showSplash(int) override {}
    void hideSplash() override {}
};

// ------------------------------------------------------------------------------------------------------------------------------------------
// One start of launcher.exe, as launcher/main.cpp does it: the start line, the data folder line, the supervisor, the exit line.
struct Env {
    FakeFileSystem fs;
    ScriptedHost host;
    Recorder rec{&host.clock};
    SupervisorConfig config;
    const char* dataDirSource = "appdata";

    Env() { host.fs = &fs; }

    int launch() {
        rec.add(startLine(544));
        rec.add(dataDirLine(dataDirSource));
        auto log = [this](const std::string& line) { rec.add(line); };
        UpdateApplier applier(fs, kRoot, kData, log, armNow);
        NoUi ui;
        Supervisor supervisor(applier, host, ui, config, log);
        const int code = supervisor.run();
        rec.add(exitLine(code));
        return code;
    }
};

// Heartbeats every `every` ms from `from` to `to`, then one more step.
std::vector<Step> beats(std::int64_t from, std::int64_t to, std::int64_t every = 5000) {
    std::vector<Step> out;
    for (std::int64_t t = from; t <= to; t += every) out.push_back({t, HostEvent::Heartbeat});
    return out;
}

Run healthyRun(std::int64_t endAt, HostEvent end, int exitCode = 0, std::function<void()> then = {}) {
    Run r;
    r.steps.push_back({1000, HostEvent::Heartbeat});
    r.steps.push_back({1500, HostEvent::Healthy});
    for (const Step& b : beats(6000, endAt - 1, 5000)) r.steps.push_back(b);
    r.steps.push_back({endAt, end, exitCode, 0, std::move(then)});
    return r;
}

Scenario done(const char* name, const char* title, Env& e, const std::vector<EventName>& emits = {}, const std::vector<std::string>& lines = {}) {
    Scenario s{name, title, e.rec.log(), {}, lines};
    for (const EventName& n : emits) s.emits.push_back(n.text());
    return s;
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// The scenarios. Each is one story; together they make the launcher write every name of launcher/client/events.h.

// A wall that runs and runs: what the acceptance run's ten minutes and the soak read.
Scenario steadyRun() {
    Env e;
    putInstall(e.fs, {});
    e.host.runs = {healthyRun(600000, HostEvent::StopRequested)};
    e.launch();
    return done("steady-run", "the app starts once, runs ten minutes without a restart and is stopped by the installer's stop request", e,
                {event::LauncherStart, event::LauncherDataDir, event::AppStarted, event::Stop, event::LauncherExit});
}

Scenario operatorQuit() {
    Env e;
    putInstall(e.fs, {});
    e.host.runs = {healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    return done("operator-quit", "the operator quits the app (exit 0): the launcher ends with 0 too", e, {event::AppQuit});
}

Scenario weeklyRestart() {
    Env e;
    putInstall(e.fs, {});
    e.host.runs = {healthyRun(30000, HostEvent::Exited, kExitRestart), healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    return done("weekly-restart", "the app exits 76 (the weekly restart) and is started again at once", e, {event::AppRestart});
}

Scenario crashAndHang() {
    Env e;
    putInstall(e.fs, {});
    Run crash = healthyRun(20000, HostEvent::Exited, 1);  // killed from outside: exit code 1
    Run hang;                                              // beats for a while, then every thread is frozen
    hang.steps = {{1000, HostEvent::Heartbeat}, {1500, HostEvent::Healthy}, {6000, HostEvent::Heartbeat}};
    Run mute;                                              // never beats at all
    e.host.runs = {crash, hang, mute, healthyRun(30000, HostEvent::StopRequested)};
    e.launch();
    return done("crash-and-hang", "the app is killed, then hangs, then never beats: each is restarted with the backoff of README section 8", e,
                {event::AppFailed, event::Backoff});
}

Scenario cannotStart() {
    Env e;
    putInstall(e.fs, {});
    Run broken;
    broken.startFails = true;
    e.host.runs = {broken, healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    return done("cannot-start", "app\\mithnah.exe cannot be started (a missing DLL, a blocked file): the launcher waits and tries again", e, {event::AppStartFailed});
}

Scenario suspended() {
    Env e;
    putInstall(e.fs, {});
    Run r;  // beats until 6 s, then the PC sleeps from 7 s for 70 s: the 60 s heartbeat deadline passed while nobody ran
    r.steps = {{1000, HostEvent::Heartbeat}, {1500, HostEvent::Healthy}, {6000, HostEvent::Heartbeat}, {7000, HostEvent::Timeout, 0, 70000}};
    for (const Step& b : beats(80000, 100000, 5000)) r.steps.push_back(b);
    r.steps.push_back({105000, HostEvent::Exited, kExitQuit});
    e.host.runs = {r};
    e.launch();
    return done("suspended", "the PC sleeps past the heartbeat deadline: the app gets fresh windows instead of a kill", e, {event::Oversleep});
}

Scenario refused() {
    // main.cpp refuses a bad data-folder flag before anything else: one line, never the value, exit 2. Two starts, one log.
    Env e;
    e.rec.add(refusedLine(kRefuseDataDir));
    e.rec.add(refusedLine(kRefuseAppDataDir));
    return done("refused", "a --launcher-data-dir that fails the rule, then an app --data-dir among the forwarded arguments: refused, exit 2", e, {event::LauncherRefused});
}

// The rehearsal's story, the one tools/ci/rehearsal.py reads: the old wall exits 75 after the app has armed the staged update, the launcher applies it,
// the new wall passes its trial.
Scenario updateApplied() {
    Env e;
    putInstall(e.fs, {});
    FakeFileSystem& fs = e.fs;
    // the app downloads and stages the update while it runs, and arms it at its quiet moment, right before it exits
    e.host.runs = {healthyRun(61000, HostEvent::Exited, kExitApplyUpdate, [&fs] { putStaging(fs); arm(fs); }), healthyRun(8000, HostEvent::StopRequested)};
    e.launch();
    return done("update-applied", "the app arms the staged 1.0.1 and exits 75; the launcher builds, swaps and starts it on trial; it is healthy and confirmed", e,
                {event::AppApplyUpdate, event::UpdateStaged, event::UpdateSpace, event::Journal, event::UpdateConfirmed, event::TrialConfirmed});
}

// The app exits 75 but nothing was armed (or the marker is too old): the launcher only starts it again, and says why.
Scenario updateNotArmed() {
    Env e;
    putInstall(e.fs, {false, true, false});
    e.host.runs = {healthyRun(61000, HostEvent::Exited, kExitApplyUpdate), healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    return done("update-not-armed", "a staged update that the app never armed is not applied, even when the app exits 75", e, {event::UpdateStaged, event::UpdatePostponed});
}

// The new version crashes in its trial: back to the old one, settings restored, 1.0.1 marked bad. Then the same version is staged again.
Scenario badVersion() {
    Env e;
    putInstall(e.fs, {false, true, true});
    FakeFileSystem& fs = e.fs;
    e.host.runs = {Run{{{300, HostEvent::Exited, 9}}, false}, healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    putStaging(fs);  // the app (or the operator) stages it again, and arms it
    arm(fs);
    e.host.runs = {healthyRun(30000, HostEvent::Exited, kExitQuit)};
    e.launch();
    return done("bad-version", "1.0.1 crashes in its trial and is rolled back; staged again, the launcher refuses it", e,
                {event::AppFailed, event::UpdateRollback, event::UpdateRejected});
}

// ------------------------------------------------------------------------------------------------------------------------------------------
// Damaged installs. A power cut, a full disk, an antivirus: the launcher meets the folders in a state that only a fault can make, and logs what it does.

enum class Trial { Healthy, Crashes };

// The install as it is right after the `nth` file-system operation `op` of an update (a power cut there). `trial`: how the new version's trial goes.
FakeFileSystem stateAfter(const World& w, Trial trial, const std::string& op, int nth) {
    FakeFileSystem fs;
    putInstall(fs, w);
    FakeFileSystem got;
    bool have = false;
    int seen = 0;
    fs.afterOp = [&](const std::string& what) {
        if (have || what != op || ++seen != nth) return;
        got.files = fs.files;
        got.dirs = fs.dirs;
        have = true;
    };
    UpdateApplier applier(fs, kRoot, kData, {}, armNow);
    const Result<LaunchMode> mode = applier.prepareLaunch();
    if (mode && mode.value() == LaunchMode::Trial) {
        if (trial == Trial::Healthy) {
            (void)applier.confirm();
        } else {
            fs.files[kData + "/config.json"] = "cfg-migrated-by-1.0.1";
            (void)applier.rollback("trial.crash");
        }
    }
    if (!have) throw std::logic_error("the update no longer does file-system operation #" + std::to_string(nth) + " '" + op + "'");
    return got;
}

struct Damaged {
    const char* name;
    const char* title;
    std::vector<EventName> emits;
    World world;
    const char* cutAfter;                        // null: the install as it is before the update; else the state after this operation (see stateAfter)
    int nth;
    Trial trial;
    std::function<void(FakeFileSystem&)> damage;  // what goes wrong on top
    std::vector<std::string> lines = {};           // the log calls this story is there for (Scenario::lines)
};

Scenario damaged(const Damaged& d) {
    Env e;
    if (d.cutAfter) {
        FakeFileSystem state = stateAfter(d.world, d.trial, d.cutAfter, d.nth);
        e.fs.files = state.files;
        e.fs.dirs = state.dirs;
    } else {
        putInstall(e.fs, d.world);
    }
    d.damage(e.fs);
    // The first run: when the update is applied here and the new version is to fail its trial, it crashes 0.3 s after its start.
    const Run first = !d.cutAfter && d.trial == Trial::Crashes ? Run{{{300, HostEvent::Exited, 9}}, false} : healthyRun(10000, HostEvent::Exited, kExitQuit);
    e.host.runs = {first, healthyRun(10000, HostEvent::Exited, kExitQuit), healthyRun(10000, HostEvent::Exited, kExitQuit)};
    e.host.maxSleeps = 16;
    e.launch();
    return done(d.name, d.title, e, d.emits, d.lines);
}

const World kArmedUpdate{false, true, true};

std::vector<Damaged> damagedInstalls() {
    const char* const kJournal = "write /inst/update/journal.txt";
    const char* const kSwapped = "mv /inst/app.new /inst/app";
    std::vector<Damaged> v;
    v.push_back({"snapshot-fails", "the data folder cannot be copied into the snapshot: the build fails, the update waits, the old wall still starts",
                 {event::BuildFailed, event::PrepareFailed, event::PrepareGaveUp}, kArmedUpdate, nullptr, 0, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.failOps.insert("cp /data/config.json /inst/update/snapshot.tmp/config.json"); }});
    v.push_back({"swap-rename-fails", "app.new\\ cannot be renamed to app\\ (an open handle): the swap is undone and tried again",
                 {event::SwapRenameFailed}, kArmedUpdate, nullptr, 0, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.failOps.insert("mv /inst/app.new /inst/app"); }});
    v.push_back({"swap-undone", "the first trial start cannot be recorded after the swap: the swap is undone", {event::SwapUndone}, kArmedUpdate, kSwapped, 1,
                 Trial::Healthy, [](FakeFileSystem& fs) { fs.failPrefixes.insert("write "); }});
    v.push_back({"swap-app-new-invalid", "a file of app.new\\ is gone after a power cut (antivirus): it is not swapped in, the tree is built again",
                 {event::SwapAppNewInvalid}, kArmedUpdate, kJournal, 2, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.files.erase("/inst/app.new/mithnah.exe"); }});
    v.push_back({"swap-obsolete", "staging\\ vanished after the build: app.new\\ no longer matches anything and is thrown away", {event::SwapObsolete}, kArmedUpdate,
                 kJournal, 2, Trial::Healthy, [](FakeFileSystem& fs) { (void)fs.removeTree("/inst/update/staging"); }});
    v.push_back({"journal-unreadable", "update\\journal.txt is garbage after a power cut: the launcher repairs from the folders", {event::JournalUnreadable},
                 kArmedUpdate, kJournal, 1, Trial::Healthy, [](FakeFileSystem& fs) { fs.files["/inst/update/journal.txt"] = "garbage\n"; }});
    v.push_back({"journal-lost", "update\\journal.txt is gone in the middle of a trial: the launcher resumes from the folders", {event::JournalLost},
                 kArmedUpdate, kSwapped, 1, Trial::Healthy, [](FakeFileSystem& fs) { fs.files.erase("/inst/update/journal.txt"); }});
    v.push_back({"journal-foreign", "a journal of another install (the installer could not delete update\\): the launcher repairs without it", {event::JournalForeign},
                 kArmedUpdate, kSwapped, 1, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.files["/inst/app/.mithnah-tree"] = serializeTree(manifestOf(kPrev)); }});
    v.push_back({"tree-unreadable", "app\\.mithnah-tree is there but cannot be read (a bad sector): the version is unknown, nothing is decided on it",
                 {event::TreeUnreadable}, kArmedUpdate, nullptr, 0, Trial::Healthy, [](FakeFileSystem& fs) { fs.unreadable.insert("/inst/app/.mithnah-tree"); }});
    v.push_back({"old-tree-in-place", "in a trial, app\\ cannot say which version it is and nothing can be renamed: the old tree is started where it is",
                 {event::OldTreeChecked, event::PrepareGaveUp}, kArmedUpdate, kSwapped, 1, Trial::Healthy, [](FakeFileSystem& fs) {
                     fs.unreadable.insert("/inst/app/.mithnah-tree");
                     fs.failPrefixes.insert("mv ");
                 }});
    v.push_back({"cleanup-fails", "a leftover (the marker) cannot be deleted: logged, never in the way of the start", {event::CleanupFailed}, kArmedUpdate, nullptr, 0,
                 Trial::Healthy, [](FakeFileSystem& fs) { fs.failOps.insert("rm /inst/update/armed"); }});
    v.push_back({"last-result-fails", "the result of the update cannot be written (a full disk): logged, the update goes on", {event::LastResultFailed}, kArmedUpdate, nullptr,
                 0, Trial::Healthy, [](FakeFileSystem& fs) { fs.failOps.insert("write /inst/update/last-result.txt"); }});
    v.push_back({"bad-versions-unreadable", "bad-versions.txt is there but cannot be read: nothing is applied that it may name", {event::BadVersionsUnreadable, event::UpdatePostponed},
                 kArmedUpdate, nullptr, 0, Trial::Healthy, [](FakeFileSystem& fs) {
                     fs.files["/inst/update/bad-versions.txt"] = "9.9.9\n";
                     fs.unreadable.insert("/inst/update/bad-versions.txt");
                 }});
    v.push_back({"bad-versions-fails", "the failed version cannot be put on the list (the journal was lost after the rollback)", {event::BadVersionsFailed}, kArmedUpdate,
                 "rm /inst/update/journal.txt", 1, Trial::Crashes, [](FakeFileSystem& fs) {
                     fs.files["/inst/update/bad-versions.txt"] = "9.9.9\n";
                     fs.unreadable.insert("/inst/update/bad-versions.txt");
                 }});
    v.push_back({"staged-file-damaged", "a staged file is not what the manifest says (zeros after a power cut): the update is rejected, and the notice cannot be written",
                 {event::UpdateRejected, event::DiscardsFailed}, kArmedUpdate, nullptr, 0, Trial::Healthy, [](FakeFileSystem& fs) {
                     fs.files["/inst/update/staging/files/mithnah.exe"][0] ^= 1;
                     fs.failPrefixes.insert("write /inst/update/discards.txt");
                 }});
    v.push_back({"disk-space-unknown", "the free space cannot be found out: the update is postponed", {event::UpdateSpace, event::UpdatePostponed}, kArmedUpdate, nullptr, 0,
                 Trial::Healthy, [](FakeFileSystem& fs) { fs.freeSpace = FakeFileSystem::kFreeUnknown; }});
    v.push_back({"confirm-fails", "the healthy trial cannot be recorded as confirmed: logged, tried again a minute later", {event::ConfirmFailed}, kArmedUpdate, kSwapped, 1,
                 Trial::Healthy, [](FakeFileSystem& fs) { fs.failPrefixes.insert("rm "); },
                 {"event=cleanup.failed path=/inst/update/staging"}});  // the used-up staging folder, after the swap
    v.push_back({"confirm-unfinished", "the version is confirmed but its journal cannot be closed", {event::ConfirmUnfinished}, kArmedUpdate,
                 "mv /inst/update/snapshot /inst/update/snapshot.confirmed", 1, Trial::Healthy, [](FakeFileSystem& fs) { fs.failPrefixes.insert("rm "); }});
    v.push_back({"rollback-fails", "the trial fails and the settings cannot be copied back: the rollback is blocked", {event::RollbackFailed, event::RestoreFailed},
                 kArmedUpdate, nullptr, 0, Trial::Crashes, [](FakeFileSystem& fs) { fs.failOps.insert("cpr /inst/update/snapshot/config.json /data/config.json"); }});
    // The log calls that the stories above do not reach: a name written at several places of update_applier.cpp is written by every one of them.
    v.push_back({"journal-foreign-trial", "a journal in its trial phase of an install that is not the one at app\\ (a reinstall left update\\ behind): repaired without it",
                 {event::JournalForeign}, kArmedUpdate, kJournal, 3, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.files["/inst/app/.mithnah-tree"] = serializeTree(manifestOf(kPrev)); },
                 {"event=journal.foreign phase=trial version=1.0.1"}});
    v.push_back({"cleanup-fails-snapshot", "an old snapshot.confirmed\\ cannot be deleted, neither by the leftover cleanup nor by the new snapshot: it stays, the update goes on",
                 {event::CleanupFailed}, kArmedUpdate, nullptr, 0, Trial::Healthy,
                 [](FakeFileSystem& fs) {
                     fs.files["/inst/update/snapshot.confirmed/config.json"] = "{}";
                     fs.failOps.insert("rm /inst/update/snapshot.confirmed");
                 },
                 // the folder is tried, and the line written, four times in this story
                 {"event=cleanup.failed path=/inst/update/snapshot.confirmed", "event=cleanup.failed path=/inst/update/snapshot.confirmed",
                  "event=cleanup.failed path=/inst/update/snapshot.confirmed", "event=cleanup.failed path=/inst/update/snapshot.confirmed"}});
    v.push_back({"cleanup-fails-discards", "discards.txt of an earlier rejected version cannot be deleted when another update begins: the back-off count may be off, nothing else",
                 {event::CleanupFailed}, kArmedUpdate, nullptr, 0, Trial::Healthy,
                 [](FakeFileSystem& fs) {
                     fs.files["/inst/update/discards.txt"] = serializeLastResult({"rejected", "0.9.5", "staging.malformed", 2});
                     fs.failOps.insert("rm /inst/update/discards.txt");
                 },
                 {"event=cleanup.failed path=/inst/update/discards.txt"}});
    v.push_back({"cleanup-fails-staging", "a staging folder without its descriptor is not an update, and it cannot be deleted: logged, the app starts",
                 {event::CleanupFailed}, World{false, false, false}, nullptr, 0, Trial::Healthy,
                 [](FakeFileSystem& fs) {
                     fs.files["/inst/update/staging/files/leftover.bin"] = "x";
                     fs.failOps.insert("rm /inst/update/staging");
                 },
                 {"event=cleanup.failed path=/inst/update/staging"}});
    v.push_back({"build-cut-notice-fails", "the power was cut during a build, and the notice of the postponed update cannot be written: logged, the app starts",
                 {event::LastResultFailed, event::UpdatePostponed}, kArmedUpdate, kJournal, 1, Trial::Healthy,
                 [](FakeFileSystem& fs) { fs.failOps.insert("write /inst/update/last-result.txt"); },
                 {"event=last_result.failed"}});
    return v;
}

}  // namespace

std::vector<Scenario> runScenarios() {
    std::vector<Scenario> all;
    all.push_back(steadyRun());
    all.push_back(operatorQuit());
    all.push_back(weeklyRestart());
    all.push_back(crashAndHang());
    all.push_back(cannotStart());
    all.push_back(suspended());
    all.push_back(refused());
    all.push_back(updateApplied());
    all.push_back(updateNotArmed());
    all.push_back(badVersion());
    for (const Damaged& d : damagedInstalls()) all.push_back(damaged(d));
    return all;
}

}  // namespace mithnah::launcher::test
