// The tracker feature (work order 4-3): the rakah tracker screen as a view of AppState.
#include "shell/feature_host.h"
#include "tracker/tracker_wiring.h"

namespace mithnah::app {
void registerFeature_tracker(shell::FeatureHost& host) { tracker::wireTracker(host); }
}  // namespace mithnah::app
