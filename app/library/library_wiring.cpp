#include "library/library_wiring.h"

#include <QTimer>

#include "library/library_overlay.h"
#include "library/strings_ar.h"

namespace mithnah::library {

LibraryWiring wireLibrary(shell::FeatureHost& host) { return wireLibrary(host, defaultContentPaths()); }

LibraryWiring wireLibrary(shell::FeatureHost& host, const ContentPaths& paths) {
    ServiceDeps deps;
    deps.files = &host.files;
    deps.clock = &host.clock;
    deps.osClock = &host.osClock;
    deps.logger = &host.logger;
    deps.config = &host.config;
    deps.state = &host.state;
    deps.paginator = &host.paginator;
    deps.dataDir = host.dataDir;
    auto* service = new LibraryService(deps, paths, &host.window);
    LibraryWiring w;
    w.service = service;

    const LibraryUi ui{&host.overlays(), &host.toasts(), &host.errors(), &host.config};
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kLibrary), [&host, service, ui](QWidget* parent) -> shell::Overlay* {
        return new LibraryOverlay(service, &host.theme, ui, false, parent);
    });
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kFavourites), [&host, service, ui](QWidget* parent) -> shell::Overlay* {
        return new LibraryOverlay(service, &host.theme, ui, true, parent);
    });
    host.addHelpSource({strings::title(), [] { return &LibraryOverlay::helpKeys(); }, QString::fromLatin1(shell::ids::kLibrary)});
    // The wall paints first; the pack index, custom items and prefs load right after (an operator who opens the library earlier gets them
    // loaded by aboutToOpen()).
    QObject::connect(&host.window, &shell::MainWindow::firstPaint, service, [service] { QTimer::singleShot(0, service, [service] { service->ensureLoaded(); }); });
    return w;
}

}  // namespace mithnah::library
