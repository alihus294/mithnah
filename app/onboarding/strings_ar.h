// UI strings of the onboarding / location picker (CONVENTIONS section 7). Same rules as settings/strings_ar.h: one table, Arabic only,
// %1/%2 filled with QString::arg, every character checked against the bundled font by tests/unit/onboarding_ui.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::onboarding {

enum class Str {
    Title, Subtitle, SettingsTitle, SettingsSubtitle, SearchLabel, SearchHint, PresetsTitle, ResultsTitle, NoResults, Loading, LoadFailed,
    OfflineNote, CoordsButton, Skip, SkipTitle, SkipText, SkipYes, SkipNo, ConfirmTitle, ConfirmCoords, ConfirmZone, ConfirmCountry, ConfirmYes, ConfirmNo,
    CoordsTitle, CoordsHint, Lat, Lng, Name, DefaultName, ErrLat, ErrLng, ErrName, Save, Back, Close, SaveFailed, ChooseHint, KeyUp, KeyDown, KeyChoose,
    KeySwitch, RegionTitle, RegionText, RegionYes, RegionNo, PlacesSubtitle, PlacesHint, OtherCities, NoPlaceMatch, NearLine, TimesToday, Fajr, Dhuhr, Asr, Maghrib, Isha, Am, Pm, kCount
};

QString str(Str id);
int stringCount();
Str stringIdAt(int index);
QStringList allStrings();

}  // namespace mithnah::onboarding
