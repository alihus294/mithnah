// Registers the help screen ("help"; F1 is bound by the main window).
#include "help/feature.h"
#include "help/help_overlay.h"

namespace mithnah::app {

void registerFeature_help(shell::FeatureHost& host) {
    using namespace mithnah::help;
    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kHelp), [h](QWidget* parent) -> shell::Overlay* { return new HelpOverlay(*h, parent); });
}

}  // namespace mithnah::app
