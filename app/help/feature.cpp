// Registers the help screen ("help"; F1 is bound by the main window). The HelpHub (child of the window, objectName "helpHub") is where a
// feature whose overlay is closed registers its key map so help can list it (HelpHub::addSource).
#include "help/feature.h"
#include "help/help_content.h"
#include "help/help_overlay.h"

namespace mithnah::app {

void registerFeature_help(shell::FeatureHost& host) {
    using namespace mithnah::help;
    auto* hub = new HelpHub(&host.window);
    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kHelp), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new HelpOverlay(*h, hub, parent);
    });
}

}  // namespace mithnah::app
