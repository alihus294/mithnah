// Entry point of the pairing module (declared here for tests; the generated feature table declares it for the exe).
#pragma once

#include "shell/feature_host.h"

namespace mithnah::app {
void registerFeature_pairing(mithnah::shell::FeatureHost& host);
}
