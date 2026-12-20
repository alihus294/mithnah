// Supervisor policy (work order 6A check 2, launcher/README.md sections 4 and 8): heartbeat hang detection, startup grace, restart with
// backoff (cap, reset after a stable run, never giving up), exit codes 0/75/76, suspend/resume gaps, the update trial (confirm on
// healthy, rollback on crash / hang / no healthy within 60 s) and the installer's stop request. The host is a scripted fake with a
// monotonic fake clock; the file system is the in-memory fake.
#include <QVector>
#include <QtTest>

#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "fake_file_system.h"
#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"
#include "launcher/core/splash_words.h"
#include "launcher/core/supervisor.h"

using namespace mithnah::launcher;
using test::FakeFileSystem;

namespace {

const std::string kRoot = "/inst";
const std::string kData = "/data";

// One scripted event of a run, at `at` ms after the app was started. Suspend jumps the clock by `jumpMs` while waiting (a sleeping
// machine with a clock that does not stop, or a starved process).
struct Step {
    std::int64_t at;
    HostEvent event;
    int exitCode = 0;
    std::int64_t jumpMs = 0;
};

struct Run {
    std::vector<Step> steps;  // if the script ends without Exited, the app hangs silently until killed
    bool startFails = false;
};

class FakeHost : public Host {
public:
    std::int64_t clock = 1000000;
    std::deque<Run> runs;
    FakeFileSystem* fs = nullptr;  // when set, a start needs the exe to be there
    int startsWithoutExe = 0;
    std::vector<AppTree> trees;
    std::vector<std::int64_t> startTimes;
    std::vector<std::int64_t> sleeps;  // durations
    std::vector<std::int64_t> kills;   // clock at kill
    int quitRequests = 0;
    int releases = 0;
    bool stopDuringSleep = false;
    int maxSleeps = -1;  // ends a supervisor that only ever retries
    bool exitOnQuit = true;
    bool latchStop = false;  // the stop event is manual-reset: once set, a host that keeps waiting on it reports it again at once
    int stopReports = 0;
    std::function<bool()> splashUp;  // when set, asked at every wait without an app:
    std::vector<bool> splashInSleep;
    std::function<void()> onSleep;  // when set, called at every wait without an app

    bool running() const { return running_; }
    std::int64_t nowMs() override { return clock; }
    mithnah::common::Status startApp(AppTree tree) override {
        if (runs.empty()) {
            // Out of script: the operator quits right away (ends run()).
            current_ = Run{{{0, HostEvent::Exited, 0}}, false};
        } else {
            current_ = runs.front();
            runs.pop_front();
        }
        if (current_.startFails) return mithnah::common::Status::failure("fake.start", "cannot start");
        if (fs && !fs->exists(kRoot + (tree == AppTree::Current ? "/app" : "/app.old") + "/mithnah.exe")) {
            ++startsWithoutExe;
            return mithnah::common::Status::failure("fake.start", "no exe");
        }
        trees.push_back(tree);
        startTimes.push_back(clock);
        start_ = clock;
        next_ = 0;
        running_ = true;
        return mithnah::common::Status::success();
    }
    HostWait waitApp(std::int64_t until) override {
        if (!running_) return {HostEvent::Exited, 1};
        if (latchStop && stopReports > 0) {
            clock += 1;
            if (++stopReports > 20000) {  // a spinning supervisor would never end: let the test finish and fail on the counters
                running_ = false;
                return {HostEvent::Exited, 0};
            }
            return {HostEvent::StopRequested, 0};
        }
        if (next_ < current_.steps.size()) {
            const Step& s = current_.steps[next_];
            if (s.event == HostEvent::Timeout && s.jumpMs > 0 && start_ + s.at <= until) {
                // the machine sleeps at `at` and wakes `jumpMs` later; the waiter sees a late timeout
                ++next_;
                clock = std::max(clock, start_ + s.at) + s.jumpMs;
                return {HostEvent::Timeout, 0};
            }
            if (start_ + s.at <= until) {
                ++next_;
                clock = std::max(clock, start_ + s.at);
                if (s.event == HostEvent::Exited) running_ = false;
                if (s.event == HostEvent::StopRequested) ++stopReports;
                return {s.event, s.exitCode};
            }
        }
        clock = std::max(clock, until);
        return {HostEvent::Timeout, 0};
    }
    void requestQuit() override {
        ++quitRequests;
        if (exitOnQuit && running_) {
            current_.steps.insert(current_.steps.begin() + static_cast<long>(next_), Step{clock - start_ + 300, HostEvent::Exited, 0});
        }
    }
    void killApp() override {
        kills.push_back(clock);
        running_ = false;
    }
    bool sleepUntil(std::int64_t until) override {
        sleeps.push_back(until - clock);
        if (splashUp) splashInSleep.push_back(splashUp());
        if (onSleep) onSleep();
        clock = std::max(clock, until);
        if (maxSleeps >= 0 && static_cast<int>(sleeps.size()) >= maxSleeps) return false;
        return !stopDuringSleep;
    }
    void releaseTree() override { ++releases; }

private:
    Run current_;
    std::int64_t start_ = 0;
    std::size_t next_ = 0;
    bool running_ = false;
};

// A starved launcher thread (reviewer B's probe): the app beats every 5 s (or only once), and a wait that runs into its deadline returns
// `late` ms after it, `lateWaits` times. A wait for a moment that already passed returns at once: that is a spin.
class LateHost : public Host {
public:
    std::int64_t clock = 1000000;
    std::int64_t late = 0;
    int lateWaits = 1;
    bool keepsBeating = true;
    std::int64_t healthyAt = -1;
    int spins = 0, kills = 0, starts = 0;
    std::int64_t firstRunMs = -1;

    std::int64_t nowMs() override { return clock; }
    mithnah::common::Status startApp(AppTree) override {
        ++starts;
        start_ = clock;
        nextBeat_ = start_ + 1000;
        return mithnah::common::Status::success();
    }
    HostWait waitApp(std::int64_t until) override {
        if (starts > 1 || clock - start_ > 4 * 3600000 || spins > 1000) return {HostEvent::Exited, 0};
        if (healthyAt >= 0 && start_ + healthyAt <= std::max(until, clock)) {
            clock = std::max(clock, start_ + healthyAt);
            healthyAt = -1;
            return {HostEvent::Healthy, 0};
        }
        if (nextBeat_ <= std::max(until, clock)) {
            clock = std::max(clock, nextBeat_);
            nextBeat_ = keepsBeating ? clock + 5000 : std::int64_t(1) << 60;
            return {HostEvent::Heartbeat, 0};
        }
        if (until <= clock) {
            ++spins;
            clock += 1;
            return {HostEvent::Timeout, 0};
        }
        clock = until;
        if (lateWaits > 0 && clock - start_ >= 60000) {  // a deadline, not the moment the splash goes
            --lateWaits;
            clock += late;
            if (keepsBeating) nextBeat_ = clock + 3000;
        }
        return {HostEvent::Timeout, 0};
    }
    void requestQuit() override {}
    void killApp() override {
        ++kills;
        if (firstRunMs < 0) firstRunMs = clock - start_;
    }
    bool sleepUntil(std::int64_t until) override {
        clock = std::max(clock, until);
        return true;
    }
    void releaseTree() override {}

private:
    std::int64_t start_ = 0, nextBeat_ = 0;
};

// CR-1's host for the one-hour scenarios: 1.1.0 crashes 0.3 s after every start, any other version beats for as long as it may.
// `lit` adds up how long a working app was on the wall.
class HourHost : public Host {
public:
    explicit HourHost(FakeFileSystem& fs) : fs_(fs) {}
    std::int64_t clock = 1000000;
    const std::int64_t end = clock + 3600000;
    std::int64_t lit = 0;
    std::vector<AppTree> trees;

    std::int64_t nowMs() override { return clock; }
    mithnah::common::Status startApp(AppTree tree) override {
        const std::string dir = kRoot + (tree == AppTree::Current ? "/app" : "/app.old");
        if (!fs_.exists(dir + "/mithnah.exe")) return mithnah::common::Status::failure("fake.start", "no exe");
        trees.push_back(tree);
        crashes_ = fs_.files[dir + "/.mithnah-tree"].find("version 1.1.0") != std::string::npos;
        healthy_ = false;
        return mithnah::common::Status::success();
    }
    HostWait waitApp(std::int64_t) override {
        if (clock >= end) return {HostEvent::Exited, 0};
        if (crashes_) {
            clock += 300;
            return {HostEvent::Exited, 9};
        }
        const std::int64_t step = healthy_ ? 5000 : 1000;
        clock += step;
        lit += step;
        const HostEvent e = healthy_ ? HostEvent::Heartbeat : HostEvent::Healthy;
        healthy_ = true;
        return {e, 0};
    }
    void requestQuit() override {}
    void killApp() override {}
    bool sleepUntil(std::int64_t until) override {
        clock = std::max(clock, until);
        return clock < end;
    }
    void releaseTree() override {}

private:
    FakeFileSystem& fs_;
    bool crashes_ = false, healthy_ = false;
};

// One session of the PC (power on to power off) for the chains of lasting faults. The old versions are healthy, beat, and once per session
// arm what is staged and exit 75. 1.1.0 is healthy, or it crashes after 0.3 s; either way it first migrates the settings. While a healthy
// version runs, the operator saves something. A start needs a complete exe; a power cut (fs.dead) ends the session at once.
class SessionHost : public Host {
public:
    SessionHost(FakeFileSystem& fs, bool newIsHealthy, std::int64_t lengthMs) : fs_(fs), newIsHealthy_(newIsHealthy), end_(clock + lengthMs) {}
    std::int64_t clock = 1000000;
    std::int64_t lit = 0, firstLit = -1;
    int newStarts = 0;
    bool newCrashed = false;
    std::string saved;                    // what the operator saved last, "" = nothing in this session
    std::string seen;                     // the settings the first healthy version found
    std::function<void()> onNewVersion;   // right after 1.1.0 was started for the first time

