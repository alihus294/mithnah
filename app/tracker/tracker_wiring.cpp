#include "tracker/tracker_wiring.h"

#include "appstate/app_state.h"
#include "library/library_service.h"
#include "tracker/tracker_desk.h"
#include "tracker/tracker_overlay.h"

namespace mithnah::tracker {

void wireTracker(shell::FeatureHost& host) {
    QWidget* window = &host.window;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kTracker), [&host, window](QWidget* parent) -> shell::Overlay* {
        TrackerDeps d;
        d.state = &host.state;
        d.theme = &host.theme;
        d.config = &host.config;
        d.clock = &host.clock;
        d.timeTrust = [&host] { return host.timeTrust(); };
        d.errors = &host.errors();
        if (auto* lib = library::LibraryService::find(window)) {
            d.tasbih = [lib] { return lib->tasbih(); };
            d.ensureLoaded = [lib] { lib->ensureLoaded(); };
        }
        auto* overlay = new TrackerOverlay(std::move(d), parent);
        QObject::connect(overlay, &TrackerOverlay::resetArmedChanged, window, [&host] { host.window.refreshDesk(); });
        return overlay;
    });
    // The state is the truth: a tracker opened or closed by the phone shows or removes the screen. (F5 and the menu open the screen first and
    // the overlay then opens the state in aboutToOpen.)
    QObject::connect(&host.state, &appstate::AppState::changed, window, [&host](int topic, qint64) {
        if (topic != static_cast<int>(appstate::Topic::Tracker)) return;
        const QString id = QString::fromLatin1(shell::ids::kTracker);
        if (host.state.tracker().isOpen()) host.overlays().open(id);
        else host.overlays().forceClose(id);
    });
    wireTrackerDesk(host);
}

}  // namespace mithnah::tracker
