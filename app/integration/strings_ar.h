// Arabic texts of app/integration, in one table (CONVENTIONS section 7). `all()` lets a test prove the UI font has every glyph.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::integration::strings {

/// A toast after the old app's settings were taken over; the hint names the most important thing that did not come over.
QString importedTitle();
QString importedHintAllFine();
/// A toast after a new phone took the place of the one that was not used for the longest time (the limit of paired phones was reached).
QString evictedTitle(const QString& deviceName);
QString evictedHint();
/// The USB question (usb_prompt.h) and its answers.
QString usbKeys();
QString usbUpdateTitle(const QString& version);
QString usbUpdateBody();
QString usbResetTitle();
QString usbResetBody();
QString resetDoneTitle();
QString resetDoneHint();
QString usbStagedTitle();
QString usbStagedHint();

QStringList all();

}  // namespace mithnah::integration::strings
