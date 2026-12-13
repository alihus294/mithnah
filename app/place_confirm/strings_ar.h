// UI strings of the place confirmation (CONVENTIONS section 7): one table, Arabic only, %1/%2 filled with QString::arg, every character checked
// against the bundled font by tests/unit/place_confirm.
#pragma once

#include <QString>
#include <QStringList>

namespace mithnah::place_confirm {

enum class Str { Title, Country, Coords, Zone, Yes, No, NearLine, TimesToday, Fajr, Dhuhr, Asr, Maghrib, Isha, Am, Pm, KeySwitch, KeyChoose, kCount };

QString str(Str id);
int stringCount();
Str stringIdAt(int index);
QStringList allStrings();

}  // namespace mithnah::place_confirm
