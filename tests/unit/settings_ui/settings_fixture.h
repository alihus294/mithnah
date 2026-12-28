// Shared by the tests of the four 4-4 modules: a real AppRuntime (shell_fixture.h) with the 4-4 features registered, plus the little
// helpers the tests need (a seeded PIN, a paired phone, "what did the last config change touch").
#pragma once

#include <QSet>

#include "library/library_wiring.h"
#include "settings/feature.h"
#include "storage/file_ops.h"
#include "settings/settings_overlay.h"
#include "settings/time_confirm.h"
#include "shell_fixture.h"

namespace testutil {

using namespace mithnah;

struct ChangeLog {
    QVector<config::ConfigChange> changes;
    explicit ChangeLog(config::ConfigStore& store) {
        QObject::connect(&store, &config::ConfigStore::changed, &sink, [this](const config::ConfigChange& c) { changes.push_back(c); });
    }
    QStringList lastKeys() const {
        QStringList k;
        if (changes.isEmpty()) return k;
        for (const config::FieldChange& f : changes.last().fields) k << f.key;
        k.sort();
        return k;
    }
    QObject sink;
};

/// Where the library of a settings test finds its content folder (cities.json, marjas.json for the old-app import); set before start.
inline mithnah::library::ContentPaths g_libraryPaths;
inline void wireTestLibrary(mithnah::shell::FeatureHost& host) { mithnah::library::wireLibrary(host, g_libraryPaths); }

struct SettingsFixture : ShellFixture {
    settings::SettingsHub* hub = nullptr;

    /// The click guard of the time panel (1 s after it opens or takes a proposal over) runs on this clock in every settings test. By default it has
    /// always passed (each read moves the clock past the guard), so a test that answers at once is not a test of the guard; a test of the guard sets
    /// `guardRuns` and moves `guardNowMs` itself.
    std::int64_t guardNowMs = 0;
    bool guardRuns = false;
    SettingsFixture() {
        settings::TimeConfirmPanel::setGuardClock([this]() -> std::int64_t {
            if (!guardRuns) guardNowMs += 10 * settings::TimeConfirmPanel::kClickGuardMs;
            return guardNowMs;
        });
    }
    ~SettingsFixture() { settings::TimeConfirmPanel::setGuardClock(nullptr); }

    /// Every start of a fixture that has the settings feature (also the ones of onboarding, help and pairing, and the golden suites) replaces the
    /// Windows date and time launcher with a stub: the feature wires the real control.exe, and the Windows runner of ci would start it for real on
    /// any Enter or click that reaches «افتح ضبط التاريخ والوقت».
    void start(std::vector<shell::FeatureEntry> features = {}, const std::function<void(const QString&)>& beforeStart = nullptr) {
        ShellFixture::start(std::move(features), beforeStart);
        if (!win().findChild<settings::SettingsHub*>()) return;
        hub = win().findChild<settings::SettingsHub*>();
        stubLauncher();
    }

    void startSettings() {
        start({{"settings", &mithnah::app::registerFeature_settings}});
        hub = win().findChild<settings::SettingsHub*>();
        stubLauncher();
    }
    /// Settings beside the library (the backup carries its own items and favourites; the old-app import reads its city table). With `ops` the
    /// stores of the data folder live on that file layer (a MemoryFileOps), so a test can make any one write fail.
    void startSettingsWithLibrary(const mithnah::library::ContentPaths& paths, mithnah::storage::FileOps* ops = nullptr,
                                  const std::function<void(mithnah::storage::FileOps*)>& beforeStart = nullptr) {
        g_libraryPaths = paths;
        shell::RuntimeOptions o;
        o.dataDir = dir.path();
        o.osClock = &clock;
        o.fileOps = ops;
        o.secrets.pinIterations = 100;
        o.features = {{"library", &wireTestLibrary}, {"settings", &mithnah::app::registerFeature_settings}};
        if (beforeStart) beforeStart(ops);
        rt = std::make_unique<shell::AppRuntime>(std::move(o));
        rt->start();
        rt->window().setExitFunction([this](int code) { exits.push_back(code); });
        rt->window().showWall(false, QSize(1280, 720));
        QVERIFY2(QTest::qWaitForWindowExposed(&rt->window()), "window not exposed");
        rt->window().activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&rt->window()));
        rt->window().setFocus(Qt::OtherFocusReason);
        hub = win().findChild<settings::SettingsHub*>();
        stubLauncher();
        mithnah::library::LibraryService::find(&win())->ensureLoaded();
    }
    /// The feature wires the real Windows date and time dialog (control.exe), which the Windows runner of ci would start for real on any Enter or
    /// click that reaches «افتح ضبط التاريخ والوقت». Every test of the screen starts with a stub in its place; a test that counts the calls sets its own.
    void stubLauncher() {
        if (!hub) return;
        hub->services.openWindowsTime = [] { return true; };
        hub->services.openWindowsDisplay = [] { return true; };
    }
    config::ConfigStore& cfg() { return rt->config(); }
    security::SecretsStore& secrets() { return rt->secrets(); }
    settings::SettingsOverlay* openSettings() {
        return qobject_cast<settings::SettingsOverlay*>(ov().open(QString::fromLatin1(shell::ids::kSettings)));
    }
    /// A model on the live services, as the screen builds it (not unlocked).
    settings::ModelEnv env() {
        return settings::ModelEnv{&rt->config(), &rt->secrets(), &rt->host().clock, &clock, hub, dir.path(), [this] { return rt->host().timeSource(); },
                                  mithnah::library::LibraryService::find(&win()), &rt->fileOps()};
    }
};

}  // namespace testutil
