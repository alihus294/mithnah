// Shared by the tests of the four 4-4 modules: a real AppRuntime (shell_fixture.h) with the 4-4 features registered, plus the little
// helpers the tests need (a seeded PIN, a paired phone, "what did the last config change touch").
#pragma once

#include <QSet>

#include "settings/feature.h"
#include "settings/settings_overlay.h"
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

struct SettingsFixture : ShellFixture {
    settings::SettingsHub* hub = nullptr;

    void startSettings() {
        start({{"settings", &mithnah::app::registerFeature_settings}});
        hub = win().findChild<settings::SettingsHub*>();
    }
    config::ConfigStore& cfg() { return rt->config(); }
    security::SecretsStore& secrets() { return rt->secrets(); }
    settings::SettingsOverlay* openSettings() {
        return qobject_cast<settings::SettingsOverlay*>(ov().open(QString::fromLatin1(shell::ids::kSettings)));
    }
    /// A model on the live services, as the screen builds it (not unlocked).
    settings::ModelEnv env() { return settings::ModelEnv{&rt->config(), &rt->secrets(), &clock, hub, dir.path()}; }
};

}  // namespace testutil
