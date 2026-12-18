// The update controller (app/integration/update_controller.h) on a real folder: what last-result.txt makes it do, the three back-offs, arming
// at most once per night, exit 75 and 76 only with a launcher, update.auto, and packages that fail their own manifest.
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include "common/clock.h"
#include "log/logger.h"
#include "integration/update_controller.h"
#include "update/update_errors.h"
#include "update/http_client.h"
#include "storage/file_ops.h"
#include "update/arming.h"
#include "update/staging.h"

using namespace mithnah;
using namespace mithnah::integration;

namespace {

void write(const QString& path, const QByteArray& bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) qFatal("cannot write %s", qPrintable(path));
    f.write(bytes);
}

QByteArray result(const char* kind, const char* version, const char* reason, int count = -1) {
    QByteArray b = QByteArray("mithnah-update-result 1\nresult ") + kind + "\nversion " + version + "\nreason " + reason + "\n";
    if (count >= 0) b += "count " + QByteArray::number(count) + "\n";
    return b;
}

struct Idle final : update::ActivityView {
    bool slideshowOpen() const override { return slideshow; }
    bool trackerOpen() const override { return false; }
    bool slideshow = false;
};

/// One start of the app: a controller over the same folders.
struct Start {
    QTemporaryDir& root;
    common::FakeClock clock{common::UtcMs{1797200000000}, 10800};
    storage::DurableFiles files{storage::platformFileOps()};
    Idle idle;
    std::vector<int> exits;
    bool launcher = true;
    QString holder;   // what holds the screen (ruling 432); not empty: mayExit says no
    bool autoOn = true;
    int hour = 2;   // 02:30, inside the window
    std::vector<common::UtcMs> prayers;   // empty: the times are unknown
    std::int64_t uptime = 0;
    log::Logger* logger = nullptr;
    std::unique_ptr<UpdateController> c;

    explicit Start(QTemporaryDir& r) : root(r) {}
    QString updateDir() const { return root.filePath(QStringLiteral("update")); }
    UpdateController& make() {
        UpdateDeps d;
        d.updateDir = updateDir();
        d.appDir = root.filePath(QStringLiteral("app"));
        d.stateFile = root.filePath(QStringLiteral("data/update-state.json"));
        d.downloadDir = root.filePath(QStringLiteral("update/downloads"));
        d.installed = Version{1, 0, 0};
        d.files = &files;
        d.logger = logger;
        d.osClock = &clock;
        d.uptimeMs = [] { return std::int64_t(1000); };
        d.monotonicMs = [this] { return uptime; };
        d.autoEnabled = [this] { return autoOn; };
        d.quietNow = [this] {
            update::QuietInputs in;
            in.now = clock.nowUtc();
            in.localNow = common::CivilDateTime{common::CivilDate{2026, 12, 13}, hour, 30, 0};
            in.prayers = prayers;
            return std::optional<update::QuietInputs>(in);
        };
        d.activity = &idle;
        d.mayExit = [this] { return launcher && holder.isEmpty(); };
        d.screenHolder = [this] { return holder; };
        d.exit = [this](int code) { exits.push_back(code); };
        d.runAsync = [](std::function<void()> work) { work(); };
        QDir().mkpath(root.filePath(QStringLiteral("data")));
        c = std::make_unique<UpdateController>(std::move(d));
        return *c;
    }
    void stage(const char* version) { write(updateDir() + QStringLiteral("/staging/staging.txt"), QByteArray("mithnah-staging 1\nversion ") + version + "\n"); }
    bool armed() const { return QFile::exists(updateDir() + QStringLiteral("/armed")); }
    void lastResult(const QByteArray& b) { write(updateDir() + QStringLiteral("/last-result.txt"), b); }
    void settle() { QCoreApplication::processEvents(); QCoreApplication::processEvents(); }
};

/// The "update" lines of the log in `dir` that contain `needle`.
QStringList logLines(const QString& dir, const char* needle) {
    QFile f(QDir(dir).filePath(QStringLiteral("mithnah.log")));
    QStringList out;
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray& l : f.readAll().split('\n'))
            if (l.contains(needle)) out << QString::fromUtf8(l);
    return out;
}

}  // namespace

