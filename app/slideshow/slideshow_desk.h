// What the operator's window says of an open dua (ruling 902): its name, the page's number, the page's text whole, and the buttons of the slideshow screen.
#pragma once

#include "shell/feature_host.h"
#include "slideshow/reading_settings.h"
#include "slideshow/resumed_deck.h"

namespace mithnah::slideshow {

void wireSlideshowDesk(shell::FeatureHost& host, ReadingSettings* settings, ResumedDeck* resumed);

}  // namespace mithnah::slideshow
