// Arabic texts of app/integration, in one table (CONVENTIONS section 7). `all()` lets a test prove the UI font has every glyph.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::integration::strings {

/// On the wall while the settings shown may not be the mosque's latest (config_guard.h). One text for "an older backup" and "the built-in
/// defaults": what to do is the same.
QString restoreNotice();
/// A toast after the old app's settings were taken over; the hint names the most important thing that did not come over.
QString importedTitle();
QString importedHintAllFine();

QStringList all();

}  // namespace mithnah::integration::strings
