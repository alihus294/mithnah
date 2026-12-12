// Wiring of the tracker feature: registers the screen (F5, the floating menu) and keeps it in step with AppState (the phone can open and close
// the tracker too). The tasbih text comes from the library service when the library feature is present.
#pragma once

#include "shell/feature_host.h"

namespace mithnah::tracker {

void wireTracker(shell::FeatureHost& host);

}  // namespace mithnah::tracker
