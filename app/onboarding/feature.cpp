// Registers the first-run screen ("onboarding", opened once the event loop runs when the config says onboardingCompleted is false and the
// store can save) and the settings location picker ("location-picker").
#include <QPointer>
#include <QTimer>

#include "onboarding/feature.h"
#include "onboarding/hub.h"
#include "onboarding/location_overlay.h"
#include "onboarding/strings_ar.h"

namespace mithnah::app {

void registerFeature_onboarding(shell::FeatureHost& host) {
    using namespace mithnah::onboarding;
    auto* hub = new OnboardingHub(&host.window);
    shell::FeatureHost* h = &host;
    host.overlays().registerFactory(QString::fromLatin1(shell::ids::kOnboarding), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new LocationOverlay(*h, hub, LocationOverlay::Mode::Onboarding, parent);
    });
    host.overlays().registerFactory(QString::fromLatin1(ids::kLocationPicker), [h, hub](QWidget* parent) -> shell::Overlay* {
        return new LocationOverlay(*h, hub, LocationOverlay::Mode::Settings, parent);
    });
    // Help lists the city-list keys while the screen is closed (the settings reach the picker from their Location tab)
    host.addHelpSource({str(Str::SettingsTitle), [] { return &LocationOverlay::searchKeys(); }, QString::fromLatin1(ids::kLocationPicker)});
    // The wall is built after the features and the window is shown after that: open the first-run screen from the event loop.
    QTimer::singleShot(0, &host.window, [h] {
        if (h->config.config().onboardingCompleted || !h->config.isWritable()) return;
        h->overlays().open(QString::fromLatin1(shell::ids::kOnboarding));
    });
}

}  // namespace mithnah::app
