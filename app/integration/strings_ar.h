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
QString usbYes();
QString usbNo();
/// Under the question (rulings 373, 374): it closes by itself after `minutes` without a key or mouse input, and the answer is then "no".
QString usbClosesBy(int minutes);
QString usbUpdateTitle(const QString& version);
QString usbUpdateBody();
QString usbResetTitle();
QString usbResetBody();
QString resetDoneTitle();
QString resetDoneHint();
QString usbStagedTitle();
QString usbStagedHint();
/// The location a phone proposed (phase 7 ruling 193): the card's heading when the phone gave no name and no city is within 50 km, and the
/// toast after the operator kept it at the wall.
QString phoneLocationName();
QString phoneLocationSaved();

QStringList all();

}  // namespace mithnah::integration::strings
