// The wall as a feature module (work order 4-2): registers itself as the main window's base layer through the generated feature table.
#include <QDir>

#include "log/logger.h"
#include "shell/feature_host.h"
#include "wall/feature.h"
#include "wall/wall_controller.h"
#include "wall/wall_data.h"
#include "wall/wall_state.h"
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
        controller->start();
        // what the operator's window says while the wall is before the worshippers (ruling 902)
        shell::DeskSource desk;
        desk.now = [controller] {
            const wall::WallState& s = controller->state();
            shell::DeskNow now;
            now.title = s.mosqueName;
            QString next = s.countdown;   // no cell is the next one while the clock is in doubt: this says so, as the wall does
            for (const wall::PrayerCell& c : s.cells)
                if (c.next) next = c.wallName + QLatin1Char(' ') + c.wallTime;   // as the worshippers read it
            now.headline = s.hasNext ? s.nextLabel + QLatin1Char('\n') + next : wall::prayersMissingText(s.prayers);
            now.note = wall::noticeText(wall::noticeRowFor(s));
            return now;
        };
        host.window.setDeskSource(QString(), std::move(desk));
        QObject::connect(controller, &wall::WallController::changed, &host.window, [&host](unsigned groups) {
            if (groups & ~unsigned(wall::kGroupCountdown | wall::kGroupClock)) host.window.refreshDesk();
        });
        return widget;
    });
}

}  // namespace mithnah::app