    std::int64_t nowMs() override { return clock; }
    mithnah::common::Status startApp(AppTree tree) override {
        const std::string dir = kRoot + (tree == AppTree::Current ? "/app" : "/app.old");
        if (fs_.dead || !fs_.files.count(dir + "/mithnah.exe")) return mithnah::common::Status::failure("fake.start", "no exe");
        isNew_ = fs_.files[dir + "/mithnah.exe"] == "exe-1.1";
        healthySent_ = false;
        started_ = clock;
        if (isNew_) {
            fs_.files[kData + "/config.json"] = "migrated:" + fs_.files[kData + "/config.json"];
            if (newStarts++ == 0 && onNewVersion) onNewVersion();
        }
        return mithnah::common::Status::success();
    }
    HostWait waitApp(std::int64_t) override {
        if (fs_.dead || clock >= end_) return {HostEvent::Exited, 0};
        if (isNew_ && !newIsHealthy_) {
            clock += 300;
            newCrashed = true;
            return {HostEvent::Exited, 9};
        }
        const std::int64_t step = healthySent_ ? 5000 : 1000;
        clock += step;
        lit += step;
        if (!healthySent_) {
            healthySent_ = true;
            if (firstLit < 0) {
                firstLit = clock;
                seen = fs_.files[kData + "/config.json"];
            }
            return {HostEvent::Healthy, 0};
        }
        static int serial = 0;
        saved = "saved" + std::to_string(++serial);
        fs_.files[kData + "/config.json"] = saved;
        if (!armed_ && clock - started_ >= 60000 && fs_.files.count(kRoot + "/update/staging/staging.txt")) {
            armed_ = true;
            const std::int64_t ago = 1000 + serial % 500000;  // never the same marker twice, and never too old
            fs_.files[kRoot + "/update/armed"] = test::armedText("1.1.0", ago, ago);
            return {HostEvent::Exited, kExitApplyUpdate};
        }
        return {HostEvent::Heartbeat, 0};
    }
    void requestQuit() override {}
    void killApp() override {}
    bool sleepUntil(std::int64_t until) override {
        clock = std::max(clock, until);
        return !fs_.dead && clock < end_;
    }
    void releaseTree() override {}

private:
    FakeFileSystem& fs_;
    bool newIsHealthy_;
    std::int64_t end_, started_ = 0;
    bool isNew_ = false, healthySent_ = false, armed_ = false;
};

class FakeUi : public Ui {
public:
    int shows = 0, hides = 0;
    bool up = false;
    int raises = 0;                         // of the splash above every other window: at each change from hidden to shown, the launcher's start aside
    int showsOverTheApp = 0;                // only with `host`
    const FakeHost* host = nullptr;         // if set:
    std::vector<std::int64_t> hiddenAt;     // the moment of each hide, in ms since the start of the run it belongs to
    SplashWords words;                      // as in launcher/main.cpp, only with `host`
    char text = ' ';                        // the text on the splash: A = Wait, B = Retry
    void showSplash(int failures) override {
        ++shows;
        if (!up && shows > 1) ++raises;
        if (host) text = words.next(failures, host->clock) == SplashText::Retry ? 'B' : 'A';
        up = true;
        if (host && host->running()) ++showsOverTheApp;
    }
    void hideSplash() override {
        ++hides;
        up = false;
        words.appIsOnTheWall();
        if (host) hiddenAt.push_back(host->clock - host->startTimes.back());
    }
};

std::string sha(const std::string& s) {
    Sha512 h;
    h.update(s.data(), s.size());
    return h.finishHex();
}

void putTree(FakeFileSystem& fs, const std::string& dir, const std::string& version, const std::string& exe) {
    TreeManifest m;
    m.version = version;
    m.files.push_back({sha(exe), exe.size(), "mithnah.exe"});
    fs.files[dir + "/mithnah.exe"] = exe;
    fs.files[dir + "/.mithnah-tree"] = serializeTree(m);
}

// An installed 1.0.0, optionally with 1.1.0 staged.
FakeFileSystem install(bool staged) {
    FakeFileSystem fs;
    putTree(fs, kRoot + "/app", "1.0.0", "exe-1.0");
    fs.dirs.insert(kRoot + "/update");
    fs.files[kData + "/config.json"] = "cfg";
    if (staged) {
        const std::string exe = "exe-1.1";
        fs.files[kRoot + "/update/staging/staging.txt"] =
            "mithnah-staging 1\nversion 1.1.0\nfile " + sha(exe) + " " + std::to_string(exe.size()) + " mithnah.exe\n";
        fs.files[kRoot + "/update/staging/files/mithnah.exe"] = exe;
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
    }
    return fs;
}

std::string appVersion(FakeFileSystem& fs) {
    Result<TreeManifest> m = parseManifest(fs.files[kRoot + "/app/.mithnah-tree"], ManifestKind::Tree);
    return m ? m.value().version : "?";
}

SupervisorConfig config() { return SupervisorConfig{}; }

Step beat(std::int64_t at) { return {at, HostEvent::Heartbeat}; }
Step healthy(std::int64_t at) { return {at, HostEvent::Healthy}; }
Step exitAt(std::int64_t at, int code) { return {at, HostEvent::Exited, code}; }

}  // namespace

class TestLauncherSupervisor : public QObject {
    Q_OBJECT

