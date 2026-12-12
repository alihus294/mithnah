// Core state -> protocol JSON ($defs/Slideshow, $defs/Tracker, library and city items).
#pragma once

#include <QJsonObject>

#include "content/library_index.h"
#include "remote/server/city_directory.h"
#include "slideshow/slideshow.h"
#include "tracker/tracker.h"

namespace mithnah::remote {

QJsonObject slideshowJson(const slideshow::SlideshowSnapshot& s);
QJsonObject trackerJson(const tracker::TrackerSnapshot& t);
QJsonObject libraryItemJson(const content::LibraryEntry& e);
QJsonObject cityJson(const City& c);

}  // namespace mithnah::remote
