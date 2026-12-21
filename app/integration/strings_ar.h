// Arabic texts of app/integration, in one table (CONVENTIONS section 7). `all()` lets a test prove the UI font has every glyph.
#pragma once

#include <QString>
#include <QStringList>

#include "update/quiet_time.h"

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
/// The keys under «نعم» while «لا» has the focus (ruling 763): the arrow that goes to it, then the key that answers.
QString usbArrowThen(const QString& arrow, const QString& key);
/// Under the question (rulings 373, 374): it closes by itself after `minutes` without a key or mouse input, and the answer is then "no".
QString usbClosesBy(int minutes);
QString usbUpdateTitle(const QString& version);
/// Ruling 231b: outside a prayer window the update is applied in a quiet moment and the screen is back in about a minute; inside one
/// (update_controller.h insidePrayerWindow: 10 minutes before to 30 after a prayer) it waits until after the prayer.
/// R9 (ruling 567): with the clock unset nobody but the person can tell whether it is prayer time, and «نعم» installs at once; with a time that the
/// restart loses, the body adds that it must be set again.
/// Ruling 725 (855 Q8): `installsHere` false (started without the launcher): the promise clause says it does not install until the app is opened from its
/// shortcut, and the rest of the body stands; the clock's variants do not apply, as nothing installs here.
QString usbUpdateBody(bool insidePrayerWindow = false, update::ClockHold clock = update::ClockHold::None, bool installsHere = true);
QString usbResetTitle();
/// Ruling 635(a): what «نعم» removes. A store that cannot be used is deleted whole, with every pairing (core/security resetPinFromUsb), so that
/// body never says that the phones stay.
QString usbResetBody(bool storeUsable);
QString resetDoneTitle();
/// `phonesKept`: what happened, not what the question said (ruling 666).
QString resetDoneHint(bool phonesKept);
QString usbStagedTitle();
/// What follows the «نعم» to a package.
enum class UsbStaged {
    Quiet,      ///< it goes at the next quiet moment
    AtOnce,     ///< the question said that the clock is unset, and nothing holds the installation back
    ClockLost,  ///< the question promised a quiet moment and the clock has been lost since: the request is dropped (rulings 700, 705)
    TimeNotKept,   ///< the same, when a restart would lose the time shown and the question did not say so (ruling 751)
    NotHere,    ///< this process cannot install: started without the launcher (ruling 725, 855 Q8)
};
QString usbStagedHint(UsbStaged then = UsbStaged::Quiet);
/// The location a phone proposed (phase 7 ruling 193): the card's heading when the phone gave no name and no city is within 50 km, and the
/// toast after the operator kept it at the wall.
QString phoneLocationName();
QString phoneLocationSaved();

QStringList all();

}  // namespace mithnah::integration::strings
