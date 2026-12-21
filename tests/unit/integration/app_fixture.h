// The composed application for tests: AppRuntime + Integration + the real features on the offscreen platform, a fake clock, a fake launcher
// and a content folder laid out as the installer does. The phone remote listens on a free port of this PC and sees no network unless a test
// gives it addresses.
#pragma once

#include <QtTest>

#include <QDirIterator>
#include <QTemporaryDir>

#include "fake_launcher.h"
#include "integration/integration.h"
#include "library/library_service.h"
#include "settings/hub.h"
#include "wall/wall_controller.h"

namespace mithnah::app {
void registerFeature_library(shell::FeatureHost& host);
void registerFeature_onboarding(shell::FeatureHost& host);
void registerFeature_pairing(shell::FeatureHost& host);
void registerFeature_settings(shell::FeatureHost& host);
void registerFeature_slideshow(shell::FeatureHost& host);
void registerFeature_tracker(shell::FeatureHost& host);
void registerFeature_wall(shell::FeatureHost& host);
}  // namespace mithnah::app

namespace testutil {

using namespace mithnah;
using namespace mithnah::integration;

inline constexpr std::int64_t kNow = 1797066000000LL;    // 2026-12-12 09:00 UTC
inline constexpr std::int64_t kBuild = 1796000000000LL;

inline void copyTree(const QString& from, const QString& to) {
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString f = it.next();
        const QString target = to + f.mid(from.size());
        QVERIFY(QDir().mkpath(QFileInfo(target).absolutePath()));
        QVERIFY2(QFile::copy(f, target), qPrintable(target));
    }
}

inline QByteArray readAll(const QString& path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
inline void writeAll(const QString& path, const QByteArray& bytes) {
    QFile f(path);
    QVERIFY2(f.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(f.write(bytes), qint64(bytes.size()));
}

struct App {
    common::FakeClock clock;
    std::shared_ptr<testutil::LauncherLog> launcher = std::make_shared<testutil::LauncherLog>();
    std::vector<int> exits;
    QTemporaryDir install;
    std::unique_ptr<Integration> integration;
    std::unique_ptr<shell::AppRuntime> rt;

    /// What a test may change before the start.
    struct Options {
        IntegrationOptions integration;
        shell::RuntimeOptions runtime;
        std::int64_t now = kNow;
        bool judgesJumps = false;
    };
    static Options defaults() {
        Options o;
        o.integration.remote.port = 0;
        o.integration.remote.addresses = [] { return QVector<QHostAddress>(); };
        o.integration.remote.checkOutgoing = true;
        return o;
    }

    App(const QString& contentDir, const QString& dataDir) : App(contentDir, dataDir, defaults()) {}
    App(const QString& contentDir, const QString& dataDir, Options options) : clock(common::UtcMs{options.now}, 10800) {
        qputenv("MITHNAH_CONTENT_DIR", contentDir.toLocal8Bit());   // the features resolve the folder themselves
        // The app's tests set the date to move it, as time passing: the judgement of a set clock (M-J plan 2.4) is off here, as in 1.0.3. A test of a
        // jump in the running app turns it on (Phase 2).
        clock.setJudgesJumps(options.judgesJumps);
        IntegrationOptions io = std::move(options.integration);
        io.launcher = std::make_unique<testutil::FakeLauncher>(launcher);
        io.beatIntervalMs = 20;
        io.buildTime = common::UtcMs{kBuild};
        // the install folder (update path, install-info.ini) is the test's own, never next to the test binary and never in the data folder
        if (io.update.installRoot.isEmpty()) io.update.installRoot = install.path();
        if (io.installInfo.isEmpty()) {
            io.installInfo = install.filePath(QStringLiteral("install-info.ini"));
            QFile f(io.installInfo);
            if (f.open(QIODevice::WriteOnly)) f.write("[install]\r\nfirewall=ok\r\n");   // the installer made the rule
        }
        if (!io.update.osClock) io.update.osClock = &clock;
        if (!io.update.runAsync) io.update.runAsync = [](std::function<void()> work) { work(); };
        if (!io.update.feedUrl) io.update.feedUrl = QString();
        integration = std::make_unique<Integration>(std::move(io));
        shell::RuntimeOptions o = std::move(options.runtime);
        o.dataDir = dataDir;
        o.osClock = &clock;
        o.secrets.pinIterations = 100;
        o.features = {{"library", &app::registerFeature_library}, {"onboarding", &app::registerFeature_onboarding}, {"pairing", &app::registerFeature_pairing},
                      {"settings", &app::registerFeature_settings}, {"slideshow", &app::registerFeature_slideshow}, {"tracker", &app::registerFeature_tracker},
                      {"wall", &app::registerFeature_wall}};
        auto first = std::move(o.onConfigLoaded);   // a test's look at the stores right after load(), before the integration's own part
        integration->install(o);
        if (first) o.onConfigLoaded = [first, then = std::move(o.onConfigLoaded)](shell::AppRuntime& r) { first(r); then(r); };
        rt = std::make_unique<shell::AppRuntime>(std::move(o));
        rt->start();
        // the real Windows date and time launcher (control.exe) must never start from a test
        if (auto* h = rt->window().findChild<settings::SettingsHub*>()) h->services.openWindowsTime = [] { return true; };
        rt->window().setExitFunction([this](int code) { exits.push_back(code); });
        rt->window().showWall(false, QSize(1280, 720));
    }
    ~App() { rt.reset(); }
    shell::MainWindow& win() { return rt->window(); }
    bool settled() {
        auto* lib = library::LibraryService::find(&win());
        return QTest::qWaitFor([&] { return lib && lib->isLoaded() && !integration->health()->missing().contains(QStringLiteral("content_check")); }, 20000);
    }
    wall::WallController& wall() { return *win().findChild<wall::WallController*>(); }
    bool notice() { return wall().state().restoreWarning; }
};

/// A saved config of a set-up mosque.
inline void seedConfig(const QString& dataDir) {
    storage::DurableFiles files(storage::platformFileOps());
    common::FakeClock clock{common::UtcMs{kNow - 86400000}, 10800};
    config::ConfigStore store(files, dataDir, clock);
    store.load();
    QVERIFY(store.update([](config::Config& c) {
        c.onboardingCompleted = true;
        c.mosqueName = QStringLiteral("مسجد النور");
    }).ok());
    QVERIFY(store.update([](config::Config& c) { c.clockFormat = QStringLiteral("24"); }).ok());
}

}  // namespace testutil
