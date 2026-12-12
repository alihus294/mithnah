// Supervisor policy (work order 6A check 2, launcher/README.md sections 4 and 8): heartbeat hang detection, startup grace, restart with
// backoff (cap, reset after a stable run, never giving up), exit codes 0/75/76, suspend/resume gaps, the update trial (confirm on
// healthy, rollback on crash / hang / no healthy within 60 s) and the installer's stop request. The host is a scripted fake with a
// monotonic fake clock; the file system is the in-memory fake.
#include <QtTest>

#include <deque>
#include <string>
#include <vector>

#include "fake_file_system.h"
#include "launcher/core/formats.h"
#include "launcher/core/sha512.h"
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

    std::int64_t nowMs() override { return clock; }
    mithnah::common::Status startApp() override {
        if (runs.empty()) {
            // Out of script: the operator quits right away (ends run()).
            current_ = Run{{{0, HostEvent::Exited, 0}}, false};
        } else {
            current_ = runs.front();
            runs.pop_front();
        }
        if (current_.startFails) return mithnah::common::Status::failure("fake.start", "cannot start");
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

class FakeUi : public Ui {
public:
    int shows = 0, hides = 0;
    void showSplash() override { ++shows; }
    void hideSplash() override { ++hides; }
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

private slots:
    void quitEndsTheLauncher() {
        FakeFileSystem fs = install(false);
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        const std::string lr = fs.files[kRoot + "/update/last-result.txt"];
        QVERIFY2(lr.find("result rolled-back") != std::string::npos, lr.c_str());
        QVERIFY2(lr.find("reason " + reason.toStdString()) != std::string::npos, lr.c_str());
        QVERIFY(fs.files[kRoot + "/update/bad-versions.txt"].find("1.1.0") != std::string::npos);
        if (caseId == 1) QCOMPARE(h.kills[0] - h.startTimes[0], std::int64_t(60000));
    }

    // The installer's stop request: quit event first, terminate only if the app does not end within 5 s.
    void stopRequest() {
        for (bool appListens : {true, false}) {
            FakeFileSystem fs = install(false);
            UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
        UpdateApplier a(fs, kRoot, kData);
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
