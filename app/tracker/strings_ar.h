// UI strings of the tracker screen (CONVENTIONS 7), wording from the old PrayerTracker.jsx. Arrows are painted with QPainter, never typed.
#pragma once

#include <QString>
#include <QStringList>

#include "tracker/tracker.h"

namespace mithnah::tracker::strings {

QString prayerName(Prayer p);                  // الفجر / الظهر / الجمعة / العصر / المغرب / العشاء
QString prayerTitle(const TrackerSnapshot& s); // "صلاة الظهر" or the rakah count when no prayer fits
QString rakahCount(int rakahs);                // ركعتان / ثلاث ركعات / أربع ركعات
QString presetLabel(Prayer p);                 // "الفجر · ركعتان"
QString ordinal(int rakah);                    // الركعة الأولى ... الرابعة
QString progress(int rakah, int rakahs);       // ١ من ٤
QString modeTrack();                           // تتبّع الركعات
QString modeDisplay();                         // عرض فقط
QString imamLabel();                           // الإمام:
QString imamPlaceholder();                     // — اختر الإمام —
QString imamEmptyHint();                       // أضف الأئمة من F3 (المسجد) لتظهر القائمة هنا
QString imamLine(const QString& name);         // الإمام: name
QString prev();
QString next();
QString reset();
QString resetArmed();                         // after the first press of reset, the phone's words
QString close();
QString tasbihTitleFallback();                 // تسبيح السيدة الزهراء عليها السلام
QString times(int count);                      // ×٣٤
QString tasbihPhraseFallback(int order);       // plain names, used only when tasbih.json is missing
QString tasbihProgress();                      // ثم التسبيح
QString helpTitle();                           // the name of the screen in the help table
QString keyNext();
QString keyPrev();
QString keyReset();
QString keyLast();
QStringList all();

}  // namespace mithnah::tracker::strings