class TestIntUpdate : public QObject {
    Q_OBJECT
private slots:
    /// CR-1d (required): three packages of one version thrown away in a row, and the app stops staging it by itself; the operator lifts it.
    void threeDiscardsInARowStopTheVersion() {
        QTemporaryDir root;
        for (int n = 1; n <= 3; ++n) {
            Start s(root);
            s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", n));
            s.make().start();
            s.settle();
            QVERIFY(!QFile::exists(s.updateDir() + QStringLiteral("/last-result.txt")));   // read once, and the decision kept
            QCOMPARE(s.c->ledger().discards, n);
            QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
            const bool stop = n >= update::kMaxDiscards;
            QCOMPARE(s.c->status().errorCode == kErrUpdateNeedsAttention, stop);
            QCOMPARE(s.c->ledger().stopStaging(), stop);
        }
        Start s(root);
        s.make().start();
        s.settle();
        QVERIFY(s.c->ledger().stopStaging());   // across a restart without a new result
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);   // and the panel still says so (CR-2 B1)
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
        s.c->checkNow();
        QVERIFY(!s.c->ledger().stopStaging());
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
    }
    void anotherVersionStartsTheCountAgain() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("rejected", "2.0.0", "build.io", 3)); s.make().start(); QVERIFY(s.c->ledger().stopStaging()); }
        Start s(root);
        s.lastResult(result("rejected", "2.0.1", "staging.incomplete", 1));
        s.make().start();
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.1"));
        QCOMPARE(s.c->ledger().discards, 1);
        QVERIFY(!s.c->ledger().needsAttention());
    }
    void aRejectionWithoutACountChangesNothing() {
        QTemporaryDir root;
        Start s(root);
        s.lastResult(result("rejected", "2.0.0", "staging.same_version"));
        s.make().start();
        QCOMPARE(s.c->ledger().discards, 0);
        QVERIFY(!s.c->ledger().needsAttention());
    }
    void aMalformedStagingCountsForTheVersionThatWasStaged() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("rejected", "2.0.0", "staging.hash_mismatch", 1)); s.make().start(); }
        Start s(root);
        s.lastResult(result("rejected", "unknown", "staging.malformed", 2));
        s.make().start();
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().discards, 2);
    }

    /// Ruling 65/89: three builds cut in a row: still staged, but no longer armed by itself; the operator's "install now" still arms it.
    void threeCutBuildsStopTheArming() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3));
        s.make().start();
        QVERIFY(s.c->ledger().stopArming());
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
        s.c->tick();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
        QVERIFY(s.armed());
    }
    /// CR-2 B1: the needs-attention notice survives a restart without a new last-result, and the tick neither arms nor clears it.
    void theNoticeSurvivesARestart() {
        QTemporaryDir root;
        { Start s(root); s.stage("2.0.0"); s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3)); s.make().start(); s.settle();
          QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention)); }
        Start s(root);
        s.make().start();
        s.settle();
        QVERIFY(s.c->ledger().stopArming());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
        s.c->tick();
        QVERIFY(s.exits.empty() && !s.armed());
        QCOMPARE(s.c->status().errorCode, std::string(kErrUpdateNeedsAttention));
    }
    /// CR-2 B1: with a feed URL and an offline PC the start-up check does not overwrite the notice.
    void theNoticeSurvivesAnOfflineCheck() {
        struct Down final : update::HttpClient {
            common::Result<void> get(const update::HttpGet&, update::HttpSink&) override { return common::Error{update::errors::kTransport, "offline"}; }
        };
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3));
        UpdateDeps d;
        d.updateDir = s.updateDir();
        d.appDir = root.filePath(QStringLiteral("app"));
        d.stateFile = root.filePath(QStringLiteral("data/update-state.json"));
        d.downloadDir = root.filePath(QStringLiteral("update/downloads"));
        d.installed = Version{1, 0, 0};
        d.files = &s.files;
        d.osClock = &s.clock;
        d.autoEnabled = [] { return true; };
        d.feedUrl = QStringLiteral("https://example.invalid/feed.json");
        d.http = [] { return std::unique_ptr<update::HttpClient>(new Down()); };
        d.activity = &s.idle;
        d.mayExit = [] { return true; };
        d.exit = [](int) {};
        d.runAsync = [](std::function<void()> work) { work(); };
        QDir().mkpath(root.filePath(QStringLiteral("data")));
        UpdateController c(std::move(d));
        c.start();
        s.settle();
        QVERIFY(c.ledger().stopArming());
        QCOMPARE(c.status().phase, settings::UpdateStatus::Phase::Failed);
        QCOMPARE(c.status().errorCode, std::string(kErrUpdateNeedsAttention));
    }
    void twoCutBuildsArmAgain() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.lastResult(result("postponed", "2.0.0", "build_interrupted", 2));
        s.make().start();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
    }
    void aBaseMismatchAsksForTheFullPackage() {
        QTemporaryDir root;
        Start s(root);
        s.lastResult(result("base-mismatch", "2.0.0", "staging.base_mismatch"));
        s.make().start();
        QVERIFY(s.c->ledger().fullOnly);
        QCOMPARE(s.c->ledger().version, QStringLiteral("2.0.0"));
        QCOMPARE(s.c->ledger().discards, 0);   // not a bad version, not a discard
    }
    void aConfirmedVersionClearsEverything() {
        QTemporaryDir root;
        { Start s(root); s.lastResult(result("postponed", "2.0.0", "build_interrupted", 3)); s.make().start(); }
        Start s(root);
        s.lastResult(result("confirmed", "2.0.0", "-"));
        s.make().start();
        QVERIFY(!s.c->ledger().needsAttention());
        QVERIFY(s.c->ledger().version.isEmpty());
        QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::UpToDate);
    }

    /// Decision 2: only a quiet moment arms, once per night, and only with a launcher to apply it.
    void armsOnlyWhenQuiet() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.make().start();
        s.hour = 14;   // outside the window, staged just now: no grace yet
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.hour = 2;
        s.idle.slideshow = true;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.idle.slideshow = false;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
        QVERIFY(s.armed());
    }
    /// A launcher that does not apply (no space, an old marker) brings the app back: the same night is not armed again, so N starts are not N
    /// dark minutes.
    void oneArmingPerNight() {
        QTemporaryDir root;
        { Start s(root); s.stage("2.0.0"); s.make().start(); s.c->tick(); QCOMPARE(s.exits.size(), size_t(1)); }
        QFile::remove(root.filePath(QStringLiteral("update/armed")));   // the launcher deleted the marker and started the app again
        for (int n = 0; n < 5; ++n) {
            Start s(root);
            s.make().start();
            s.c->tick();
            QVERIFY(s.exits.empty());
            QVERIFY(!s.armed());
        }
    }
    void noExitWithoutALauncher() {
        QTemporaryDir root;
        Start s(root);
        s.launcher = false;
        s.stage("2.0.0");
        s.make().start();
        s.c->tick();
        s.c->installNow();
        QVERIFY(s.exits.empty());
        QVERIFY(!s.armed());
    }
    void updateAutoOffWaitsForTheOperator() {
        QTemporaryDir root;
        Start s(root);
        s.autoOn = false;
        s.stage("2.0.0");
        s.make().start();
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.c->installNow();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
    }
    void installNowWaitsForAQuietMomentToo() {
        QTemporaryDir root;
        Start s(root);
        s.stage("2.0.0");
        s.make().start();
        s.idle.slideshow = true;
        s.c->installNow();
        QVERIFY(s.exits.empty());
        s.idle.slideshow = false;
        s.hour = 15;   // the operator asked: no window needed, only no slideshow and no prayer
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
    }

    /// Ruling 231b: the prayer window of the USB text is the one the arming waits by (quiet_time.h rule 2), both bounds included, to the
    /// millisecond; no prayer times: never inside (that rule is skipped then).
    void thePrayerWindowOfTheUsbText() {
        constexpr std::int64_t P = 1797240000000LL;
        update::QuietInputs in;
        in.prayers = {common::UtcMs{P - 6LL * 3600 * 1000}, common::UtcMs{P}};
        auto at = [&](std::int64_t ms) {
            in.now = common::UtcMs{ms};
            return insidePrayerWindow(in);
        };
        QVERIFY(!at(P - update::kBeforePrayerMs - 1));
        QVERIFY(at(P - update::kBeforePrayerMs));
        QVERIFY(at(P));
        QVERIFY(at(P + update::kAfterPrayerMs));
        QVERIFY(!at(P + update::kAfterPrayerMs + 1));
        in.prayers.clear();
        QVERIFY(!at(P));
        // the controller reads the same through its time source, and the arming agrees with it
        QTemporaryDir root;
        Start s(root);
        s.clock.setUtc(common::UtcMs{P + update::kAfterPrayerMs});
        s.prayers = {common::UtcMs{P}};
        s.stage("2.0.0");
        s.make().start();
        QVERIFY(s.c->insidePrayerWindowNow());
        s.c->installNow();
        QVERIFY(s.exits.empty());   // waits until after the prayer, as the text says
        s.clock.setUtc(common::UtcMs{P + update::kAfterPrayerMs + 1});
        QVERIFY(!s.c->insidePrayerWindowNow());
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});   // and goes the first minute after it
        s.prayers.clear();
        QVERIFY(!s.c->insidePrayerWindowNow());
    }
    /// Ruling 231c: why a staged update waits is in the log, one line per version, trigger and reason (not one a minute), and the arming
    /// line follows when it goes.
    void waitDecisionsAreLogged() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        auto lines = [&] {
            QFile f(logs.filePath(QStringLiteral("mithnah.log")));
            QStringList out;
            if (f.open(QIODevice::ReadOnly))
                for (const QByteArray& l : f.readAll().split('\n'))
                    if (l.contains("waiting") || l.contains("armed")) out << QString::fromUtf8(l);
            return out;
        };
        s.hour = 14;   // outside 02:00-03:30, staged just now
        for (int i = 0; i < 5; ++i) s.c->tick();
        QCOMPARE(lines().size(), 1);
        QVERIFY2(lines().at(0).contains(QStringLiteral("WARN")) && lines().at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")), qPrintable(lines().join('\n')));
        s.idle.slideshow = true;
        for (int i = 0; i < 3; ++i) s.c->tick();
        s.idle.slideshow = false;
        s.c->tick();
        QCOMPARE(lines().size(), 3);
        QVERIFY(lines().at(1).contains(QStringLiteral("waiting 2.0.0 (scheduled): slideshow_open")));
        QVERIFY(lines().at(2).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        // the operator asks near a prayer: the trigger and the reason change
        s.prayers = {common::UtcMs{s.clock.nowUtc().ms + 5 * 60 * 1000}};
        s.c->installNow();
        s.c->tick();
        QCOMPARE(lines().size(), 4);
        QVERIFY(lines().at(3).contains(QStringLiteral("waiting 2.0.0 (operator): near_prayer")));
        s.prayers.clear();
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
        QCOMPARE(lines().size(), 5);
        QVERIFY(lines().at(4).contains(QStringLiteral("armed 2.0.0 (operator)")));
        s.c.reset();   // before the logger it writes to
    }
    /// Ruling 432: a tick held at the screen gate says what holds the screen, once per change; the missing launcher is not the screen and
    /// writes nothing.
    void theScreenGateIsLogged() {
        QTemporaryDir root, logs;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.holder = QStringLiteral("settings");
        for (int i = 0; i < 3; ++i) s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
        QVERIFY(logLines(logs.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): screen_in_use settings")));
        s.holder = QStringLiteral("usb_question");
        s.c->tick();
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 2);
        QVERIFY(logLines(logs.path(), "waiting").at(1).contains(QStringLiteral("screen_in_use usb_question")));
        s.holder.clear();
        s.launcher = false;
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 2);
        QVERIFY(s.exits.empty());
        s.launcher = true;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
        s.c.reset();
    }
    /// Ruling 432 on the scheduled path: "already armed tonight" once per night (not per tick), "auto-update off" once per start.
    void alreadyArmedAndAutoOffAreLoggedOnce() {
        QTemporaryDir root, logs;
        log::LoggerOptions lo;
        lo.directory = logs.path();
        { Start s(root); s.stage("2.0.0"); s.make().start(); s.c->tick(); QCOMPARE(s.exits.size(), size_t(1)); }
        QFile::remove(root.filePath(QStringLiteral("update/armed")));   // the launcher did not apply it and started the app again
        {
            Start s(root);
            log::Logger logger(s.clock, lo);
            QVERIFY(logger.open().ok());
            s.logger = &logger;
            s.make().start();
            for (int i = 0; i < 4; ++i) s.c->tick();
            QVERIFY(s.exits.empty());
            QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
            QVERIFY(logLines(logs.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): already armed tonight")));
            s.c.reset();
        }
        QTemporaryDir root2, logs2;
        lo.directory = logs2.path();
        Start s(root2);
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.autoOn = false;
        s.stage("2.0.0");
        s.make().start();
        for (int i = 0; i < 4; ++i) s.c->tick();
        QCOMPARE(logLines(logs2.path(), "waiting").size(), 1);
        QVERIFY(logLines(logs2.path(), "waiting").at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): auto-update off")));
        s.c->installNow();   // the operator still can
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitUpdate});
        QCOMPARE(logLines(logs2.path(), "auto-update off").size(), 1);
        s.c.reset();
    }
    /// Ruling 433: the previous-line rule holds, but a package discarded and staged again (the same version) logs its wait again.
    void aRestagedPackageLogsItsWaitAgain() {
        QTemporaryDir root, logs, usb;
        Start s(root);
        log::LoggerOptions lo;
        lo.directory = logs.path();
        log::Logger logger(s.clock, lo);
        QVERIFY(logger.open().ok());
        s.logger = &logger;
        s.stage("2.0.0");
        s.make().start();
        s.hour = 14;
        s.c->tick();
        s.c->tick();
        QCOMPARE(logLines(logs.path(), "waiting").size(), 1);
        const QString missing = usb.filePath(QStringLiteral("gone.mup"));   // a stick taken out: the stage fails and the staged state is read again
        QVERIFY(QDir(s.updateDir() + QStringLiteral("/staging")).removeRecursively());   // the launcher threw the staged package away
        s.c->stageFromUsb(missing);
        s.settle();
        QVERIFY(!s.c->staged());
        s.stage("2.0.0");   // staged again, the same version
        s.c->stageFromUsb(missing);
        s.settle();
        QVERIFY(s.c->staged());
        s.c->tick();
        const QStringList lines = logLines(logs.path(), "waiting");
        QCOMPARE(lines.size(), 2);
        QVERIFY(lines.at(0).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        QVERIFY(lines.at(1).contains(QStringLiteral("waiting 2.0.0 (scheduled): outside_window")));
        s.c.reset();
    }
    /// Decision 4: exit 76 after 7 days, in the window, once per night; never without a launcher.
    void theWeeklyRestart() {
        QTemporaryDir root;
        Start s(root);
        s.make().start();
        s.uptime = UpdateController::kWeeklyRestartMs - 60000;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.uptime = UpdateController::kWeeklyRestartMs;
        s.hour = 14;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.launcher = false;
        s.hour = 2;
        s.c->tick();
        QVERIFY(s.exits.empty());
        s.launcher = true;
        s.c->tick();
        QCOMPARE(s.exits, std::vector<int>{UpdateController::kExitRestart});
        QVERIFY(!s.armed());
    }

    /// A package that fails its own manifest is not the version's fault: counted by the app, three in a row stop it.
    void packagesThatFailTheirManifestAreCounted() {
        QTemporaryDir root, usb;
        const QString bad = usb.filePath(QStringLiteral("mithnah-2.0.0.mup"));
        write(bad, "not a zip at all");
        for (int n = 1; n <= kMaxBadDownloads; ++n) {
            Start s(root);
            s.make().start();
            s.c->stageFromUsb(bad);
            s.settle();
            QCOMPARE(s.c->ledger().badDownloads, n);
            QCOMPARE(s.c->status().phase, settings::UpdateStatus::Phase::Failed);
            QCOMPARE(s.c->status().errorCode == kErrUpdateNeedsAttention, n >= kMaxBadDownloads);
            QVERIFY(QFile::exists(bad));   // never written to a USB stick
        }
        QVERIFY(!QDir(root.filePath(QStringLiteral("update/staging"))).exists());
    }
};

QTEST_GUILESS_MAIN(TestIntUpdate)
#include "test_int_update.moc"
