// The slideshow feature (work order 4-3): installs the real paginator, registers the overlay and keeps it in step with AppState (a deck opened
// by the library, the phone or a resume shows the overlay; a close from anywhere removes it), and records the open page for crash-resume.
#include "shell/feature_host.h"
#include "slideshow/slideshow_wiring.h"

namespace mithnah::app {

void registerFeature_slideshow(shell::FeatureHost& host) {
    slideshow::wireSlideshow(host);
}

}  // namespace mithnah::app
