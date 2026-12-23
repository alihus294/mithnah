// The wall as a feature module (work order 4-2): registers itself as the main window's base layer through the generated feature table.
#include <QDir>

#include "log/logger.h"
#include "security/secrets_store.h"
#include "shell/feature_host.h"
#include "wall/feature.h"
#include "wall/wall_controller.h"
#include "wall/wall_data.h"
#include "wall/wall_widget.h"

namespace mithnah::app {

void registerFeature_wall(mithnah::shell::FeatureHost& host) {
    host.setWallFactory([&host](QWidget* parent) -> QWidget* {
        wall::WallControllerOptions o;
        o.osClock = &host.osClock;
        o.config = &host.config;
        o.theme = &host.theme;
        o.state = &host.state;
        o.timeSource = host.timeSource();   // the shared one once the integration has installed it
        o.makeTimeSource = host.timeSourceMaker();
        o.buildTime = host.buildTime();
        o.data = wall::loadWallData(wall::resolveContentDir());
        for (const QString& problem : o.data.problems)
            host.logger.warning(QStringLiteral("wall"), QStringLiteral("data: %1").arg(problem));
        auto* controller = new wall::WallController(std::move(o), parent);
        auto* widget = new wall::WallWidget(controller, &host.theme, QDir(host.dataDir).filePath(QStringLiteral("logo.png")), parent);
        // the row "the clock is not set" names the phone only where one is paired (E Missed 3). Asked only while that row is due, so that an ordinary wall
        // never opens the secrets for it; a phone paired or removed meanwhile changes the row at once.
        const auto tellPaired = [controller, widget, &host] {
            if (controller->state().timeWarning == wall::TimeWarning::ClockUnset) widget->setPhonePaired(!host.secrets.devices().isEmpty());
        };
        QObject::connect(controller, &wall::WallController::changed, widget, [tellPaired](unsigned groups) {
            if (groups & wall::kGroupMasthead) tellPaired();
        });
        QObject::connect(&host.secrets, &security::SecretsStore::devicesChanged, widget, tellPaired);
        controller->start();
        tellPaired();
        return widget;
    });
}

}  // namespace mithnah::app
