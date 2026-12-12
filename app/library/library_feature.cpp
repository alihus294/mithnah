// The library feature (work order 4-3): the service, the library screen (F4) and the favourites screen, loaded after the first frame.
#include "library/library_wiring.h"

namespace mithnah::app {
void registerFeature_library(shell::FeatureHost& host) { library::wireLibrary(host); }
}  // namespace mithnah::app
