// The features of the real app that register a help source, started the way main() starts them (the generated feature table calls these
// same functions). Declared here because no header declares the library, slideshow and tracker ones (the table declares them itself).
#pragma once

#include "help/feature.h"
#include "onboarding/feature.h"
#include "pairing/feature.h"
#include "settings/feature.h"
#include "shell/feature_host.h"

namespace mithnah::app {
void registerFeature_library(shell::FeatureHost& host);
void registerFeature_slideshow(shell::FeatureHost& host);
void registerFeature_tracker(shell::FeatureHost& host);
}  // namespace mithnah::app

namespace helptest {

inline std::vector<mithnah::shell::FeatureEntry> realFeatures() {
    using namespace mithnah::app;
    return {{"help", &registerFeature_help},         {"library", &registerFeature_library},       {"onboarding", &registerFeature_onboarding},
            {"pairing", &registerFeature_pairing},   {"settings", &registerFeature_settings},     {"slideshow", &registerFeature_slideshow},
            {"tracker", &registerFeature_tracker}};
}

/// The real app opens the first-run screen on a new install; a configured mosque has finished it. Call after start().
template <typename Fixture>
void finishFirstRun(Fixture& f) {
    f.cfg().update([](mithnah::config::Config& c) { c.onboardingCompleted = true; });
    while (f.ov().isOpen(QString::fromLatin1(mithnah::shell::ids::kOnboarding))) f.ov().closeTop();
}

/// How many of them register a help source: settings, library, slideshow, tracker, pairing and the first-run location picker.
constexpr int kRealHelpSources = 6;

}  // namespace helptest
