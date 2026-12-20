// The wiring of the slideshow feature, separated from the registration entry so tests can call it with a FeatureHost of their own.
#pragma once

#include "shell/feature_host.h"
#include "slideshow/reading_settings.h"
#include "slideshow/resumed_deck.h"

namespace mithnah::slideshow {

/// What wireSlideshow() created (owned by the window; the pointers stay valid as long as it lives).
struct SlideshowWiring {
    ReadingSettings* settings = nullptr;
    ResumedDeck* resumed = nullptr;   ///< the deck that came back by itself after a restart, until its first key or click (UX-B4)
};

/// Installs the paginator into host.paginator, registers the "slideshow" overlay factory, opens/closes the overlay from AppState changes and
/// records the page in the session store.
SlideshowWiring wireSlideshow(shell::FeatureHost& host);

}  // namespace mithnah::slideshow
