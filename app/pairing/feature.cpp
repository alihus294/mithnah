// Registers the pairing screen ("pairing"). The hub (child of the window, objectName "pairingHub") carries the backend that Phase 7 installs
// over the phone remote server. Which key or menu entry opens the screen is the menu's / the wall's business (they call
// overlays().toggle("pairing")); this module binds no key.
#include "pairing/backend.h"
#include "pairing/feature.h"
#include "pairing/pairing_overlay.h"
#include "pairing/strings_ar.h"

namespace mithnah::app {

void registerFeature_pairing(shell::FeatureHost& host) {
    using namespace mithnah::pairing;
    auto* hub = new PairingHub(&host.window);
    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kPairing), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new PairingOverlay(*h, hub, parent);
    });
    host.addHelpSource({str(Str::Title), [] { return &PairingOverlay::helpKeys(); }, QString::fromLatin1(shell::ids::kPairing)});
}

}  // namespace mithnah::app