    std::map<std::string, int> goodListed_;  // reason -> how often

private slots:
    void quitEndsTheLauncher() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(1000), healthy(1500), exitAt(5000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(1));
        QVERIFY(h.sleeps.empty());
        QVERIFY(ui.hides >= 1);
        QVERIFY(h.releases >= 1);
    }

    // Hang: heartbeats stop; the kill comes exactly hangMs after the last one, not earlier.
    void hangIsDetectedAfterSixtySeconds() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(1000), healthy(1200), beat(11000), beat(21000)}});  // then silence
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.kills.size(), std::size_t(1));
        QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(21000 + 60000));
        QCOMPARE(h.startTimes.size(), std::size_t(2));  // restarted (then the script quits)
        QCOMPARE(h.sleeps, std::vector<std::int64_t>{1000});
    }

    // Steady heartbeats for an hour: never killed.
    void steadyHeartbeatIsNeverKilled() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        Run r;
        r.steps.push_back(healthy(500));
        for (std::int64_t t = 1000; t <= 3600000; t += 10000) r.steps.push_back(beat(t));
        r.steps.push_back(exitAt(3600500, 0));
        h.runs.push_back(r);
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QVERIFY(h.kills.empty());
    }

    // An app that never beats is killed after the startup grace (120 s), not after the 60 s hang threshold.
    void startupGraceIsSeparate() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{}});
        Supervisor s(a, h, ui, config());
        s.run();
        QCOMPARE(h.kills.size(), std::size_t(1));
        QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(120000));
    }

    // Crash loop: backoff 1, 2, 5, 10, 30, 60, 120, 300, 300 ... s - and it never gives up.
    void crashLoopBacksOffAndNeverGivesUp() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        for (int i = 0; i < 12; ++i) h.runs.push_back(Run{{beat(200), exitAt(500, 0xC0000005)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(13));
        const std::vector<std::int64_t> want = {1000, 2000, 5000, 10000, 30000, 60000, 120000, 300000, 300000, 300000, 300000, 300000};
        QCOMPARE(h.sleeps, want);
        QVERIFY(ui.shows >= 13);  // splash back up whenever the app is down
    }

    // A run of 10 minutes or more resets the backoff.
    void stableRunResetsBackoff() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(100), exitAt(500, 3)}});
        h.runs.push_back(Run{{beat(100), exitAt(500, 3)}});
        Run longRun;
        for (std::int64_t t = 100; t < 600000; t += 10000) longRun.steps.push_back(beat(t));
        longRun.steps.push_back(exitAt(600500, 3));
        h.runs.push_back(longRun);
        h.runs.push_back(Run{{beat(100), exitAt(500, 3)}});
        Supervisor s(a, h, ui, config());
        s.run();
        QCOMPARE(h.sleeps, (std::vector<std::int64_t>{1000, 2000, 1000, 2000}));
    }

    // Exit 76 restarts at once; exit 75 applies the staged update (the applier runs again before the next start).
    void exitCodes75And76() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 76)}});
        h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 75)}});
        h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(3));
        QVERIFY(h.sleeps.empty());
    }

    // The machine sleeps for 2 hours with the app's heartbeat timer frozen: a late wake is not a hang.
    void suspendResumeGapIsNotAHang() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(1000), healthy(1100), Step{30000, HostEvent::Timeout, 0, 7200000}, beat(7200000 + 40000),
                              exitAt(7200000 + 50000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QVERIFY(h.kills.empty());
    }

    // An update: staged 1.1.0 is applied before the first start, healthy within 60 s confirms it.
    void trialConfirmedOnHealthy() {
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(1000), healthy(8000), exitAt(20000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(appVersion(fs), std::string("1.1.0"));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
        QVERIFY(fs.files[kRoot + "/update/last-result.txt"].find("result confirmed") != std::string::npos);
    }

    void trialRollbackCases_data() {
        QTest::addColumn<int>("caseId");
        QTest::addColumn<QString>("reason");
        QTest::newRow("crash before healthy") << 0 << "trial.crash";
        QTest::newRow("no healthy within 60 s (beats fine)") << 1 << "trial.no_healthy";
        QTest::newRow("hang before healthy") << 2 << "trial.no_healthy";
        QTest::newRow("exit 75 before healthy") << 3 << "trial.crash";
        QTest::newRow("start fails") << 4 << "trial.crash";
    }
    void trialRollbackCases() {
        QFETCH(int, caseId);
        QFETCH(QString, reason);
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        Run bad;
        if (caseId == 0) bad.steps = {beat(1000), exitAt(3000, 1)};
        if (caseId == 1) for (std::int64_t t = 1000; t < 200000; t += 5000) bad.steps.push_back(beat(t));
        if (caseId == 2) bad.steps = {beat(1000)};
        if (caseId == 3) bad.steps = {beat(1000), exitAt(2000, 75)};
        if (caseId == 4) bad.startFails = true;
        h.runs.push_back(bad);
        h.runs.push_back(Run{{beat(1000), healthy(2000), exitAt(5000, 0)}});  // the old version, after rollback
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QVERIFY(h.sleeps.empty());  // rollback restarts at once
        QCOMPARE(h.releases, 3);    // the read-ahead lets go of the tree before the two starts and before the rollback
        const std::string lr = fs.files[kRoot + "/update/last-result.txt"];
        QVERIFY2(lr.find("result rolled-back") != std::string::npos, lr.c_str());
        QVERIFY2(lr.find("reason " + reason.toStdString()) != std::string::npos, lr.c_str());
        QVERIFY(fs.files[kRoot + "/update/bad-versions.txt"].find("1.1.0") != std::string::npos);
        if (caseId == 1) QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(60000));
    }

    // B-B1: a wake far past the trial deadline grants a fresh window (the app may have been starved too), but only a bounded number of
    // times, without spinning and without flooding the log; a version that never gets healthy is rolled back in the end.
    void lateWakeInsideTheTrial_data() {
        QTest::addColumn<int>("late");
        QTest::addColumn<int>("lateWaits");
        QTest::addColumn<bool>("keepsBeating");
        QTest::addColumn<int>("healthyAt");
        QTest::addColumn<int>("grants");
        QTest::newRow("on time") << 0 << 0 << true << -1 << 0;
        QTest::newRow("3 s late is no oversleep") << 3000 << 1 << true << -1 << 0;
        QTest::newRow("6 s late, beating") << 6000 << 1 << true << -1 << 1;
        QTest::newRow("6 s late, hung after the first beat") << 6000 << 1 << false << -1 << 1;
        QTest::newRow("2 h late, hung after the first beat") << 7200000 << 1 << false << -1 << 1;
        QTest::newRow("late every time, beating") << 6000 << 1000 << true << -1 << 3;
        QTest::newRow("late every time, hung") << 6000 << 1000 << false << -1 << 3;
        QTest::newRow("6 s late, healthy in the second window") << 6000 << 1 << true << 100000 << 1;
    }
    void lateWakeInsideTheTrial() {
        QFETCH(int, late);
        QFETCH(int, lateWaits);
        QFETCH(bool, keepsBeating);
        QFETCH(int, healthyAt);
        QFETCH(int, grants);
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        LateHost h;
        h.late = late;
        h.lateWaits = lateWaits;
        h.keepsBeating = keepsBeating;
        h.healthyAt = healthyAt;
        FakeUi ui;
        int oversleeps = 0;
        Supervisor s(a, h, ui, config(), [&](const std::string& l) { oversleeps += l.find("oversleep") != std::string::npos; });
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.spins, 0);
        QCOMPARE(oversleeps, grants);
        QCOMPARE(h.kills, healthyAt < 0 ? 1 : 0);
        QCOMPARE(appVersion(fs), std::string(healthyAt < 0 ? "1.0.0" : "1.1.0"));
        if (healthyAt < 0 && late < 100000) QVERIFY2(h.firstRunMs <= 4 * 66000, "the bad version ran for too long");
    }

    // The same bound for hang detection outside a trial: a starved launcher still kills a hung app after the third fresh window.
    void chronicOversleepStillDetectsAHang() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        LateHost h;
        h.late = 6000;
        h.lateWaits = 1000;
        h.keepsBeating = false;
        FakeUi ui;
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.kills, 1);
        QCOMPARE(h.spins, 0);
        QCOMPARE(h.firstRunMs, std::int64_t(1000 + 4 * 66000));
    }

    // I1, N1: a rename of the rollback is blocked (app/ -> app.failed/, app.old/ -> app/, or both). Retried every second; after 10 s of
    // dark wall the old version runs from app.old/; the renames are finished at the next start after the block is gone.
    void blockedRollbackRunsTheOldVersionInPlace_data() {
        QTest::addColumn<int>("way");
        QTest::addColumn<QStringList>("blocked");
        const QString first = QStringLiteral("mv /inst/app /inst/app.failed"), second = QStringLiteral("mv /inst/app.old /inst/app");
        const char* const ways[] = {"the trial fails now", "a power cut inside the rollback, found at start", "third trial start without healthy"};
        for (int way = 0; way < 3; ++way) {
            QTest::addRow("second rename: %s", ways[way]) << way << QStringList{second};
            QTest::addRow("first rename: %s", ways[way]) << way << QStringList{first};
            QTest::addRow("both renames: %s", ways[way]) << way << QStringList{first, second};
        }
        QTest::newRow("a leftover app.failed/ in the way") << 0 << QStringList{QStringLiteral("rm /inst/app.failed")};
    }
    void blockedRollbackRunsTheOldVersionInPlace() {
        QFETCH(int, way);
        QFETCH(QStringList, blocked);
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        h.maxSleeps = 200;  // ends a supervisor that would leave the wall dark
        h.fs = &fs;
        FakeUi ui;
        if (way == 0) {
            h.runs.push_back(Run{{beat(1000), exitAt(3000, 1)}});
        } else {
            QVERIFY(a.prepareLaunch().ok());
            if (way == 1) {
                FakeFileSystem probe = fs;
                (void)UpdateApplier(probe, kRoot, kData, {}, test::armNow).rollback("trial.crash");
                const auto cut = std::find(probe.opLog.begin(), probe.opLog.end(), blocked.first().toStdString());
                QVERIFY(cut != probe.opLog.end());
                fs.faultAt = static_cast<int>(cut - probe.opLog.begin());
                fs.fault = FakeFileSystem::Fault::CutBefore;
                (void)a.rollback("trial.crash");
                QVERIFY(fs.dead);
                fs.revive();
            } else {
                QVERIFY(a.prepareLaunch().ok());
                QVERIFY(a.prepareLaunch().ok());
            }
        }
        for (const QString& op : blocked) fs.failOps.insert(op.toStdString());
        // The old version, in place: crashes once (still blocked: no second 10 s wait), then asks for a restart; by then the block is gone.
        h.runs.push_back(Run{{beat(1000), healthy(1500), exitAt(5000, 9)}});
        h.runs.push_back(Run{{beat(1000), healthy(1500), exitAt(5000, 76)}});
        int starts = 0;
        std::vector<std::string> log;
        Supervisor s(a, h, ui, config(), [&](const std::string& l) {
            log.push_back(l);
            if (l.find("event=app.started") == 0 && ++starts == (way == 0 ? 3 : 2)) fs.failOps.clear();
        });
        QCOMPARE(s.run(), 0);
        const std::size_t first = way == 0 ? 1 : 0;
        QCOMPARE(h.trees.size(), first + 3);
        QVERIFY(h.trees[first] == AppTree::OldInPlace);
        QVERIFY(h.trees[first + 1] == AppTree::OldInPlace);
        QVERIFY(h.trees[first + 2] == AppTree::Current);
        QCOMPARE(h.startsWithoutExe, 0);
        const std::int64_t darkFrom = way == 0 ? h.startTimes[0] + 3000 : std::int64_t(1000000);
        QCOMPARE(h.startTimes[first] - darkFrom, std::int64_t(10000));
        std::vector<std::int64_t> sleeps(10, 1000);
        sleeps.push_back(1000);  // the crash backoff
        QCOMPARE(h.sleeps, sleeps);
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QVERIFY(!fs.exists(kRoot + "/app.old") && !fs.exists(kRoot + "/app.failed"));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
    }

    // N1, CR-1's scenario: 1.1.0 crashes at every start and something of its rollback stays blocked for an hour. The wall is lit but for the
    // seconds of retries.
    void blockedRollbackForAnHour_data() {
        QTest::addColumn<QStringList>("blocked");
        const QString first = QStringLiteral("mv /inst/app /inst/app.failed"), second = QStringLiteral("mv /inst/app.old /inst/app");
        QTest::newRow("first rename") << QStringList{first};
        QTest::newRow("second rename") << QStringList{second};
        QTest::newRow("both renames") << QStringList{first, second};
        QTest::newRow("app.failed/ cannot be deleted") << QStringList{QStringLiteral("rm /inst/app.failed")};
        QTest::newRow("settings cannot be restored") << QStringList{QStringLiteral("cpr /inst/update/snapshot/config.json /data/config.json")};
        QTest::newRow("journal cannot be written (disk full)") << QStringList{QStringLiteral("write /inst/update/journal.txt")};
    }
    void blockedRollbackForAnHour() {
        QFETCH(QStringList, blocked);
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        HourHost h(fs);
        FakeUi ui;
        Supervisor s(a, h, ui, config(), [&](const std::string& l) {
            if (l == "event=app.started trial=1") for (const QString& op : blocked) fs.failOps.insert(op.toStdString());
        });
        QCOMPARE(s.run(), 0);
        qInfo("lit %d of 3600 s", int(h.lit / 1000));
        QVERIFY2(h.lit >= 3585000, qPrintable(QStringLiteral("lit only %1 of 3600 s").arg(h.lit / 1000)));
        QCOMPARE(h.trees.size(), std::size_t(2));
        QVERIFY(h.trees[0] == AppTree::Current && h.trees[1] == AppTree::OldInPlace);
        // The next start of the PC, nothing blocked any more.
        fs.failOps.clear();
        Result<LaunchMode> m = UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));  // also when the journal could not be written: 1.1.0 gets no second trial
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt") && !fs.exists(kRoot + "/app.old") && !fs.exists(kRoot + "/app.failed"));
    }

    // The same launcher, once the journal can be written again: the rollback is finished, 1.1.0 is not tried a second time.
    void unrecordedFailureIsRolledBackNotTriedAgain() {
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
        fs.files[kData + "/config.json"] = "migrated";
        fs.failPrefix = "write " + kRoot + "/update/journal.txt";
        QVERIFY(!a.rollback("trial.crash").ok());
        QVERIFY(!a.prepareLaunch().ok());
        QVERIFY(a.mustStartOldTree());
        fs.failPrefix.clear();
        Result<LaunchMode> m = a.prepareLaunch();
        QVERIFY(m.ok());
        QCOMPARE(int(m.value()), int(LaunchMode::Normal));
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QCOMPARE(fs.files[kData + "/config.json"], std::string("cfg"));
        QVERIFY(!a.mustStartOldTree());
    }

    // D8 (ruling 569): the app announces "updated" when the version in its own ledger is older than itself, and the new version writes itself into that
    // ledger. A rollback puts the ledger back, and says "rolled-back" in last-result.txt, before the old version is started: so that one finds its
    // own version there and the failure beside it, and never "updated". A guard: it holds since the launcher takes snapshots.
    void theOldVersionFindsItsOwnLedgerAfterARollback() {
        struct LedgerHost final : HourHost {
            explicit LedgerHost(FakeFileSystem& f) : HourHost(f), files(f) {}
            FakeFileSystem& files;
            int newStarts = 0;
            std::string ledgerFound, resultFound;   // what the old version found at its first start after the new one
            mithnah::common::Status startApp(AppTree tree) override {
                const mithnah::common::Status s = HourHost::startApp(tree);
                if (!s.ok()) return s;
                if (files.files["/inst/app/mithnah.exe"] == "exe-1.1") {
                    ++newStarts;
                    files.files["/data/update-state.json"] = "lastVersion 1.1.0, notice updated";
                } else if (newStarts > 0 && ledgerFound.empty()) {
                    ledgerFound = files.files["/data/update-state.json"];
                    resultFound = files.files["/inst/update/last-result.txt"];
                }
                return s;
            }
        };
        FakeFileSystem fs = install(true);
        fs.files[kData + "/update-state.json"] = "lastVersion 1.0.0";
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        LedgerHost h(fs);
        FakeUi ui;
        QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
        QCOMPARE(h.newStarts, 1);
        QCOMPARE(h.ledgerFound, std::string("lastVersion 1.0.0"));
        QVERIFY2(h.resultFound.find("result rolled-back\nversion 1.1.0\n") != std::string::npos, h.resultFound.c_str());
    }

    // Ruling 56, CR-1b's probe: 1.1.0 crashes in its trial, the journal (or everything in update/) cannot be written, and the PC is restarted
    // with that fault still there. Before the fix: lit 0 of 600 s.
    void litAfterARestartWithAnUnwritableJournal_data() {
        QTest::addColumn<QStringList>("prefix");
        QTest::addColumn<bool>("provable");
        QTest::newRow("journal") << QStringList{"write /inst/update/journal.txt"} << true;
        QTest::newRow("every write") << QStringList{"write /inst/update"} << true;
        QTest::newRow("every write and rename in update/") << QStringList{"write /inst/update", "mv /inst/update"} << false;
    }
    void litAfterARestartWithAnUnwritableJournal() {
        QFETCH(QStringList, prefix);
        QFETCH(bool, provable);
        FakeFileSystem fs = install(true);
        FakeUi ui;
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, false, 600000);
            h.onNewVersion = [&] { for (const QString& p : prefix) fs.failPrefixes.insert(p.toStdString()); };
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            QCOMPARE(h.newStarts, 1);
            QVERIFY2(h.lit >= 585000, qPrintable(QStringLiteral("lit %1 of 600 s").arg(h.lit / 1000)));
        }
        for (int restart = 0; restart < 2; ++restart) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, false, 600000);
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            qInfo("after the restart: lit %d of 600 s", int(h.lit / 1000));
            QVERIFY2(h.lit >= 585000, qPrintable(QStringLiteral("lit %1 of 600 s after a restart").arg(h.lit / 1000)));
            QCOMPARE(h.newStarts, 0);
        }
        fs.failPrefixes.clear();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        SessionHost h(fs, false, 600000);
        QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
        QCOMPARE(h.newStarts, provable ? 0 : 1);  // nothing at all could be written down: the trial goes on, once
        QVERIFY(h.lit >= 585000);
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), std::vector<std::string>{"1.1.0"});
    }

    // The same faults and a good 1.1.0: whatever is blocked from its first start on, it stays or comes back, and is never marked bad.
    void goodVersionSurvivesAnUnwritableJournal() {
        for (bool renames : {false, true}) {
            FakeFileSystem fs = install(true);
            FakeUi ui;
            for (int session = 0; session < 4; ++session) {
                UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
                SessionHost h(fs, true, 600000);
                if (session == 0)
                    h.onNewVersion = [&] {
                        fs.failPrefixes = {"write /inst/update", "rm /inst/update/journal.txt"};
                        if (renames) fs.failPrefixes.insert("mv /inst/update");
                    };
                if (session == 3) fs.failPrefixes.clear();
                QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
                QVERIFY2(h.lit >= 585000, qPrintable(QStringLiteral("session %1: lit %2 of 600 s").arg(session).arg(h.lit / 1000)));
            }
            QCOMPARE(appVersion(fs), std::string("1.1.0"));
            QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
            QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
        }
    }

    // A confirmation that is blocked for a moment is finished while the app runs; the app is not disturbed and nothing is tried again.
    void blockedConfirmationIsRetriedWhileTheAppRuns() {
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        fs.failOps = {"rm " + kRoot + "/update/journal.txt"};
        h.runs.push_back(Run{{beat(1000), healthy(2000), beat(10000), beat(50000), beat(63000), beat(70000), beat(124000), exitAt(125000, 0)}});
        int tries = 0;
        Supervisor s(a, h, ui, config(), [&](const std::string& l) {
            if (l.find("event=confirm.failed") == 0 && ++tries == 2) fs.failOps.clear();
        });
        QCOMPARE(s.run(), 0);
        QCOMPARE(tries, 2);
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
        QVERIFY(!fs.exists(kRoot + "/update/snapshot.confirmed"));
        QCOMPARE(appVersion(fs), std::string("1.1.0"));
    }

    // Ruling 49: the old version is back and only a record is missing: at most 2 s of waiting at each start of the launcher, none at the later
    // starts of the app; and the rollback stays open.
    void missingRecordDelaysAStartByTwoSecondsAtMost_data() {
        QTest::addColumn<QString>("blocked");
        QTest::newRow("bad list cannot be read") << "";
        QTest::newRow("bad list cannot be written") << "write /inst/update/bad-versions.txt";
        QTest::newRow("last-result cannot be written") << "write /inst/update/last-result.txt";
        QTest::newRow("journal cannot be deleted") << "rm /inst/update/journal.txt";
    }
    void missingRecordDelaysAStartByTwoSecondsAtMost() {
        QFETCH(QString, blocked);
        FakeFileSystem fs = install(true);
        fs.files[kRoot + "/update/bad-versions.txt"] = serializeBadVersions({"1.0.5"});
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(a.prepareLaunch().ok());
            if (blocked.isEmpty()) fs.unreadable.insert(kRoot + "/update/bad-versions.txt");
            else fs.failOps.insert(blocked.toStdString());
            (void)a.rollback("trial.crash");
        }
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        for (int launcher = 0; launcher < 2; ++launcher) {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            FakeHost h;
            FakeUi ui;
            h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 76)}});
            h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 0)}});
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            QCOMPARE(h.startTimes.size(), std::size_t(2));
            QVERIFY2(h.startTimes[0] - 1000000 <= 2000, qPrintable(QStringLiteral("dark for %1 ms").arg(h.startTimes[0] - 1000000)));
            QCOMPARE(h.startTimes[1] - h.startTimes[0], std::int64_t(1000));
            QVERIFY(fs.exists(kRoot + "/update/journal.txt"));
        }
        fs.unreadable.clear();
        fs.failOps.clear();
        QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        QCOMPARE(parseBadVersions(fs.files[kRoot + "/update/bad-versions.txt"]), (std::vector<std::string>{"1.0.5", "1.1.0"}));
        QVERIFY(!fs.exists(kRoot + "/update/journal.txt"));
    }

    // Ruling 57 at the wall: app/.mithnah-tree cannot be read, in any phase, with a 1.1.0 that crashes: lit within seconds.
    void unreadableTreeFileKeepsTheWallLit_data() {
        QTest::addColumn<int>("phase");
        QTest::addColumn<bool>("oldTree");
        QTest::newRow("armed update") << int(Phase::Build) << true;
        QTest::newRow("trial") << int(Phase::Trial) << true;
        QTest::newRow("rollback") << int(Phase::Rollback) << true;
        QTest::newRow("leftover rollback, fresh install, no app.old/") << int(Phase::Rollback) << false;
    }
    void unreadableTreeFileKeepsTheWallLit() {
        QFETCH(int, phase);
        QFETCH(bool, oldTree);
        FakeFileSystem fs = install(Phase(phase) == Phase::Build);
        if (Phase(phase) != Phase::Build) {
            Journal j;
            j.phase = Phase(phase);
            j.version = "1.1.0";
            j.previous = "1.0.0";
            j.attempts = 1;
            fs.files[kRoot + "/update/journal.txt"] = serializeJournal(j);
            if (oldTree) {
                putTree(fs, kRoot + "/app.old", "1.0.0", "exe-1.0");
                putTree(fs, kRoot + "/app", "1.1.0", "exe-1.1");
            }
        }
        fs.unreadable.insert(kRoot + "/app/.mithnah-tree");
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        SessionHost h(fs, false, 600000);
        FakeUi ui;
        QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
        QVERIFY2(h.firstLit >= 0 && h.firstLit - 1000000 <= 12000, qPrintable(QStringLiteral("lit after %1 ms").arg(h.firstLit - 1000000)));
        QCOMPARE(h.newStarts, 0);
        QVERIFY(h.lit >= 570000);
    }

    // The journal or the tree file cannot be read after 1.1.0 was cut in its first trial window: the old version runs in place with ITS settings,
    // and what the operator saves there is neither overwritten when the trial goes on nor when it then fails.
    void savesSurviveAnUnreadableFileInATrial_data() {
        QTest::addColumn<QString>("file");
        QTest::addColumn<bool>("rollback");
        QTest::newRow("journal") << "/update/journal.txt" << false;
        QTest::newRow("tree file") << "/app/.mithnah-tree" << false;
        QTest::newRow("journal, cut in the rollback before the settings were back") << "/update/journal.txt" << true;
        QTest::newRow("tree file, cut in the rollback before the settings were back") << "/app/.mithnah-tree" << true;
    }
    void savesSurviveAnUnreadableFileInATrial() {
        QFETCH(QString, file);
        QFETCH(bool, rollback);
        FakeFileSystem fs = install(true);
        fs.files[kData + "/config.json"] = "original";
        {
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            QVERIFY(a.prepareLaunch().ok());
            fs.files[kData + "/config.json"] = "migrated:original";
            fs.afterOp = [&](const std::string& op) { fs.dead = op == "write " + kRoot + "/update/journal.txt"; };
            if (rollback) QVERIFY(!a.rollback("trial.crash").ok());
            fs.afterOp = nullptr;
            fs.revive();
        }
        fs.unreadable.insert(kRoot + file.toStdString());
        std::string saved;
        for (int session = 0; session < 3; ++session) {
            if (session == 2) fs.unreadable.clear();
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, false, 600000);
            FakeUi ui;
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            QVERIFY(h.lit >= 585000);
            QCOMPARE(h.newStarts, session == 2 && !rollback ? 1 : 0);
            QCOMPARE(h.seen, session == 0 ? std::string("original") : saved);
            saved = h.saved;
        }
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
    }

    // Ruling 74: the splash goes with the healthy signal, or 15 s after the first heartbeat of the run. Once per run, at every start alike.
    void splashGoes15sAfterTheFirstHeartbeat_data() {
        QTest::addColumn<QVector<int>>("beats");
        QTest::addColumn<int>("healthyAt");
        QTest::addColumn<int>("exitsAt");
        QTest::addColumn<int>("hiddenAt");
        const QVector<int> every5s{2000, 7000, 12000, 17000, 22000, 27000, 32000};
        QTest::newRow("never healthy") << every5s << -1 << 33000 << 17000;
        QTest::newRow("never healthy, beats between the deadlines") << QVector<int>{2000, 16000, 30000} << -1 << 33000 << 17000;
        QTest::newRow("healthy at once") << every5s << 2500 << 33000 << 2500;
        QTest::newRow("healthy just before") << every5s << 16999 << 33000 << 16999;
        QTest::newRow("healthy after") << every5s << 25000 << 33000 << 17000;
        QTest::newRow("healthy before any heartbeat") << QVector<int>{3000, 8000, 13000, 18000, 23000} << 1000 << 24000 << 1000;
        QTest::newRow("late first heartbeat") << QVector<int>{100000, 105000, 110000, 115000} << -1 << 119000 << 115000;
        QTest::newRow("ends before") << every5s << -1 << 16000 << -1;
        QTest::newRow("no heartbeat") << QVector<int>{} << -1 << 90000 << -1;
    }
    void splashGoes15sAfterTheFirstHeartbeat() {
        QFETCH(QVector<int>, beats);
        QFETCH(int, healthyAt);
        QFETCH(int, exitsAt);
        QFETCH(int, hiddenAt);
        Run run;
        for (int at : beats)
            if (at < exitsAt) run.steps.push_back(beat(at));
        if (healthyAt >= 0) run.steps.push_back(healthy(healthyAt));
        std::stable_sort(run.steps.begin(), run.steps.end(), [](const Step& a, const Step& b) { return a.at < b.at; });
        run.steps.push_back(exitAt(exitsAt, 0xC0000005));
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        ui.host = &h;
        // Crashes twice, then is restarted on request: three runs, all the same.
        h.runs.push_back(run);
        h.runs.push_back(run);
        run.steps.back() = exitAt(exitsAt, 76);
        h.runs.push_back(run);
        QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(4));  // the last one quits at once
        QVERIFY(h.kills.empty());
        QCOMPARE(ui.shows, 4 + 3 + 2);  // before each start, at the end of each run but the operator's quit, and at each wait after a failure
        QCOMPARE(ui.hiddenAt, hiddenAt < 0 ? std::vector<std::int64_t>() : std::vector<std::int64_t>(3, hiddenAt));
    }

    // Ruling 829: no wait without an app shows the desktop, whatever the app had reached before it ended. The waits themselves are as they were.
    void splashIsUpInEveryWait_data() {
        QTest::addColumn<int>("what");
        QTest::addColumn<int>("waits");
        QTest::newRow("crashes, never healthy") << 0 << 9;
        QTest::newRow("crashes after it was healthy") << 1 << 9;
        QTest::newRow("crashes 15 s after the first heartbeat, never healthy") << 2 << 9;
        QTest::newRow("hangs after it was healthy") << 3 << 9;
        QTest::newRow("crashes after it was healthy, then cannot be started") << 4 << 9;
        QTest::newRow("asks for an update again and again") << 5 << 8;  // the first exit 75 has no wait
        QTest::newRow("fails its trial after the 15 s, the rollback is blocked") << 6 << 10;
    }
    void splashIsUpInEveryWait() {
        QFETCH(int, what);
        QFETCH(int, waits);
        FakeFileSystem fs = install(what == 6);
        if (what == 6) fs.failPrefix = "mv " + kRoot + "/app.old " + kRoot + "/app";
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        ui.host = &h;
        h.splashUp = [&ui] { return ui.up; };
        const std::vector<Step> late{beat(1000), beat(10000), beat(17000), exitAt(20000, 1)};
        for (int i = 0; i < 9; ++i) {
            Run run;
            if (what == 0) run.steps = {beat(1000), exitAt(3000, 1)};
            else if (what == 2 || what == 6) run.steps = late;
            else if (what == 3) run.steps = {beat(1000), healthy(1500)};
            else run.steps = {beat(1000), healthy(1500), exitAt(3000, what == 5 ? 75 : 1)};
            run.startFails = what == 4 && i > 0;
            h.runs.push_back(run);
        }
        if (what == 6) h.runs.resize(1);
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.splashInSleep.size(), std::size_t(waits));
        QCOMPARE(h.splashInSleep, std::vector<bool>(h.splashInSleep.size(), true));
        QCOMPARE(ui.showsOverTheApp, 0);
        if (what != 5 && what != 6) QCOMPARE(h.sleeps, (std::vector<std::int64_t>{1000, 2000, 5000, 10000, 30000, 60000, 120000, 300000, 300000}));
    }

    // Ruling 849: the splash comes above a technician's window only when the app had been on the wall, never at each try of a crash loop.
    void theSplashIsRaisedOncePerRunThatReachedTheWall_data() {
        QTest::addColumn<int>("what");
        QTest::addColumn<int>("raises");
        QTest::newRow("crashes at once") << 0 << 0;
        QTest::newRow("beats, crashes before it is healthy") << 1 << 0;
        QTest::newRow("cannot be started") << 2 << 0;
        QTest::newRow("no sign of life, killed after the grace") << 3 << 0;
        QTest::newRow("healthy, then crashes") << 4 << 9;
        QTest::newRow("healthy, then hangs") << 5 << 9;
        QTest::newRow("on the wall without being healthy, then crashes") << 6 << 9;
        QTest::newRow("healthy once, then crashes at once") << 7 << 1;
    }
    void theSplashIsRaisedOncePerRunThatReachedTheWall() {
        QFETCH(int, what);
        QFETCH(int, raises);
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        ui.host = &h;
        for (int i = 0; i < 9; ++i) {
            Run run;
            if (what == 0 || (what == 7 && i > 0)) run.steps = {exitAt(500, 1)};
            else if (what == 1) run.steps = {beat(1000), exitAt(3000, 1)};
            else if (what == 4 || what == 7) run.steps = {beat(1000), healthy(1500), exitAt(3000, 1)};
            else if (what == 5) run.steps = {beat(1000), healthy(1500)};
            else if (what == 6) run.steps = {beat(1000), beat(10000), beat(17000), exitAt(20000, 1)};
            run.startFails = what == 2;
            h.runs.push_back(run);
        }
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(ui.raises, raises);
        QCOMPARE(ui.showsOverTheApp, 0);  // after the app's end was seen, killed ones too
    }

    // Ruling 831: the second text from the fourth failure in a row, or from the first once the wall has been a minute without the app.
    void whichWordsInTheWaits_data() {
        QTest::addColumn<int>("what");
        QTest::addColumn<QString>("texts");
        QTest::newRow("crashes after it was healthy") << 0 << QStringLiteral("AAABBBBBB");
        QTest::newRow("crashes at once, never on the wall") << 1 << QStringLiteral("AAABBBBBB");
        QTest::newRow("cannot be started") << 2 << QStringLiteral("AAABBBBBB");
        QTest::newRow("asks for an update again and again") << 3 << QStringLiteral("AAABBBBB");
        QTest::newRow("hangs without a sign of life for the 90 s of grace") << 4 << QStringLiteral("BBBBBBBBB");
        QTest::newRow("a run of ten minutes in the middle") << 5 << QStringLiteral("AAABBAAAB");
        QTest::newRow("a restart the operator asked for in the middle") << 6 << QStringLiteral("AAABAAAB");
    }
    void whichWordsInTheWaits() {
        QFETCH(int, what);
        QFETCH(QString, texts);
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        ui.host = &h;
        std::string seen;
        h.onSleep = [&] { seen += ui.text; };
        for (int i = 0; i < 9; ++i) {
            Run run;
            if (what == 1) run.steps = {exitAt(500, 1)};
            else if (what != 4) run.steps = {beat(1000), healthy(1500), exitAt(3000, what == 3 ? 75 : what == 6 && i == 4 ? 76 : 1)};
            run.startFails = what == 2;
            if (what == 5 && i == 5) {
                run.steps = {beat(1000), healthy(1500)};
                for (int t = 11000; t < 610000; t += 10000) run.steps.push_back(beat(t));
                run.steps.push_back(exitAt(610000, 1));
            }
            h.runs.push_back(run);
        }
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(QString::fromStdString(seen), texts);
    }

    // The launcher ends with the app after the operator's quit and the installer's stop: no splash flashes up behind it. Nor with no-restart.
    void noSplashAfterQuitOrStop() {
        for (int how : {0, 1, 2, 3}) {
            FakeFileSystem fs = install(false);
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            FakeHost h;
            FakeUi ui;
            ui.host = &h;
            h.exitOnQuit = how != 2;  // 2: the app does not listen and is terminated
            Run run{{beat(1000), healthy(1500)}};
            if (how == 0) run.steps.push_back(exitAt(5000, 0));
            else if (how == 3) run.steps.push_back(exitAt(5000, 7));
            else run.steps.push_back(Step{5000, HostEvent::StopRequested});
            h.runs.push_back(run);
            SupervisorConfig c = config();
            c.noRestart = how == 3;
            QCOMPARE(Supervisor(a, h, ui, c).run(), how == 3 ? 7 : 0);
            QCOMPARE(h.startTimes.size(), std::size_t(1));
            QCOMPARE(ui.shows, 1);  // the one before the start
            QVERIFY(!ui.up);
        }
    }

    // In a trial: the splash goes, the deadline stays. 60 s without healthy is a rollback, and the old version's splash goes the same way.
    void splashSaysNothingAboutTheTrial() {
        for (bool getsHealthy : {false, true}) {
            FakeFileSystem fs = install(true);
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            FakeHost h;
            FakeUi ui;
            ui.host = &h;
            Run run;
            for (int at = 1000; at < 60000; at += 5000) run.steps.push_back(beat(at));
            if (getsHealthy) {
                run.steps.push_back(healthy(59000));
                run.steps.push_back(exitAt(59500, 0));
            }
            h.runs.push_back(run);
            h.runs.push_back(Run{{beat(1000), beat(10000), beat(20000), exitAt(21000, 0)}});
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            QCOMPARE(appVersion(fs), std::string(getsHealthy ? "1.1.0" : "1.0.0"));
            if (getsHealthy) {
                QVERIFY(h.kills.empty());
                QCOMPARE(ui.hiddenAt, (std::vector<std::int64_t>{16000}));
            } else {
                QCOMPARE(h.kills.size(), std::size_t(1));
                QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(60000));
                QCOMPARE(ui.hiddenAt, (std::vector<std::int64_t>{16000, 16000}));
            }
        }
    }

    // A good 1.1.0, cut in its first trial window, and then neither the journal nor the tree file can be read: nobody saw it fail, so the old
    // version is only a stand-in. When the files can be read again the trial goes on and 1.1.0 stays.
    void unreadableFilesAreNoFailure() {
        FakeFileSystem fs = install(true);
        QVERIFY(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().ok());
        fs.unreadable = {kRoot + "/update/journal.txt", kRoot + "/app/.mithnah-tree"};
        for (int session = 0; session < 3; ++session) {
            if (session == 2) fs.unreadable.clear();
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, true, 600000);
            FakeUi ui;
            QCOMPARE(Supervisor(a, h, ui, config()).run(), 0);
            QVERIFY(h.lit >= 585000);
            QCOMPARE(h.newStarts, session == 2 ? 1 : 0);
        }
        QCOMPARE(appVersion(fs), std::string("1.1.0"));
        QVERIFY(!fs.files.count(kRoot + "/update/bad-versions.txt"));
    }

    // Chains of LASTING faults at the level of the wall: 2 to 5 sessions of the PC, each with up to four things blocked or unreadable for as long
    // as it lasts (from its start, or from the first start of 1.1.0 on), and some ended by a power cut at a random operation. In every session
    // the wall must be lit but for a few tries; a version seen to fail never runs again once one record of that could be made; what the operator
    // saved is there at the end. Then the faults are gone and everything settles: a good 1.1.0 is in place, a bad one is listed.
    void randomChainsOfLastingFaults() {
        const std::vector<std::string> blockable = {
            "write /inst/update/journal.txt", "rm /inst/update/journal.txt", "write /inst/update/bad-versions.txt",
            "write /inst/update/last-result.txt", "rm /inst/update/staging", "rm /inst/update/armed", "rm /inst/app.failed", "rm /inst/app.new",
            "rm /inst/app.old", "mv /inst/app /inst/app.old", "mv /inst/app.new /inst/app", "mv /inst/app /inst/app.failed",
            "mv /inst/app /inst/app.new", "mv /inst/app.old /inst/app", "mv /inst/update/snapshot ", "mv /inst/update/snapshot.tmp",
            "cp /inst/update/staging", "cp /data", "cpr ", "rm /inst/update/snapshot", "rm /inst/update/snapshot.restored",
            "rm /inst/update/snapshot.confirmed", "rm /inst/update/snapshot.returned", "write /inst/update/discards.txt"};
        const std::vector<std::string> readable = {"/update/journal.txt", "/update/bad-versions.txt", "/app/.mithnah-tree", "/app.old/.mithnah-tree",
                                                   "/update/staging/staging.txt", "/app/mithnah.exe", "/update/last-result.txt"};
        std::mt19937 g(20261213);
        auto below = [&g](unsigned n) { return static_cast<unsigned>(g() % n); };
        std::vector<std::string> broken;
        std::int64_t worstDark = 0;
        int sessions = 0, lost = 0, lostUnexplained = 0, secondTrials = 0, journalsLost = 0, stagedZeroed = 0;
        const int kRuns = 6000;
        for (int run = 0; run < kRuns; ++run) {
            const bool good = below(2);
            FakeFileSystem fs = install(true);
            std::string context = "run " + std::to_string(run) + (good ? " good" : " bad");
            auto note = [&](const std::string& what) { if (broken.size() < 20) broken.push_back(context + ": " + what); };
            std::string latest = "cfg", why;  // why: the reason of the last refusal or rollback
            bool restoreBlocked = false, recordedFailure = false, wasTried = false;
            const int faulty = 2 + static_cast<int>(below(4));
            for (int session = 0; session < faulty + 4; ++session) {
                fs.revive();
                fs.failPrefixes.clear();
                fs.unreadable.clear();
                fs.ops = 0;
                context += " |";
                std::set<std::string> block, unread;
                bool cut = false;
                const bool late = below(2);
                if (session < faulty) {
                    for (unsigned n = below(5); n > 0; --n) {
                        if (below(3)) block.insert(blockable[below(static_cast<unsigned>(blockable.size()))]);
                        else unread.insert(kRoot + readable[below(static_cast<unsigned>(readable.size()))]);
                    }
                    cut = below(3) == 0;
                    if (cut) {
                        fs.faultAt = static_cast<int>(below(45));
                        fs.fault = FakeFileSystem::Fault(1 + below(3));
                        context += " cut" + std::to_string(int(fs.fault)) + "@" + std::to_string(fs.faultAt);
                    }
                    for (const std::string& b : block) context += " [" + b + "]";
                    for (const std::string& u : unread) context += " {" + u + "}";
                    if (late) context += " late";
                }
                // What a power cut may have done to the files meanwhile: the journal is gone or zeroed, a staged file is zeroed.
                if (session > 0 && session < faulty) {
                    const std::string journal = kRoot + "/update/journal.txt", staged = kRoot + "/update/staging/files/mithnah.exe";
                    if (fs.files.count(journal) && below(4) == 0) {
                        const bool gone = below(2);
                        context += gone ? " journal-gone" : " journal-zeroed";
                        if (gone) fs.files.erase(journal);
                        else fs.files[journal] = std::string(fs.files[journal].size(), '\0');
                        ++journalsLost;
                        // Known to have failed only if one of the other two records says so.
                        recordedFailure = recordedFailure && (fs.exists(kRoot + "/update/bad-versions.txt") || fs.exists(kRoot + "/update/snapshot.restored"));
                    }
                    if (fs.files.count(staged) && below(6) == 0) {
                        context += " staged-zeroed";
                        fs.files[staged] = std::string(fs.files[staged].size(), '\0');
                        ++stagedZeroed;
                    }
                }
                auto apply = [&] {
                    fs.failPrefixes = block;
                    fs.unreadable = unread;
                };
                UpdateApplier a(fs, kRoot, kData, [&why](const std::string& l) {
                    for (const char* end : {"event=update.rejected ", "event=update.rollback "})
                        if (l.find(end) == 0) why = l.substr(l.find("reason=") + 7);
                }, test::armNow);
                SessionHost h(fs, good, 600000);
                if (late) h.onNewVersion = apply;
                else apply();
                FakeUi ui;
                (void)Supervisor(a, h, ui, config()).run();
                ++sessions;
                for (const std::string& b : block) restoreBlocked = restoreBlocked || b == "cpr " || b == "mv /inst/update/snapshot ";
                if (!fs.dead) {
                    const std::int64_t dark = 600000 - h.lit;
                    worstDark = std::max(worstDark, dark);
                    if (dark > 45000) note("dark for " + std::to_string(dark / 1000) + " s");
                }
                wasTried = wasTried || h.newStarts > 0;
                if (recordedFailure && h.newStarts > 0) note("a version known to have failed was started again");
                if (!good && h.newStarts > 1) note("started twice in one session");
                if (h.newCrashed) {
                    Result<Journal> j = parseJournal(fs.files.count(kRoot + "/update/journal.txt") ? fs.files[kRoot + "/update/journal.txt"] : "");
                    const std::string list = fs.files.count(kRoot + "/update/bad-versions.txt") ? fs.files[kRoot + "/update/bad-versions.txt"] : "";
                    recordedFailure = (j && j.value().phase == Phase::Rollback) || list.find("1.1.0\n") != std::string::npos ||
                                      fs.exists(kRoot + "/update/snapshot.restored");
                    if (!recordedFailure) ++secondTrials;
                }
                if (h.firstLit >= 0 && h.seen.find(latest) == std::string::npos) {
                    ++lost;
                    if (!restoreBlocked) {
                        ++lostUnexplained;
                        note("the operator had saved " + latest + ", the wall shows " + h.seen);
                    }
                }
                if (!h.saved.empty()) latest = h.saved;
            }
            if (fs.exists(kRoot + "/update/journal.txt") || fs.exists(kRoot + "/update/staging")) note("did not settle");
            const std::vector<std::string> bad =
                parseBadVersions(fs.files.count(kRoot + "/update/bad-versions.txt") ? fs.files[kRoot + "/update/bad-versions.txt"] : "");
            if (!good && (appVersion(fs) != "1.0.0")) note("ends on " + appVersion(fs));
            if (!good && wasTried && bad != std::vector<std::string>{"1.1.0"}) note("the failed version is not listed");
            if (good && !bad.empty()) {
                // Only by the rule: three recorded trial starts ended before "healthy". Never for a build, a package or a record.
                ++goodListed_[why];
                if (why != "trial.attempts") note("a good version is listed because of " + why);
            }
        }
        std::string listed;
        for (const auto& g : goodListed_) listed += g.first + " " + std::to_string(g.second) + "; ";
        qInfo("lasting faults: %d runs, %d sessions, longest dark time %d s, settings lost %d times (%d without a blocked restore), %d second trials, "
              "%d journals lost, %d staged files zeroed, good versions listed: %s", kRuns, sessions, int(worstDark / 1000), lost, lostUnexplained, secondTrials,
              journalsLost, stagedZeroed, listed.empty() ? "none" : listed.c_str());
        for (const std::string& b : broken) qInfo("broken chain: %s", b.c_str());
        QVERIFY2(broken.empty(), broken.empty() ? "" : broken.front().c_str());
    }

    // Ruling 100, the reviewer's probe: the journal is gone or zeroed after the first trial start. A version that crashes is rolled back at its
    // next crash instead of being restarted for ever beside a complete app.old/; a good one is confirmed. Nor does it stay dark when the journal
    // cannot be written again.
    void lostTrialJournalNeverDarkensTheWall_data() {
        QTest::addColumn<bool>("zeroed");
        QTest::addColumn<bool>("good");
        QTest::addColumn<bool>("locked");
        for (bool zeroed : {false, true})
            for (bool good : {false, true})
                for (bool locked : {false, true})
                    QTest::newRow(qPrintable(QStringLiteral("%1, %2%3").arg(QLatin1String(zeroed ? "zeroed" : "gone"), QLatin1String(good ? "good" : "bad"),
                                                                          QLatin1String(locked ? ", not writable" : "")))) << zeroed << good << locked;
    }
    void lostTrialJournalNeverDarkensTheWall() {
        QFETCH(bool, zeroed);
        QFETCH(bool, good);
        QFETCH(bool, locked);
        const std::string journal = kRoot + "/update/journal.txt";
        FakeFileSystem fs = install(true);
        QCOMPARE(int(UpdateApplier(fs, kRoot, kData, {}, test::armNow).prepareLaunch().value()), int(LaunchMode::Trial));
        if (zeroed) fs.files[journal] = std::string(fs.files[journal].size(), '\0');
        else fs.files.erase(journal);
        if (locked) fs.failPrefixes = {"write " + journal};
        std::string latest = "cfg";
        for (int session = 0; session < 4; ++session) {
            if (session == 2) fs.failPrefixes.clear();
            fs.revive();
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, good, 600000);
            FakeUi ui;
            (void)Supervisor(a, h, ui, config()).run();
            QVERIFY2(h.lit >= 585000, qPrintable(QStringLiteral("session %1: lit %2 s of 600").arg(session).arg(h.lit / 1000)));
            QVERIFY2(h.seen.find(latest) != std::string::npos, h.seen.c_str());
            if (locked && session < 2) QCOMPARE(h.newStarts, 0);
            latest = h.saved;
        }
        QCOMPARE(appVersion(fs), std::string(good ? "1.1.0" : "1.0.0"));
        QCOMPARE(fs.exists(kRoot + "/update/bad-versions.txt"), !good);
        QVERIFY(!fs.exists(journal));
    }

    // Ruling 101: swap and undo blocked, the old version runs from app.old/ and the operator saves; after a restart the journal cannot be read.
    // app.new/ is still there, so the new version never ran: the snapshot is older than what the operator saved and stays where it is.
    void nothingIsRestoredWhileTheSwapIsOpen() {
        FakeFileSystem fs = install(true);
        fs.failPrefixes = {"mv /inst/app.new /inst/app", "mv /inst/app.old /inst/app"};
        std::string saved;
        for (int session = 0; session < 3; ++session) {
            if (session == 1) fs.unreadable.insert(kRoot + "/update/journal.txt");
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            SessionHost h(fs, true, 600000);
            FakeUi ui;
            (void)Supervisor(a, h, ui, config()).run();
            QVERIFY(h.lit >= 585000);
            if (session) QCOMPARE(h.seen, saved);
            saved = h.saved;
        }
    }

    // The other way to lose app/: the second rename of a swap fails and so does its undo.
    void blockedUndoOfASwapRunsTheOldVersionInPlace() {
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        fs.failPrefix = "mv " + kRoot + "/app.";  // app.new/ -> app/ and app.old/ -> app/
        FakeHost h;
        h.maxSleeps = 200;
        h.fs = &fs;
        FakeUi ui;
        h.runs.push_back(Run{{beat(1000), healthy(1500), exitAt(5000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.trees.size(), std::size_t(1));
        QVERIFY(h.trees[0] == AppTree::OldInPlace);
        QCOMPARE(h.startTimes[0], std::int64_t(1000000 + 10000));
        // Next start of the PC, the marker long expired: app/ is the old version again and the update waits to be armed.
        fs.failPrefix.clear();
        fs.files.erase(kRoot + "/update/armed");
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Normal));
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        QCOMPARE(int(a.prepareLaunch().value()), int(LaunchMode::Trial));
        QCOMPARE(appVersion(fs), std::string("1.1.0"));
    }

    // A stop request (installer) while waiting for the blocked rename ends the launcher.
    void stopWhileTheRollbackIsBlocked() {
        FakeFileSystem fs = install(true);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        fs.failPrefix = "mv " + kRoot + "/app.old " + kRoot + "/app";
        h.runs.push_back(Run{{beat(1000), exitAt(3000, 1)}});
        h.stopDuringSleep = true;
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.sleeps.size(), std::size_t(1));
        QCOMPARE(h.startTimes.size(), std::size_t(1));
    }

    // Staged but not armed: a crash restart, a weekly restart (76) and the launcher start leave it alone. An app that keeps exiting 75
    // without a valid marker is slowed down instead of restarting the wall in a tight loop.
    void unarmedUpdateIsNotAppliedByRestarts() {
        FakeFileSystem fs = install(true);
        fs.files.erase(kRoot + "/update/armed");
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        for (int code : {5, 76, 75, 75, 75, 0}) h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, code)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QVERIFY(fs.exists(kRoot + "/update/staging/staging.txt"));
        QVERIFY(!fs.exists(kRoot + "/update/last-result.txt"));
        QCOMPARE(h.sleeps, (std::vector<std::int64_t>{1000 /* crash */, 1000, 2000 /* the second and third fruitless 75 */}));
    }

    // The normal way: the app runs, arms, exits 75; the update is applied at once.
    void armedThenExit75AppliesAtOnce() {
        FakeFileSystem fs = install(true);
        fs.files.erase(kRoot + "/update/armed");
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 75)}});
        h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 0)}});
        Supervisor s(a, h, ui, config(), [&](const std::string& l) {
            if (l.find("event=app.started") == 0 && l.find("trial=0") != std::string::npos) fs.files[kRoot + "/update/armed"] = test::armedText("1.1.0");
        });
        QCOMPARE(s.run(), 0);
        QCOMPARE(appVersion(fs), std::string("1.1.0"));
        QVERIFY(h.sleeps.empty());
    }

    // The installer's stop request: quit event first, terminate only if the app does not end within 5 s.
    void stopRequest() {
        for (bool appListens : {true, false}) {
            FakeFileSystem fs = install(false);
            UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
            FakeHost h;
            FakeUi ui;
            h.exitOnQuit = appListens;
            h.runs.push_back(Run{{beat(1000), healthy(1500), beat(11000), Step{12000, HostEvent::StopRequested}, beat(13000)}});
            Supervisor s(a, h, ui, config());
            QCOMPARE(s.run(), 0);
            QCOMPARE(h.quitRequests, 1);
            QCOMPARE(h.kills.size(), std::size_t(appListens ? 0 : 1));
            if (!appListens) QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(12000 + 5000));
            QCOMPARE(h.startTimes.size(), std::size_t(1));
        }
    }

    // The stop event stays set. An app that ignores the quit event is still terminated 5 s later, not waited for forever.
    void latchedStopStillTerminatesTheApp() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.exitOnQuit = false;
        h.latchStop = true;
        h.runs.push_back(Run{{beat(1000), healthy(1500), Step{12000, HostEvent::StopRequested}}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.quitRequests, 1);
        QCOMPARE(h.kills.size(), std::size_t(1));
        QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(12000 + 5000));
    }

    // A step that keeps failing must not keep the wall dark: after a few quick tries the current app/ is started anyway (README 6).
    void blockedUpdateStillStartsTheCurrentApp_data() {
        QTest::addColumn<QString>("blocked");
        QTest::newRow("app/ cannot be renamed (open handle)") << "mv /inst/app /inst/app.old";
        QTest::newRow("app.new/ cannot be renamed") << "mv /inst/app.new /inst/app";
        QTest::newRow("journal cannot be written (disk full)") << "write /inst/update/journal.txt";
        QTest::newRow("staged files cannot be copied") << "cp /inst/update/staging/files/mithnah.exe";
    }
    void blockedUpdateStillStartsTheCurrentApp() {
        QFETCH(QString, blocked);
        FakeFileSystem fs = install(true);
        fs.failPrefix = blocked.toStdString();
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.maxSleeps = 50;
        h.runs.push_back(Run{{beat(1000), healthy(2000), exitAt(5000, 0)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(1));
        QCOMPARE(appVersion(fs), std::string("1.0.0"));
        QVERIFY2(h.startTimes[0] - 1000000 <= 10000, "the display stayed dark for more than 10 s of retries");
    }

    // The app sees the staged update and exits 75 again and again while the update is blocked: restarts are spaced by the backoff.
    void exit75WhileBlockedBacksOff() {
        FakeFileSystem fs = install(true);
        fs.failPrefix = "write /inst/update/journal.txt";
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        for (int i = 0; i < 3; ++i) h.runs.push_back(Run{{beat(100), healthy(200), exitAt(1000, 75)}});
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.run(), 0);
        QCOMPARE(h.startTimes.size(), std::size_t(4));
        QCOMPARE(h.sleeps, (std::vector<std::int64_t>{1000, 2000, 5000, /* after each exit 75: */ 1000, 2000, 5000}));
    }

    // --launcher-no-restart: one run, its exit code is returned.
    void noRestartForwardsExitCode() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        h.runs.push_back(Run{{beat(100), exitAt(400, 7)}});
        SupervisorConfig c = config();
        c.noRestart = true;
        Supervisor s(a, h, ui, c);
        QCOMPARE(s.run(), 7);
        QCOMPARE(h.startTimes.size(), std::size_t(1));
    }

    void backoffTable() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData, {}, test::armNow);
        FakeHost h;
        FakeUi ui;
        Supervisor s(a, h, ui, config());
        QCOMPARE(s.backoffFor(0), std::int64_t(1000));
        QCOMPARE(s.backoffFor(7), std::int64_t(300000));
        QCOMPARE(s.backoffFor(1000), std::int64_t(300000));
        QCOMPARE(s.backoffFor(-1), std::int64_t(1000));
    }
};

QTEST_GUILESS_MAIN(TestLauncherSupervisor)
#include "test_launcher_supervisor.moc"
