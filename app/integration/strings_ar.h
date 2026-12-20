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
/// Ruling 231b: outside a prayer window the update is applied in a quiet moment and the screen is back in about a minute; inside one
/// (update_controller.h insidePrayerWindow: 10 minutes before to 30 after a prayer) it waits until after the prayer.
QString usbUpdateBody(bool insidePrayerWindow = false);
QString usbResetTitle();
/// Ruling 635(a): what «نعم» removes. A store that cannot be used is deleted whole, with every pairing (core/security resetPinFromUsb), so that
/// body never says that the phones stay.
QString usbResetBody(bool storeUsable);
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
