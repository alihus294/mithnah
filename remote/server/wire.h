// Core state -> protocol JSON ($defs/Slideshow, $defs/PageText, $defs/Tracker, library and city items).
#pragma once

#include <QJsonObject>
#include <QJsonValue>

#include "content/library_index.h"
#include "remote/server/city_directory.h"
#include "slideshow/slideshow.h"
#include "tracker/tracker.h"

namespace mithnah::remote {

/// The bounds of $defs/PageText. The longest paragraph of the library has 260 code points and its longest page 6 lines (test_slideshow_corpus).
inline constexpr int kMaxPageLines = 12;
inline constexpr int kMaxPageTextCodePoints = 600;

/// $defs/PageText: the page's heading and lines, letter for letter (sacred text: never cut, trimmed or corrected). Null when the schema could not
/// carry them exactly as they are (over the bounds above, a control character, a lone surrogate): the whole text or none of it.
QJsonValue pageTextJson(const slideshow::Page& page);
/// `fontPercent`: WallBridge::fontPercent(). pageText is null while closed or blanked.
QJsonObject slideshowJson(const slideshow::Slideshow& show, int fontPercent);
QJsonObject trackerJson(const tracker::TrackerSnapshot& t);
QJsonObject libraryItemJson(const content::LibraryEntry& e);
QJsonObject cityJson(const City& c);

}  // namespace mithnah::remote
