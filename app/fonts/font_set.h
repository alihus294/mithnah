// Loads the bundled fonts (two families, three files; app/fonts/README.md) and nothing else. Both are embedded Qt resources, registered with
// QFontDatabase::addApplicationFontFromData; no file is read from disk and no system font is ever chosen (text/text_style.cpp turns
// font merging off).
//
// Order (phase 4-6 ruling 2, everything not needed for the first frame runs after it):
//   loadUiFont()        before the first paint: the first frame is UI text (Noto Naskh Arabic, Regular and Bold)
//   loadReadingFont()   after the first frame, or implicitly by ensureLoaded() when a slideshow needs it earlier (Scheherazade New)
// Both are idempotent and main-thread only (QFontDatabase). A load returns the registered family name checked against theme::k*Family,
// so a wrong file in the resource can never pass silently.
#pragma once

#include <QByteArray>
#include <QString>

#include "common/result.h"

namespace mithnah::fonts {

common::Status loadUiFont();
common::Status loadReadingFont();
bool uiFontLoaded();
bool readingFontLoaded();

/// Loads the font that provides `family` (one of the two bundled family names). Other names: failure "fonts.unknown_family".
common::Status ensureLoaded(const QString& family);

/// The bytes of an embedded file: "ScheherazadeNew-Regular.ttf", "NotoNaskhArabic-Regular.ttf", "NotoNaskhArabic-Bold.ttf" (tests hash them) or the two licence texts.
QByteArray resourceBytes(const QString& fileName);
/// The OFL text of a bundled family (help / about screen).
QString licenceText(const QString& family);

namespace errors {
inline constexpr const char kMissing[] = "fonts.resource_missing";
inline constexpr const char kRejected[] = "fonts.rejected_by_qt";
inline constexpr const char kWrongFamily[] = "fonts.wrong_family";
inline constexpr const char kUnknown[] = "fonts.unknown_family";
}  // namespace errors

}  // namespace mithnah::fonts
