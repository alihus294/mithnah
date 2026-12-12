// Wiring of the library feature: the service (child of the window), the two screens and the deferred load. Separate from the feature entry
// point so tests can build the same thing on a ShellFixture.
#pragma once

#include "library/library_service.h"
#include "shell/feature_host.h"

namespace mithnah::library {

struct LibraryWiring {
    LibraryService* service = nullptr;
};

/// Creates the service as a child of host.window, registers the factories of ids::kLibrary and ids::kFavourites (global key F4 is bound by the
/// shell to ids::kLibrary), and schedules ensureLoaded() for after the first paint. `paths` default: ContentPaths from the environment.
LibraryWiring wireLibrary(shell::FeatureHost& host);
LibraryWiring wireLibrary(shell::FeatureHost& host, const ContentPaths& paths);

}  // namespace mithnah::library
